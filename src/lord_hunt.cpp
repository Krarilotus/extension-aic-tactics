#include "aic_tactics/lord_hunt.hpp"
#include "aic_tactics/allies.hpp"
#include "aic_tactics/combat.hpp"
#include "aic_tactics/diagnostics.hpp"
#include "aic_tactics/groups.hpp"
#include "aic_tactics/runtime.hpp"
#include <cstring>

namespace AicTactics {
namespace SHC141 {

int lordHuntRetarget[17];
int lordHuntSiege[17];
int lordHuntShare[17];
int lordHuntSplit[17];
int lordHuntBreachBuildings[17];
int lordHuntRetargetFallback = 1;
int lordHuntSiegeFallback = 0;
int lordHuntShareFallback = 50;
int lordHuntSplitFallback = 50;
int lordHuntBreachBuildingsFallback = 0;
int attackBuildingParts[17];
int attackWaveFallback = 0;
int attackWaveSteps[9];
unsigned int attackWaveSearches[3];
unsigned int lordHuntCycle[3];
unsigned int siegeEngineLists[2];
LordHuntState lordHunts[9];
LordHuntCensus lordHuntCensus[9];
int lordHuntUnits[9];

namespace {
const unsigned int PlayerStride = 0x39F4;
const int LordType = 55;
// UnitInstructionType values of the native group order.
const int OrderAttackUnit = 4;
const int OrderAttackBuilding = 9;
const int OrderAttackWall = 23;
const int OrderStop = 31;
const short AggressiveStance = 2;      // UnitStanceEnum
// The way to the lord shut this long ends a hunt; a new shelter held this
// long draws the siege.
const unsigned int ClosedTicks = 200;
const unsigned int ReorderTicks = 80;  // hunters off the lord get the order again
const int WallSearch = 30;             // tiles around a split group searched for walls and towers
const int SplitGroupSize = 5;          // melee split troops per group
const int SplitGroups = 3;             // melee split groups at most
const int Spread = 6;                  // tiles between the wall or tower targets of two split groups
// Returning hunt and split troops moved per AI update; forming a wave,
// opening a split and moving leaving hunters aside are outside it.
const int ReturnBudget = 32;
const int ReachQueries = 32;           // area pairs per AI update, hunt and split troops each
const int TargetableLimit = 100;       // the native targetable building list
// AIAttackWaveTarget of the wall assault assignment: buildings.
const int BuildingsKind = 0x3F5;
// A siege engine target list per AI: count, free count, then 1000 entries of 16 bytes.
const unsigned int EngineListStride = 0x177BC;
const unsigned int EngineListBytes = 8 + 1000 * 16;
// The wall assault cycle: steps from 4 pick towers or gatehouses, from this one on buildings.
const int CycleTowerStep = 4;
const int CycleBuildingStep = 6;
// The returning mask holds one bit per detached record; this bit asks for the
// native return order once the groups of a finished attack are back.
const int ReturnAfterAttack = 0x100;

template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
typedef int (__thiscall *AreaRoute)(void*, int, int, int, int);
typedef void (__thiscall *Relay)(void*, int, int, int, unsigned int, int);
typedef void (__thiscall *PlayerAction)(void*, int);
typedef int (__thiscall *KeepTest)(void*, int, int);
typedef int (__thiscall *Assign)(void*, int, int);

// Census scratch, rebuilt at every census reset.
short slotOwner[TribeCapacity];
// The tribes markOwners last marked per player.
short markedTribes[9][200];
int markedCount[9];
int collecting[9];
// Diagnostics only: the target of the last reported breach fallback per AI,
// cleared when an attack record starts.
int breachNoted[9];

unsigned int playerAddress(int player) { return nativeBindings.players + player * PlayerStride; }
int field(int player, unsigned int offset) { return at<int>(playerAddress(player) + offset); }

// Marks the tribes of the player's army slots as the player's, from the game's records.
void markOwners(int player)
{
    const unsigned int address = playerAddress(player);
    for (int slot = 0; slot < 200; ++slot) {
        const int tribe = at<short>(address + 0x310C + slot * 2);
        if (tribe > 0 && tribe < TribeCapacity
            && at<unsigned int>(tribeAddress(tribe) + 0x34) == at<unsigned int>(address + 0x329C + slot * 4)) {
            slotOwner[tribe] = static_cast<short>(player);
            markedTribes[player][markedCount[player]++] = static_cast<short>(tribe);
        }
    }
}

// Clears the player's marks; markOwners is the only writer besides the reset.
void clearOwners(int player)
{
    for (int index = 0; index < markedCount[player]; ++index)
        if (slotOwner[markedTribes[player][index]] == player) slotOwner[markedTribes[player][index]] = 0;
    markedCount[player] = 0;
}

// AIC character 1..16 of an AI player; 0 for a human player.
int character(int player)
{
    if (player < 1 || player > 8) return 0;
    const int value = field(player, 0x2300) - 1;
    return value >= 1 && value <= 16 ? value : 0;
}

bool enabled(int ch)
{
    return setting(lordHuntRetarget, ch, lordHuntRetargetFallback) == 1
        || setting(lordHuntShare, ch, lordHuntShareFallback) > 0;
}

// PlayerData.aiType is zero for a human player on every peer.
bool human(int player) { return player >= 1 && player <= 8 && field(player, 0x2300) == 0; }
int team(int player) { return at<int>(nativeBindings.teams + player * 4); }

// Area of the keep tile, as the AI's own breach test reads it.
int keepArea(int player)
{
    return player >= 1 && player <= 8 && field(player, 0x94) ? area(field(player, 0x1E0)) : 0;
}

// The game's walking keep test from `player`'s keep, the AI's breach test
// without ladders.
bool keepWalkable(int player, int castle)
{
    return reinterpret_cast<KeepTest>(nativeBindings.keepWalkTest)(
        reinterpret_cast<void*>(nativeBindings.gameState), player, castle) != 0;
}

int distance(int ax, int ay, int bx, int by)
{
    const int dx = ax > bx ? ax - bx : bx - ax;
    const int dy = ay > by ? ay - by : by - ay;
    return dx > dy ? dx : dy;
}

struct Lord { int unit; unsigned int uid; int x; int y; int tile; int height; };

bool liveLord(int player, Lord& lord)
{
    lord.unit = liveCensusLord(player);
    if (!lord.unit) return false;
    const unsigned int address = unitAddress(lord.unit);
    lord.uid = at<unsigned int>(address + 0x98);
    lord.x = at<short>(address + 0xC4);
    lord.y = at<short>(address + 0xC6);
    lord.tile = at<int>(address + 0xD4);
    lord.height = at<short>(address + 0xBC);
    return true;
}

// The lord stands up on the keep of `player`: the building on his tile
// (+0xD4) is that keep (+0x94); +0xBC is the height of the building a unit
// stands on.
bool onKeep(const Lord& lord, int player)
{
    const int keep = field(player, 0x94);
    return lord.height > 0 && keep > 0 && tileBuilding(lord.tile) == keep;
}

// The lord stands up on a keep, his own or another castle's.
bool onAnyKeep(const Lord& lord)
{
    for (int player = 1; player <= 8; ++player)
        if (onKeep(lord, player)) return true;
    return false;
}

int unitArea(int unit) { return area(at<int>(unitAddress(unit) + 0xD4)); }

struct Reach {
    int player;
    int count;
    int from[ReachQueries];
    int to[ReachQueries];
    int result[ReachQueries];        // 1: a walking route, 2: a route with climbing links
};

enum { Incapable = -2, Unreached = 0, Reached = 1 };

// The game's own area test, without (mode 0) and with (mode 2) climbing
// links: the two queries the AI uses to call a castle breached. `climbing`
// accepts either route, otherwise only the walking route. A pair beyond the
// per-update budget counts as out of reach.
int route(Reach& memo, int from, int to, bool climbing)
{
    if (!from || !to) return Unreached;
    if (from == to) return Reached;
    int index = 0;
    while (index < memo.count && (memo.from[index] != from || memo.to[index] != to)) ++index;
    if (index == memo.count) {
        if (memo.count == ReachQueries) return Unreached;
        void* finder = reinterpret_cast<void*>(nativeBindings.areaPathFinder);
        const AreaRoute query = reinterpret_cast<AreaRoute>(nativeBindings.areaRoute);
        const bool walks = query(finder, memo.player, to, from, 0) != 0;
        memo.from[index] = from;
        memo.to[index] = to;
        memo.result[index] = walks ? 3 : query(finder, memo.player, to, from, 2) ? 2 : 0;
        ++memo.count;
    }
    return memo.result[index] & (climbing ? 2 : 1) ? Reached : Unreached;
}

bool reaches(Reach& memo, int from, int to) { return route(memo, from, to, true) == Reached; }

// Whether the unit can reach the lord. The game's flag of unit types that
// climb onto towers and walls decides the route: a troop that climbs takes
// routes with climbing links, others take walking routes and never reach a
// lord on a building.
int reachesLord(Reach& memo, int unit, const Lord& lord)
{
    const int type = at<short>(unitAddress(unit) + 0x8E);
    const bool climber = type >= 0 && type < 80 && at<int>(nativeBindings.climbsTowers + type * 4) != 0;
    if (lord.height > 0 && !climber) return Incapable;
    return route(memo, unitArea(unit), area(lord.tile), climber);
}

// A hunter with this reach leaves the hunt: it cannot climb to the lord, or
// it has no route while other hunters reach him.
bool leaves(int reach, int reached) { return reach == Incapable || (reach == Unreached && reached); }

// True once the lord's hiding change at `castle` has held for ClosedTicks;
// another castle starts the count again. Callers clear it when it fails.
bool held(LordHuntState& state, int castle)
{
    const unsigned int tick = at<unsigned int>(nativeBindings.gameTick);
    if (!state.shelterTick || state.shelterHost != castle) {
        state.shelterTick = tick ? tick : 1;
        state.shelterHost = castle;
    }
    return tick - state.shelterTick >= ClosedTicks;
}

void clearShelter(LordHuntState& state)
{
    state.shelterTick = 0;
    state.shelterHost = 0;
}

void order(int tribe, int instruction, int target, unsigned int uid)
{
    reinterpret_cast<Relay>(nativeBindings.relayRaidOrder)(reinterpret_cast<void*>(nativeBindings.units),
        tribe, instruction, target, uid, 0);
}

void aggressive(int tribe) { at<short>(tribeAddress(tribe) + nativeBindings.tribeStance) = AggressiveStance; }

// Behaviour types of the attack army, in the order of the AI's breach troop
// table (main army first). Engineers (10), moat diggers (11), laddermen (14)
// and tunnellers (15) keep their own jobs.
int huntRank(int role)
{
    static const int ranks[21] = {0,0,0,0,0,0,0,0,0,0, 0,0,4,3,0,0,7,5,6,2,1};
    return role >= 0 && role <= 20 ? ranks[role] : 0;
}

// Siege engines, their crews and the lord never fight a lord.
bool leftAlone(int type)
{
    return type == 29 || type == 30 || (type >= 39 && type <= 41) || type == 55
        || (type >= 58 && type <= 61) || type == 77;
}

// Archers, crossbowmen, Arabian archers, slingers and horse archers walk with
// the split troops and shoot what they meet instead of attacking buildings.
bool ranged(int type) { return type == 22 || type == 23 || type == 70 || type == 72 || type == 74; }

struct Candidate { int first; int second; int unit; };

bool before(const Candidate& left, const Candidate& right)
{
    if (left.first != right.first) return left.first < right.first;
    if (left.second != right.second) return left.second < right.second;
    return left.unit < right.unit;
}

void insert(Candidate* list, int& count, const Candidate& entry)
{
    int position = count++;
    while (position > 0 && before(entry, list[position - 1])) {
        list[position] = list[position - 1];
        --position;
    }
    list[position] = entry;
}

// Marks a referenced group for return; the budgeted hand-back runs in
// returnGroups, where the game's own attack group selection takes the troops
// like its reinforcements. Hunters first get the native stop order, so their
// attack on the lord ends at once. An empty record is cleared at once by the
// owner.
void handBack(void* aic, int player, LordHuntState& state, int& reference)
{
    if (reference > 0) {
        const DetachedGroup& group = detachedGroups[player][reference - 1];
        if (group.duty == HuntDuty && detachedGroupSize(player, reference - 1) > 0)
            order(group.tribe, OrderStop, 0, 0);
        returnDetachedGroup(aic, player, reference - 1, 0);
        if (detachedGroups[player][reference - 1].duty != NoDuty) state.returning |= 1 << (reference - 1);
    }
    reference = 0;
}

// The record of the troops a breach sends at the lord's building or at
// buildings, or -1.
int breachRecord(int player)
{
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        const DetachedGroup& group = detachedGroups[player][index];
        if (group.duty == BreachDuty && !group.returning) return index;
    }
    return -1;
}

// The melee split groups, state.splitGroup's first: the split records other
// than the shooters'.
int meleeGroups(int player, const LordHuntState& state, int* list)
{
    int count = 0;
    if (state.splitGroup) list[count++] = state.splitGroup - 1;
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        const DetachedGroup& group = detachedGroups[player][index];
        if (group.duty == SplitDuty && !group.returning && index + 1 != state.splitGroup
            && index + 1 != state.shooterGroup) list[count++] = index;
    }
    return count;
}

// A tribe of the split troops.
bool inSplit(int player, int tribe)
{
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        const DetachedGroup& group = detachedGroups[player][index];
        if (group.duty == SplitDuty && !group.returning && group.tribe == tribe) return true;
    }
    return false;
}

void endSplit(void* aic, int player, LordHuntState& state)
{
    int list[DetachedGroupsPerPlayer];
    const int count = meleeGroups(player, state, list);
    for (int index = 0; index < count; ++index) {
        int reference = list[index] + 1;
        handBack(aic, player, state, reference);
    }
    state.splitGroup = 0;
    handBack(aic, player, state, state.shooterGroup);
    state.splitTo = 0;
    state.splitOrder = NoSplitOrder;
    state.splitSize = 0;
}

// The siege goes to `castle` with a new native plan; an army that marches or
// assaults (attack states 3 to 6) goes there from where it stands.
void siege(LordHuntState& state, int castle, int phase, SiegeRetarget& change)
{
    if (phase >= 3) state.phase |= LordHuntKeepsPlace;
    else state.phase &= ~(LordHuntKeepsPlace | LordHuntSkipsWait);
    state.host = castle == state.origin ? 0 : castle;
    change.castle = castle;
    change.phase = 1;
}

// The owner frees records whose tribe is gone and reuses them for any duty,
// so a reference holds only while its record keeps the duty it was opened for.
void dropFreed(int player, int& reference, int duty)
{
    if (reference > 0 && detachedGroups[player][reference - 1].duty != duty) reference = 0;
}

void returnGroups(void* aic, int player, LordHuntState& state)
{
    int budget = ReturnBudget;
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        if (!(state.returning & (1 << index))) continue;
        const DetachedGroup& group = detachedGroups[player][index];
        if ((group.duty != HuntDuty && group.duty != SplitDuty && group.duty != BreachDuty) || !group.returning) {
            state.returning &= ~(1 << index);
            continue;
        }
        if (budget <= 0) continue;
        const int size = detachedGroupSize(player, index);
        const int left = returnDetachedGroup(aic, player, index, budget);
        budget -= size > left ? size - left : 0;
        if (detachedGroups[player][index].duty == NoDuty) state.returning &= ~(1 << index);
    }
    if (state.returning == ReturnAfterAttack) {
        state.returning = 0;
        // Members handed back after the native return order went out get it again.
        const int phase = field(player, 0x2BA4);
        if (phase == 0 || phase == 9)
            reinterpret_cast<PlayerAction>(nativeBindings.returnAttack)(aic, player);
    }
}

SiegeRetarget finish(void* aic, int player, LordHuntState& state)
{
    diagnostic("player %d: the attack on player %d is over; lord hunt troops return", player, state.origin);
    SiegeRetarget change = {0, 0};
    if (state.host && field(player, 0x2BD8) == state.host) change.castle = state.origin;
    int list[DetachedGroupsPerPlayer];
    int breach = breachRecord(player) + 1;
    const bool groups = state.huntGroup || state.shooterGroup || breach || meleeGroups(player, state, list) > 0;
    handBack(aic, player, state, state.huntGroup);
    handBack(aic, player, state, breach);
    endSplit(aic, player, state);
    const int returning = state.returning | (groups && state.returning ? ReturnAfterAttack : 0);
    std::memset(&state, 0, sizeof(state));
    state.returning = returning;
    return change;
}

void openSplit(int player, LordHuntState& state, const LordHuntCensus& census, int castle, int share)
{
    Candidate list[LordHuntCandidateCapacity];
    int count = 0;
    const int kx = field(castle, 0x98), ky = field(castle, 0x9C);
    for (int index = 0; index < census.candidateCount; ++index) {
        const int entry = census.candidates[index];
        if (entry >> 16 != MainArmySource) continue;
        const unsigned int address = unitAddress(entry & 0xFFFF);
        const int tribe = at<short>(address + 0x2D8);
        if (tribe <= 0 || tribe >= TribeCapacity || slotOwner[tribe] != player) continue;
        const Candidate candidate = {distance(at<short>(address + 0xC4), at<short>(address + 0xC6), kx, ky), 0,
            entry & 0xFFFF};
        insert(list, count, candidate);
    }
    const int chosen = (count * share + 50) / 100;
    // One melee group per SplitGroupSize troops, 1 to SplitGroups, dealt in turn.
    int melee = 0;
    for (int index = 0; index < chosen; ++index) melee += !ranged(at<short>(unitAddress(list[index].unit) + 0x8E));
    const int wanted = melee < SplitGroupSize ? 1 : melee / SplitGroupSize > SplitGroups ? SplitGroups
        : melee / SplitGroupSize;
    int groups[SplitGroups];
    int opened = 0;
    while (melee && opened < wanted && (groups[opened] = openDetachedGroup(player, SplitDuty)) >= 0) ++opened;
    int shooters = -1, dealt = 0;
    for (int index = 0; index < chosen; ++index) {
        const int unit = list[index].unit;
        int group = -1;
        if (ranged(at<short>(unitAddress(unit) + 0x8E))) {
            if (shooters < 0) shooters = openDetachedGroup(player, SplitDuty);
            group = shooters;
        } else if (opened) group = groups[dealt++ % opened];
        if (group >= 0) moveUnitToDetachedGroup(player, group, unit);
    }
    state.splitGroup = opened ? groups[0] + 1 : 0;
    state.shooterGroup = shooters >= 0 ? shooters + 1 : 0;
    state.splitTo = castle;
    state.splitOrder = NoSplitOrder;
    state.splitSize = 0;
}

// The ally of `origin`, an enemy of `player`, whose keep area holds the lord.
int hidingHost(int player, int origin, int lordArea)
{
    for (int other = 1; other <= 8; ++other)
        if (other != origin && other != player && team(other) == team(origin) && team(other) != team(player)
            && keepArea(other) == lordArea) return other;
    return 0;
}

// The castle whose keep area holds the lord: an ally's, his own while the
// walking keep test finds it shut, or 0. A castle open to walkers shares its
// keep area with the field around it.
int shelterOf(int player, int origin, int lordArea)
{
    if (!lordArea) return 0;
    if (keepArea(origin) == lordArea) return keepWalkable(player, origin) ? 0 : origin;
    return hidingHost(player, origin, lordArea);
}

// The castle the attack has followed the lord to.
int followed(const LordHuntState& state)
{
    if (state.host) return state.host;
    return state.splitTo && state.splitTo != state.origin ? state.splitTo : state.origin;
}

// The lord shelters in a castle no main army troop can reach: the siege
// follows him there. The first shelter of an attack is followed at once, a
// later one once he has stayed there for ClosedTicks. In the open the siege
// stays where it is.
void followLord(void* aic, int player, int ch, int phase, LordHuntState& state, const LordHuntCensus& census,
    const Lord& lord, Reach& memo, SiegeRetarget& change)
{
    // The native update starts an attack in state 0 and plans it to state 2 in
    // one call, so the census before that call holds no attack troops.
    const int origin = state.origin;
    const int shelter = census.attackTroops ? shelterOf(player, origin, area(lord.tile)) : 0;
    if (!shelter || shelter == followed(state)) {
        clearShelter(state);
        return;
    }
    // Not sheltered while any main army troop can reach him: that is the hunt's job.
    for (int index = 0; index < census.candidateCount; ++index) {
        const int entry = census.candidates[index];
        if (entry >> 16 == MainArmySource && reachesLord(memo, entry & 0xFFFF, lord) == Reached) {
            clearShelter(state);
            return;
        }
    }
    if ((state.phase & LordHuntHidingDecided) && !held(state, shelter)) return;
    clearShelter(state);
    state.phase = (state.phase | LordHuntHidingDecided) & ~LordHuntOver;
    // His own castle still holds people and buildings: part of the army attacks it.
    const int share = shelter != origin && lordHuntUnits[origin] > 0 && field(origin, 0x3684) > 0
        ? setting(lordHuntSplit, ch, lordHuntSplitFallback) : 0;
    const bool home = share > 0 && setting(lordHuntSiege, ch, lordHuntSiegeFallback) == 1;
    const int castle = home ? origin : shelter;
    const int splitTo = share == 0 ? 0 : home ? shelter : origin;
    if ((state.host ? state.host : origin) != castle) siege(state, castle, phase, change);
    if (!splitTo) endSplit(aic, player, state);
    else if (!state.splitTo) openSplit(player, state, census, splitTo, share);
    else if (state.splitTo != splitTo) {
        state.splitTo = splitTo;
        state.splitOrder = NoSplitOrder;
    }
    diagnostic("player %d: the lord of player %d shelters in the castle of player %d; siege on player %d, "
        "%d%% of the main army to player %d", player, origin, shelter, castle, share, splitTo);
}

// A building's entrance, else the tile below its corner.
void buildingTile(unsigned int address, int& x, int& y)
{
    x = at<short>(address + 0xFE);
    y = at<short>(address + 0x100);
    if (x > 0 || y > 0) return;
    x = at<short>(address + 0xEE);
    y = at<short>(address + 0xF0) + at<int>(address + 0xF8);
}

// A group's target stands: a building or tower of `castle` (by its UID), or a
// wall or gatehouse tile of it.
bool targetHolds(int castle, int target, unsigned int uid)
{
    if (!uid) return wallOf(target, castle, false);
    if (target <= 0 || target >= static_cast<int>(nativeBindings.buildingCapacity)) return false;
    const unsigned int address = buildingAddress(target);
    return at<short>(address + 0xD0) != 0 && at<unsigned int>(address + 0xD8) == uid
        && at<short>(address + 0xD6) == castle;
}

// The targets of the other groups of a search.
struct Claims {
    int castle;
    int count;
    int target[DetachedGroupsPerPlayer];
    unsigned int uid[DetachedGroupsPerPlayer];
    int x[DetachedGroupsPerPlayer];
    int y[DetachedGroupsPerPlayer];
};

void claim(Claims& claims, int target, unsigned int uid, int x, int y)
{
    if (claims.count == DetachedGroupsPerPlayer) return;
    claims.target[claims.count] = target;
    claims.uid[claims.count] = uid;
    claims.x[claims.count] = x;
    claims.y[claims.count++] = y;
}

// Another group attacks this target.
bool claimed(const Claims& claims, int target, unsigned int uid)
{
    for (int index = 0; index < claims.count; ++index)
        if (claims.target[index] == target && claims.uid[index] == uid) return true;
    return false;
}

// Another group attacks a standing target within Spread tiles.
bool crowded(const Claims& claims, int x, int y)
{
    for (int index = 0; index < claims.count; ++index)
        if (targetHolds(claims.castle, claims.target[index], claims.uid[index])
            && distance(claims.x[index], claims.y[index], x, y) < Spread) return true;
    return false;
}

// The nearest building of the castle's native target list that the group
// can reach and no other split group attacks.
bool nearestBuilding(Reach& memo, const Claims& claims, int fromArea, int x, int y, int& building,
    unsigned int& uid, int& bx, int& by)
{
    const int castle = claims.castle;
    int count = field(castle, 0x3684);
    if (count > TargetableLimit) count = TargetableLimit;
    Candidate list[TargetableLimit];
    int listed = 0;
    for (int index = 0; index < count; ++index) {
        const int id = at<short>(playerAddress(castle) + 0x35BC + index * 2);
        if (id <= 0 || id >= static_cast<int>(nativeBindings.buildingCapacity)) continue;
        const unsigned int address = buildingAddress(id);
        if (at<short>(address + 0xD0) == 0 || at<short>(address + 0xD6) != castle
            || claimed(claims, id, at<unsigned int>(address + 0xD8))) continue;
        int ex = 0, ey = 0;
        buildingTile(address, ex, ey);
        if (!tileIndex(ex, ey)) continue;
        const Candidate candidate = {distance(ex, ey, x, y), id, id};
        insert(list, listed, candidate);
    }
    for (int index = 0; index < listed; ++index) {
        const unsigned int address = buildingAddress(list[index].unit);
        int ex = 0, ey = 0;
        buildingTile(address, ex, ey);
        if (!reaches(memo, fromArea, area(tileIndex(ex, ey)))) continue;
        building = list[index].unit;
        uid = at<unsigned int>(address + 0xD8);
        bx = ex;
        by = ey;
        return true;
    }
    return false;
}

// The building on a tile, else minus the tile.
int structureOf(int tile)
{
    const int building = tileBuilding(tile);
    return building ? building : -tile;
}

// The nearest wall or gatehouse tile, or tower, of the castle within
// WallSearch tiles of x, y that the group can stand next to, away from the
// other groups' targets; with a `structure` (structureOf) only its tiles. A
// wall target is its tile with UID 0, a tower its building.
bool nearestDefence(Reach& memo, const Claims& claims, int fromArea, int x, int y, int structure, int& target,
    unsigned int& uid, int& tx, int& ty)
{
    static const int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int best = -1;
    for (int cy = y - WallSearch < 0 ? 0 : y - WallSearch; cy <= y + WallSearch && cy < 400; ++cy)
        for (int cx = x - WallSearch < 0 ? 0 : x - WallSearch; cx <= x + WallSearch && cx < 400; ++cx) {
            const int tile = tileIndex(cx, cy);
            const bool wall = wallOf(tile, claims.castle, true);
            if (!wall && (!tile || !towerOf(tile, claims.castle))) continue;
            if (structure && structureOf(tile) != structure) continue;
            const int d = distance(cx, cy, x, y);
            if (best >= 0 && d >= best) continue;
            const int id = wall ? tile : tileBuilding(tile);
            const unsigned int key = wall ? 0 : at<unsigned int>(buildingAddress(id) + 0xD8);
            if (claimed(claims, id, key) || crowded(claims, cx, cy)) continue;
            for (int side = 0; side < 4; ++side) {
                if (!reaches(memo, fromArea, area(tileIndex(cx + sides[side][0], cy + sides[side][1])))) continue;
                best = d;
                target = id;
                uid = key;
                tx = cx;
                ty = cy;
                break;
            }
        }
    return best >= 0;
}

// A melee split group attacks a standing target of the split's castle.
bool splitAttacks(int player, const LordHuntState& state)
{
    int list[DetachedGroupsPerPlayer];
    const int count = meleeGroups(player, state, list);
    for (int index = 0; index < count; ++index) {
        const DetachedGroup& group = detachedGroups[player][list[index]];
        if (targetHolds(state.splitTo, group.target, group.targetUID)) return true;
    }
    return false;
}

// Either of the game's own keep tests, walking or climbing, finds the castle open.
bool keepOpen(int player, int castle)
{
    return keepWalkable(player, castle) || reinterpret_cast<KeepTest>(nativeBindings.keepBreachTest)(
        reinterpret_cast<void*>(nativeBindings.gameState), player, castle);
}

// A unit of the attack reaches the lord: a census candidate, a hunter or a
// breach troop. A lord on no path area counts as reached.
bool lordReached(int player, const LordHuntState& state, const Lord& lord, Reach& memo)
{
    if (!area(lord.tile)) return true;
    const LordHuntCensus& census = lordHuntCensus[player];
    for (int index = 0; index < census.candidateCount; ++index)
        if (reachesLord(memo, census.candidates[index] & 0xFFFF, lord) == Reached) return true;
    const int groups[2] = {state.huntGroup - 1, breachRecord(player)};
    int members[LordHuntCandidateCapacity];
    for (int which = 0; which < 2; ++which) {
        if (groups[which] < 0) continue;
        const int count = detachedGroupMembers(player, groups[which], members, LordHuntCandidateCapacity);
        for (int member = 0; member < count; ++member)
            if (reachesLord(memo, members[member], lord) == Reached) return true;
    }
    return false;
}

// The attack lord hunt follows against `castle`, with the lord alive and off
// a keep.
bool followedLord(int player, int castle, Lord& lord)
{
    if (player < 1 || player > 8) return false;
    const LordHuntState& state = lordHunts[player];
    const int ch = character(player);
    return ch && enabled(ch) && state.origin && (castle == state.origin || (state.host && castle == state.host))
        && liveLord(state.origin, lord) && !onKeep(lord, state.origin) && !onKeep(lord, castle);
}

// The first group of the native breach orders: the first live group in the
// order of their slots, without the backup slots 186 to 188 that they never
// send to the lord and the moat diggers of slot 17, who keep their job.
int firstAttackGroup(int player)
{
    static const int slots[15] = {192, 193, 194, 195, 196, 197, 198, 199, 190, 191, 12, 11, 189, 15, 16};
    const unsigned int address = playerAddress(player);
    for (int index = 0; index < 15; ++index) {
        const int tribe = at<short>(address + 0x310C + slots[index] * 2);
        if (tribe > 0 && tribe < TribeCapacity
            && at<unsigned int>(tribeAddress(tribe) + 0x34) == at<unsigned int>(address + 0x329C + slots[index] * 4)
            && liveMember(player, at<short>(tribeAddress(tribe) + 0x5A), tribe)) return tribe;
    }
    return 0;
}

// While the wall assault goes on because no unit of the attack reaches the
// lord (`shut`), the first group of the breach orders attacks the gate, tower
// or wall he stands on if it can stand next to it, in a record of its own; the
// native assault orders every other unit. The group follows him to another
// such target and returns once there is none.
void attackLordStructure(void* aic, int player, LordHuntState& state, const LordHuntCensus& census,
    const Lord& lord, int castle, bool shut, Reach& memo)
{
    const int structure = shut && lord.height > 0 ? structureOf(lord.tile) : 0;
    const Claims none = {castle, 0};
    int target = 0, x = 0, y = 0;
    unsigned int uid = 0;
    const int record = breachRecord(player);
    if (record >= 0) {
        DetachedGroup& group = detachedGroups[player][record];
        if (!group.target) return;
        const int lead = detachedGroupLeader(player, record);
        if (structure && lead && structureOf(tileIndex(group.x, group.y)) == structure
            && targetHolds(castle, group.target, group.targetUID)) return;
        if (structure && lead && nearestDefence(memo, none, unitArea(lead), lord.x, lord.y, structure, target, uid, x, y)) {
            order(group.tribe, uid ? OrderAttackBuilding : OrderAttackWall, target, uid);
            group.target = target;
            group.targetUID = uid;
            group.x = x;
            group.y = y;
            return;
        }
        int reference = record + 1;
        handBack(aic, player, state, reference);
        return;
    }
    const int tribe = structure ? firstAttackGroup(player) : 0;
    if (!tribe) return;
    const int leader = at<short>(tribeAddress(tribe) + 0x5A);
    if (!nearestDefence(memo, none, unitArea(leader), lord.x, lord.y, structure, target, uid, x, y)) return;
    const int index = openDetachedGroup(player, BreachDuty);
    if (index < 0) return;
    for (int candidate = 0; candidate < census.candidateCount; ++candidate) {
        const int unit = census.candidates[candidate] & 0xFFFF;
        if (census.candidates[candidate] >> 16 == MainArmySource && at<short>(unitAddress(unit) + 0x2D8) == tribe)
            moveUnitToDetachedGroup(player, index, unit);
    }
    DetachedGroup& group = detachedGroups[player][index];
    group.target = target;
    group.targetUID = uid;
    group.x = x;
    group.y = y;
    int reference = index + 1;
    if (detachedGroupSize(player, index) <= 0) {
        handBack(aic, player, state, reference);
        return;
    }
    order(group.tribe, uid ? OrderAttackBuilding : OrderAttackWall, target, uid);
    aggressive(group.tribe);
    diagnostic("player %d: the lord of player %d is out of reach on a building; the first attack group attacks it",
        player, state.origin);
}

// In attack state 6 with the setting on and a cycle with buildings, the units
// of the roles that cycle serves before a breach (main army, siege defence,
// vanguard and assassins) each take one step of the player's cycle, from its
// step, once per stay in state 6. The units whose step picks buildings
// move into one record and the native stop order ends their wall orders. At
// the next AI update and every ReorderTicks after (startTick), the native
// refresh of the wall assault's target lists and its assignment give the
// record's idle units buildings (kind 0x3F5), as the cycle does before a
// breach; the others keep the native orders to the lord. The record returns
// when state 6 ends, the setting or the cycle is off, or the target has no
// building left. Rams and siege towers keep the target lists the game built
// before the breach, as the game does in state 6; rebuilt after the breach,
// those lists can rate every remaining target unusable.
void splitBuildingShare(void* aic, int player, int ch, LordHuntState& state, const LordHuntCensus& census,
    int castle, int phase)
{
    const int length = attackWaveLength(player);
    const bool on = phase == 6 && length > CycleBuildingStep
        && setting(lordHuntBreachBuildings, ch, lordHuntBreachBuildingsFallback) == 1;
    if (!on) state.phase &= ~LordHuntBreachSplit;
    const int record = breachRecord(player);
    if (record >= 0) {
        DetachedGroup& group = detachedGroups[player][record];
        if (group.target) return;
        int reference = record + 1;
        const unsigned int tick = at<unsigned int>(nativeBindings.gameTick);
        if (!on || field(castle, 0x3684) <= 0 || detachedGroupSize(player, record) <= 0)
            handBack(aic, player, state, reference);
        else if (tick - group.startTick >= ReorderTicks) {
            static unsigned char engineLists[2][EngineListBytes];
            for (int list = 0; list < 2; ++list)
                std::memcpy(engineLists[list], reinterpret_cast<void*>(siegeEngineLists[list] + player * EngineListStride),
                    EngineListBytes);
            reinterpret_cast<KeepTest>(lordHuntCycle[1])(aic, player, 0);
            reinterpret_cast<PlayerAction>(lordHuntCycle[2])(aic, player);
            for (int list = 0; list < 2; ++list)
                std::memcpy(reinterpret_cast<void*>(siegeEngineLists[list] + player * EngineListStride), engineLists[list],
                    EngineListBytes);
            reinterpret_cast<Assign>(lordHuntCycle[0])(reinterpret_cast<void*>(nativeBindings.tribes), group.tribe,
                BuildingsKind);
            group.startTick = tick;
        }
        return;
    }
    if (!on || (state.phase & LordHuntBreachSplit)) return;
    int picks[LordHuntCandidateCapacity];
    int count = 0, cycled = 0, step = attackWaveSteps[player];
    for (int index = 0; index < census.candidateCount; ++index) {
        const int entry = census.candidates[index];
        const unsigned int address = unitAddress(entry & 0xFFFF);
        const int role = at<short>(address + 0x42A);
        const int tribe = at<short>(address + 0x2D8);
        if (entry >> 16 != MainArmySource || (role != 12 && role != 13 && role != 19 && role != 20)
            || tribe <= 0 || tribe >= TribeCapacity || slotOwner[tribe] != player) continue;
        // A step at or above the length starts the cycle again, as in attackWaveSearch.
        if (static_cast<unsigned int>(step) >= static_cast<unsigned int>(length)) step = 0;
        if (step >= CycleBuildingStep) picks[count++] = entry & 0xFFFF;
        ++step;
        ++cycled;
    }
    const int index = count ? openDetachedGroup(player, BreachDuty) : -1;
    if (count && index < 0) return;
    attackWaveSteps[player] = step;
    state.phase |= LordHuntBreachSplit;
    if (!count) return;
    for (int pick = 0; pick < count; ++pick) moveUnitToDetachedGroup(player, index, picks[pick]);
    int reference = index + 1;
    if (detachedGroupSize(player, index) <= 0) {
        handBack(aic, player, state, reference);
        return;
    }
    DetachedGroup& group = detachedGroups[player][index];
    order(group.tribe, OrderStop, 0, 0);
    aggressive(group.tribe);
    group.startTick = 0;
    diagnostic("player %d: %d of %d troops split off to the buildings of player %d", player, count, cycled, castle);
}

// The split troops have no siege plan. Until the game's keep tests find the
// castle open, the melee groups attack its walls, gatehouses and towers they
// can stand next to, each its own target at least Spread tiles from the
// others'. Then the first group keeps to them and the others attack buildings
// of the castle's native target list, each its own. A group with neither
// walks to the keep. Ranged troops walk with the first group. One group
// searches per update, with its own query budget; a group walking to the
// keep searches again after ReorderTicks.
void orderSplit(void* aic, int player, LordHuntState& state)
{
    if (!state.splitTo) return;
    int groups[DetachedGroupsPerPlayer];
    const int count = meleeGroups(player, state, groups);
    int kept = 0, size = 0;
    for (int index = 0; index < count; ++index) {
        const int members = detachedGroupSize(player, groups[index]);
        if (members > 0) {
            groups[kept++] = groups[index];
            size += members;
            continue;
        }
        int reference = groups[index] + 1;
        handBack(aic, player, state, reference);
    }
    state.splitGroup = kept ? groups[0] + 1 : 0;
    if (state.shooterGroup && detachedGroupSize(player, state.shooterGroup - 1) <= 0)
        handBack(aic, player, state, state.shooterGroup);
    if (!kept && !state.shooterGroup) {
        endSplit(aic, player, state);
        return;
    }
    if (state.shooterGroup) size += detachedGroupSize(player, state.shooterGroup - 1);
    // Troops that joined since the orders get them anew.
    if (state.splitSize && size > state.splitSize)
        for (int index = 0; index < kept; ++index) {
            detachedGroups[player][groups[index]].target = 0;
            detachedGroups[player][groups[index]].targetUID = 0;
        }
    state.splitSize = size;
    DetachedGroup* shooters = state.shooterGroup ? &detachedGroups[player][state.shooterGroup - 1] : 0;
    const int kx = field(state.splitTo, 0x98), ky = field(state.splitTo, 0x9C);
    if (!kept) {
        if (state.splitOrder == SplitMoves) return;
        moveGroup(shooters->tribe, kx, ky);
        shooters->x = kx;
        shooters->y = ky;
        aggressive(shooters->tribe);
        state.splitOrder = SplitMoves;
        return;
    }
    const unsigned int tick = at<unsigned int>(nativeBindings.gameTick);
    const bool due = state.splitOrder == NoSplitOrder || tick - state.splitSearchTick >= ReorderTicks;
    int serve = 0;
    while (serve < kept) {
        const DetachedGroup& group = detachedGroups[player][groups[serve]];
        const bool walking = group.target == state.splitTo && !group.targetUID;
        if (!targetHolds(state.splitTo, group.target, group.targetUID) && (due || !walking)) break;
        ++serve;
    }
    if (serve == kept) return;
    DetachedGroup& group = detachedGroups[player][groups[serve]];
    const int lead = detachedGroupLeader(player, groups[serve]);
    if (!lead) return;
    state.splitSearchTick = tick;
    Claims claims = {state.splitTo, 0};
    for (int index = 0; index < kept; ++index) {
        const DetachedGroup& other = detachedGroups[player][groups[index]];
        if (index != serve) claim(claims, other.target, other.targetUID, other.x, other.y);
    }
    Reach memo = {player, 0};
    const int lx = at<short>(unitAddress(lead) + 0xC4), ly = at<short>(unitAddress(lead) + 0xC6);
    const int fromArea = unitArea(lead);
    const bool defences = (serve == 0 && kept > 1) || !keepOpen(player, state.splitTo);
    int target = 0, tx = 0, ty = 0;
    unsigned int uid = 0;
    const bool found = defences
        ? nearestDefence(memo, claims, fromArea, lx, ly, 0, target, uid, tx, ty)
            || nearestBuilding(memo, claims, fromArea, lx, ly, target, uid, tx, ty)
        : nearestBuilding(memo, claims, fromArea, lx, ly, target, uid, tx, ty)
            || nearestDefence(memo, claims, fromArea, lx, ly, 0, target, uid, tx, ty);
    if (found) {
        order(group.tribe, uid ? OrderAttackBuilding : OrderAttackWall, target, uid);
        state.splitOrder = uid ? SplitAttacksBuilding : SplitAttacksWall;
    } else {
        state.splitOrder = SplitMoves;
        if (group.target == state.splitTo && !group.targetUID) return;
        target = state.splitTo;
        tx = kx;
        ty = ky;
        moveGroup(group.tribe, tx, ty);
    }
    group.target = target;
    group.targetUID = uid;
    group.x = tx;
    group.y = ty;
    aggressive(group.tribe);
    if (serve == 0 && shooters) {
        moveGroup(shooters->tribe, tx, ty);
        shooters->x = tx;
        shooters->y = ty;
        aggressive(shooters->tribe);
    }
}

void startHunt(void* aic, int player, int share, int wave, int source, LordHuntState& state,
    const LordHuntCensus& census, const Lord& lord, Reach& memo)
{
    Candidate list[LordHuntCandidateCapacity];
    int reachable = 0;
    // An ended hunt stays ended while a candidate reaches the lord.
    const bool over = (state.phase & LordHuntOver) != 0;
    for (int index = 0; index < census.candidateCount; ++index) {
        const int entry = census.candidates[index];
        if (entry >> 16 != source) continue;
        const int unit = entry & 0xFFFF;
        const unsigned int address = unitAddress(unit);
        const int tribe = at<short>(address + 0x2D8);
        if (source == MainArmySource ? tribe <= 0 || tribe >= TribeCapacity || slotOwner[tribe] != player
                : !inSplit(player, tribe)) continue;
        if (reachesLord(memo, unit, lord) != Reached) continue;
        if (over) return;
        const Candidate candidate = {huntRank(at<short>(address + 0x42A)),
            distance(at<short>(address + 0xC4), at<short>(address + 0xC6), lord.x, lord.y), unit};
        insert(list, reachable, candidate);
    }
    if (!reachable) {
        // No troop reaches him: the hunt pauses, and the next one starts at wave 1.
        state.phase &= ~LordHuntOver;
        return;
    }
    const int chosen = wave == 1 ? (reachable * share + 99) / 100 : reachable;
    const int index = openDetachedGroup(player, HuntDuty);
    if (index < 0) return;
    DetachedGroup& group = detachedGroups[player][index];
    group.target = lord.unit;
    group.targetUID = lord.uid;
    group.x = lord.x;
    group.y = lord.y;
    int moved = 0;
    for (int candidate = 0; candidate < chosen; ++candidate)
        if (moveUnitToDetachedGroup(player, index, list[candidate].unit)) ++moved;
    state.huntGroup = index + 1;
    if (!moved) {
        handBack(aic, player, state, state.huntGroup);
        return;
    }
    order(group.tribe, OrderAttackUnit, lord.unit, lord.uid);
    aggressive(group.tribe);
    diagnostic("player %d: wave %d, %d of %d troops that reach him hunt the lord of player %d", player, wave, moved,
        reachable, state.origin);
    state.huntWave = wave;
    state.huntSource = source;
    state.huntOrderTick = at<unsigned int>(nativeBindings.gameTick);
    state.huntClosedTick = 0;
    if (source == SplitTroopSource) state.splitOrder = NoSplitOrder;
}

void huntLord(void* aic, int player, int share, LordHuntState& state, const LordHuntCensus& census,
    const Lord& lord, Reach& memo)
{
    const int lordArea = area(lord.tile);
    const unsigned int tick = at<unsigned int>(nativeBindings.gameTick);
    int members[LordHuntCandidateCapacity];
    const int count = state.huntGroup
        ? detachedGroupMembers(player, state.huntGroup - 1, members, LordHuntCandidateCapacity) : 0;
    if (count) {
        // The hunters are checked like candidates.
        const int index = state.huntGroup - 1;
        int reach[LordHuntCandidateCapacity], reached = 0, leaving = 0;
        for (int member = 0; member < count; ++member) {
            reach[member] = reachesLord(memo, members[member], lord);
            reached += reach[member] == Reached;
        }
        for (int member = 0; member < count; ++member) leaving += leaves(reach[member], reached);
        if (leaving == count) {
            // Every hunter left for its unit type: he is out of their reach and
            // the hunt pauses.
            handBack(aic, player, state, state.huntGroup);
            state.huntWave = 0;
            state.huntClosedTick = 0;
            return;
        }
        // The leaving troops move into a group of their own, which stops and
        // returns; the others keep the hunt and its wave. With no record free
        // they leave at a later update, and until then the hunt gets no new
        // order.
        int spare = leaving ? openDetachedGroup(player, HuntDuty) : -1;
        for (int member = 0; member < count && spare >= 0; ++member)
            if (leaves(reach[member], reached) && moveUnitToDetachedGroup(player, spare, members[member])) --leaving;
        ++spare;
        handBack(aic, player, state, spare);
        if (!reached) {
            if (!state.huntClosedTick) state.huntClosedTick = tick ? tick : 1;
            if (tick - state.huntClosedTick >= ClosedTicks) {
                diagnostic("player %d: the hunters cannot reach the lord of player %d; they return", player,
                    state.origin);
                handBack(aic, player, state, state.huntGroup);
                state.huntWave = 0;
                state.huntClosedTick = 0;
            }
            return;
        }
        state.huntClosedTick = 0;
        const int leader = detachedGroupLeader(player, index);
        const unsigned int address = unitAddress(leader);
        if (leader && !leaving && tick - state.huntOrderTick >= ReorderTicks
            && (at<short>(address + 0x39C) != OrderAttackUnit || at<short>(address + 0x39E) != lord.unit)) {
            order(detachedGroups[player][index].tribe, OrderAttackUnit, lord.unit, lord.uid);
            state.huntOrderTick = tick;
        }
        return;
    }
    int source = state.splitTo && keepArea(state.splitTo) == lordArea ? SplitTroopSource : MainArmySource;
    if (state.huntWave) {
        // Every hunter is gone. Lost while the way to him was shut, the hunt
        // pauses; lost while they reached him, the rest of that army goes,
        // once, and after that wave the hunt ends.
        const int wave = state.huntWave;
        const bool shut = state.huntClosedTick != 0;
        source = state.huntSource;
        handBack(aic, player, state, state.huntGroup);
        state.huntWave = 0;
        state.huntClosedTick = 0;
        if (shut) return;
        if (wave >= 2) {
            diagnostic("player %d: the second wave of hunters is gone; the hunt ends", player);
            state.phase |= LordHuntOver;
            return;
        }
        startHunt(aic, player, share, 2, source, state, census, lord, memo);
        return;
    }
    startHunt(aic, player, share, 1, source, state, census, lord, memo);
}

} // namespace

void resetLordHuntCensus()
{
    std::memset(lordHuntCensus, 0, sizeof(lordHuntCensus));
    std::memset(lordHuntUnits, 0, sizeof(lordHuntUnits));
    std::memset(slotOwner, 0, sizeof(slotOwner));
    std::memset(markedCount, 0, sizeof(markedCount));
    std::memset(collecting, 0, sizeof(collecting));
    for (int player = 1; player <= 8; ++player) {
        // Runs right after the owner dropped the records of vanished tribes.
        LordHuntState& state = lordHunts[player];
        dropFreed(player, state.huntGroup, HuntDuty);
        dropFreed(player, state.splitGroup, SplitDuty);
        dropFreed(player, state.shooterGroup, SplitDuty);
        const int ch = character(player);
        const int phase = field(player, 0x2BA4);
        // A running attack record keeps its census while it unwinds switched-off settings.
        if (!ch || (!enabled(ch) && !state.origin) || phase < 1 || phase > 6) continue;
        collecting[player] = 1;
        markOwners(player);
    }
}

void countLordHuntUnit(int unit, int player, int type)
{
    if (type != LordType) ++lordHuntUnits[player];
    if (!collecting[player]) return;
    const unsigned int address = unitAddress(unit);
    const int role = at<short>(address + 0x42A);
    if (role < 10 || role > 20) return;
    LordHuntCensus& census = lordHuntCensus[player];
    if (!allyReliefAway(unit)) ++census.attackTroops;
    if (!huntRank(role) || leftAlone(type) || census.candidateCount == LordHuntCandidateCapacity) return;
    const int tribe = at<short>(address + 0x2D8);
    if (tribe <= 0 || tribe >= TribeCapacity) return;
    int source;
    if (slotOwner[tribe] == player) source = MainArmySource;
    else if (inSplit(player, tribe)) source = SplitTroopSource;
    else return;
    census.candidates[census.candidateCount++] = unit | (source << 16);
}

SiegeRetarget updateLordHunt(void* aic, int player)
{
    SiegeRetarget change = {0, 0};
    if (player < 1 || player > 8) return change;
    LordHuntState& state = lordHunts[player];
    if (state.returning) returnGroups(aic, player, state);
    // An ally order names the castle: no hunt and no retarget while it stands.
    if (allyOrder(player)) {
        if (state.origin) finish(aic, player, state);
        return change;
    }
    const int ch = character(player);
    const int phase = field(player, 0x2BA4);
    const int target = field(player, 0x2BD8);
    Lord lord = {0, 0, 0, 0, 0, 0};
    if (!state.origin) {
        // An attack on a human player is followed once the native plan exists.
        if (!ch || !enabled(ch) || phase < 2 || phase > 6 || !human(target) || !liveLord(target, lord)) return change;
        state.origin = target;
        state.originLordUID = static_cast<int>(lord.uid);
        breachNoted[player] = 0;
    }
    // The attack ended, its opponent changed, or the lord is gone.
    if (!ch || phase < 1 || phase > 6 || (target != state.origin && target != state.host)
        || !liveLord(state.origin, lord) || static_cast<int>(lord.uid) != state.originLordUID)
        return finish(aic, player, state);
    if (!combatCensusFresh(at<unsigned int>(nativeBindings.gameTick))) return change;
    // The owners follow the game's records here too: a census restored from a
    // save comes without them.
    clearOwners(player);
    markOwners(player);
    const LordHuntCensus& census = lordHuntCensus[player];
    if (state.host && target == state.origin) change.castle = state.host;
    Reach memo = {player, 0};
    if (setting(lordHuntRetarget, ch, lordHuntRetargetFallback) == 1)
        followLord(aic, player, ch, phase, state, census, lord, memo, change);
    else {
        // Switched off during the attack, e.g. before a reload.
        clearShelter(state);
        endSplit(aic, player, state);
        if (state.host && field(state.origin, 0x3684) > 0) siege(state, state.origin, phase, change);
    }
    // An attack on an emptied castle stays in native state 6, or in state 5
    // while lord hunt fails the open keep tests. With no building left there,
    // no hunters out, no split attacking a wall there and no eligible hunt
    // candidate that can reach the lord, the army sieges the castle he hides
    // in while retargeting is on; otherwise, or with no such castle, the
    // attack ends through the native cleanup.
    if (enabled(ch) && (phase == 6 || (phase == 5 && keepOpen(player, target))) && !change.phase && !state.host
        && target == state.origin && !state.huntGroup
        && field(state.origin, 0x3684) == 0 && !(state.splitTo == state.origin && splitAttacks(player, state))) {
        const int lordArea = area(lord.tile);
        bool reachable = !lordArea;
        for (int index = 0; index < census.candidateCount && !reachable; ++index)
            reachable = reachesLord(memo, census.candidates[index] & 0xFFFF, lord) == Reached;
        if (!reachable) {
            const int host = setting(lordHuntRetarget, ch, lordHuntRetargetFallback) == 1
                ? hidingHost(player, state.origin, lordArea) : 0;
            if (host) {
                endSplit(aic, player, state);
                state.phase |= LordHuntHidingDecided;
                siege(state, host, phase, change);
                diagnostic("player %d: the castle of player %d is empty; siege on player %d, where the lord hides",
                    player, state.origin, host);
            } else {
                change.phase = 8;
                diagnostic("player %d: the castle of player %d is empty and the lord is out of reach; the attack ends",
                    player, state.origin);
            }
        }
    }
    orderSplit(aic, player, state);
    // The hunt runs while the army marches or assaults (native attack states 3
    // to 6) and this decision keeps that state, and while the lord is off his
    // keep; otherwise the native attack orders stand. A keep, his own or
    // another castle's, pauses the hunt; when he leaves it, a new hunt starts
    // at wave 1.
    const int share = setting(lordHuntShare, ch, lordHuntShareFallback);
    const bool keep = share > 0 && onAnyKeep(lord);
    if (share > 0 && phase >= 3 && !change.phase && !keep)
        huntLord(aic, player, share, state, census, lord, memo);
    else {
        if (keep) state.phase &= ~LordHuntOver;
        handBack(aic, player, state, state.huntGroup);
        state.huntWave = 0;
    }
    // The breach troops act in attack states 5 and 6 of this castle only.
    const int breachPhase = enabled(ch) && !change.phase ? phase : 0;
    const bool shut = breachPhase == 5 && !onKeep(lord, state.origin) && !onKeep(lord, target)
        && keepOpen(player, target) && !lordReached(player, state, lord, memo);
    attackLordStructure(aic, player, state, census, lord, target, shut, memo);
    splitBuildingShare(aic, player, ch, state, census, target, breachPhase);
    return change;
}

int __cdecl attackWaveLength(int player)
{
    const int ch = character(player);
    if (!ch) return 0;
    return attackBuildingParts[ch] ? CycleBuildingStep + attackBuildingParts[ch] - 1 : attackWaveFallback;
}

int __fastcall attackWaveSearch(void* troops, void*, int unit)
{
    typedef int (__thiscall *Search)(void*, int);
    const int tribe = at<short>(unitAddress(unit) + 0x2D8);
    const int player = tribe > 0 && tribe < TribeCapacity ? at<int>(tribeAddress(tribe) + 0x2C) : 0;
    const int length = attackWaveLength(player);
    int search = 0;
    if (length) {
        int& step = attackWaveSteps[player];
        if (static_cast<unsigned int>(step) >= static_cast<unsigned int>(length)) step = 0;
        search = step < CycleTowerStep ? 0 : step < CycleBuildingStep ? 1 : 2;
        step = step + 1 < length ? step + 1 : 0;
    }
    // A unit whose tower or building search finds nothing takes the native wall search.
    const int found = reinterpret_cast<Search>(attackWaveSearches[search])(troops, unit);
    return found || !search ? found : reinterpret_cast<Search>(attackWaveSearches[0])(troops, unit);
}

int __cdecl lordHuntBreachOpen(int player)
{
    Lord lord;
    const int castle = player >= 1 && player <= 8 ? field(player, 0x2BD8) : 0;
    if (!followedLord(player, castle, lord) || !keepOpen(player, castle)) return 0;
    Reach memo = {player, 0};
    return lordReached(player, lordHunts[player], lord, memo) ? 1 : 0;
}

int __cdecl lordHuntKeepShut(int player, int castle)
{
    Lord lord;
    if (!followedLord(player, castle, lord)) return 0;
    Reach memo = {player, 0};
    const int shut = lordReached(player, lordHunts[player], lord, memo) ? 0 : 1;
    if (shut && breachNoted[player] != castle)
        diagnostic("player %d: the lord of player %d is out of reach in the castle of player %d; the wall assault goes on",
            player, lordHunts[player].origin, castle);
    breachNoted[player] = shut ? castle : 0;
    return shut;
}

int __cdecl lordHuntKeepsPlace(int player)
{
    if (player < 1 || player > 8 || !(lordHunts[player].phase & LordHuntKeepsPlace)) return 0;
    lordHunts[player].phase = (lordHunts[player].phase & ~LordHuntKeepsPlace) | LordHuntSkipsWait;
    return 1;
}

int __cdecl lordHuntSkipsWait(int player)
{
    if (player < 1 || player > 8 || !(lordHunts[player].phase & LordHuntSkipsWait)) return 0;
    lordHunts[player].phase &= ~LordHuntSkipsWait;
    return 1;
}

int lordHuntSiegeCastle(int player, int opponent)
{
    if (player < 1 || player > 8) return opponent;
    const LordHuntState& state = lordHunts[player];
    const int ch = character(player);
    // With retargeting off the siege stays on the host only while the lord's own castle is empty.
    return state.host && ch
        && (setting(lordHuntRetarget, ch, lordHuntRetargetFallback) == 1 || field(state.origin, 0x3684) == 0)
        && (opponent == state.origin || opponent == state.host) ? state.host : opponent;
}

} // namespace SHC141
} // namespace AicTactics
