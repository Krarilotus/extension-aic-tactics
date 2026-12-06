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
-- a group moves to the target's lord (edx, [esp+0x20]). A failed move (+52)
-- returns 0 for the whole call (+0x13E); a group's raid on the castle starts
-- at +0x49 with its role (eax, [esp+0x10]) and the tribe in edi. The AI is the
-- argument at [esp+0x38].
local breachSignature = '85 D2 74 45 3D BA 00 00 00 74 3E 8B C2 69 C0 90 04 00 00 0F BF 88 ? ? ? ? 0F BF 80 ? ? ? ? '..
  '6A 00 6A 00 6A 00 51 50 57 B9 ? ? ? ? E8 ? ? ? ? 85 C0 0F 84 02 01 00 00 C7 44 24 18 01 00 00 00 '..
  'E9 AD 00 00 00 8B 4C 24 28 50 57 E8 ? ? ? ? 85 C0 0F 85 9A 00 00 00 81 7C 24 10 BA 00 00 00'
local breachMove = '85 C0 0F 84 02 01 00 00'
-- updateAIPlayerState in attack state 6: those orders (+0, thiscall on the AI
-- object; edi plus the operand at +15 is the AI's target), then the walking
-- (+26) and the climbing (+52) keep test on the AI and its target; all three
-- failing set state 5 and refresh the wall assault's target lists (+79, +87).
local breachCallerSignature = 'E8 ? ? ? ? 85 C0 0F 85 ? ? ? ? 8B 97 ? ? ? ? 52 56 B9 ? ? ? ? E8 ? ? ? ? '..
  '85 C0 0F 85 ? ? ? ? 8B 87 ? ? ? ? 50 56 B9 ? ? ? ? E8 ? ? ? ? 85 C0 0F 85 ? ? ? ? C7 87 ? ? ? ? 05 00 00 00 '..
  '55 56 8B CB E8 ? ? ? ? 56 8B CB E8'
-- Attack state 5 after its orders: the walking (+13) and the climbing (+35)
-- keep test; either passing sets state 6 (+48).
local assaultTestSignature = '8B 97 ? ? ? ? 52 56 B9 ? ? ? ? E8 ? ? ? ? 85 C0 75 1A 8B 87 ? ? ? ? 50 56 B9 ? ? ? ? '..
  'E8 ? ? ? ? 85 C0 0F 84 ? ? ? ? 5D C7 87 ? ? ? ? 06 00 00 00'
-- Attack state 4: the walking keep test (+13); passing jumps (+20) to that
-- state 6, else state 5.
local approachTestSignature = '8B 8F ? ? ? ? 51 56 B9 ? ? ? ? E8 ? ? ? ? 85 C0 0F 85 ? ? ? ? 56 8B CB '..
  'C7 87 ? ? ? ? 05 00 00 00 E8'
-- The state-5 wall assault of the main army, slots 192 to 199: each group's
-- units get targets of kind 0x3F2 from the per-unit assignment (+104), a
-- method of the tribe table (+91).
local mainAssaultSignature = '8B 44 24 04 69 C0 F4 39 00 00 83 B8 ? ? ? ? 00 74 68 55 56 57 33 F6 8D B8 ? ? ? ? '..
  '8B FF 0F BF 0F 85 C9 74 46 8B 54 24 10 8B C1 69 D2 7D 0E 00 00 69 C0 ? ? ? ? 8B A8 ? ? ? ? 03 D6 '..
  '3B 2C 95 ? ? ? ? 75 23 66 83 B8 ? ? ? ? 00 74 19 68 F2 03 00 00 51 B9 ? ? ? ? 66 C7 80 ? ? ? ? 02 00 '..
  'E8 ? ? ? ? 83 C6 01 83 C7 02 83 FE 08'
-- The assignment: the tribe (ebx) and its first unit; its wall search for kind
-- 0x3F2 (+0x163), a call that the attack wave cycle replaces.
local assignSignature = '83 EC 14 53 8B 5C 24 1C 56 57 8B F9 53 89 7C 24 18 33 F6 E8'
local wallSearch = '50 B9 ? ? ? ? ? ? ? ? ? 85 C0 0F 84 70 01 00 00 81 7C 24 2C 14 04 00 00'
-- The searches of the assignment for kinds 0x3F5 (buildings, +0x1C6 from the
-- wall search call) and 0x3F6 (towers and gatehouses, +0x20E), each with the
-- unit pushed and the troop value state in ecx.
local searchKinds = {{0x1C6, '81 FE F5 03 00 00 75 10 50 B9'}, {0x20E, '81 FE F6 03 00 00 75 10 50 B9'}}
-- The target lists rams and siege towers take a new target from when theirs
-- falls: the searches for kinds 0x3F6 (towers and gatehouses, +0x20E) and
-- 0x413 (walls, +0x226), each reading its list's count per AI (+0x23, +0x2D;
-- stride 0x177BC, entries from count + 8).
local engineLists = {
  {0x20E, '81 FE F6 03 00 00 75 10 50 B9', 0x23, '83 EC 14 53 55 56 57 8B 7C 24 28 69 FF 90 04 00 00 '..
    '0F BF 9F ? ? ? ? 69 DB BC 77 01 00 83 CA FF 83 BB ? ? ? ? 00'},
  {0x226, '81 FE 13 04 00 00 75 10 50 B9', 0x2D, '83 EC 20 55 8B 6C 24 28 69 ED 90 04 00 00 89 4C 24 20 '..
    '0F BF 8D ? ? ? ? 69 C9 BC 77 01 00 8B 81 ? ? ? ? 69 C0 F4 39 00 00 83 B9 ? ? ? ? 00'}}
-- sendUnitsToAttackBreachedCastle, before breachSignature: the test whether a
-- group already went to the lord (-0x17, 5 bytes); set, the group raids (-2).
local breachGroupTest = '83 7C 24 18 00 0F BF 9E ? ? ? ? 66 C7 86 ? ? ? ? 01 00 75 49'
-- TroopValueState::recomputeAttackInfo(player, target), the wall target list
-- of the player ([esp+0x30]): a wall tile stays out when one of the player's
-- units already targets it (+5, getTileInTargetedBuildingTiles), and a
-- neighbour tile flagged 0x10000100 (+0x23, 11 bytes) is no place to stand.
local wallListSignature = '8B 4C 24 18 55 E8 ? ? ? ? 85 C0 0F 85 ? ? ? ? A1 ? ? ? ? 8D 0C C7 8B 04 8D ? ? ? ? '..
  '03 C5 F7 04 85 ? ? ? ? 00 01 00 10 75'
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
local linkLayer, zoneLayer = 0x38B2F0, 0x400F50
-- PathFindingState::updateWalkLayerAndAIPathCostLayer, the AI distance fill
-- from the tiles whose AIZoneLayer value is 1: a tile at the contour distance
-- whose area the AI reaches becomes an approach candidate (+22), then a tile
-- whose logic flags hold sea, border, border edge or river (+57) passes the
-- fill to none of its four axis neighbours (+68); the others are read from
-- TileMapState's directionTranslationMatrix (+84).
local fillSignature = '0F BF 14 6D ? ? ? ? 8B 44 24 24 6A 00 52 50 53 B9 ? ? ? ? E8 ? ? ? ? 85 C0 74 1A '..
  'A1 ? ? ? ? 3D E8 03 00 00 7D 0E 89 2C C5 ? ? ? ? 83 05 ? ? ? ? 01 F7 04 AD ? ? ? ? 31 00 10 00 '..
  '0F 85 ? ? ? ? C1 E7 05 B9 ? ? ? ? 81 C7 ? ? ? ?'
local fillStart, fillPrologue = 0x3F5, '83 EC 08 53 55 56 57 8B F1 BF 01 00 00 00 01 7E 04'
-- AICState::recomputeAIPathCostToAttackedKeep(AI, contour): the attacked
-- castle (+18), the AIZoneLayer cleared (+97) and built (+173), then the fill
-- (+188) to distance 110 from that zone with the contour distance, the area of
-- the AI's campground and the AI.
local planSignature = '53 55 56 57 8B 7C 24 14 8B F7 69 F6 F4 39 00 00 8B 8E ? ? ? ? 8B 86 ? ? ? ? '..
  '0F BF 2C 45 ? ? ? ? 8B D1 69 D2 F4 39 00 00 8B 82 ? ? ? ? 83 F8 78 7E 07 BB 62 00 00 00 EB 11 '..
  '33 DB 83 F8 5A 0F 9E C3 83 EB 01 83 E3 14 83 C3 32 83 7C 24 18 00 75 02 33 DB 8B C7 69 C0 BC 77 01 00 '..
  '68 ? ? ? ? 6A 00 89 88 ? ? ? ? 68 10 3A 01 00 B9 ? ? ? ? E8 ? ? ? ? 8B 8E ? ? ? ? 51 57 B9 ? ? ? ? '..
  'E8 ? ? ? ? 85 C0 6A 01 B9 ? ? ? ? 74 0B 8B 96 ? ? ? ? 6A 01 52 EB 09 8B 86 ? ? ? ? 6A 00 50 '..
  'E8 ? ? ? ? 57 55 53 6A 6E B9 ? ? ? ? E8 ? ? ? ? 5F 5E 5D 5B C2 08 00'

-- The fill's river test and the approach plan's call of the fill, checked
-- against the tile map the fill reads.
function M.resolveDistanceFill(game)
  local read = core.readInteger
  local fill = context.find('distance fill', fillSignature)
  local tileMap = read(fill + 84)
  context.verify(fill - fillStart, 'distance fill', fillPrologue)
  assert(read(fill + 60) == tileMap + logicLayer and read(fill + 4) == tileMap + areaLayer,
    'AIC Tactics: inconsistent native distance fill layers')
  local plan = context.find('approach distances', planSignature)
  assert(context.call(plan + 188, 'approach distance fill') == fill - fillStart
      and read(plan + 184) == read(fill + 18) and read(plan + 97) == tileMap + zoneLayer
      and read(plan + 32) == tileMap + areaLayer and read(plan + 18) == game.players + 0x2BD8,
    'AIC Tactics: inconsistent native approach distances')
  return {fillRiverTest = fill + 57, fillExpand = fill + 74, fillBlocked = fill + 74 + read(fill + 70),
    fillTileMap = tileMap, fillLogic = tileMap + logicLayer, fillLinks = tileMap + linkLayer,
    fillZone = tileMap + zoneLayer,
    distanceFill = fill - fillStart, approachFillCall = plan + 188}
end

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

-- The per-unit wall assault assignment of the main army.
local function assignment(game)
  local read = core.readInteger
  local mainAssault = context.find('main army wall assault', mainAssaultSignature)
  local assign = context.call(mainAssault + 104, 'wall assault assignment')
  context.verify(assign, 'wall assault assignment', assignSignature)
  context.verify(assign + 0x15D, 'wall assault wall search', wallSearch)
  assert(read(mainAssault + 26) == game.players + 0x310C + 192 * 2 and read(mainAssault + 91) == game.tribes,
    'AIC Tactics: inconsistent native wall assault')
  return assign
end

-- The wall assault's target cycle: the wall search call and the three
-- searches it picks from, the breached castle's group test and the two tests
-- of the wall target list.
function M.resolveAttackWave(game)
  local read = core.readInteger
  local call = assignment(game) + 0x163
  local searches = {context.call(call, 'wall assault wall search')}
  local troops = read(call - 4)
  for _, kind in ipairs(searchKinds) do
    context.verify(call + kind[1] - 14, 'wall assault target search', kind[2])
    searches[#searches + 1] = context.call(call + kind[1], 'wall assault target search')
    assert(read(call + kind[1] - 4) == troops, 'AIC Tactics: inconsistent native wall assault searches')
  end
  -- Walls, then towers and gatehouses, then buildings.
  searches[2], searches[3] = searches[3], searches[2]
  -- Lord hunt's hook at breach + 52 lies inside breachSignature.
  local breach = game.breachLordMove and game.breachLordMove - 52
    or context.find('breached castle orders', breachSignature)
  context.verify(breach - 0x17, 'breached castle group test', breachGroupTest)
  local list = context.find('wall target list', wallListSignature)
  local flag = context.find('wall flag test', wallFlagSignature)
  assert(read(list + 0x26) == read(flag + 11), 'AIC Tactics: inconsistent native wall target list')
  return {attackWaveCall = call, attackWaveSearches = searches, attackWaveBreachTest = breach - 0x17,
    attackWaveTaken = list + 5, attackWaveTakenTest = context.call(list + 5, 'targeted wall tile test'),
    attackWaveFlags = list + 0x23, attackWaveLogic = read(list + 0x26)}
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
  assert(read(breach + 43) == game.tribes, 'AIC Tactics: inconsistent native breached castle orders')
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
  local assault = context.find('wall assault keep tests', assaultTestSignature)
  local approach = context.find('approach keep test', approachTestSignature)
  assert(read(assault + 2) == game.players + 0x2BD8 and read(assault + 24) == game.players + 0x2BD8
      and read(approach + 2) == game.players + 0x2BD8
      and read(assault + 9) == game.gameState and read(assault + 31) == game.gameState
      and read(approach + 9) == game.gameState
      and context.call(assault + 13, 'wall assault walking keep test') == walk
      and context.call(assault + 35, 'wall assault climbing keep test') == keep
      and context.call(approach + 13, 'approach walking keep test') == walk
      and approach + 26 + read(approach + 22) == assault + 48,
    'AIC Tactics: inconsistent native attack state keep tests')
  local assign = assignment(game)
  local lists = {}
  for index, list in ipairs(engineLists) do
    context.verify(assign + 0x163 + list[1] - 14, 'siege engine target search', list[2])
    local search = context.call(assign + 0x163 + list[1], 'siege engine target search')
    context.verify(search, 'siege engine target search', list[4])
    lists[index] = read(search + list[3])
  end

  -- The table lies in a readable, initialised data section of the game's
  -- image (PE section flags 0x40000000 and 0x40, no code flag 0x20) and is the
  -- game's flag of unit types that climb onto towers and walls, as decoded from
  -- both editions: 0 for exactly the knight (28), the horse archer (74) and
  -- the siege engines and their crews (29, 39 to 41, 58, 59, 77), 1 for every
  -- other type. Balance modules such as Rebalancer may change up to eight of
  -- these flags; the hunt reads the live table.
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
  local changed = 0
  for unitType = 0, 79 do
    local flag = read(climbing + unitType * 4)
    flags = flags and (flag == 0 or flag == 1)
    if flag ~= (grounded[unitType] or 1) then changed = changed + 1 end
  end
  flags = flags and changed <= 8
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
  result.breachCall, result.breachOrders, result.breachCastle = caller, breach - 0xEF, read(caller + 15)
  result.listsPrepare = context.call(caller + 79, 'wall assault target areas')
  result.listsBuild = context.call(caller + 87, 'wall assault target lists')
  result.walkTestCalls = {approach + 13, assault + 13, caller + 26}
  result.climbTestCalls = {assault + 35, caller + 52}
  result.assignTargets, result.engineLists = assign, lists
  result.rallyCall, result.rallyMove = rally + 67, rallyMove
  result.readyCall, result.attackReady = rally + 87, ready
  return result
end

-- `hooks` is nil before install, else the installed stubs.
function M.preflight(game, hooks)
  local site, rally, ready = game.breachLordMove, game.rallyCall, game.readyCall
  local function calls(call, target)
    return core.readByte(call) == 0xE8 and call + 5 + core.readInteger(call + 1) == target
  end
  if hooks then
    local tests = true
    for _, call in ipairs(game.walkTestCalls) do tests = tests and calls(call, hooks.walk) end
    for _, call in ipairs(game.climbTestCalls) do tests = tests and calls(call, hooks.climb) end
    assert(core.readByte(site) == 0xE9 and site + 5 + core.readInteger(site + 1) == hooks.breach and tests
        and calls(game.breachCall, hooks.dispatch),
      'AIC Tactics: the native breached castle orders were replaced; restart with compatible modules')
    assert(calls(rally, hooks.rally),
      'AIC Tactics: the native attack rally was replaced; restart with compatible modules')
    assert(calls(ready, hooks.ready),
      'AIC Tactics: the native attack readiness test was replaced; restart with compatible modules')
    return
  end
  context.verify(site, 'breached castle orders', breachMove)
  local tests = calls(game.breachCall, game.breachOrders)
  for _, call in ipairs(game.walkTestCalls) do tests = tests and calls(call, game.keepWalkTest) end
  for _, call in ipairs(game.climbTestCalls) do tests = tests and calls(call, game.keepBreachTest) end
  assert(tests, 'AIC Tactics: the native attack state keep tests were replaced; restart with compatible modules')
  assert(context.call(rally, 'attack rally move') == game.rallyMove,
    'AIC Tactics: the native attack rally was replaced; restart with compatible modules')
  assert(context.call(ready, 'attack readiness') == game.attackReady,
    'AIC Tactics: the native attack readiness test was replaced; restart with compatible modules')
end

-- open(player) == 1 lets the group whose move to the lord failed raid the
-- castle, and the next groups move to him; 0 ends the orders with 0 as
-- before. shut(player, castle) == 1 makes a passing keep test of attack
-- states 4 to 6 fail, and makes the orders of attack state 6 end with 0
-- before they start. keeps(player) == 1 leaves the attack groups where they
-- stand instead of the rally move of attack state 1. skips(player) == 1
-- passes the readiness test of attack state 2.
function M.install(game, open, shut, keeps, skips)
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
    mov eax, dword [esp + 0x10]
    jmp attack
ended:
    jmp finish
moved:
    jmp resume
  ]], {breachOpen = open, attack = game.breachAttack, finish = game.breachEnd, resume = site + 8})
  -- A keep test with the AI at [esp+4] and its target at [esp+8], thiscall
  -- on the game state; a pass stands unless shut(AI, target) answers 1.
  local function test(native)
    return core.allocateAssembly([[
      push dword [esp + 8]
      push dword [esp + 8]
      call keepTest
      test eax, eax
      jz done
      push dword [esp + 8]
      push dword [esp + 8]
      call keepShut
      add esp, 8
      xor eax, 1
done:
      ret 8
    ]], {keepTest = native, keepShut = shut})
  end
  local walk, climb = test(game.keepWalkTest), test(game.keepBreachTest)
  -- The orders of attack state 6, thiscall with the AI at [esp+4]; edi holds
  -- the AI's player offset.
  local dispatch = core.allocateAssembly([[
    push ecx
    push dword [edi + castle]
    push dword [esp + 12]
    call keepShut
    add esp, 8
    pop ecx
    test eax, eax
    jnz shut
    jmp orders
shut:
    xor eax, eax
    ret 4
  ]], {castle = game.breachCastle, keepShut = shut, orders = game.breachOrders})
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
  core.writeCode(game.breachCall, {core.callTo(dispatch)})
  for _, call in ipairs(game.walkTestCalls) do core.writeCode(call, {core.callTo(walk)}) end
  for _, call in ipairs(game.climbTestCalls) do core.writeCode(call, {core.callTo(climb)}) end
  core.writeCode(game.rallyCall, {core.callTo(rally)})
  core.writeCode(game.readyCall, {core.callTo(ready)})
  return {breach = hook, dispatch = dispatch, walk = walk, climb = climb, rally = rally, ready = ready}
end

-- `hooks` is nil before installAttackWave, else its stubs.
function M.preflightAttackWave(game, hooks)
  local function calls(site, target)
    return core.readByte(site) == 0xE8 and site + 5 + core.readInteger(site + 1) == target
  end
  if hooks then
    assert(calls(game.attackWaveCall, hooks.search) and calls(game.attackWaveBreachTest, hooks.breach)
        and calls(game.attackWaveTaken, hooks.taken) and calls(game.attackWaveFlags, hooks.flags),
      'AIC Tactics: the native wall assault targets were replaced; restart with compatible modules')
    return
  end
  context.verify(game.attackWaveBreachTest, 'breached castle group test', breachGroupTest)
  context.verify(game.attackWaveFlags, 'wall target list', 'F7 04 85 ? ? ? ? 00 01 00 10 75')
  assert(calls(game.attackWaveCall, game.attackWaveSearches[1])
      and calls(game.attackWaveTaken, game.attackWaveTakenTest),
    'AIC Tactics: the native wall assault targets were replaced; restart with compatible modules')
end

-- length(player) is the player's cycle length, 0 for the native wall assault.
-- With a cycle, search(troops, unit) replaces the wall search, every attack
-- group but the backup goes for the lord after the breach, and the player's
-- wall target list keeps the wall tiles its units already target and stands
-- on any neighbour tile of the right height.
function M.installAttackWave(game, length, search)
  -- At the group test: the AI at [esp+0x38] of the orders, the flag at [esp+0x18].
  local breach = core.allocateAssembly([[
    push eax
    push ecx
    push edx
    push dword [esp + 0x48]
    call waveLength
    add esp, 4
    test eax, eax
    pop edx
    pop ecx
    pop eax
    jnz every
    cmp dword [esp + 0x1C], 0
    ret
every:
    cmp eax, eax
    ret
  ]], {waveLength = length})
  -- In the wall target list the player is at [esp+0x30], at the call after the pushed tile.
  local taken = core.allocateAssembly([[
    push ecx
    push dword [esp + 0x3C]
    call waveLength
    add esp, 4
    pop ecx
    test eax, eax
    jnz kept
    jmp targeted
kept:
    xor eax, eax
    ret 4
  ]], {waveLength = length, targeted = game.attackWaveTakenTest})
  local flags = core.allocateAssembly([[
    push eax
    push ecx
    push edx
    push dword [esp + 0x40]
    call waveLength
    add esp, 4
    test eax, eax
    pop edx
    pop ecx
    pop eax
    jnz free
    test dword [eax * 4 + logic], 0x10000100
    ret
free:
    cmp eax, eax
    ret
  ]], {waveLength = length, logic = game.attackWaveLogic})
  core.writeCode(game.attackWaveCall, {core.callTo(search)})
  core.writeCode(game.attackWaveBreachTest, {core.callTo(breach)})
  core.writeCode(game.attackWaveTaken, {core.callTo(taken)})
  core.writeCode(game.attackWaveFlags, {core.callTo(flags), 0x90, 0x90, 0x90, 0x90, 0x90, 0x90})
  return {search = search, breach = breach, taken = taken, flags = flags}
end

return M
