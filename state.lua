local M = {}
local path = 'recruitment-state.bin'
local header = 'AICTACT\020'
-- Format 19 has no attack wave steps at the end; format 17 is format 19.
local header19, header17 = 'AICTACT\019', 'AICTACT\017'
-- Format 16 has 9 patrol route records of 9 words per player: no record for
-- native slot 15, and the leader's best distance to the route point in place
-- of its last tile.
local header16, routes16, routeWords16 = 'AICTACT\016', 9, 9
-- Format 15 has no shelterTick and shelterHost words at the end of each lord
-- hunt record.
local header15, huntWords15 = 'AICTACT\015', 17
-- Format 14 has no reliefSize word at the end of each player's ally record.
local header14, allyWords14 = 'AICTACT\014', 65
local huntArrays = {'lordHuntRetarget', 'lordHuntSiege', 'lordHuntShare', 'lordHuntSplit', 'lordHuntBreachBuildings'}
local huntFallbacks = {'lordHuntRetargetFallback', 'lordHuntSiegeFallback', 'lordHuntShareFallback',
  'lordHuntSplitFallback', 'lordHuntBreachBuildingsFallback'}
local configurationBytes, aicBytes, censusWords, harassWords, waveWords = 16 * 352, 16 * 676, 9 * 80, 9 * 9, 9
-- The saved identity: the header, 10 words for all AIs, 5 words for each of
-- the AIs 1 to 16, and the configuration and AIC records of the AIs 1 to 16.
-- The AI words after largeSiegePolicy stay zero.
local identityBytes = #header + 10 * 4 + 5 * 16 * 4 + configurationBytes + aicBytes
-- Per-AI ally settings: one word per setting and character.
local allyBytes = #require('config.allies').settings * 4
-- Per-AI storage maximums: one word per resource type and character.
local storageBytes = require('config.economy').words * 4

local function word(value)
  if value < 0 then value = value + 4294967296 end
  local bytes = {}
  for index = 1, 4 do
    bytes[index] = string.char(value % 256)
    value = math.floor(value / 256)
  end
  return table.concat(bytes)
end

local function number(bytes, offset)
  local a,b,c,d = bytes:byte(offset, offset + 3)
  return a + b * 256 + c * 65536 + d * 16777216
end

function M.new(native, legacyInterval, version)
  assert(type(version) == 'string', 'AIC Tactics: missing module version')
  assert(native.configurationSize == 352, 'AIC Tactics: incompatible save ABI')
  assert(native.siegeHarassPlanSize == 36, 'AIC Tactics: incompatible siege plan ABI')
  assert(type(native.captureIntegrityWithIdentity) == 'number'
    and type(native.observeIntegrityBoundaryWithIdentity) == 'number', 'AIC Tactics: incompatible integrity ABI')
  local combat = require('combat-state').new(native)
  local army = require('army-state').new(native)
  local raids = require('raid-state').new(native)
  local groups = require('group-state').new(native)
  local hunts = require('lord-hunt-state').new(native)
  local routes = require('patrol-state').new(native)
  local patrolArrays = require('config.attacks').arrays
  local allies = require('ally-state').new(native)
  local nativeIntegrity = core.exposeCode(native.captureIntegrityWithIdentity, 4, 0)
  local observeBoundary = core.exposeCode(native.observeIntegrityBoundaryWithIdentity, 4, 0)
  local boundaryIntegrity = core.exposeCode(native.captureBoundaryIntegrity, 0, 0)
  local observed=false
  local function digest()
    local first, second = core.readInteger(native.integrityDigest), core.readInteger(native.integrityDigest + 4)
    if first < 0 then first = first + 4294967296 end
    if second < 0 then second = second + 4294967296 end
    return string.format('aic-tactics-word-digest-v1-%08x%08x', first, second)
  end
  local function legacyIdentity()
    local value = legacyInterval
    if type(value) == 'function' then
      local target
      value, target = value()
      assert(value ~= nil, target)
      return value and 1 or 0, target
    end
    return value and 1 or 0, core.readInteger(native.legacyTargetPolicy)
  end
  local function observe(callback)
    local interval, target = legacyIdentity()
    callback(interval, core.readInteger(native.game.initialDefenseTicks), target, native.game.aicRecords)
  end
  -- Whether the records hold troops or an attack commitment that AIC Tactics
  -- owns: a reserve, detached or split raid groups, or a target commitment.
  local function owns(records)
    return army.holdsGroups(records.army) or groups.holdsGroups(records.groups)
      or raids.holdsGroups(records.raids) or combat.commits(records.combat)
  end
  local function settingsActive()
    -- The module-level engineer switch participates in match identity.
    if core.readInteger(native.safePlacementFallback) ~= 0 then return true end
    if core.readInteger(native.engineerRoleFallback) ~= 0 then return true end
    if core.readInteger(native.siegePaymentFallback) ~= 0 then return true end
    if core.readInteger(native.siegeHarassFallback) ~= 0 then return true end
    if core.readInteger(native.largeSiegeFallback) ~= 0 then return true end
    -- Native raid slots keep their target search in the raid records.
    if core.readInteger(native.raidRetargetFallback) ~= 0 then return true end
    -- Lord hunt keeps detachments and their census in this section.
    if core.readInteger(native.lordHuntRetargetFallback) ~= 0
        or core.readInteger(native.lordHuntShareFallback) ~= 0 then return true end
    -- Extra patrol and siege-defence groups and patrol routes keep their records in this section.
    if core.readInteger(native.patrolExtraGroupsFallback) ~= 0
        or core.readInteger(native.siegeScreenExtraGroupsFallback) ~= 0
        or core.readInteger(native.patrolModeFallback) ~= 0 then return true end
    -- Ally help keeps gifts and relief timers in this section.
    if core.readInteger(native.allyFallback) ~= 0 or core.readInteger(native.allyFallback + 4) ~= 0 then
      return true
    end
    if core.readString(native.allySettings + allyBytes, 16 * allyBytes) ~= string.rep('\0', 16 * allyBytes) then
      return true
    end
    -- The attack wave steps are saved in this section.
    if core.readInteger(native.attackWaveFallback) ~= 0 then return true end
    for ai = 1, 16 do
      if core.readInteger(native.attackBuildingParts + ai * 4) ~= 0 then return true end
      for _, name in ipairs(huntArrays) do
        if core.readInteger(native[name] + ai * 4) ~= 0 then return true end
      end
      if core.readInteger(native.patrolExtraGroups + ai * 4) > 1
          or core.readInteger(native.siegeScreenExtraGroups + ai * 4) > 1
          or core.readInteger(native.patrolMode + ai * 4) > 1 then return true end
      if core.readInteger(native.siegePaymentPolicy + ai * 4) ~= 0 then return true end
      if core.readInteger(native.siegeHarassPolicy + ai * 4) ~= 0
          or core.readInteger(native.siegeHarassMinimum + ai * 4) ~= 0 then return true end
      if core.readInteger(native.largeSiegePolicy + ai * 4) ~= 0 then return true end
      local address = native.configuration + ai * 352
      if core.readInteger(address) ~= 0 or core.readInteger(address + 288) ~= 0
          or core.readInteger(address + 292) ~= 0 or core.readInteger(address + 296) ~= 0
          or core.readInteger(address + 316) ~= 0 or core.readInteger(address + 320) ~= 0
          or core.readInteger(address + 344) ~= 0 then return true end
    end
    return false
  end
  -- A save also needs AIC Tactics while it owns troops, also with every
  -- feature now off.
  local function active()
    return settingsActive() or owns({army = army.capture(), groups = groups.capture(),
      raids = raids.capture(), combat = combat.capture()})
  end
  local function identity()
    local interval, target = legacyIdentity()
    return header .. word(interval) .. word(core.readInteger(native.game.initialDefenseTicks))
      .. word(target)
      .. word(core.readInteger(native.safePlacementFallback))
      .. word(core.readInteger(native.engineerRoleFallback))
      .. word(core.readInteger(native.siegePaymentFallback))
      .. core.readString(native.siegePaymentPolicy + 4, 16 * 4)
      .. word(core.readInteger(native.siegeHarassFallback))
      .. word(core.readInteger(native.siegeHarassMinimumFallback))
      .. core.readString(native.siegeHarassPolicy + 4, 16 * 4)
      .. core.readString(native.siegeHarassMinimum + 4, 16 * 4)
      .. word(core.readInteger(native.largeSiegeFallback)) .. word(core.readInteger(native.raidRetargetFallback))
      .. core.readString(native.largeSiegePolicy + 4, 16 * 4) .. string.rep('\0', 16 * 4)
      .. core.readString(native.configuration + 352, configurationBytes)
      .. core.readString(native.game.aicRecords, aicBytes)
  end
  -- Multiplayer peers must also agree on settings that keep no saved state.
  -- Those settings stay out of save admission: a save reloads with changed
  -- patrol settings and simply follows them from the next native decision.
  local function matchIdentity()
    local result = {identity(), version}
    for _, name in ipairs(patrolArrays) do result[#result + 1] = core.readString(native[name] + 4, 16 * 4) end
    for _, name in ipairs(patrolArrays) do result[#result + 1] = word(core.readInteger(native[name .. 'Fallback'])) end
    result[#result + 1] = core.readString(native.attackBuildingParts + 4, 16 * 4)
    result[#result + 1] = word(core.readInteger(native.attackWaveFallback))
    for _, name in ipairs(huntArrays) do result[#result + 1] = core.readString(native[name] + 4, 16 * 4) end
    for _, name in ipairs(huntFallbacks) do result[#result + 1] = word(core.readInteger(native[name])) end
    result[#result + 1] = core.readString(native.allySettings + allyBytes, 16 * allyBytes)
    result[#result + 1] = core.readString(native.allyFallback, allyBytes)
    result[#result + 1] = core.readString(native.storageMaxima + storageBytes, 16 * storageBytes)
    -- Features another module left off install no hooks even for an AI that opts in.
    local off = {}
    for key in pairs(native.unavailableFeatures) do off[#off + 1] = key end
    table.sort(off)
    result[#result + 1] = table.concat(off, ',')
    return table.concat(result)
  end
  local function capture()
    local result = {identity(), word(core.readInteger(native.defenseCensusTick)),
      word(core.readInteger(native.defenseCensusValid))}
    for index = 0, censusWords - 1 do
      result[#result + 1] = word(core.readInteger(native.defenseTypeCounts + index * 4))
    end
    for _, value in ipairs(combat.capture()) do result[#result + 1] = word(value) end
    for _, value in ipairs(army.capture()) do result[#result + 1] = word(value) end
    for _, value in ipairs(raids.capture()) do result[#result + 1] = word(value) end
    for index = 0, harassWords - 1 do
      result[#result + 1] = word(core.readInteger(native.siegeHarassPlans + index * 4))
    end
    for _, value in ipairs(groups.capture()) do result[#result + 1] = word(value) end
    for _, value in ipairs(hunts.capture()) do result[#result + 1] = word(value) end
    for _, value in ipairs(routes.capture()) do result[#result + 1] = word(value) end
    for _, value in ipairs(allies.capture()) do result[#result + 1] = word(value) end
    for player = 0, waveWords - 1 do
      result[#result + 1] = word(core.readInteger(native.attackWaveSteps + player * 4))
    end
    return table.concat(result)
  end
  local function payloadSize()
    return identityBytes + 8 + (censusWords + combat.wordCount + army.wordCount + raids.wordCount + harassWords
      + groups.wordCount + hunts.wordCount + routes.wordCount + allies.wordCount + waveWords) * 4
  end
  -- A format-14 payload as format 15: each ally record gains reliefSize 0.
  -- A format-15 payload as format 16: each lord hunt record gains shelterTick
  -- and shelterHost 0, and a record that left its hiding castle checks the
  -- hiding again. A format-16 payload as format 17: each player gains an empty
  -- route for slot 15 before its other routes, and each route's distance word
  -- becomes leaderX and leaderY 0. A format-17 payload is format 19. A
  -- format-19 payload as format 20: every player's attack wave step 0. A
  -- payload of another size is left to the size check.
  local function upgrade(bytes)
    local players = 9
    if bytes:sub(1, #header14) == header14 then
      local records = #bytes - players * allyWords14 * 4
      local result = {header15, bytes:sub(#header14 + 1, records)}
      for player = 0, players - 1 do
        local start = records + player * allyWords14 * 4
        result[#result + 1] = bytes:sub(start + 1, start + allyWords14 * 4) .. word(0)
      end
      bytes = table.concat(result)
    end
    local routeBytes16 = players * routes16 * routeWords16 * 4
    local size19 = payloadSize() - waveWords * 4
    local size16 = size19 - routes.wordCount * 4 + routeBytes16
    -- Earlier saves carry a 64-character package fingerprint after the header.
    local function sized(size) return #bytes == size or #bytes == size + 64 end
    if bytes:sub(1, #header15) == header15 then
      if not sized(size16 - players * 2 * 4) then return bytes end
      -- The hunt records come before the hunt census, the patrol routes and the ally records.
      local records = #bytes - (hunts.wordCount - players * 2 + allies.wordCount) * 4 - routeBytes16
      local result = {header16, bytes:sub(#header15 + 1, records)}
      for player = 0, players - 1 do
        local start = records + player * huntWords15 * 4
        local phase = number(bytes, start + 17)
        if phase % 4 == 3 then phase = phase - 1 end
        result[#result + 1] = bytes:sub(start + 1, start + 16) .. word(phase)
          .. bytes:sub(start + 21, start + huntWords15 * 4) .. word(0) .. word(0)
      end
      result[#result + 1] = bytes:sub(records + players * huntWords15 * 4 + 1)
      bytes = table.concat(result)
    end
    if bytes:sub(1, #header16) == header16 and sized(size16) then
      -- The patrol routes come before the ally records.
      local records = #bytes - allies.wordCount * 4 - routeBytes16
      local result = {header17, bytes:sub(#header16 + 1, records)}
      for route = 0, players * routes16 - 1 do
        if route % routes16 == 0 then result[#result + 1] = string.rep('\0', native.patrolRouteSize) end
        local start = records + route * routeWords16 * 4
        result[#result + 1] = bytes:sub(start + 1, start + 28) .. word(0) .. word(0)
          .. bytes:sub(start + 33, start + 36)
      end
      result[#result + 1] = bytes:sub(records + routeBytes16 + 1)
      bytes = table.concat(result)
    end
    if bytes:sub(1, #header17) == header17 and sized(size19) then bytes = header19 .. bytes:sub(#header17 + 1) end
    if bytes:sub(1, #header19) ~= header19 or not sized(size19) then return bytes end
    return header .. bytes:sub(#header19 + 1) .. string.rep('\0', waveWords * 4)
  end
  -- Reads and checks every saved record; any invalid record is an error.
  local function validate(bytes)
    assert(type(bytes) == 'string', 'AIC Tactics: missing saved recruitment state')
    -- The records are checked against the native pool sizes of the Layout owner.
    require('native-bindings').requireBindings(native.game, {'Layout'})
    local size = payloadSize()
    bytes = upgrade(bytes)
    -- Earlier saves carry a 64-character package fingerprint after the header.
    if #bytes == size + 64 and bytes:sub(#header + 1, #header + 64):match('^%x+$') then bytes = bytes:sub(1, #header) .. bytes:sub(#header + 65) end
    assert(#bytes == size and bytes:sub(1, #header) == header, 'AIC Tactics: unknown saved policy state format')
    local position = identityBytes + 1
    local records = {aic = bytes:sub(identityBytes - aicBytes + 1, identityBytes)}
    for _, block in ipairs({{'census', 2 + censusWords}, {'combat', combat.wordCount}, {'army', army.wordCount},
        {'raids', raids.wordCount}, {'plans', harassWords}, {'groups', groups.wordCount},
        {'hunts', hunts.wordCount}, {'routes', routes.wordCount}, {'allies', allies.wordCount},
        {'waves', waveWords}}) do
      local values = {}
      for index = 0, block[2] - 1 do values[index + 1] = number(bytes, position + index * 4) end
      position = position + block[2] * 4
      records[block[1]] = values
    end
    local census, total = records.census, 0
    assert(census[2] <= 1, 'AIC Tactics: invalid saved defense census')
    for index = 0, censusWords - 1 do
      local count = census[index + 3]
      assert(count <= native.game.unitCapacity and (index >= 80 and index % 80 ~= 0 or count == 0),
        'AIC Tactics: invalid saved defender count')
      total = total + count
    end
    assert(total <= native.game.unitCapacity, 'AIC Tactics: saved defender count exceeds the native pool')
    combat.validate(records.combat)
    army.validate(records.army)
    raids.validate(records.raids)
    for player = 0, 8 do
      local start = player * 9 + 1
      -- Phases 0 and 1 start a new plan. In phases 2 and 3, word 7 is the
      -- side's compass octant + 1, or 0 for a plan that numbers its side.
      local phase = records.plans[start + 5]
      assert(records.plans[start] <= 8 and records.plans[start + 4] <= 7 and phase <= 3
          and (phase < 2 or records.plans[start + 6] <= 8),
        'AIC Tactics: invalid saved siege harassment plan')
    end
    groups.validate(records.groups)
    hunts.validate(records.hunts, records.groups)
    routes.validate(records.routes)
    allies.validate(records.allies)
    -- The longest cycle is 6 + 100 picks.
    for _, step in ipairs(records.waves) do assert(step < 106, 'AIC Tactics: invalid saved attack wave step') end
    return records
  end
  -- Writes checked records. Every player keeps its records with any current
  -- settings; their owners apply the current settings at the next decision.
  local function write(records)
    local census = records.census
    core.writeInteger(native.defenseCensusValid, 0)
    for index = 0, censusWords - 1 do core.writeInteger(native.defenseTypeCounts + index * 4, census[index + 3]) end
    core.writeInteger(native.defenseCensusTick, census[1] >= 2147483648 and census[1] - 4294967296 or census[1])
    core.writeInteger(native.defenseCensusValid, census[2])
    combat.restore(records.combat)
    army.restore(records.army)
    raids.restore(records.raids)
    groups.restore(records.groups)
    hunts.restore(records.hunts, records.groups)
    routes.restore(records.routes)
    allies.restore(records.allies)
    -- A step at or above the player's cycle length starts the cycle again.
    for player, value in ipairs(records.waves) do
      core.writeInteger(native.attackWaveSteps + (player - 1) * 4, value >= 2147483648 and value - 4294967296 or value)
    end
    for index, value in ipairs(records.plans) do
      core.writeInteger(native.siegeHarassPlans + (index - 1) * 4,
        value >= 2147483648 and value - 4294967296 or value)
    end
  end
  -- The single-type attack roles with their AIC unit type fields: AttUnit2,
  -- AttUnitPatrol, AttUnitBackup, AttUnitEngage and AttUnitSiegeDef.
  local roleTypes = {{13, 0x248}, {16, 0x25C}, {17, 0x268}, {18, 0x274}, {19, 0x27C}}
  -- The native bindings of the migration, resolved and published once; false
  -- when they are unavailable.
  local reassign
  local function migration()
    if reassign == nil then
      local ok, failure = pcall(function()
        local bindings = require('native-bindings')
        bindings.requireBindings(native.game, {'AICLayout', 'Layout', 'Army', 'Groups'})
        bindings.publish(native)
      end)
      reassign = ok and core.exposeCode(native.reassignRole, 4, 0)
      if not ok then log(ERROR, 'AIC Tactics: attack roles of the loaded save are not migrated: ' .. tostring(failure)) end
    end
    return reassign
  end
  -- Units keep the attack role that the AIC of their save gave their type.
  -- Where the current AIC moved that type to another of these roles, its
  -- members join that role once at load.
  local function reassignRoles(saved)
    if not native.game.aicRecords and not migration() then return end
    for ai = 1, 16 do
      local current = native.game.aicRecords + (ai - 1) * 676
      for _, from in ipairs(roleTypes) do
        local unitType = number(saved, (ai - 1) * 676 + from[2] + 1)
        if unitType > 0 and unitType < 80 and core.readInteger(current + from[2]) ~= unitType then
          for _, to in ipairs(roleTypes) do
            if core.readInteger(current + to[2]) == unitType then
              if not migration() then return end
              reassign(ai + 1, from[1], to[1], unitType)
            end
          end
        end
      end
    end
  end
  local cleanupOff = 'AIC Tactics: this save holds AI troops that need attack control, which is off'
  -- Validates the entire payload before writing any state.
  local function restore(bytes)
    write(validate(bytes))
  end
  local function initialize()
    core.writeInteger(native.defenseCensusValid, 0)
    core.setMemory(native.defenseTypeCounts, 0, censusWords * 4)
    core.writeInteger(native.defenseCensusTick, 0)
    combat.initialize()
    army.initialize()
    raids.initialize()
    groups.initialize()
    hunts.initialize()
    routes.initialize()
    allies.initialize()
    core.setMemory(native.siegeHarassPlans, 0, harassWords * 4)
    core.setMemory(native.attackWaveSteps, 0, waveWords * 4)
  end
  local function writeState(self, handle)
    if type(legacyInterval) == 'function' and legacyInterval() == nil and not active() then return end
    handle:put(path, capture())
  end
  return {
    capture = capture, validate = validate, restore = restore, identity = identity,
    matchIdentity = matchIdentity,
    callbacks = {
      isRequired = active,
      initialize = initialize,
      serialize = writeState,
      capture = writeState,
      integrity = function()
        observe(nativeIntegrity)
        return digest()
      end,
      observeBoundary = function()
        observe(observeBoundary); observed=true
      end,
      boundaryIntegrity = function()
        assert(observed,'AIC Tactics: no observed replay boundary')
        boundaryIntegrity();return digest()
      end,
      -- Map Extensions calls this for every module before any restores.
      validate = function(self, handle)
        if not handle:exists(path) then
          return assert(not handle.required, 'AIC Tactics: required policy state is missing from this save')
        end
        if owns(validate(handle:get(path))) then
          native.preflightCombat()
          assert(not native.unavailableFeatures.Combat, cleanupOff)
        end
      end,
      deserialize = function(self, handle)
        if not handle:exists(path) then return initialize() end
        local records = validate(handle:get(path))
        -- The combat hooks hand back restored groups and end commitments, also
        -- with every feature now off. They are installed first, as the
        -- restored reserves are reconciled with the native bindings.
        if owns(records) then
          native.activateCombat()
          assert(not native.unavailableFeatures.Combat, cleanupOff)
        end
        write(records)
        reassignRoles(records.aic)
      end,
    },
  }
end
return M
