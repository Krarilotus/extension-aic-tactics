#ifndef AIC_TACTICS_GROUPS_HPP
#define AIC_TACTICS_GROUPS_HPP

namespace AicTactics {
namespace SHC141 {

const int TribeCapacity = 1250;
// Packed isometric tile count of a 400x400 map (OpenSHC Map/TileMapState.hpp).
const int TileCapacity = 80400;
unsigned int tribeAddress(int tribe);
unsigned int unitAddress(int unit);
// A living unit of the player that belongs to the given tribe.
bool liveMember(int player, int unit, int tribe);
// Unit types that shoot: archer, crossbowman, Arabian archer, slinger, horse archer, fire thrower.
bool rangedTroop(int type);
// A native building record: buildings + 0x14 + id * 0x32C. Life 2 = standing.
unsigned int buildingAddress(int building);
const unsigned int BuildingLife = 0xD0, BuildingType = 0xD2, BuildingOwner = 0xD6;
// The packed tile at map coordinates (the map's row table); 0 off the map.
int tileIndex(int x, int y);
// The building id on a packed tile (tile map building layer); 0 none.
int tileBuilding(int tile);
// A wall or gatehouse tile of `player` (towers lack the flag): logic flag 0x100 and the wall
// owner byte (& 7) + 1. `searching` also excludes tiles with logic flag 0x2,
// which are not attacked as walls.
bool wallOf(int tile, int player, bool searching);
// Lookout tower, perimeter and defence turret, square and round tower (OpenSHC BuildingType).
const int FirstTowerType = 74;
const int LastTowerType = 78;
// A standing lookout, turret or tower of `player` on the tile.
bool towerOf(int tile, int player);
// The player's standing siege tents of its current attack wave, in building
// order, and with `kinds` each one's entry in the assault batch's engine table.
int siegeTents(int player, int* tents, int* kinds, int capacity);
// The tile's path area (0 = not walkable), as the native path queries read it.
int area(int tile);
// A live gatehouse, gate or tower; troops stand up on it.
bool elevatingBuilding(int building);
// A wall, gatehouse, gate or tower tile of the player.
bool defenceTile(int tile, int player);
// A ranged troop standing up on a defence tile and its native combat value.
struct DefenceTroop { int tile; int x; int y; int power; };
// The native combat value of each ranged troop type; 0 for the others.
void rangedTroopValues(int values[80]);
// One pass over the units: the target's live ranged troops standing up on its
// walls, gatehouses and towers (at most `capacity`), and the ranged power of
// the player's troops with roles 10 to 20 in `attack`. Returns the troop count.
int defenceTroops(int player, int target, const int values[80], DefenceTroop* troops, int capacity,
    __int64& attack);

// Detached attack groups: troops an AI duty moves out of the native role
// slots into a tribe of their own (a lord hunt, a split assault, an extra
// patrol, an ally relief force, an extra siege-defence group, the troops a
// breach sends at the lord's building or at buildings). The native AI
// never orders a tribe outside its slot table, so the owning duty does, and
// the record below is saved so a reload continues the same duty with the
// same troops.
enum GroupDuty {
    NoDuty = 0,
    PatrolDuty = 1,
    HuntDuty = 2,
    SplitDuty = 3,
    ReliefDuty = 4,
    SiegeDefenceDuty = 5,
    BreachDuty = 6,
    GroupDutyCount = 7
};

struct DetachedGroup {
    int tribe;
    unsigned int uid;
    int duty;
    int target;            // duty-defined: player, unit or building id
    unsigned int targetUID;
    int x;                 // duty-defined goal tile
    int y;
    unsigned int startTick;
    int launchSize;        // members when the duty began, for loss checks
    int returning;         // members are being handed back to native slots
    int cursor;            // member word to continue from
    unsigned int leaving;  // relief: tick its troops began to leave the ally's walls; 0 none
};

const int DetachedGroupsPerPlayer = 8;
extern DetachedGroup detachedGroups[9][DetachedGroupsPerPlayer];

// Returns the record index, or -1 when no record or native tribe is free.
int openDetachedGroup(int player, int duty);
bool detachedGroupValid(int player, int index);
int detachedGroupSize(int player, int index);
// The group's native leader when it is a living member; 0 otherwise.
int detachedGroupLeader(int player, int index);
// Moves one living unit of the player from its current tribe into the group.
bool moveUnitToDetachedGroup(int player, int index, int unit);
// Hands up to `budget` members back to their native role slots through the
// game's own attack-group selection; clears the record once the group is
// empty. Returns the members still left.
int returnDetachedGroup(void* aic, int player, int index, int budget);
// Lists up to `capacity` living members in unit ID order and stops once the
// group's size of members is visited. Returns the count.
int detachedGroupMembers(int player, int index, int* units, int capacity);
// Drops records whose tribe no longer matches its saved identity.
void validateDetachedGroups();

} // namespace SHC141
} // namespace AicTactics
#endif
