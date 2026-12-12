-- Per-character attack patrol, rally, siege-defence and assault settings. An absent
-- field uses the module setting from Customizations; an explicit value switches
-- the feature for this character only. Stored per AI as 0 (use the module
-- setting) or the chosen value + 1, like the siege fields. An absent
-- AICTactics_BuildingParts uses the module setting attackWave.
-- AICTactics_PatrolOrders and AICTactics_PatrolFormation are read as
-- AICTactics_PatrolMode while that is absent; AICTactics_PatrolSpacing is
-- accepted and has no effect.
local ignored = 'AICTactics_PatrolSpacing'
local M = {fields = {'AICTactics_PatrolMode', 'AICTactics_PatrolOrders', 'AICTactics_PatrolFormation', ignored,
  'AICTactics_PatrolExtraGroups', 'AICTactics_PatrolMinSize', 'AICTactics_PatrolRadius',
  'AICTactics_SiegeScreen', 'AICTactics_SiegeScreenForward', 'AICTactics_SiegeScreenExtraGroups',
  'AICTactics_SiegeTowerCrew', 'AICTactics_BuildingParts', 'AICTactics_CrossFords',
  'AICTactics_DefenceDistances'}}
local modes = {Vanilla = 0, Spread = 1, Routes = 2}
local orders = {Native = true, AllGroups = true}
local formations = {Native = true, Wing = true, Mirror = true, Routes = true}
local screens = {Native = 0, EngineApproach = 1}
-- Field, module setting, lowest, highest, default.
local numbers = {
  {'AICTactics_PatrolExtraGroups', 'patrolExtraGroups', 0, 6, 0},
  {'AICTactics_PatrolMinSize', 'patrolMinSize', 1, 2147483646, 4},
  {'AICTactics_PatrolRadius', 'patrolRadius', 4, 100, 12},
  {'AICTactics_SiegeScreenForward', 'siegeScreenForward', 0, 10, 4},
  {'AICTactics_SiegeScreenExtraGroups', 'siegeScreenExtraGroups', 0, 6, 0},
  {'AICTactics_BuildingParts', nil, 0, 100},
}

M.modes, M.screens = modes, screens
-- The native per-AI arrays (int[17]) the compiled values go to; each has a
-- module setting word named <array>Fallback. attackBuildingParts follows them;
-- its module setting is attackWaveFallback, a cycle length.
M.arrays = {'patrolMode', 'patrolExtraGroups', 'patrolMinSize', 'patrolRadius', 'siegeScreen',
  'siegeScreenForward', 'siegeScreenExtraGroups', 'crossFords', 'defenceDistances'}

local function integer(value, low, high)
  return type(value) == 'number' and value == math.floor(value) and value >= low and value <= high
end

-- The patrol mode of the earlier order and formation settings: Native orders
-- are Vanilla, every group on Routes is Routes, every group otherwise Spread.
local function earlierMode(order, formation)
  if order == nil or not orders[order] then return nil end
  return order == 'Native' and 'Vanilla' or formation == 'Routes' and 'Routes' or 'Spread'
end

function M.defaults() return {} end

function M.prepare(previous, spec, resetting, check)
  check = check or assert
  local result = {}
  if not resetting then
    for _, field in ipairs(M.fields) do
      if previous and previous[field] ~= nil then result[field] = previous[field] end
      if spec[field] ~= nil then result[field] = spec[field] end
    end
  end
  local mode, order, formation = result.AICTactics_PatrolMode, result.AICTactics_PatrolOrders,
    result.AICTactics_PatrolFormation
  local screen = result.AICTactics_SiegeScreen
  assert(mode == nil or type(mode) == 'string', 'AICTactics_PatrolMode must be a string')
  check(mode == nil or modes[mode] ~= nil, 'AICTactics_PatrolMode must be Vanilla, Spread or Routes')
  assert(order == nil or type(order) == 'string', 'AICTactics_PatrolOrders must be a string')
  check(order == nil or orders[order], 'AICTactics_PatrolOrders must be Native or AllGroups')
  assert(formation == nil or type(formation) == 'string', 'AICTactics_PatrolFormation must be a string')
  check(formation == nil or formations[formation], 'AICTactics_PatrolFormation must be Native, Wing, Mirror or Routes')
  if mode == nil then mode = earlierMode(order, formation) end
  assert(screen == nil or type(screen) == 'string', 'AICTactics_SiegeScreen must be a string')
  check(screen == nil or screens[screen] ~= nil, 'AICTactics_SiegeScreen must be Native or EngineApproach')
  local switches = {}
  for _, field in ipairs({'AICTactics_SiegeTowerCrew', 'AICTactics_CrossFords', 'AICTactics_DefenceDistances'}) do
    local value = result[field]
    assert(value == nil or type(value) == 'boolean', field .. ' must be a boolean')
    switches[field] = value == nil and 0 or value and 2 or 1
  end
  local stored = {}
  for _, number in ipairs(numbers) do
    local value = result[number[1]]
    assert(value == nil or type(value) == 'number', number[1] .. ' must be a number')
    check(value == nil or integer(value, number[3], number[4]),
      string.format('%s must be an integer from %d to %d', number[1], number[3], number[4]))
    stored[number[1]] = value == nil and 0 or value + 1
  end
  -- In the order of M.arrays, then the tower crew and the building parts.
  return result, {mode == nil and 0 or modes[mode] + 1, stored.AICTactics_PatrolExtraGroups,
    stored.AICTactics_PatrolMinSize, stored.AICTactics_PatrolRadius, screen == nil and 0 or screens[screen] + 1,
    stored.AICTactics_SiegeScreenForward, stored.AICTactics_SiegeScreenExtraGroups,
    switches.AICTactics_CrossFords, switches.AICTactics_DefenceDistances,
    switches.AICTactics_SiegeTowerCrew, stored.AICTactics_BuildingParts}
end

function M.active(candidate)
  for _, field in ipairs(M.fields) do if field ~= ignored and candidate[field] ~= nil then return true end end
  return false
end

function M.copy(candidate)
  local result = {}
  for _, field in ipairs(M.fields) do result[field] = candidate[field] end
  return result
end

-- Module settings: the defaults for every AI, in the order of
-- native.configureAttackPatrols. The earlier patrolOrders and patrolFormation
-- settings decide the mode while patrolMode is absent or Vanilla.
function M.fallbacks(config)
  local option = require('config.settings')
  local mode = option(config, 'patrolMode', 'Vanilla', modes)
  if mode == 'Vanilla' and config and config.patrolOrders ~= nil then
    local order = option(config, 'patrolOrders', 'Native', orders)
    local formation = option(config, 'patrolFormation', 'Native', formations)
    mode = earlierMode(order, formation)
  end
  local screen = option(config, 'siegeScreen', 'Native', screens)
  local values = {}
  for index = 1, 5 do
    local number = numbers[index]
    values[index] = option(config, number[2], number[5], nil, number[3], number[4])
  end
  return modes[mode], values[1], values[2], values[3], screens[screen], values[4], values[5]
end

-- The module setting attackWave, {enabled, sliderValue = building parts}: the
-- wall assault cycle length 6 + parts, or 0 for the game's wall assault.
function M.waveFallback(config)
  local wave = config and config.attackWave
  if wave == nil then return 0 end
  if type(wave) ~= 'table' or type(wave.enabled) ~= 'boolean'
      or (wave.sliderValue ~= nil and type(wave.sliderValue) ~= 'number') then
    log(ERROR, 'AIC Tactics: attackWave must be a table with enabled and sliderValue. Using the default.')
    return 0
  end
  if not wave.enabled then return 0 end
  local parts = require('config.settings')(wave, 'sliderValue', 1, nil, 0, 100)
  return 6 + parts
end

return M
