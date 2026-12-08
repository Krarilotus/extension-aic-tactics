#include "aic_tactics/groups.hpp"
#include "aic_tactics/runtime.hpp"
#include "aic_tactics/shc141_groups.hpp"
#include <cstring>

namespace AicTactics {
namespace SHC141 {

DetachedGroup detachedGroups[9][DetachedGroupsPerPlayer];

unsigned int tribeAddress(int tribe) { return nativeBindings.tribes + tribe * nativeBindings.tribeStride; }
unsigned int unitAddress(int unit) { return nativeBindings.unitRecords + unit * 0x490; }
unsigned int buildingAddress(int building) { return nativeBindings.buildings + 0x14 + building * 0x32C; }

namespace {
template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
// Tile map building layer (OpenSHC Map/TileMapState.hpp).
const unsigned int BuildingLayer = 0x2029B0;
// Logic layer: wall or gatehouse (OpenSHC Logic1); with 0x2 as well not attacked as a wall.
const int WallFlag = 0x100;
const int NotWallFlag = 0x2;
typedef int (__thiscall *CreateTribe)(void*, int);
typedef void (__thiscall *TribeAction)(void*, int, int);
typedef int (__thiscall *FindGroup)(void*, int, int, int);

bool tribeMatches(int player, int tribe, unsigned int uid)
{
    return tribe > 0 && tribe < TribeCapacity && at<unsigned int>(tribeAddress(tribe) + 0x34) == uid
        && at<int>(tribeAddress(tribe) + 0x2C) == player && at<short>(tribeAddress(tribe) + 0x40) == 2;
}
} // namespace

bool liveMember(int player, int unit, int tribe)
{
    if (unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return false;
    const unsigned int address = unitAddress(unit);
    return at<short>(address + 0x96) == player && at<short>(address + 0x8C) == 2
        && at<short>(address + 0x2A0) == 0 && at<int>(address + 0x3C8) > 0
        && at<short>(address + 0x2D8) == tribe
        && at<unsigned int>(address + 0x2E4) == at<unsigned int>(tribeAddress(tribe) + 0x34);
}

bool rangedTroop(int type)
{
    return type == 22 || type == 23 || type == 70 || type == 72 || type == 74 || type == 76;
}

int tileIndex(int x, int y)
{
    if (x < 0 || y < 0 || x >= 400 || y >= 400) return 0;
    const int tile = at<int>(nativeBindings.mapRows + y * 12) + x;
    return tile > 0 && tile < TileCapacity ? tile : 0;
}

int tileBuilding(int tile)
{
    // A detachment restored from a save can ask while the feature that resolves the map is off.
    return nativeBindings.siegeTileMap && tile >= 0 && tile < TileCapacity
        ? at<unsigned short>(nativeBindings.siegeTileMap + BuildingLayer + tile * 2) : 0;
}

bool wallOf(int tile, int player, bool searching)
{
    if (tile <= 0 || tile >= TileCapacity) return false;
    const int flags = at<int>(nativeBindings.tileLogic + tile * 4);
    if (!(flags & WallFlag) || (searching && (flags & NotWallFlag))) return false;
    return (at<unsigned char>(nativeBindings.tileWallOwner + tile) & 7) + 1 == player;
}

bool towerOf(int tile, int player)
{
    const int id = tileBuilding(tile);
    if (id <= 0 || id >= static_cast<int>(nativeBindings.buildingCapacity)) return false;
    const unsigned int record = buildingAddress(id);
    const int type = at<short>(record + BuildingType);
    return at<short>(record + BuildingLife) == 2 && at<short>(record + BuildingOwner) == player
        && type >= FirstTowerType && type <= LastTowerType;
}

int siegeTents(int player, int* tents, int* kinds, int capacity)
{
    if (!nativeBindings.buildings) return 0;
    const int wave = at<int>(nativeBindings.players + player * 0x39F4 + 0x3924);
    // Tent building types in the order of the batch's engine table: catapult,
    // trebuchet, siege tower, ram, shield, fire ballista.
    const int tentTypes[6] = {80, 81, 83, 82, 84, 54};
    int count = 0;
    for (int building = 1; building < static_cast<int>(nativeBindings.buildingCapacity) && count < capacity;
            ++building) {
        const unsigned int record = buildingAddress(building);
        if (at<short>(record + BuildingLife) != 2
            || at<short>(record + BuildingOwner) != player
            || at<int>(record + 0x2AC) != wave) continue;
        const int type = at<short>(record + BuildingType);
        for (int kind = 0; kind < 6; ++kind)
            if (tentTypes[kind] == type) {
                if (kinds) kinds[count] = kind;
                tents[count++] = building;
            }
    }
    return count;
}

int area(int tile)
{
    // A detachment restored from a save can ask while the feature that resolves the map is off.
    return nativeBindings.areaMap && tile > 0 && tile < TileCapacity
        ? at<unsigned short>(nativeBindings.areaMap + tile * 2) : 0;
}

bool elevatingBuilding(int building)
{
    if (building <= 0 || building >= 2000 || at<short>(buildingAddress(building) + BuildingLife) != 2) return false;
    const int type = at<short>(buildingAddress(building) + BuildingType);
    return (type >= 45 && type <= 48) || type == 60 || type == 61 || (type >= 74 && type <= 78);
}

bool defenceTile(int tile, int player)
{
    if (wallOf(tile, player, false)) return true;
    const int building = tileBuilding(tile);
    return elevatingBuilding(building) && at<short>(buildingAddress(building) + BuildingOwner) == player;
}

void rangedTroopValues(int values[80])
{
    typedef int (__thiscall *CombatValue)(void*, int);
    for (int type = 0; type < 80; ++type)
        values[type] = rangedTroop(type) ? reinterpret_cast<CombatValue>(nativeBindings.combatValue)(
            reinterpret_cast<void*>(nativeBindings.troopValues), type) : 0;
}

int defenceTroops(int player, int target, const int values[80], DefenceTroop* troops, int capacity,
    __int64& attack)
{
    int count = 0;
    for (int unit = 1; unit < static_cast<int>(nativeBindings.unitCapacity); ++unit) {
        const unsigned int address = unitAddress(unit);
        if (at<short>(address + 0x8C) != 2 || at<short>(address + 0x2A0) != 0
            || at<int>(address + 0x3C8) <= 0) continue;
        const int type = at<short>(address + 0x8E);
        if (type < 0 || type >= 80 || values[type] <= 0) continue;
        const int owner = at<short>(address + 0x96);
        if (owner == player) {
            const int role = at<short>(address + 0x42A);
            if (role >= 10 && role <= 20) attack += values[type];
        } else if (owner == target && at<short>(address + 0xBC) > 0 && count < capacity) {
            const int x = at<short>(address + 0xC4), y = at<short>(address + 0xC6);
            const int tile = tileIndex(x, y);
            if (!tile || !defenceTile(tile, target)) continue;
            troops[count].tile = tile;
            troops[count].x = x;
            troops[count].y = y;
            troops[count++].power = values[type];
        }
    }
    return count;
}

int openDetachedGroup(int player, int duty)
{
    if (player < 1 || player > 8 || duty <= NoDuty || duty >= GroupDutyCount) return -1;
    int index = 0;
    while (index < DetachedGroupsPerPlayer && detachedGroups[player][index].duty != NoDuty) ++index;
    if (index == DetachedGroupsPerPlayer) return -1;
    TribeAvailability available;
    if (!queryTribeAvailability(reinterpret_cast<const unsigned char*>(nativeBindings.tribes + 0x28),
            TribeCapacity, nativeBindings.tribeStride, player, available) || available.freeSlots == 0) return -1;
    const int tribe = reinterpret_cast<CreateTribe>(nativeBindings.createTribe)(
        reinterpret_cast<void*>(nativeBindings.tribes), player);
    if (tribe <= 0 || tribe >= TribeCapacity) return -1;
    DetachedGroup& group = detachedGroups[player][index];
    std::memset(&group, 0, sizeof(group));
    group.tribe = tribe;
    group.uid = at<unsigned int>(tribeAddress(tribe) + 0x34);
    group.duty = duty;
    group.startTick = at<unsigned int>(nativeBindings.gameTick);
    return index;
}

bool detachedGroupValid(int player, int index)
{
    if (player < 1 || player > 8 || index < 0 || index >= DetachedGroupsPerPlayer) return false;
    const DetachedGroup& group = detachedGroups[player][index];
    return group.duty != NoDuty && tribeMatches(player, group.tribe, group.uid);
}

int detachedGroupSize(int player, int index)
{
    return detachedGroupValid(player, index)
        ? at<short>(tribeAddress(detachedGroups[player][index].tribe) + 0x5C) : 0;
}

int detachedGroupLeader(int player, int index)
{
    if (!detachedGroupValid(player, index)) return 0;
    const int tribe = detachedGroups[player][index].tribe;
    const int leader = at<short>(tribeAddress(tribe) + 0x5A);
    return liveMember(player, leader, tribe) ? leader : 0;
}

bool moveUnitToDetachedGroup(int player, int index, int unit)
{
    if (!detachedGroupValid(player, index)) return false;
    DetachedGroup& group = detachedGroups[player][index];
    if (group.returning || unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return false;
    const int from = at<short>(unitAddress(unit) + 0x2D8);
    if (from <= 0 || from >= TribeCapacity || from == group.tribe || !liveMember(player, unit, from)) return false;
    // Native add/remove maintain size, selection bits, the unit's tribe UID and speed.
    reinterpret_cast<TribeAction>(nativeBindings.removeUnitFromTribe)(
        reinterpret_cast<void*>(nativeBindings.tribes), unit, from);
    reinterpret_cast<TribeAction>(nativeBindings.addUnitToTribe)(
        reinterpret_cast<void*>(nativeBindings.tribes), unit, group.tribe);
    ++group.launchSize;
    return true;
}

int detachedGroupMembers(int player, int index, int* units, int capacity)
{
    const int size = detachedGroupSize(player, index);
    if (size <= 0) return 0;
    const int tribe = detachedGroups[player][index].tribe;
    int count = 0, visited = 0;
    for (int word = 0; word < static_cast<int>(nativeBindings.tribeMemberWords) && visited < size; ++word) {
        const unsigned int bits = at<unsigned short>(tribeAddress(tribe) + 0x60 + word * 2);
        if (!bits) continue;
        for (int bit = 0; bit < 16 && visited < size; ++bit) {
            if (!(bits & (1U << bit))) continue;
            ++visited;
            if (count < capacity && liveMember(player, word * 16 + bit, tribe)) units[count++] = word * 16 + bit;
        }
    }
    return count;
}

int returnDetachedGroup(void* aic, int player, int index, int budget)
{
    if (!detachedGroupValid(player, index)) {
        if (player >= 1 && player <= 8 && index >= 0 && index < DetachedGroupsPerPlayer)
            std::memset(&detachedGroups[player][index], 0, sizeof(DetachedGroup));
        return 0;
    }
    DetachedGroup& group = detachedGroups[player][index];
    group.returning = 1;
    const int words = static_cast<int>(nativeBindings.tribeMemberWords);
    int moved = 0;
    for (int inspected = 0; inspected < words && moved < budget; ++inspected) {
        if (group.cursor < 0 || group.cursor >= words) group.cursor = 0;
        const unsigned int bits = at<unsigned short>(tribeAddress(group.tribe) + 0x60 + group.cursor * 2);
        bool finished = true;
        for (int bit = 0; bit < 16; ++bit) {
            if (!(bits & (1U << bit))) continue;
            const int unit = group.cursor * 16 + bit;
            if (!liveMember(player, unit, group.tribe)) continue;
            const int role = at<short>(unitAddress(unit) + 0x42A);
            const int destination = role >= 10 && role <= 20
                ? reinterpret_cast<FindGroup>(nativeBindings.findAttackGroup)(aic, player, unit, role) : 0;
            if (destination <= 0 || destination >= TribeCapacity || destination == group.tribe
                || at<short>(tribeAddress(destination) + 0x40) != 2) continue;
            reinterpret_cast<TribeAction>(nativeBindings.removeUnitFromTribe)(
                reinterpret_cast<void*>(nativeBindings.tribes), unit, group.tribe);
            reinterpret_cast<TribeAction>(nativeBindings.addUnitToTribe)(
                reinterpret_cast<void*>(nativeBindings.tribes), unit, destination);
            if (++moved == budget) { finished = false; break; }
        }
        if (finished && ++group.cursor == words) group.cursor = 0;
    }
    const int left = detachedGroupSize(player, index);
    if (left <= 0) std::memset(&group, 0, sizeof(group));
    return left;
}

void validateDetachedGroups()
{
    for (int player = 1; player <= 8; ++player)
        for (int index = 0; index < DetachedGroupsPerPlayer; ++index)
            if (detachedGroups[player][index].duty != NoDuty && !detachedGroupValid(player, index))
                std::memset(&detachedGroups[player][index], 0, sizeof(DetachedGroup));
}

} // namespace SHC141
} // namespace AicTactics
