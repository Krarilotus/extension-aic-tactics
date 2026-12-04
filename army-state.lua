local M = {}
function M.new(native)
  assert(native.reserveSize == 196, 'AIC Tactics: incompatible reserve state ABI')
  local count = 9 * 49
  -- src/army.cpp hands back the reserves of AIs that no longer prepare during
  -- attacks and rebuilds its group index.
  local reconcile = core.exposeCode(native.restoreReserves, 0, 0)
  local function validate(values)
    assert(#values == count, 'AIC Tactics: invalid reserve state size')
    local function range(value, maximum)
      assert(value >= 0 and value <= maximum, 'AIC Tactics: invalid saved reserve state')
    end
    for player = 0, 8 do
      local start = player * 49 + 1
      range(values[start], 1)
      range(values[start + 1], 1)
      assert(values[start] + values[start + 1] <= 1, 'AIC Tactics: inconsistent saved army lifecycle')
      range(values[start + 2], 4)
      range(values[start + 3], 21)
      range(values[start + 4], native.game.tribeMemberWords - 1)
      for group = 0, 21 do
        local index = start + 5 + group * 2
        range(values[index], 1249)
        if values[index] == 0 then range(values[index + 1], 0) end
      end
    end
    return values
  end
  -- Whether a player's reserve names a group.
  local function holdsGroups(values)
    for player = 1, 8 do
      local start = player * 49 + 1
      for index = start + 5, start + 47, 2 do
        if values[index] ~= 0 then return true end
      end
    end
    return false
  end
  return {wordCount = count, validate = validate, holdsGroups = holdsGroups,
    capture = function()
      local values = {}
      for index = 0, count - 1 do values[index + 1] = core.readInteger(native.reserves + index * 4) end
      return values
    end,
    restore = function(values)
      validate(values)
      for index, value in ipairs(values) do
        core.writeInteger(native.reserves + (index - 1) * 4, value >= 2147483648 and value - 4294967296 or value)
      end
      reconcile()
    end,
    initialize = function()
      core.setMemory(native.reserves, 0, count * 4)
      reconcile()
    end}
end
return M
