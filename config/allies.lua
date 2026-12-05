-- Per-character ally help settings (src/allies.cpp). An absent field uses the
-- module setting from Customizations; an explicit value changes it for this
-- character only. Stored per AI as 0 (use the module setting) or the value + 1.
local M = {fields = {'AICTactics_AllyRelief', 'AICTactics_AllyGoods', 'AICTactics_AllyGoldKeep',
  'AICTactics_AllyRecruitGoldBuffer', 'AICTactics_AllyGoldSharePercent',
  'AICTactics_AllyMonthlyGivePercent', 'AICTactics_AllyArmySharePercent',
  'AICTactics_AllyReliefGates', 'AICTactics_AllyReliefKeep', 'AICTactics_AllyReliefMinMonths',
  'AICTactics_AllyReliefTopUp', 'AICTactics_AllyReliefEnds', 'AICTactics_AllyReliefMaxMonths',
  'AICTactics_AllyReliefPauseMonths'}}

-- What brings a relief home (src/allies.cpp AllyReliefTrigger bits).
local triggers = {Threatened = 1, WaveReady = 2, AllyCalm = 4}

-- Field, module option, kind, minimum, maximum, default; in storage order.
local settings = {
  {'AICTactics_AllyRelief', 'allyRelief', 'boolean', nil, nil, false},
  {'AICTactics_AllyGoods', 'allyGoods', 'boolean', nil, nil, false},
  {'AICTactics_AllyGoldKeep', 'allyGoldKeep', 'integer', 0, 100000, 1000},
  {'AICTactics_AllyRecruitGoldBuffer', 'allyRecruitGoldBuffer', 'integer', 0, 100000, 300},
  {'AICTactics_AllyGoldSharePercent', 'allyGoldSharePercent', 'integer', 0, 100, 25},
  {'AICTactics_AllyMonthlyGivePercent', 'allyMonthlyGivePercent', 'integer', 0, 100, 30},
  {'AICTactics_AllyArmySharePercent', 'allyArmySharePercent', 'integer', 0, 100, 75},
  {'AICTactics_AllyReliefGates', 'allyReliefGates', 'boolean', nil, nil, false},
  {'AICTactics_AllyReliefKeep', 'allyReliefKeep', 'boolean', nil, nil, false},
  {'AICTactics_AllyReliefMinMonths', 'allyReliefMinMonths', 'integer', 0, 120, 0},
  {'AICTactics_AllyReliefTopUp', 'allyReliefTopUp', 'boolean', nil, nil, true},
  {'AICTactics_AllyReliefEnds', 'allyReliefEnds', 'triggers', nil, nil, {'Threatened', 'WaveReady', 'AllyCalm'}},
  {'AICTactics_AllyReliefMaxMonths', 'allyReliefMaxMonths', 'integer', 1, 120, 12},
  {'AICTactics_AllyReliefPauseMonths', 'allyReliefPauseMonths', 'integer', 0, 120, 3},
}
M.settings = settings

-- A list of trigger names as their bits; a name listed twice counts once.
local function triggerBits(value, name, check)
  local count, bits = 0, 0
  assert(type(value) == 'table' and getmetatable(value) == nil, name .. ' must be a list')
  for _ in pairs(value) do count = count + 1 end
  assert(count == #value, name .. ' must be a list')
  for _, word in ipairs(value) do
    assert(type(word) == 'string', name .. ' must list trigger names')
    local bit = triggers[word]
    check(bit, 'Unknown ' .. name .. ' trigger: ' .. word)
    if bit and bits % (bit * 2) < bit then bits = bits + bit end
  end
  return bits
end

local function validate(value, setting, name, check)
  if setting[3] == 'triggers' then return triggerBits(value, name, check) end
  if setting[3] == 'boolean' then
    assert(type(value) == 'boolean', name .. ' must be boolean')
    return value and 1 or 0
  end
  assert(type(value) == 'number', name .. ' must be a number')
  check(value == math.floor(value) and value >= setting[4]
      and value <= setting[5],
    string.format('%s must be an integer from %d to %d', name, setting[4], setting[5]))
  return value
end

-- Trigger lists are kept as copies, apart from the caller's tables.
local function detached(value)
  if type(value) ~= 'table' then return value end
  local result = {}
  for index, word in ipairs(value) do result[index] = word end
  return result
end

function M.defaults() return {} end

function M.prepare(previous, spec, resetting, check)
  check = check or assert
  local result, words = {}, {}
  for index, setting in ipairs(settings) do
    local field = setting[1]
    local value
    if not resetting then
      if previous then value = previous[field] end
      if spec[field] ~= nil then value = spec[field] end
    end
    words[index] = value == nil and 0 or validate(value, setting, field, check) + 1
    result[field] = detached(value)
  end
  return result, words
end

function M.active(candidate)
  for _, field in ipairs(M.fields) do if candidate[field] ~= nil then return true end end
  return false
end

function M.copy(candidate)
  local result = {}
  for _, field in ipairs(M.fields) do result[field] = detached(candidate[field]) end
  return result
end

-- Module settings: the defaults for every AI, in storage order.
function M.fallbacks(config)
  local option = require('config.settings')
  local words = {}
  for index, setting in ipairs(settings) do
    local default = setting[3] == 'triggers' and table.concat(setting[6], ',') or setting[6]
    local value = option(config, setting[2], default, nil, setting[4], setting[5])
    if setting[3] == 'triggers' then
      -- The module setting lists the names separated by commas.
      local names = {}
      for name in value:gmatch('[^,%s]+') do names[#names + 1] = name end
      local valid, bits = pcall(triggerBits, names, setting[2], assert)
      if not valid then
        log(WARNING, 'AIC Tactics: ' .. setting[2] .. ' is outside the supported values. Using the default.')
        bits = triggerBits(setting[6], setting[2], assert)
      end
      value = bits
    end
    if setting[3] == 'boolean' then value = value and 1 or 0 end
    words[index] = value
  end
  return words
end

return M
