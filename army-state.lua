local M = {}
function M.new(native)
  assert(native.reserveSize == 196, 'AIC Tactics: incompatible reserve state ABI')
  local count = 9 * 49
  local function range(value, maximum)
    assert(value >= 0 and value <= maximum, 'AIC Tactics: invalid saved reserve state')
  end
  local function validateRow(values, player)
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
  local function validate(values)
    assert(#values == count, 'AIC Tactics: invalid reserve state size')
    for player = 0, 8 do validateRow(values, player) end
    return values
  end
  -- A player's AI, 1 to 16, or 0.
  local function aiOf(player)
    local character = native.game.players and core.readInteger((native.game.players + 0x2300) + player * 0x39F4) or 0
    return character >= 2 and character <= 17 and character - 1 or 0
  end
  local function prepares(ai)
    return core.readInteger(native.configuration + ai * native.configurationSize + 316) == 1
  end
  -- Marks the player's reserve as returning. src/army.cpp moves the members of
  -- its live groups into the native attack groups.
  local function handBack(values, player)
    local start, groups = player * 49 + 1, 0
    for index = start + 5, start + 47, 2 do groups = groups + values[index] end
    values[start], values[start + 1] = 0, groups > 0 and 1 or 0
  end
  -- An unreadable row keeps only the group references in range and hands them
  -- back. src/army.cpp checks each against its tribe before use.
  local function salvage(values, player)
    local start = player * 49 + 1
    for index = start, start + 4 do values[index] = 0 end
    for index = start + 5, start + 47, 2 do
      if player == 0 or values[index] < 1 or values[index] > 1249 then values[index], values[index + 1] = 0, 0 end
    end
    handBack(values, player)
  end
  local function rebuildIndex()
    core.setMemory(native.reserveGroupOwner, 0, 1250 * 4)
    core.setMemory(native.reserveGroupUID, 0, 1250 * 4)
    if not native.game.players then return end
    for player = 1, 8 do
      local ai = aiOf(player)
      -- A returning reserve keeps its owner while its groups have members (src/army.cpp owned).
      if ai > 0 and prepares(ai) or core.readInteger(native.reserves + player * 196 + 4) == 1 then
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
  return {wordCount = count, validate = validate, validateRow = validateRow, salvage = salvage,
    holdsGroups = holdsGroups,
    capture = function()
      local values = {}
      for index = 0, count - 1 do values[index + 1] = core.readInteger(native.reserves + index * 4) end
      return values
    end,
    -- An AI that no longer prepares during attacks hands its reserve back.
    restore = function(values)
      validate(values)
      for player = 1, 8 do
        local ai = aiOf(player)
        if ai > 0 and not prepares(ai) then handBack(values, player) end
      end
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
