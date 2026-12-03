local M = {}
local path = 'recruitment-state.bin'
local header = 'AICTACT\017'
-- Format 16 has 9 patrol route records of 9 words per player: no record for
-- native slot 15, and the leader's best distance to the route point in place
-- of its last tile.
local header16, routes16, routeWords16 = 'AICTACT\016', 9, 9
-- Format 15 has no shelterTick and shelterHost words at the end of each lord
-- hunt record.
local header15, huntWords15 = 'AICTACT\015', 17
-- Format 14 has no reliefSize word at the end of each player's ally record.
local header14, allyWords14 = 'AICTACT\014', 65
local huntArrays = {'lordHuntRetarget', 'lordHuntSiege', 'lordHuntSwitch', 'lordHuntShare', 'lordHuntSplit'}
local huntFallbacks = {'lordHuntRetargetFallback', 'lordHuntSiegeFallback', 'lordHuntSwitchFallback',
  'lordHuntShareFallback', 'lordHuntSplitFallback'}
local configurationBytes, aicBytes, censusWords, harassWords = 16 * 352, 16 * 676, 9 * 80, 9 * 9
-- Per-AI ally settings: one word per setting and character.
local allyBytes = #require('config.allies').settings * 4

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
  local attacks = require('config.attacks')
  local patrolArrays, routesFormation = attacks.arrays, attacks.formations.Routes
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
  local function active()
    -- The module-level engineer switch participates in match identity.
    if core.readInteger(native.safePlacementFallback) ~= 0 then return true end
    if core.readInteger(native.engineerRoleFallback) ~= 0 then return true end
    if core.readInteger(native.siegePaymentFallback) ~= 0 then return true end
    if core.readInteger(native.siegeHarassFallback) ~= 0 then return true end
    if core.readInteger(native.largeSiegeFallback) ~= 0 then return true end
    -- Lord hunt keeps detachments and their census in this section.
    if core.readInteger(native.lordHuntRetargetFallback) ~= 0
        or core.readInteger(native.lordHuntShareFallback) ~= 0 then return true end
    -- Extra patrol and siege-defence groups and patrol routes keep their records in this section.
    if core.readInteger(native.patrolExtraGroupsFallback) ~= 0
        or core.readInteger(native.siegeScreenExtraGroupsFallback) ~= 0
        or core.readInteger(native.patrolFormationFallback) == routesFormation then return true end
    -- Ally help keeps gifts and relief timers in this section.
    if core.readInteger(native.allyFallback) ~= 0 or core.readInteger(native.allyFallback + 4) ~= 0 then
      return true
    end
    if core.readString(native.allySettings + allyBytes, 16 * allyBytes) ~= string.rep('\0', 16 * allyBytes) then
      return true
    end
    for ai = 1, 16 do
      for _, name in ipairs(huntArrays) do
        if core.readInteger(native[name] + ai * 4) ~= 0 then return true end
      end
      if core.readInteger(native.patrolExtraGroups + ai * 4) > 1
          or core.readInteger(native.siegeScreenExtraGroups + ai * 4) > 1
          or core.readInteger(native.patrolFormation + ai * 4) == routesFormation + 1 then return true end
      if core.readInteger(native.siegePaymentPolicy + ai * 4) ~= 0 then return true end
      if core.readInteger(native.siegeHarassPolicy + ai * 4) ~= 0
          or core.readInteger(native.siegeHarassMinimum + ai * 4) ~= 0 then return true end
      if core.readInteger(native.largeSiegePolicy + ai * 4) ~= 0
          or core.readInteger(native.siegeForceMaximum + ai * 4) ~= 0 then return true end
      local address = native.configuration + ai * 352
      if core.readInteger(address) ~= 0 or core.readInteger(address + 288) ~= 0
          or core.readInteger(address + 292) ~= 0 or core.readInteger(address + 296) ~= 0
          or core.readInteger(address + 316) ~= 0 or core.readInteger(address + 320) ~= 0
          or core.readInteger(address + 344) ~= 0 then return true end
    end
    return false
  end
  -- The saved identity in order: a word for all AIs, or {address, bytes} of
  -- one entry for each of the AIs 1 to 16.
  local function identityParts()
    local interval, target = legacyIdentity()
    return {word(interval), word(core.readInteger(native.game.initialDefenseTicks)), word(target),
      word(core.readInteger(native.safePlacementFallback)),
      word(core.readInteger(native.engineerRoleFallback)),
      word(core.readInteger(native.siegePaymentFallback)), {native.siegePaymentPolicy + 4, 4},
      word(core.readInteger(native.siegeHarassFallback)),
      word(core.readInteger(native.siegeHarassMinimumFallback)),
      {native.siegeHarassPolicy + 4, 4}, {native.siegeHarassMinimum + 4, 4},
      word(core.readInteger(native.largeSiegeFallback)),
      word(core.readInteger(native.siegeForceMaximumFallback)),
      {native.largeSiegePolicy + 4, 4}, {native.siegeForceMaximum + 4, 4},
      {native.configuration + 352, configurationBytes / 16}, {native.game.aicRecords, aicBytes / 16}}
  end
  local function identity()
    local result = {header}
    for _, part in ipairs(identityParts()) do
      result[#result + 1] = type(part) == 'string' and part or core.readString(part[1], 16 * part[2])
    end
    return table.concat(result)
  end
  -- Which players' saved records were made with their current settings: the
  -- words for all AIs, and for an AI player its own entries, are unchanged.
  local function compatiblePlayers(bytes)
    local shared, ais, offset = true, {}, #header
    for _, part in ipairs(identityParts()) do
      if type(part) == 'string' then
        shared = shared and bytes:sub(offset + 1, offset + 4) == part
        offset = offset + 4
      else
        for ai = 1, 16 do
          local start = offset + (ai - 1) * part[2]
          ais[ai] = ais[ai] ~= false
            and bytes:sub(start + 1, start + part[2]) == core.readString(part[1] + (ai - 1) * part[2], part[2])
        end
        offset = offset + 16 * part[2]
      end
    end
    local result = {}
    for player = 1, 8 do
      local ai = army.character(player) - 1
      result[player] = shared and (ai < 1 or ai > 16 or ais[ai])
    end
    return result
  end
  -- Multiplayer peers must also agree on settings that keep no saved state.
  -- Those settings stay out of save admission: a save reloads with changed
  -- patrol settings and simply follows them from the next native decision.
  local function matchIdentity()
    local result = {identity(), version}
    for _, name in ipairs(patrolArrays) do result[#result + 1] = core.readString(native[name] + 4, 16 * 4) end
    for _, name in ipairs(patrolArrays) do result[#result + 1] = word(core.readInteger(native[name .. 'Fallback'])) end
    for _, name in ipairs(huntArrays) do result[#result + 1] = core.readString(native[name] + 4, 16 * 4) end
    for _, name in ipairs(huntFallbacks) do result[#result + 1] = word(core.readInteger(native[name])) end
    result[#result + 1] = core.readString(native.allySettings + allyBytes, 16 * allyBytes)
    result[#result + 1] = core.readString(native.allyFallback, allyBytes)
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
    return table.concat(result)
  end
  local function payloadSize()
    return #identity() + 8 + (censusWords + combat.wordCount + army.wordCount + raids.wordCount + harassWords
      + groups.wordCount + hunts.wordCount + routes.wordCount + allies.wordCount) * 4
  end
  -- A format-14 payload as format 15: each ally record gains reliefSize 0.
  -- A format-15 payload as format 16: each lord hunt record gains shelterTick
  -- and shelterHost 0, and a record that left its hiding castle checks the
  -- hiding again. A format-16 payload as format 17: each player gains an empty
  -- route for slot 15 before its other routes, and each route's distance word
  -- becomes leaderX and leaderY 0. A payload of another size is left to the
  -- size check.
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
    local size16 = payloadSize() - routes.wordCount * 4 + routeBytes16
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
    if bytes:sub(1, #header16) ~= header16 or not sized(size16) then return bytes end
    -- The patrol routes come before the ally records.
    local records = #bytes - allies.wordCount * 4 - routeBytes16
    local result = {header, bytes:sub(#header16 + 1, records)}
    for route = 0, players * routes16 - 1 do
      if route % routes16 == 0 then result[#result + 1] = string.rep('\0', native.patrolRouteSize) end
      local start = records + route * routeWords16 * 4
      result[#result + 1] = bytes:sub(start + 1, start + 28) .. word(0) .. word(0)
        .. bytes:sub(start + 33, start + 36)
    end
    result[#result + 1] = bytes:sub(records + routeBytes16 + 1)
    return table.concat(result)
  end
  local function validate(bytes)
    assert(type(bytes) == 'string', 'AIC Tactics: missing saved recruitment state')
    local expected = identity()
    local size = payloadSize()
    bytes = upgrade(bytes)
    -- Earlier saves carry a 64-character package fingerprint after the header.
    if #bytes == size + 64 and bytes:sub(#header + 1, #header + 64):match('^%x+$') then bytes = bytes:sub(1, #header) .. bytes:sub(#header + 65) end
    assert(#bytes == size and bytes:sub(1, #header) == header, 'AIC Tactics: unknown saved policy state format')
    local offset = #expected + 1
    local tick, valid = number(bytes, offset), number(bytes, offset + 4)
    assert(valid <= 1, 'AIC Tactics: invalid saved defense census')
    local counts, total = {}, 0
    for index = 0, censusWords - 1 do
      local count = number(bytes, offset + 8 + index * 4)
      assert(count <= native.game.unitCapacity and (index >= 80 and index % 80 ~= 0 or count == 0),
        'AIC Tactics: invalid saved defender count')
      counts[index + 1], total = count, total + count
    end
    assert(total <= native.game.unitCapacity, 'AIC Tactics: saved defender count exceeds the native pool')
    local combatValues = {}
    for index = 0, combat.wordCount - 1 do
      combatValues[index + 1] = number(bytes, offset + 8 + (censusWords + index) * 4)
    end
    combat.validate(combatValues)
    local armyValues = {}
    for index = 0, army.wordCount - 1 do
      armyValues[index + 1] = number(bytes, offset + 8 + (censusWords + combat.wordCount + index) * 4)
    end
    army.validate(armyValues)
    local raidValues = {}
    for index = 0, raids.wordCount - 1 do
      raidValues[index + 1] = number(bytes, offset + 8 + (censusWords + combat.wordCount + army.wordCount + index) * 4)
    end
    raids.validate(raidValues)
    local planValues = {}
    local planOffset = offset + 8 + (censusWords + combat.wordCount + army.wordCount + raids.wordCount) * 4
    for index = 0, harassWords - 1 do
      planValues[index + 1] = number(bytes, planOffset + index * 4)
    end
    for player = 0, 8 do
      local start = player * 9 + 1
      -- Phases 0 and 1 start a new plan. The last three words are unused.
      assert(planValues[start] <= 8 and planValues[start + 4] <= 7 and planValues[start + 5] <= 3,
        'AIC Tactics: invalid saved siege harassment plan')
    end
    local groupValues = {}
    local groupOffset = planOffset + harassWords * 4
    for index = 0, groups.wordCount - 1 do
      groupValues[index + 1] = number(bytes, groupOffset + index * 4)
    end
    groups.validate(groupValues)
    local huntValues = {}
    local huntOffset = groupOffset + groups.wordCount * 4
    for index = 0, hunts.wordCount - 1 do
      huntValues[index + 1] = number(bytes, huntOffset + index * 4)
    end
    hunts.validate(huntValues, groupValues)
    local routeValues = {}
    local routeOffset = huntOffset + hunts.wordCount * 4
    for index = 0, routes.wordCount - 1 do
      routeValues[index + 1] = number(bytes, routeOffset + index * 4)
    end
    routes.validate(routeValues)
    local allyValues = {}
    local allyOffset = routeOffset + routes.wordCount * 4
    for index = 0, allies.wordCount - 1 do
      allyValues[index + 1] = number(bytes, allyOffset + index * 4)
    end
    allies.validate(allyValues)
    return tick, valid, counts, combatValues, armyValues, raidValues, planValues, groupValues, huntValues,
      routeValues, allyValues, compatiblePlayers(bytes)
  end
  -- Records of a player whose settings changed since the save: the attack
  -- target commitment and the siege harassment plan start again, and the
  -- reserve rejoins the native attack groups. Detached groups, lord hunts,
  -- patrol routes, raids, ally help, incidents and census snapshots stay; their
  -- owners check them against the live tribes and apply the current settings
  -- at the next decision. Returns the changed players.
  local function restore(bytes)
    local tick, valid, counts, combatValues, armyValues, raidValues, planValues, groupValues, huntValues,
      routeValues, allyValues, compatible =
      validate(bytes)
    local changed = {}
    for player = 1, 8 do
      if not compatible[player] then
        changed[#changed + 1] = player
        combat.forgetTarget(combatValues, player)
        army.handBack(armyValues, player)
        for index = player * 9 + 1, player * 9 + 9 do planValues[index] = 0 end
      end
    end
    -- Validate the entire payload before writing any state.
    core.writeInteger(native.defenseCensusValid, 0)
    for index, count in ipairs(counts) do core.writeInteger(native.defenseTypeCounts + (index - 1) * 4, count) end
    core.writeInteger(native.defenseCensusTick, tick >= 2147483648 and tick - 4294967296 or tick)
    core.writeInteger(native.defenseCensusValid, valid)
    combat.restore(combatValues)
    army.restore(armyValues)
    raids.restore(raidValues)
    groups.restore(groupValues)
    hunts.restore(huntValues, groupValues)
    routes.restore(routeValues)
    allies.restore(allyValues)
    for index, value in ipairs(planValues) do
      core.writeInteger(native.siegeHarassPlans + (index - 1) * 4,
        value >= 2147483648 and value - 4294967296 or value)
    end
    return changed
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
      validate = function(self, handle)
        if handle.required then
          assert(handle:exists(path), 'AIC Tactics: required policy state is missing from this save')
        end
      end,
      deserialize = function(self, handle)
        -- A section is restored even with its features now off: the
        -- detached groups in it go back to their slots at the next AI update.
        local ok, err = handle:exists(path) and pcall(validate, handle:get(path))
        if ok then
          local changed = restore(handle:get(path))
          if #changed > 0 then
            log(INFO, 'AIC Tactics: AI settings changed since this save for player(s) ' .. table.concat(changed, ', ')
              .. '; their attack plans start again')
          end
          return
        end
        if err then log(INFO, 'AIC Tactics: saved policy state not restored (' .. tostring(err) .. '); starting with empty policy state') end
        initialize()
      end,
    },
  }
end
return M
