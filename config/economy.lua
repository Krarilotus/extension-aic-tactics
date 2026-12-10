-- Per-AI storage maximums. Each field names the game resource type whose
-- maximum it sets; an absent field keeps the AIC MaxResourceOther (hops, iron,
-- pitch) or MaxEquipment (weapons and armour) for that good.
local goods = {{'Hops', 3}, {'Iron', 6}, {'Pitch', 7}, {'Bows', 17}, {'Crossbows', 18}, {'Spears', 19},
  {'Pikes', 20}, {'Maces', 21}, {'Swords', 22}, {'LeatherArmor', 23}, {'MetalArmor', 24}}
local M = {resources = {}, fields = {}}
for index, good in ipairs(goods) do
  local field = 'AICTactics_Max' .. good[1]
  M.fields[index] = field
  M.resources[field] = good[2]
end
-- Words per AI in the native storage maximums, one per resource type.
M.words = 25

function M.defaults() return {} end

-- Returns the authored fields and the AI's row of M.words words: 0 for an
-- absent field, else the maximum + 1 as a 32-bit word.
function M.prepare(previous, spec, resetting, check)
  check = check or assert
  local result, row = {}, {}
  for index = 1, M.words do row[index] = 0 end
  for _, field in ipairs(M.fields) do
    local value
    if not resetting then
      value = spec[field]
      if value == nil and previous then value = previous[field] end
    end
    assert(value == nil or type(value) == 'number', field .. ' must be a number')
    check(value == nil or value == math.floor(value) and value >= 0 and value <= 2147483647,
      field .. ' must be an integer from 0 to 2147483647')
    result[field] = value
    if value ~= nil then
      local stored = value + 1
      row[M.resources[field] + 1] = stored > 2147483647 and stored - 4294967296 or stored
    end
  end
  return result, row
end

function M.active(candidate)
  for _, field in ipairs(M.fields) do if candidate[field] ~= nil then return true end end
  return false
end

function M.copy(candidate)
  local result = {}
  for _, field in ipairs(M.fields) do result[field] = candidate[field] end
  return result
end

return M
