local context = require('native-context')
local M = {}

-- AICState::canNavigateUnitsFromTileToTargetTile (native-layout's tribe path
-- owner): area of the leader's tile and of the target tile from the area map,
-- then the path finder's area routine (player, area, area, mode 0).
local tribePathSignature = '8B 44 24 04 69 C0 ? ? ? ? 8B 88 ? ? ? ? 0F BF 80 ? ? ? ? 69 C0 90 04 00 00 '..
  '8B 90 ? ? ? ? 0F BF 04 55 ? ? ? ? 8B 54 24 08 0F BF 14 55 ? ? ? ? 6A 00 52 50 51 B9 ? ? ? ? E8 ? ? ? ? '..
  'F7 D8 1B C0 F7 D8 C2 08 00'
-- GameStateStructures::canUnitsNavigateFromKeepToKeep, the climbing-link half
-- of the AI's breach test: keep fields, area map, then the same area routine
-- with mode 2. Its mode-0 twin differs only in the pushed mode. A module may
-- replace the target's no-keep check (+45, 9 bytes).
local keepSignature = '56 8B 74 24 08 8B C6 69 C0 F4 39 00 00 03 C1 83 B8 ? ? ? ? 00 75 09 B8 01 00 00 00 5E C2 08 00 '..
  '8B 54 24 0C 69 D2 F4 39 00 00 03 CA ? ? ? ? ? ? ? ? ? 8B 89 ? ? ? ? 8B 90 ? ? ? ? '..
  '0F B7 04 4D ? ? ? ? 66 85 C0 75 06 33 C0 5E C2 08 00 0F B7 0C 55 ? ? ? ? 66 85 C9 74 ED '..
  '66 3B C8 74 B1 0F BF C9 6A 02 51 0F BF D0 52 56 B9 ? ? ? ? E8'
-- A native wall-owner check: logic flags of the tile, then the wall owner
-- byte decoded as (byte & 7) + 1 and compared with a player.
local wallOwnerSignature = 'A1 ? ? ? ? 84 1C 85 ? ? ? ? 0F 84 ? ? ? ? 0F B6 90 ? ? ? ? A1 ? ? ? ? '..
  '83 E2 07 03 D7 3B D0 0F 85 ? ? ? ? 69 C0 F4 39 00 00'
-- A native test of the wall-or-gatehouse logic flag (0x100).
local wallFlagSignature = '85 C0 0F 84 ? ? ? ? F7 04 9D ? ? ? ? 00 01 00 00 0F 84'
-- chooseRandomBuildingIDFromPlayersArrayOfBuildings: a player's targetable
-- building count (+0x3684), its short list (+0x35BC) and the building type.
local targetableSignature = '8B 4C 24 04 69 C9 F4 39 00 00 53 0F B6 1D ? ? ? ? 56 8B B1 ? ? ? ? 33 C0 83 E3 07 '..
  '85 F6 8D 50 2E 7E ? 55 57 8D A9 ? ? ? ? 89 74 24 14 0F BF 75 00 85 F6 74 ? 33 C9 85 D2 7E ? '..
  '8B FE 69 FF 2C 03 00 00 0F BF BF ? ? ? ?'
-- sendUnitsToAttackBreachedCastle, after the test that ai_attackwave NOPs:
-- the first attack group moves to the target's lord (edx, [esp+0x20]). A
-- failed move (+52) returns 0 for the whole call (+0x13E); a group's attack on
-- the castle starts at +0x49 with its role (eax, [esp+0x10]) and the tribe in
-- edi. The AI is the argument at [esp+0x38].
local breachSignature = '85 D2 74 45 3D BA 00 00 00 74 3E 8B C2 69 C0 90 04 00 00 0F BF 88 ? ? ? ? 0F BF 80 ? ? ? ? '..
  '6A 00 6A 00 6A 00 51 50 57 B9 ? ? ? ? E8 ? ? ? ? 85 C0 0F 84 02 01 00 00 C7 44 24 18 01 00 00 00 '..
  'E9 AD 00 00 00 8B 4C 24 28 50 57 E8 ? ? ? ? 85 C0 0F 85 9A 00 00 00 81 7C 24 10 BA 00 00 00'
local breachMove = '85 C0 0F 84 02 01 00 00'
-- The loop's lord-moved flag ([esp+0x18]) before that move, and the raid
-- order of a group (+0x4F, giveSomeRaidCommand(tribe, role)): the tribe's
-- player and its raid target building, after the roles it never raids.
local breachFlag = '83 7C 24 18 00'
local raidSignature = '55 8B 6C 24 08 56 8B F5 69 F6 ? ? ? ? 8B 86 ? ? ? ? 0F BF 96 ? ? ? ? 57 8B 7C 24 14 '..
  '81 FF BA 00 00 00'
-- updateAIPlayerState in attack state 6: those orders, then the walking and
-- the climbing keep test on the AI and its target; all three failing set
-- state 5.
local breachCallerSignature = 'E8 ? ? ? ? 85 C0 0F 85 ? ? ? ? 8B 97 ? ? ? ? 52 56 B9 ? ? ? ? E8 ? ? ? ? '..
  '85 C0 0F 85 ? ? ? ? 8B 87 ? ? ? ? 50 56 B9 ? ? ? ? E8 ? ? ? ? 85 C0 0F 85 ? ? ? ? C7 87 ? ? ? ? 05 00 00 00'
-- updateAIPlayerState in attack state 1: recreate the engineers' group, set
-- state 2, the gate paths, the approach tile on the way to the target nearest
-- the AI's own campground (+0x2B98), then the move of every attack group to
-- the rally around that tile (+67, moveAttackTribesToLocations).
local rallySignature = '8B 87 ? ? ? ? B9 01 00 00 00 3B C1 75 ? 56 8B CB E8 ? ? ? ? 56 B9 ? ? ? ? '..
  'C7 87 ? ? ? ? 02 00 00 00 E8 ? ? ? ? 56 8B CB E8 ? ? ? ? 39 AF ? ? ? ? 0F 8E ? ? ? ? 56 8B CB E8 ? ? ? ? '..
  '5D 5F 5E 5B C2 04 00'
-- moveAttackTribesToLocations: AI players only, then the attack role table.
local rallyMoveSignature = '83 EC 0C 56 8B 74 24 14 8B C6 69 C0 F4 39 00 00 83 B8 ? ? ? ? 00 0F 84'
-- Attack state 2 right after state 1 (+79): the readiness test (+87) passes when
-- the AIC's share of the attack groups has fewer than 20% of its members walking.
local readySiteSignature = '83 F8 02 75 ? 56 8B CB E8'
local readySignature = '83 EC 14 8B 44 24 18 69 C0 F4 39 00 00'
-- A UnitsState climbing check: the unit's type (+0x8E of the unit record)
-- indexes the game's per-type flag of units that climb onto towers and walls
-- (OpenSHC UnitPropertiesDefinedData DAT_ABLE_TO_CLIMB_TOWERS); knights,
-- horse archers, laddermen and siege engines have 0.
local climbSignature = '0F BF 96 A2 06 00 00 8B 14 95 ? ? ? ? 33 DB 81 FD 8F 01 00 00'
-- TileMapState layer offsets (OpenSHC Map/TileMapState.hpp).
local logicLayer, wallOwnerLayer, areaLayer, rowTable = 0x165160, 0x2C6E50, 0x363ED0, 0x8A40F8

-- The path area layer and its area routine, checked against the siege tile map.
function M.resolveArea(game)
  local read = core.readInteger
  local path = game.tribePath
  context.verify(path, 'tribe path', tribePathSignature)
  local area, finder = read(path + 39), read(path + 61)
  local route = context.call(path + 65, 'area routine')
  assert(read(path + 51) == area and area > 0 and finder > 0,
    'AIC Tactics: inconsistent native tribe path area query')
  assert(area == game.siegeTileMap + areaLayer and game.mapRows == game.siegeTileMap + rowTable,
    'AIC Tactics: inconsistent native tile map layers')
  return {areaMap = area, areaRoute = route, areaPathFinder = finder}
end

-- The logic and wall owner layers, checked against the siege tile map.
function M.resolveWalls(game)
  local read = core.readInteger
  local tileMap = game.siegeTileMap
  local owner = context.find('wall owner check', wallOwnerSignature)
  local flag = context.find('wall flag test', wallFlagSignature)
  local logic, wallOwner = read(owner + 8), read(owner + 21)
  assert(logic == tileMap + logicLayer and read(flag + 11) == logic and wallOwner == tileMap + wallOwnerLayer,
    'AIC Tactics: inconsistent native tile map layers')
  return {tileLogic = logic, tileWallOwner = wallOwner, wallOwnerCheck = owner}
end

function M.resolve(game)
  local read = core.readInteger
  local result = M.resolveArea(game)
  for key, value in pairs(M.resolveWalls(game)) do result[key] = value end
  local area, finder, route = result.areaMap, result.areaPathFinder, result.areaRoute

  local keep = context.find('keep breach test', keepSignature)
  local hasKeep, keepTile = read(keep + 17), read(keep + 56)
  assert(read(keep + 62) == keepTile
      and keepTile - hasKeep == 0x1E0 - 0x94 and game.gameState + hasKeep == game.players + 0x94
      and read(keep + 70) == area and read(keep + 89) == area and read(keep + 115) == finder
      and context.call(keep + 119, 'keep area routine') == route,
    'AIC Tactics: inconsistent native keep breach test')

  local targetable = context.find('targetable buildings', targetableSignature)
  assert(read(targetable + 21) == game.players + 0x3684 and read(targetable + 41) == game.players + 0x35BC
      and read(targetable + 74) == game.buildings + 0x14 + 0xD2,
    'AIC Tactics: inconsistent native targetable building list')

  local breach = context.find('breached castle orders', breachSignature)
  context.verify(breach + 0x103, 'breached castle lord reload', '8B 54 24 20')
  context.verify(breach + 0x13E, 'breached castle end', '5F 5E 5B 33 C0 5D 83 C4 24 C2 04 00')
  context.verify(breach - 0x17, 'breached castle lord flag', breachFlag)
  local raid = context.call(breach + 0x4F, 'breached castle raid order')
  context.verify(raid, 'breached castle raid order', raidSignature)
  assert(read(breach + 43) == game.tribes and read(raid + 10) == game.tribeStride
      and read(raid + 16) == game.tribes + 0x2C and read(raid + 23) == game.tribes + game.tribeTargetBuilding,
    'AIC Tactics: inconsistent native breached castle orders')
  local caller = context.find('breached castle state', breachCallerSignature)
  local walk = context.call(caller + 26, 'walking keep test')
  -- The walking test passes mode 0; a module can change that mode byte.
  context.verify(walk, 'walking keep test', (keepSignature:gsub('6A 02 51', '6A ? 51')))
  assert(context.call(caller, 'breached castle orders') == breach - 0xEF
      and read(caller + 15) == game.players + 0x2BD8 and read(caller + 41) == game.players + 0x2BD8
      and read(caller + 22) == game.gameState and read(caller + 48) == game.gameState
      and context.call(caller + 52, 'climbing keep test') == keep
      and read(walk + 17) == hasKeep and read(walk + 56) == keepTile and read(walk + 70) == area
      and read(walk + 115) == finder and context.call(walk + 119, 'walking keep route') == route,
    'AIC Tactics: inconsistent native breached castle state')

  -- The table lies in a readable, initialised data section of the game's
  -- image (PE section flags 0x40000000 and 0x40, no code flag 0x20) and is the
  -- game's flag of unit types that climb onto towers and walls, as decoded from
  -- both editions: 0 for exactly the knight (28), the horse archer (74) and
  -- the siege engines and their crews (29, 39 to 41, 58, 59, 77), 1 for every
  -- other type.
  local climb = context.find('unit tower climbing', climbSignature)
  local climbing = read(climb + 10)
  local image = 0x400000
  local pe = image + read(image + 0x3C)
  local flags = false
  for section = 0, read(pe + 6) % 0x10000 - 1 do
    local header = pe + 24 + read(pe + 20) % 0x10000 + section * 40
    local start, kind = image + read(header + 12), read(header + 36)
    flags = flags or (math.floor(kind / 0x40000000) % 2 == 1 and math.floor(kind / 0x40) % 2 == 1
      and math.floor(kind / 0x20) % 2 == 0 and climbing >= start and climbing + 80 * 4 <= start + read(header + 8))
  end
  flags = flags and read(climb + 3) == game.unitRecords - game.units + 0x8E
  local grounded = {[28] = 0, [29] = 0, [39] = 0, [40] = 0, [41] = 0, [58] = 0, [59] = 0, [74] = 0, [77] = 0}
  for unitType = 0, 79 do
    flags = flags and read(climbing + unitType * 4) == (grounded[unitType] or 1)
  end
  assert(flags, 'AIC Tactics: inconsistent native unit climbing check')

  local rally = context.find('attack rally', rallySignature)
  local rallyMove = context.call(rally + 67, 'attack rally move')
  context.verify(rallyMove, 'attack rally move', rallyMoveSignature)
  assert(read(rally + 2) == game.players + 0x2BA4 and read(rally + 31) == game.players + 0x2BA4
      and read(rally + 54) == game.players + 0x2B98 and read(rallyMove + 18) == game.players + 0x2300,
    'AIC Tactics: inconsistent native attack rally')
  context.verify(rally + 79, 'attack state 2', readySiteSignature)
  local ready = context.call(rally + 87, 'attack readiness')
  context.verify(ready, 'attack readiness', readySignature)

  result.keepBreachTest, result.keepWalkTest, result.climbsTowers = keep, walk, climbing
  result.breachLordMove, result.breachAttack, result.breachEnd = breach + 52, breach + 0x49, breach + 0x13E
  result.breachRaidCall, result.breachRaid = breach + 0x4F, raid
  result.rallyCall, result.rallyMove = rally + 67, rallyMove
  result.readyCall, result.attackReady = rally + 87, ready
  return result
end

-- `hooks` is nil before install, else the installed stubs.
function M.preflight(game, hooks)
  local site, raid, rally, ready = game.breachLordMove, game.breachRaidCall, game.rallyCall, game.readyCall
  if hooks then
    assert(core.readByte(site) == 0xE9 and site + 5 + core.readInteger(site + 1) == hooks.breach
        and core.readByte(raid) == 0xE8 and raid + 5 + core.readInteger(raid + 1) == hooks.raid,
      'AIC Tactics: the native breached castle orders were replaced; restart with compatible modules')
    assert(core.readByte(rally) == 0xE8 and rally + 5 + core.readInteger(rally + 1) == hooks.rally,
      'AIC Tactics: the native attack rally was replaced; restart with compatible modules')
    assert(core.readByte(ready) == 0xE8 and ready + 5 + core.readInteger(ready + 1) == hooks.ready,
      'AIC Tactics: the native attack readiness test was replaced; restart with compatible modules')
    return
  end
  context.verify(site, 'breached castle orders', breachMove)
  assert(context.call(raid, 'breached castle raid order') == game.breachRaid,
    'AIC Tactics: the native breached castle orders were replaced; restart with compatible modules')
  assert(context.call(rally, 'attack rally move') == game.rallyMove,
    'AIC Tactics: the native attack rally was replaced; restart with compatible modules')
  assert(context.call(ready, 'attack readiness') == game.attackReady,
    'AIC Tactics: the native attack readiness test was replaced; restart with compatible modules')
end

-- open(player) == 1 sends the group whose move to the lord failed, and the
-- groups after it, against the castle without the lord, and marks them with
-- lord-moved flag 2; 0 ends the orders with 0 as before. For a marked group,
-- target(player, tribe, role) == 1 replaces the native raid order. keeps(player)
-- == 1 leaves the attack groups where they stand instead of the rally move of
-- attack state 1. skips(player) == 1 passes the readiness test of attack
-- state 2.
function M.install(game, open, target, keeps, skips)
  local site = game.breachLordMove
  local hook = core.allocateAssembly([[
    test eax, eax
    jnz moved
    pushad
    push dword [esp + 0x58]
    call breachOpen
    add esp, 4
    test eax, eax
    popad
    jz ended
    xor edx, edx
    mov dword [esp + 0x20], edx
    mov dword [esp + 0x18], 2
    mov eax, dword [esp + 0x10]
    jmp attack
ended:
    jmp finish
moved:
    jmp resume
  ]], {breachOpen = open, attack = game.breachAttack, finish = game.breachEnd, resume = site + 8})
  -- Called with the tribe at [esp+4] and the role at [esp+8]; the orders'
  -- lord-moved flag is at [esp+0x24] and the AI at [esp+0x44].
  local raid = core.allocateAssembly([[
    cmp dword [esp + 0x24], 2
    jne nativeOrder
    push ecx
    push dword [esp + 0xC]
    push dword [esp + 0xC]
    push dword [esp + 0x50]
    call breachTarget
    add esp, 12
    pop ecx
    test eax, eax
    jz nativeOrder
    ret 8
nativeOrder:
    jmp giveRaid
  ]], {breachTarget = target, giveRaid = game.breachRaid})
  local rally = core.allocateAssembly([[
    push ecx
    push dword [esp + 8]
    call keeps
    add esp, 4
    pop ecx
    test eax, eax
    jnz kept
    jmp rallyMove
kept:
    ret 4
  ]], {keeps = keeps, rallyMove = game.rallyMove})
  local ready = core.allocateAssembly([[
    push ecx
    push dword [esp + 8]
    call skips
    add esp, 4
    pop ecx
    test eax, eax
    jnz passed
    jmp attackReady
passed:
    ret 4
  ]], {skips = skips, attackReady = game.attackReady})
  core.writeCode(site, {core.jmpTo(hook), 0x90, 0x90, 0x90})
  core.writeCode(game.breachRaidCall, {core.callTo(raid)})
  core.writeCode(game.rallyCall, {core.callTo(rally)})
  core.writeCode(game.readyCall, {core.callTo(ready)})
  return {breach = hook, raid = raid, rally = rally, ready = ready}
end

return M
