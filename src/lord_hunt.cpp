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
int lordHuntSwitch[17];
int lordHuntShare[17];
int lordHuntSplit[17];
int lordHuntRetargetFallback = 1;
int lordHuntSiegeFallback = 0;
int lordHuntSwitchFallback = 80;
int lordHuntShareFallback = 50;
int lordHuntSplitFallback = 50;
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
const unsigned int ClosedTicks = 200;  // the way to the lord shut this long ends a hunt
const unsigned int ReorderTicks = 80;  // hunters off the lord get the order again
const int WallSearch = 30;             // tiles around the split troops searched for walls
const int ReturnBudget = 32;           // members moved between groups per AI update
const int ReachQueries = 8;            // area pairs tested per AI update
const unsigned int UpdateTicks = 200;  // one native attack update per AI in this many ticks
const int TargetableLimit = 100;       // the native targetable building list
// The returning mask holds one bit per detached record; this bit asks for the
// native return order once the groups of a finished attack are back.
const int ReturnAfterAttack = 0x100;

template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
typedef int (__thiscall *AreaRoute)(void*, int, int, int, int);
typedef void (__thiscall *Relay)(void*, int, int, int, unsigned int, int);
typedef void (__thiscall *PlayerAction)(void*, int);
typedef int (__thiscall *KeepTest)(void*, int, int);

// Census scratch, rebuilt at every census reset.
short slotOwner[TribeCapacity];
// The tribes markOwners last marked per player.
short markedTribes[9][200];
int markedCount[9];
int collecting[9];
int splitTribes[9][2];
// Diagnostics only: the target of the last reported breach fallback per AI,
// cleared when an attack record starts.
int breachNoted[9];
// Members the current AI update may still move between groups.
int transfers;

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

int unitArea(int unit) { return area(at<int>(unitAddress(unit) + 0xD4)); }

struct Reach {
    int player;
    int count;
    bool skipped;                    // a pair was left untested for the budget
    int from[ReachQueries];
    int to[ReachQueries];
    int result[ReachQueries];        // 1: a walking route, 2: a route with climbing links
};

enum { Incapable = -2, Untested = -1, Unreached = 0, Reached = 1 };

// The game's own area test, without (mode 0) and with (mode 2) climbing
// links: the two queries the AI uses to call a castle breached. `climbing`
// accepts either route, otherwise only the walking route. Pairs beyond the
// per-update budget are Untested.
int route(Reach& memo, int from, int to, bool climbing)
{
    if (!from || !to) return Unreached;
    if (from == to) return Reached;
    int index = 0;
    while (index < memo.count && (memo.from[index] != from || memo.to[index] != to)) ++index;
    if (index == memo.count) {
        if (memo.count == ReachQueries) {
            memo.skipped = true;
            return Untested;
        }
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

// The troop a sweep over `count` troops tests first, one further at each
// native attack update: within `count` updates every troop is tested.
int sweepStart(int count)
{
    return count > 0
        ? static_cast<int>(at<unsigned int>(nativeBindings.gameTick) / UpdateTicks % static_cast<unsigned int>(count)) : 0;
}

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

void endSplit(void* aic, int player, LordHuntState& state)
{
    handBack(aic, player, state, state.splitGroup);
    handBack(aic, player, state, state.shooterGroup);
    state.splitTo = 0;
    state.splitOrder = NoSplitOrder;
    state.splitSize = 0;
}

// The attack goes back to the lord's own castle: a new plan while the army
// is strong enough, else the native cleanup.
void turnBack(int ch, int phase, LordHuntState& state, const LordHuntCensus& census, SiegeRetarget& change)
{
    state.host = 0;
    change.castle = state.origin;
    const __int64 required = static_cast<__int64>(state.peak) * setting(lordHuntSwitch, ch, lordHuntSwitchFallback);
    change.phase = phase < 3 || static_cast<__int64>(census.attackTroops) * 100 >= required ? 1 : 8;
}

// The owner frees records whose tribe is gone and reuses them for any duty,
// so a reference holds only while its record keeps the duty it was opened for.
void dropFreed(int player, int& reference, int duty)
{
    if (reference > 0 && detachedGroups[player][reference - 1].duty != duty) reference = 0;
}

void returnGroups(void* aic, int player, LordHuntState& state)
{
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        if (!(state.returning & (1 << index))) continue;
        const DetachedGroup& group = detachedGroups[player][index];
        if ((group.duty != HuntDuty && group.duty != SplitDuty) || !group.returning) {
            state.returning &= ~(1 << index);
            continue;
        }
        if (transfers <= 0) continue;
        const int size = detachedGroupSize(player, index);
        const int left = returnDetachedGroup(aic, player, index, transfers);
        transfers -= size > left ? size - left : 0;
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
    const int groups = state.huntGroup | state.splitGroup | state.shooterGroup;
    handBack(aic, player, state, state.huntGroup);
    handBack(aic, player, state, state.splitGroup);
    handBack(aic, player, state, state.shooterGroup);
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
    int melee = -1, shooters = -1;
    for (int index = 0; index < chosen; ++index) {
        const int unit = list[index].unit;
        const unsigned int address = unitAddress(unit);
        int& group = ranged(at<short>(address + 0x8E)) ? shooters : melee;
        if (group < 0) group = openDetachedGroup(player, SplitDuty);
        if (group < 0) continue;
        if (moveUnitToDetachedGroup(player, group, unit)) {
            DetachedGroup& record = detachedGroups[player][group];
            record.target = castle;
            record.x = kx;
            record.y = ky;
        }
    }
    state.splitGroup = melee >= 0 ? melee + 1 : 0;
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

// `launch`: this is the first counted census of an attack followed from its
// launch, which is judged as before the march. After the attack left a hiding
// castle, the lord must hide for ClosedTicks before it turns again.
void checkHiding(int player, int ch, int phase, bool launch, LordHuntState& state, const LordHuntCensus& census,
    const Lord& lord, Reach& memo, SiegeRetarget& change)
{
    // The native update starts an attack in state 0 and plans it to state 2 in
    // one call, so the census before that call holds no attack troops.
    if (!census.attackTroops) {
        clearShelter(state);
        return;
    }
    // Cleared by every return until the lord is found hiding.
    const unsigned int since = state.shelterTick;
    const int pending = state.shelterHost;
    clearShelter(state);
    const int origin = state.origin;
    const int lordArea = area(lord.tile);
    if (!lordArea || keepArea(origin) == lordArea) return;
    const int host = hidingHost(player, origin, lordArea);
    if (!host) return;
    // Not hidden while any main army troop can reach him: that is the hunt's
    // job. Troops left untested for the query budget leave it undecided.
    bool untested = false;
    const int start = sweepStart(census.candidateCount);
    for (int step = 0; step < census.candidateCount; ++step) {
        const int entry = census.candidates[(start + step) % census.candidateCount];
        if (entry >> 16 != MainArmySource) continue;
        const int reach = reachesLord(memo, entry & 0xFFFF, lord);
        if (reach == Reached) return;
        untested = untested || reach == Untested;
    }
    state.shelterTick = since;
    state.shelterHost = pending;
    if (untested) return;
    if ((state.phase & LordHuntSwitchedBack) && !held(state, host)) return;
    const __int64 required = static_cast<__int64>(state.peak) * setting(lordHuntSwitch, ch, lordHuntSwitchFallback);
    if (phase >= 3 && !launch && static_cast<__int64>(census.attackTroops) * 100 < required) return;
    // His own castle still holds people and buildings: part of the army attacks it.
    const int share = lordHuntUnits[origin] > 0 && field(origin, 0x3684) > 0
        ? setting(lordHuntSplit, ch, lordHuntSplitFallback) : 0;
    int splitTo = host;
    if (setting(lordHuntSiege, ch, lordHuntSiegeFallback) == 0 || share == 0) {
        state.host = host;
        change.castle = host;
        change.phase = 1;
        splitTo = origin;
    }
    state.phase |= LordHuntHidingDecided;
    clearShelter(state);
    if (share > 0) openSplit(player, state, census, splitTo, share);
    diagnostic("player %d: the lord of player %d hides in the castle of player %d; siege on player %d, "
        "%d%% of the main army to player %d", player, origin, host, state.host ? host : origin, share, splitTo);
}

// The lord stayed out of the castle the attack turned to for ClosedTicks:
// the split troops rejoin the army, the attack goes back to his own castle
// and his hiding is checked again.
void checkShelter(void* aic, int player, int ch, int phase, LordHuntState& state,
    const LordHuntCensus& census, const Lord& lord, SiegeRetarget& change)
{
    const int hiding = state.host ? state.host : state.splitTo != state.origin ? state.splitTo : 0;
    const int lordArea = area(lord.tile);
    if (!hiding || !lordArea || lordArea == keepArea(hiding)) {
        clearShelter(state);
        return;
    }
    if (!held(state, hiding)) return;
    clearShelter(state);
    state.phase = (state.phase & ~LordHuntHidingDecided) | LordHuntSwitchedBack;
    diagnostic("player %d: the lord of player %d left the castle of player %d; the split troops rejoin%s",
        player, state.origin, hiding, state.host ? " and the siege returns to his castle" : "");
    endSplit(aic, player, state);
    if (state.host) turnBack(ch, phase, state, census, change);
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

bool nearestBuilding(Reach& memo, int castle, int fromArea, int x, int y, int& building, unsigned int& uid,
    int& bx, int& by)
{
    int count = field(castle, 0x3684);
    if (count > TargetableLimit) count = TargetableLimit;
    Candidate list[TargetableLimit];
    int listed = 0;
    for (int index = 0; index < count; ++index) {
        const int id = at<short>(playerAddress(castle) + 0x35BC + index * 2);
        if (id <= 0 || id >= static_cast<int>(nativeBindings.buildingCapacity)) continue;
        const unsigned int address = buildingAddress(id);
        if (at<short>(address + 0xD0) == 0 || at<short>(address + 0xD6) != castle) continue;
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
        const int reach = route(memo, fromArea, area(tileIndex(ex, ey)), true);
        // A nearer building not yet tested holds the order back.
        if (reach == Untested) return false;
        if (reach != Reached) continue;
        building = list[index].unit;
        uid = at<unsigned int>(address + 0xD8);
        bx = ex;
        by = ey;
        return true;
    }
    return false;
}

bool nearestWall(Reach& memo, int castle, int fromArea, int x, int y, int& wall, int& wx, int& wy)
{
    static const int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int best = -1;
    for (int ty = y - WallSearch < 0 ? 0 : y - WallSearch; ty <= y + WallSearch && ty < 400; ++ty)
        for (int tx = x - WallSearch < 0 ? 0 : x - WallSearch; tx <= x + WallSearch && tx < 400; ++tx) {
            const int tile = tileIndex(tx, ty);
            if (!wallOf(tile, castle, true)) continue;
            const int d = distance(tx, ty, x, y);
            if (best >= 0 && d >= best) continue;
            for (int side = 0; side < 4; ++side) {
                if (!reaches(memo, fromArea, area(tileIndex(tx + sides[side][0], ty + sides[side][1])))) continue;
                best = d;
                wall = tile;
                wx = tx;
                wy = ty;
                break;
            }
        }
    return best >= 0;
}

bool splitTargetHolds(int player, const LordHuntState& state)
{
    if (!state.splitGroup) return false;
    const DetachedGroup& group = detachedGroups[player][state.splitGroup - 1];
    if (state.splitOrder == SplitAttacksBuilding) {
        if (group.target <= 0 || group.target >= static_cast<int>(nativeBindings.buildingCapacity)) return false;
        const unsigned int address = buildingAddress(group.target);
        return at<short>(address + 0xD0) != 0 && at<unsigned int>(address + 0xD8) == group.targetUID
            && at<short>(address + 0xD6) == state.splitTo;
    }
    return state.splitOrder == SplitAttacksWall && wallOf(group.target, state.splitTo, false);
}

// The split troops have no siege plan: the melee troops attack the nearest
// building of that castle they can walk to, then the next, else the nearest
// wall they can stand next to, else they walk to the keep. Ranged troops
// walk with them.
void orderSplit(void* aic, int player, LordHuntState& state, Reach& memo)
{
    if (!state.splitTo) return;
    if (state.splitGroup && detachedGroupSize(player, state.splitGroup - 1) <= 0)
        handBack(aic, player, state, state.splitGroup);
    if (state.shooterGroup && detachedGroupSize(player, state.shooterGroup - 1) <= 0)
        handBack(aic, player, state, state.shooterGroup);
    if (!state.splitGroup && !state.shooterGroup) {
        endSplit(aic, player, state);
        return;
    }
    const int size = (state.splitGroup ? detachedGroupSize(player, state.splitGroup - 1) : 0)
        + (state.shooterGroup ? detachedGroupSize(player, state.shooterGroup - 1) : 0);
    if (state.splitSize && size > state.splitSize) state.splitOrder = NoSplitOrder;
    state.splitSize = size;
    if (splitTargetHolds(player, state)) return;
    const unsigned int tick = at<unsigned int>(nativeBindings.gameTick);
    if (state.splitOrder == SplitMoves && tick - state.splitSearchTick < ReorderTicks) return;
    const int lead = detachedGroupLeader(player, (state.splitGroup ? state.splitGroup : state.shooterGroup) - 1);
    if (!lead) return;
    memo.skipped = false;
    const int lx = at<short>(unitAddress(lead) + 0xC4), ly = at<short>(unitAddress(lead) + 0xC6);
    const int fromArea = unitArea(lead);
    DetachedGroup* melee = state.splitGroup ? &detachedGroups[player][state.splitGroup - 1] : 0;
    DetachedGroup* shooters = state.shooterGroup ? &detachedGroups[player][state.shooterGroup - 1] : 0;
    int x = 0, y = 0;
    bool ordered = false;
    if (melee) {
        int target = 0, tx = 0, ty = 0;
        unsigned int uid = 0;
        if (nearestBuilding(memo, state.splitTo, fromArea, lx, ly, target, uid, tx, ty)) {
            order(melee->tribe, OrderAttackBuilding, target, uid);
            state.splitOrder = SplitAttacksBuilding;
            ordered = true;
        } else if (!memo.skipped && nearestWall(memo, state.splitTo, fromArea, lx, ly, target, tx, ty)
            && !memo.skipped) {
            // A wall is ordered only once every nearer target is tested.
            order(melee->tribe, OrderAttackWall, target, 0);
            state.splitOrder = SplitAttacksWall;
            ordered = true;
        }
        if (ordered) {
            melee->target = target;
            melee->targetUID = uid;
            melee->x = x = tx;
            melee->y = y = ty;
        }
    }
    if (!ordered) {
        // A search that ran out of queries goes on at the next decision.
        if (memo.skipped) return;
        state.splitSearchTick = tick;
        if (state.splitOrder == SplitMoves) return;
        x = field(state.splitTo, 0x98);
        y = field(state.splitTo, 0x9C);
        if (melee) {
            moveGroup(melee->tribe, x, y);
            melee->target = state.splitTo;
            melee->targetUID = 0;
            melee->x = x;
            melee->y = y;
        }
        state.splitOrder = SplitMoves;
    }
    if (melee) aggressive(melee->tribe);
    if (shooters) {
        moveGroup(shooters->tribe, x, y);
        shooters->x = x;
        shooters->y = y;
        aggressive(shooters->tribe);
    }
}

void startHunt(void* aic, int player, int share, int wave, int source, LordHuntState& state,
    const LordHuntCensus& census, const Lord& lord, Reach& memo)
{
    Candidate list[LordHuntCandidateCapacity];
    int reachable = 0;
    const int splitTribe = state.splitGroup ? detachedGroups[player][state.splitGroup - 1].tribe : -1;
    const int shooterTribe = state.shooterGroup ? detachedGroups[player][state.shooterGroup - 1].tribe : -1;
    const int start = sweepStart(census.candidateCount);
    for (int step = 0; step < census.candidateCount; ++step) {
        const int entry = census.candidates[(start + step) % census.candidateCount];
        if (entry >> 16 != source) continue;
        const int unit = entry & 0xFFFF;
        const unsigned int address = unitAddress(unit);
        const int tribe = at<short>(address + 0x2D8);
        if (source == MainArmySource ? tribe <= 0 || tribe >= TribeCapacity || slotOwner[tribe] != player
                : tribe != splitTribe && tribe != shooterTribe) continue;
        if (reachesLord(memo, unit, lord) != Reached) continue;
        const Candidate candidate = {huntRank(at<short>(address + 0x42A)),
            distance(at<short>(address + 0xC4), at<short>(address + 0xC6), lord.x, lord.y), unit};
        insert(list, reachable, candidate);
    }
    // The share is of the troops tested in this update that reach him.
    if (!reachable) return;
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
        // The hunters are checked like candidates; hunters not tested in this
        // update keep hunting.
        const int index = state.huntGroup - 1;
        int reach[LordHuntCandidateCapacity], reached = 0, untested = 0, leaving = 0;
        const int start = sweepStart(count);
        for (int step = 0; step < count; ++step) {
            const int member = (start + step) % count;
            reach[member] = reachesLord(memo, members[member], lord);
            reached += reach[member] == Reached;
            untested += reach[member] == Untested;
        }
        for (int member = 0; member < count; ++member) leaving += leaves(reach[member], reached);
        if (leaving == count) {
            // Every hunter left for its unit type: the wave ends without its
            // escalation.
            handBack(aic, player, state, state.huntGroup);
            if (state.huntWave >= 2) state.phase |= LordHuntOver;
            state.huntWave = 0;
            state.huntClosedTick = 0;
            return;
        }
        // The leaving troops move into a group of their own within the update's
        // transfer budget; it stops and returns. The others keep the hunt and
        // its wave. Troops left for the budget or for a free record leave at a
        // later update, and until then the hunt gets no new order.
        int spare = leaving && transfers > 0 ? openDetachedGroup(player, HuntDuty) : -1;
        for (int member = 0; member < count && spare >= 0 && transfers > 0; ++member)
            if (leaves(reach[member], reached) && moveUnitToDetachedGroup(player, spare, members[member])) {
                --leaving;
                --transfers;
            }
        ++spare;
        handBack(aic, player, state, spare);
        if (!reached) {
            // The 200 ticks count only while every hunter is tested.
            if (untested) {
                state.huntClosedTick = 0;
                return;
            }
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
        // Every hunter is gone: the rest of that army goes, once.
        const int wave = state.huntWave;
        source = state.huntSource;
        handBack(aic, player, state, state.huntGroup);
        if (wave >= 2) {
            diagnostic("player %d: the second wave of hunters is gone; the hunt ends", player);
            state.phase |= LordHuntOver;
            return;
        }
        startHunt(aic, player, share, 2, source, state, census, lord, memo);
        return;
    }
    if (!(state.phase & LordHuntOver)) startHunt(aic, player, share, 1, source, state, census, lord, memo);
}
} // namespace

void resetLordHuntCensus()
{
    std::memset(lordHuntCensus, 0, sizeof(lordHuntCensus));
    std::memset(lordHuntUnits, 0, sizeof(lordHuntUnits));
    std::memset(slotOwner, 0, sizeof(slotOwner));
    std::memset(markedCount, 0, sizeof(markedCount));
    std::memset(collecting, 0, sizeof(collecting));
    std::memset(splitTribes, 0, sizeof(splitTribes));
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
        if (state.splitGroup) splitTribes[player][0] = detachedGroups[player][state.splitGroup - 1].tribe;
        if (state.shooterGroup) splitTribes[player][1] = detachedGroups[player][state.shooterGroup - 1].tribe;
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
    else if (tribe == splitTribes[player][0] || tribe == splitTribes[player][1]) source = SplitTroopSource;
    else return;
    census.candidates[census.candidateCount++] = unit | (source << 16);
}

SiegeRetarget updateLordHunt(void* aic, int player)
{
    SiegeRetarget change = {0, 0};
    if (player < 1 || player > 8) return change;
    LordHuntState& state = lordHunts[player];
    transfers = ReturnBudget;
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
        if (phase == 2) state.phase |= LordHuntLaunched;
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
    const int force = at<int>(nativeBindings.aicRecords + (ch - 1) * 676 + 0x1F4);
    if (census.attackTroops > state.peak) state.peak = census.attackTroops;
    if (force > state.peak) state.peak = force;
    const bool launch = census.attackTroops && (state.phase & LordHuntLaunched);
    if (census.attackTroops) state.phase &= ~LordHuntLaunched;
    if (state.host && target == state.origin) change.castle = state.host;
    Reach memo;
    memo.player = player;
    memo.count = 0;
    memo.skipped = false;
    if (setting(lordHuntRetarget, ch, lordHuntRetargetFallback) == 1) {
        if (!(state.phase & LordHuntHidingDecided)) checkHiding(player, ch, phase, launch, state, census, lord, memo, change);
        else checkShelter(aic, player, ch, phase, state, census, lord, change);
    } else {
        // Switched off during the attack, e.g. before a reload.
        clearShelter(state);
        endSplit(aic, player, state);
        if (state.host && field(state.origin, 0x3684) > 0) turnBack(ch, phase, state, census, change);
    }
    // Native state 6 holds an attack on an emptied castle while its keep is
    // open. With no building left there, no hunters out, no split attacking a
    // wall there and no eligible hunt candidate that can reach the lord, the
    // army sieges the castle he hides in; with no such
    // castle the attack ends through the native cleanup.
    if (phase == 6 && !change.phase && !state.host && target == state.origin && !state.huntGroup
        && field(state.origin, 0x3684) == 0 && !(state.splitTo == state.origin && splitTargetHolds(player, state))) {
        const int lordArea = area(lord.tile);
        bool reachable = !lordArea;
        const int start = sweepStart(census.candidateCount);
        for (int step = 0; step < census.candidateCount && !reachable; ++step)
            reachable = reachesLord(memo, census.candidates[(start + step) % census.candidateCount] & 0xFFFF, lord)
                == Reached;
        if (!reachable && !memo.skipped) {
            const int host = hidingHost(player, state.origin, lordArea);
            if (host) {
                endSplit(aic, player, state);
                state.host = host;
                state.phase |= LordHuntHidingDecided;
                change.castle = host;
                change.phase = 1;
                diagnostic("player %d: the castle of player %d is empty; siege on player %d, where the lord hides",
                    player, state.origin, host);
            } else {
                change.phase = 8;
                diagnostic("player %d: the castle of player %d is empty and the lord is out of reach; the attack ends",
                    player, state.origin);
            }
        }
    }
    orderSplit(aic, player, state, memo);
    // The hunt runs while the army marches or assaults (native attack states 3
    // to 6) and this decision keeps that state, and while the lord is off his
    // keep; otherwise the native attack orders stand. His keep ends the hunt
    // of this attack.
    const int share = setting(lordHuntShare, ch, lordHuntShareFallback);
    const bool keep = share > 0 && onKeep(lord, state.origin);
    if (share > 0 && phase >= 3 && !change.phase && !keep)
        huntLord(aic, player, share, state, census, lord, memo);
    else {
        if (keep && (state.huntGroup || state.huntWave)) state.phase |= LordHuntOver;
        handBack(aic, player, state, state.huntGroup);
        state.huntWave = 0;
    }
    return change;
}

int __cdecl lordHuntBreachOpen(int player)
{
    if (player < 1 || player > 8) return 0;
    const LordHuntState& state = lordHunts[player];
    const int ch = character(player), target = field(player, 0x2BD8);
    // Only the attacks lord hunt follows: on a human player, or on the
    // shelter it turned to.
    int open = 0;
    if (ch && enabled(ch) && state.origin && (target == state.origin || (state.host && target == state.host))) {
        // The native state 6 keeps the attack while either test passes.
        void* game = reinterpret_cast<void*>(nativeBindings.gameState);
        open = reinterpret_cast<KeepTest>(nativeBindings.keepWalkTest)(game, player, target)
            || reinterpret_cast<KeepTest>(nativeBindings.keepBreachTest)(game, player, target) ? 1 : 0;
    }
    if (open && breachNoted[player] != target)
        diagnostic("player %d: the lord of player %d is out of reach; the attack groups take the castle of player %d",
            player, state.origin, target);
    breachNoted[player] = open ? target : 0;
    return open;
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
