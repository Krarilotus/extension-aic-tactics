local M = {}
function M.new(native)
  assert(native.reserveSize == 196, 'AIC Tactics: incompatible reserve state ABI')
  local count = 9 * 49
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
  -- A player's native character: 2 to 17 for an AI.
  local function character(player)
    return native.game.players and core.readInteger((native.game.players + 0x2300) + player * 0x39F4) or 0
  end
  -- A reserve with settings that changed since the save: its groups rejoin
  -- the native attack groups through the returning reserve's transfer.
  local function handBack(values, player)
    local start, groups = player * 49 + 1, 0
    for index = start + 5, start + 47, 2 do groups = groups + values[index] end
    values[start], values[start + 1] = 0, groups > 0 and 1 or 0
  end
  local function rebuildIndex()
    core.setMemory(native.reserveGroupOwner, 0, 1250 * 4)
    core.setMemory(native.reserveGroupUID, 0, 1250 * 4)
    if not native.game.players then return end
    for player = 1, 8 do
      local ai = character(player) - 1
      -- A returning reserve keeps its owner until its groups have rejoined (src/army.cpp owned).
      if ai >= 1 and ai <= 16 and core.readInteger(native.configuration + ai * native.configurationSize + 316) == 1
          or core.readInteger(native.reserves + player * 196 + 4) == 1 then
        for group = 0, 21 do
          local address = native.reserves + player * 196 + 20 + group * 8
          local id, uid = core.readInteger(address), core.readInteger(address + 4)
          if id > 0 and id < 1250 then
            local record = native.game.tribes + id * native.game.tribeStride
            if core.readInteger(record + 0x34) == uid and core.readInteger(record + 0x2C) == player
                and core.readSmallInteger(record + 0x40) == 2 then
              core.writeInteger(native.reserveGroupOwner + id * 4, player)
              core.writeInteger(native.reserveGroupUID + id * 4, uid)
            end
          end
        end
      end
    end
  end
  return {wordCount = count, validate = validate, character = character, handBack = handBack,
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
      rebuildIndex()
    end,
    initialize = function()
      core.setMemory(native.reserves, 0, count * 4)
      rebuildIndex()
    end}
end
return M
