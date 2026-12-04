#include "aic_tactics/raids.hpp"
#include "aic_tactics/allies.hpp"
#include "aic_tactics/groups.hpp"
#include "aic_tactics/runtime.hpp"
#include "aic_tactics/random.hpp"
#include "aic_tactics/shc141_groups.hpp"
#include <cstring>

namespace AicTactics {
namespace SHC141 {

RaidState raidStates[9];
RaidGroupCensus raidGroupCensus[9][4];
int raidUnitPower[9][1024];
int raidStaticDefenses[9][1024];
unsigned int raidBuildingCensusTick;
int raidBuildingCensusValid;
int raidCountActive;

namespace {
const unsigned int PlayerStride = 0x39F4;
// Whether the building census counts static defenses for raid policies.
bool countingDefenses;
const unsigned int& Tribes = nativeBindings.tribes;
const unsigned int& Buildings = nativeBindings.buildings;
const unsigned int& Units = nativeBindings.unitRecords;
template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
int& field(int player, unsigned int address) { return at<int>(address + player * PlayerStride); }
int raidMaximum(void* aic, int player)
{
    typedef int (__thiscall *Maximum)(void*, int, int);
    return reinterpret_cast<Maximum>(nativeBindings.raidMaximum)(aic,
        field(player, (nativeBindings.players + 0x2300)) - 1, player);
}
bool collecting;
// Split raid groups registered for the native unit census as
// player * 4 + group + 1, and the records registered.
int groupIndex[1250];
unsigned int groupUID[1250];
int registered[36];
int registeredCount;
// Raiders of each player's split groups counted in this census.
int shareCount[9];
typedef void (__thiscall *TwoAction)(void*, int, int);
typedef int (__thiscall *TwoQuery)(void*, int, int);
typedef int (__thiscall *Activity)(void*, int, int, int);
// Raid slots (bits 0 to 5) released to the split groups in this raid update.
unsigned int releasedSlots[9];
// The admission of one raid update, planned at its first release request.
struct Admission {
    bool planned;
    bool open;         // a wave is at home and a chosen group can take raiders
    int maximum;       // the native raid maximum
    int budget;        // raiders the split groups can still take within it
    unsigned int chosen; // bits 0 to 3: the groups that take this wave's raiders
    int order[4];      // the groups in choice order
    int orders;
    bool live[4];      // the split group's target still stands
    bool survivor[4];  // the split group had members when the plan was made
    int capacity[4];   // size the group is filled to
};
Admission admissions[9];

// The raid policy of an AI whose raid policy acts: every raid hook is
// installed and the policy is not Native.
const RaidConfiguration* configuration(int player)
{
    if (!raidCountActive || player < 1 || player > 8) return 0;
    const int character = field(player, (nativeBindings.players + 0x2300));
    if (character < 2 || character > 17) return 0;
    const RaidConfiguration& config = configurations[character - 1].raids;
    return config.policy == NativeRaids ? 0 : &config;
}

bool hostile(int player, int other)
{
    return other >= 1 && other <= 8 && player != other
        && at<int>(nativeBindings.teams + player * 4) != at<int>(nativeBindings.teams + other * 4);
}

bool validGroup(const ReserveGroup& group, int player)
{
    return group.id > 0 && group.id < 1250
        && at<unsigned int>(Tribes + group.id * nativeBindings.tribeStride + 0x34) == group.uid
        && at<int>(Tribes + group.id * nativeBindings.tribeStride + 0x2C) == player
        && at<short>(Tribes + group.id * nativeBindings.tribeStride + 0x40) == 2;
}

int size(const ReserveGroup& group, int player)
{
    return validGroup(group, player) ? at<short>(Tribes + group.id * nativeBindings.tribeStride + 0x5C) : 0;
}

// One of the player's six native raid group slots (AI group slots 180 to 185).
ReserveGroup raidSlot(int player, int slot)
{
    ReserveGroup group;
    group.id = at<short>((nativeBindings.players + 0x310C) + player * PlayerStride + (180 + slot) * 2);
    group.uid = at<unsigned int>((nativeBindings.players + 0x329C) + player * PlayerStride + (180 + slot) * 4);
    return group;
}

// Members of the player's raid slot groups.
int slotMembers(int player)
{
    int members = 0;
    for (int slot = 0; slot < 6; ++slot) members += size(raidSlot(player, slot), player);
    return members;
}

// Members of the player's split raid groups.
int splitMembers(int player)
{
    int members = 0;
    for (int index = 0; index < 4; ++index) members += size(raidStates[player].groups[index].tribe, player);
    return members;
}

// Whether the native raid census counts the unit: an occupied unit record with
// its census flag (+0x2A4) and role 2, other than a lord or type 30.
bool censusRaider(unsigned int unit)
{
    const int type = at<short>(unit + 0x8E);
    return at<short>(unit + 0x8C) != 0 && at<short>(unit + 0x2A4) != 0
        && at<short>(unit + 0x42A) == 2 && type != 30 && type != 55;
}

// Gatehouses, gates and towers.
bool elevating(int type)
{
    return (type >= 45 && type <= 48) || type == 60 || type == 61 || (type >= 74 && type <= 78);
}

bool combatant(int type)
{
    return (type >= 22 && type <= 28) || type == 37 || (type >= 70 && type <= 76);
}

int category(int type)
{
    if (type == 7 || type == 17 || type == 19 || type == 30 || type == 32 || type == 33 || type == 34) return FoodRaidFocus;
    if ((type >= 3 && type <= 6) || (type >= 12 && type <= 16) || type == 18
        || type == 20 || type == 21 || type == 31) return IndustryRaidFocus;
    if (type == 1 || (type >= 8 && type <= 11) || (type >= 22 && type <= 28)
        || (type >= 35 && type <= 38)) return AnyRaidFocus;
    return -1;
}

bool validBuilding(int player, const RaidConfiguration& config, int id, unsigned int uid)
{
    if (id <= 0 || id >= 2000 || id >= at<int>((nativeBindings.buildings + 8))) return false;
    const unsigned int address = Buildings + 0x14 + id * 0x32C;
    const int owner = at<short>(address + 0xD6);
    if (!hostile(player, owner) || !liveCensusLord(owner)) return false;
    return at<short>(address + 0xD0) == 2 && at<unsigned int>(address + 0xD8) == uid
        && at<short>(address + 0x2BE) == 0 && category(at<short>(address + 0xD2)) >= 0
        && (config.scope == AnyRaidEnemy || field(player, (nativeBindings.players + 0x2BD4)) == owner);
}

void returnHome(void* aic, int player, const ReserveGroup& tribe)
{
    if (validGroup(tribe, player)) {
        reinterpret_cast<TwoAction>(nativeBindings.returnTribe)(aic, tribe.id, player);
        at<short>(Tribes + tribe.id * nativeBindings.tribeStride + nativeBindings.tribeTargetBuilding) = 0;
        at<unsigned int>(Tribes + tribe.id * nativeBindings.tribeStride + nativeBindings.tribeTargetBuildingUID) = 0;
    }
}

void attack(RaidGroup& group)
{
    typedef void (__thiscall *Relay)(void*, int, int, int, unsigned int, int);
    reinterpret_cast<Relay>(nativeBindings.relayRaidOrder)(reinterpret_cast<void*>(nativeBindings.units),
        group.tribe.id, 9, group.building, group.buildingUID, 0);
    at<short>(Tribes + group.tribe.id * nativeBindings.tribeStride + nativeBindings.tribeTargetBuilding) = static_cast<short>(group.building);
    at<unsigned int>(Tribes + group.tribe.id * nativeBindings.tribeStride + nativeBindings.tribeTargetBuildingUID) = group.buildingUID;
    at<short>(Tribes + group.tribe.id * nativeBindings.tribeStride + nativeBindings.tribeStance) = 1;
}

int replacementValue(int type, const int prices[4])
{
    if (type < 1 || type >= 110) return 0;
    const unsigned int cost = nativeBindings.buildings + 0x18C7D4 + type * 20;
    __int64 value = at<int>(cost + 16);
    for (int index = 0; index < 4; ++index) {
        const int amount = at<int>(cost + index * 4);
        const int price = prices[index];
        if (amount > 0 && price > 0) value += static_cast<__int64>(amount) * price;
    }
    return value <= 0 ? 0 : value > 512 ? 512 : static_cast<int>(value);
}

bool exposure(const bool enemies[9], int x, int y, int ownPower, int risk, int& penalty)
{
    __int64 mobile = 0, defenses = 0;
    const int cellX = x / 16, cellY = y / 16;
    for (int cy = cellY - 1; cy <= cellY + 1; ++cy) {
        if (cy < 0 || cy >= 32) continue;
        for (int cx = cellX - 1; cx <= cellX + 1; ++cx) {
            if (cx < 0 || cx >= 32) continue;
            for (int enemy = 1; enemy <= 8; ++enemy) if (enemies[enemy]) {
                mobile += raidUnitPower[enemy][cy * 32 + cx];
                defenses += raidStaticDefenses[enemy][cy * 32 + cx];
            }
        }
    }
    const __int64 danger = mobile + defenses * 25;
    const __int64 budget = risk == LowRaidRisk ? ownPower / 4
        : risk == MediumRaidRisk ? ownPower / 2 : static_cast<__int64>(ownPower) * 2;
    if (danger > budget || (risk == LowRaidRisk && defenses != 0)) return false;
    const __int64 score = danger * 64 / (static_cast<__int64>(ownPower) + 1);
    penalty = score > 128 ? 128 : static_cast<int>(score);
    return true;
}

struct Candidate { int id; unsigned int uid; int tile; int x; int y; int type; int penalty; int value; };

int selectedFocus(int setting)
{
    if ((setting & 0x1000000) == 0) return setting;
    const int food = setting & 127;
    const int industry = (setting >> 7) & 127;
    const int highValue = (setting >> 14) & 127;
    if (food + industry + highValue > 100) return AnyRaidFocus;
    BoundedDraw draw;
    if (drawBounded(100, nativeRandom, 0, draw) != DrawSucceeded) return AnyRaidFocus;
    if (draw.ticket < food) return FoodRaidFocus;
    if (draw.ticket < food + industry) return IndustryRaidFocus;
    if (draw.ticket < food + industry + highValue) return HighValueRaidFocus;
    return AnyRaidFocus;
}

int candidateScore(const Candidate& candidate, int fromX, int fromY,
    int focus, bool considerRisk)
{
    int dx = candidate.x - fromX, dy = candidate.y - fromY;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int score = (dx > dy ? dx : dy) * 16 + (considerRisk ? candidate.penalty : 0);
    if (focus == FoodRaidFocus || focus == IndustryRaidFocus) {
        if (category(candidate.type) == focus) score -= 128;
    } else if (focus == HighValueRaidFocus) {
        score -= candidate.value / 4;
    }
    return score;
}

void retire(void* aic, int player, RaidGroup& group);

// Gives the group a reachable target. A group whose scope has no raidable
// building left leaves its raid; one without a usable candidate or whose path
// checks fail keeps its position and current orders until its next decision.
bool chooseTarget(void* aic, int player, int index, const RaidConfiguration& config, int probeBudget)
{
    RaidGroup& group = raidStates[player].groups[index];
    if (!combatCensusValid || at<unsigned int>(nativeBindings.gameTick) - combatCensusTick > 1
        || !raidBuildingCensusValid || at<unsigned int>(nativeBindings.gameTick) - raidBuildingCensusTick > 1) return false;
    const int leader = at<short>(Tribes + group.tribe.id * nativeBindings.tribeStride + 0x5A);
    if (leader <= 0 || leader >= static_cast<int>(nativeBindings.unitCapacity)) return false;
    const unsigned int unit = Units + leader * 0x490;
    if (at<short>(unit + 0x2D8) != group.tribe.id || at<unsigned int>(unit + 0x2E4) != group.tribe.uid) return false;
    const int fromX = at<short>(unit + 0xC4), fromY = at<short>(unit + 0xC6);
    Candidate candidates[800];
    bool enemies[9] = {false};
    for (int enemy = 1; enemy <= 8; ++enemy) enemies[enemy] = hostile(player, enemy);
    int cellPenalty[1024], prices[4] = {0};
    unsigned char seen[2000] = {0};
    for (int cell = 0; cell < 1024; ++cell) cellPenalty[cell] = -2;
    if ((config.policy == OpportunisticRaid || config.policy == RandomNearbyRaid)
        && (config.focus == HighValueRaidFocus || ((config.focus & 0x1000000) != 0
            && ((config.focus >> 14) & 127) != 0))) {
        const int resources[4] = {2,4,6,7};
        typedef int (__thiscall *Price)(void*, int);
        for (int resource = 0; resource < 4; ++resource)
            prices[resource] = reinterpret_cast<Price>(nativeBindings.marketPrice)(reinterpret_cast<void*>(nativeBindings.gameState), resources[resource]);
    }
    int count = 0;
    bool targets = false;
    for (int enemy = 1; enemy <= 8; ++enemy) {
        if (!enemies[enemy] || (config.scope == PrimeRaidTarget && field(player, (nativeBindings.players + 0x2BD4)) != enemy)) continue;
        int length = field(enemy, (nativeBindings.players + 0x3684));
        if (length < 0 || length > 100) continue;
        for (int entry = 0; entry < length; ++entry) {
            const int building = at<short>((nativeBindings.players + 0x35BC) + enemy * PlayerStride + entry * 2);
            if (building <= 0 || building >= 2000) continue;
            const unsigned int address = Buildings + 0x14 + building * 0x32C;
            const unsigned int uid = at<unsigned int>(address + 0xD8);
            if (!validBuilding(player, config, building, uid)) continue;
            if (seen[building]) continue;
            seen[building] = 1;
            targets = true;
            bool reserved = false;
            for (int other = 0; other < 4; ++other)
                if (other != index && raidStates[player].groups[other].building == building
                    && raidStates[player].groups[other].buildingUID == uid) reserved = true;
            if (reserved) continue;
            const int x = at<short>(address + 0xFE), y = at<short>(address + 0x100);
            if (x < 0 || x >= 400 || y < 0 || y >= 400) continue;
            int& penalty = cellPenalty[(y / 16) * 32 + x / 16];
            if (penalty == -2 && !exposure(enemies, x, y, raidGroupCensus[player][index].power, config.risk, penalty)) penalty = -1;
            if (penalty < 0) continue;
            const int tile = at<int>(nativeBindings.mapRows + y * 12) + x;
            if (tile <= 0 || tile >= 160000) continue;
            if (count >= 800) continue;
            const int type = at<short>(address + 0xD2);
            Candidate candidate = {building, uid, tile, x, y, type, penalty,
                (config.focus == HighValueRaidFocus || ((config.focus & 0x1000000) != 0
                    && ((config.focus >> 14) & 127) != 0)) ? replacementValue(type, prices) : 0};
            candidates[count++] = candidate;
        }
    }
    if (count == 0) {
        // The raid ends when its scope has no raidable building left. A group
        // whose candidates are all too exposed or taken by the other groups
        // keeps its current order and decides again later.
        group.pathCursor = 0;
        if (!targets) retire(aic, player, group);
        return true;
    }
    const int focus = config.policy == NearestReachableRaid ? AnyRaidFocus : selectedFocus(config.focus);
    if (config.policy == RandomNearbyRaid) {
        // pathCursor is the saved phase for this policy: zero draws a new
        // destination, one clears reachable buildings near the group.
        int local[8], localCount = 0;
        if (group.pathCursor == 1) {
            for (int entry = 0; entry < count; ++entry) {
                int dx = candidates[entry].x - fromX, dy = candidates[entry].y - fromY;
                if (dx < 0) dx = -dx;
                if (dy < 0) dy = -dy;
                if (dx > 20 || dy > 20) continue;
                const int score = candidateScore(candidates[entry], fromX, fromY, focus, true);
                int position = 0;
                while (position < localCount) {
                    const Candidate& prior = candidates[local[position]];
                    const int priorScore = candidateScore(prior, fromX, fromY, focus, true);
                    if (score < priorScore || (score == priorScore && candidates[entry].id < prior.id)) break;
                    ++position;
                }
                if (position >= 8) continue;
                if (localCount < 8) ++localCount;
                for (int move = localCount - 1; move > position; --move) local[move] = local[move - 1];
                local[position] = entry;
            }
        }
        if (localCount != 0) {
            for (int probe = 0; probe < probeBudget && probe < localCount; ++probe) {
                const Candidate& candidate = candidates[local[probe]];
                if (!reinterpret_cast<TwoQuery>(nativeBindings.tribePath)(aic, group.tribe.id, candidate.tile)) continue;
                group.building = candidate.id;
                group.buildingUID = candidate.uid;
                attack(group);
                return true;
            }
            group.pathCursor = 0;
            return true;
        }
        group.pathCursor = 0;
        int maximumValue = 0;
        if (focus == HighValueRaidFocus) {
            for (int entry = 0; entry < count; ++entry) {
                const int value = candidates[entry].value;
                if (value > maximumValue) maximumValue = value;
            }
        }
        int pool = 0;
        for (int entry = 0; entry < count; ++entry) {
            const bool preferred = focus == FoodRaidFocus || focus == IndustryRaidFocus
                ? category(candidates[entry].type) == focus
                : focus == HighValueRaidFocus && maximumValue > 0
                    ? candidates[entry].value * 4 >= maximumValue * 3
                    : true;
            if (preferred) ++pool;
        }
        const bool filtered = pool != 0;
        if (!filtered) pool = count;
        BoundedDraw draw;
        if (drawBounded(pool, nativeRandom, 0, draw) != DrawSucceeded) return false;
        int selected = -1;
        for (int entry = 0, ordinal = 0; entry < count; ++entry) {
            const bool preferred = focus == FoodRaidFocus || focus == IndustryRaidFocus
                ? category(candidates[entry].type) == focus
                : focus == HighValueRaidFocus && maximumValue > 0
                    ? candidates[entry].value * 4 >= maximumValue * 3
                    : true;
            if (!filtered || preferred) {
                if (ordinal++ == draw.ticket) { selected = entry; break; }
            }
        }
        if (selected < 0) return false;
        for (int probe = 0; probe < probeBudget && probe < count; ++probe) {
            const Candidate& candidate = candidates[(selected + probe) % count];
            if (!reinterpret_cast<TwoQuery>(nativeBindings.tribePath)(aic, group.tribe.id, candidate.tile)) continue;
            group.building = candidate.id;
            group.buildingUID = candidate.uid;
            group.pathCursor = 1;
            attack(group);
            return true;
        }
        return true;
    }
    int ranked[8], rankedCount = 0;
    for (int entry = 0; entry < count; ++entry) {
        const int score = candidateScore(candidates[entry], fromX, fromY, focus,
            config.policy == OpportunisticRaid);
        int position = 0;
        while (position < rankedCount) {
            const Candidate& prior = candidates[ranked[position]];
            const int priorScore = candidateScore(prior, fromX, fromY, focus,
                config.policy == OpportunisticRaid);
            if (score < priorScore || (score == priorScore && candidates[entry].id < prior.id)) break;
            ++position;
        }
        if (position >= 8) continue;
        if (rankedCount < 8) ++rankedCount;
        for (int move = rankedCount - 1; move > position; --move) ranked[move] = ranked[move - 1];
        ranked[position] = entry;
    }
    for (int probe = 0; probe < probeBudget && probe < rankedCount; ++probe) {
        const Candidate& candidate = candidates[ranked[(group.pathCursor + probe) % rankedCount]];
        if (!reinterpret_cast<TwoQuery>(nativeBindings.tribePath)(aic, group.tribe.id, candidate.tile)) continue;
        group.building = candidate.id;
        group.buildingUID = candidate.uid;
        group.pathCursor = 0;
        attack(group);
        return true;
    }
    group.pathCursor = rankedCount ? (group.pathCursor + probeBudget) % rankedCount : 0;
    return true;
}

// Sizes the chosen groups: the native raid maximum divided among them, the
// remainder going to the first groups in choice order.
void divide(Admission& plan)
{
    int chosen = 0;
    for (int k = 0; k < plan.orders; ++k) if (plan.chosen & (1U << plan.order[k])) ++chosen;
    for (int k = 0, n = 0; k < plan.orders; ++k) {
        const int index = plan.order[k];
        plan.capacity[index] = !(plan.chosen & (1U << index)) ? 0
            : plan.maximum / chosen + (n++ < plan.maximum % chosen ? 1 : 0);
    }
}

// The size a new group needs before it leaves.
int requiredSize(const RaidConfiguration& config, int maximum)
{
    return config.minimumSize < maximum ? config.minimumSize : maximum;
}

// Plans the admission of one raid update. A wave is at home when the native
// raid census, which leaves out the split raiders, reaches the native raid
// maximum. The split groups together take at most that maximum. Up to
// RaidGroupCount groups, and at most maximum / RaidMinGroupSize, take the
// wave: surviving groups first, those with a live target first, then new
// groups while free group records last and the raiders left after filling the
// chosen survivors give each new group at least RaidMinGroupSize. The maximum
// is divided among the chosen groups.
Admission& admission(void* aic, int player, const RaidConfiguration& config)
{
    Admission& plan = admissions[player];
    if (plan.planned) return plan;
    std::memset(&plan, 0, sizeof(plan));
    plan.planned = true;
    plan.maximum = raidMaximum(aic, player);
    if (plan.maximum <= 0 || field(player, (nativeBindings.players + 0x30EC)) < plan.maximum) return plan;
    plan.budget = plan.maximum - splitMembers(player);
    if (plan.budget <= 0) return plan;
    const RaidState& state = raidStates[player];
    const int required = requiredSize(config, plan.maximum);
    int planned = plan.maximum / required;
    if (planned > config.groups) planned = config.groups;
    int members[4], survivors = 0, empty = 0;
    for (int index = 0; index < 4; ++index) {
        members[index] = size(state.groups[index].tribe, player);
        plan.survivor[index] = members[index] > 0;
        plan.live[index] = plan.survivor[index] && state.groups[index].building != 0
            && validBuilding(player, config, state.groups[index].building, state.groups[index].buildingUID);
        if (!plan.survivor[index]) ++empty;
    }
    for (int pass = 0; pass < 2; ++pass) for (int index = 0; index < 4; ++index) {
        if (!plan.survivor[index] || plan.live[index] != (pass == 0) || survivors >= planned) continue;
        plan.order[plan.orders++] = index;
        ++survivors;
    }
    int fresh = planned - survivors < empty ? planned - survivors : empty;
    if (fresh > 0) {
        TribeAvailability available;
        const int free = queryTribeAvailability(reinterpret_cast<const unsigned char*>(Tribes + 0x28), TribeCapacity,
            nativeBindings.tribeStride, player, available) ? available.freeSlots : 0;
        if (fresh > free) fresh = free;
    }
    for (int index = 0, added = 0; index < 4 && added < fresh; ++index)
        if (!plan.survivor[index]) { plan.order[plan.orders++] = index; ++added; }
    for (;; --fresh) {
        plan.chosen = 0;
        for (int k = 0; k < survivors + fresh; ++k) plan.chosen |= 1U << plan.order[k];
        if (!plan.chosen) return plan;
        divide(plan);
        int left = plan.budget;
        for (int k = 0; k < survivors; ++k) {
            const int index = plan.order[k];
            if (plan.capacity[index] > members[index]) left -= plan.capacity[index] - members[index];
        }
        if (fresh == 0 || left >= fresh * required) break;
    }
    plan.orders = survivors + fresh;
    divide(plan);
    for (int k = 0; k < plan.orders; ++k)
        if (plan.capacity[plan.order[k]] > members[plan.order[k]]) plan.open = true;
    return plan;
}

// Whether the raid slot's group leader is a fighter.
bool fighterLed(const ReserveGroup& source)
{
    const int leader = at<short>(Tribes + source.id * nativeBindings.tribeStride + 0x5A);
    return leader > 0 && leader < static_cast<int>(nativeBindings.unitCapacity)
        && combatant(at<short>(Units + leader * 0x490 + 0x8E));
}

// Decides an idle raid slot of an AI whose raid policy acts, before its native
// target choice or raid move: 0 continues natively, 1 releases the slot to the
// split groups and 2 takes the native gathering branch. Raiders gather at home
// until a wave reaches the native raid maximum and a chosen group has room. A
// slot without a fighter leader is released only after an earlier slot of the
// same update or when a chosen group already has members, since only a fighter
// starts a new group.
int holdSlot(void* aic, int group, int slot)
{
    if (group <= 0 || group >= TribeCapacity || slot < 0 || slot >= 6) return 0;
    const int player = at<int>(Tribes + group * nativeBindings.tribeStride + 0x2C);
    const RaidConfiguration* config = configuration(player);
    if (!config) return 0;
    const ReserveGroup source = raidSlot(player, slot);
    if (source.id != group || !validGroup(source, player)) return 0;
    const Admission& plan = admission(aic, player, *config);
    if (!plan.open) return 2;
    if (!releasedSlots[player] && !fighterLed(source)) {
        bool joined = false;
        for (int k = 0; k < plan.orders; ++k) if (plan.survivor[plan.order[k]]) joined = true;
        if (!joined) return 2;
    }
    releasedSlots[player] |= 1U << slot;
    return 1;
}

// The chosen group below its size that takes the raider next: groups with a
// live target first, then the other surviving groups, then new groups, the
// smallest first. An empty group takes only a fighter.
int destination(int player, const Admission& plan, bool fighter)
{
    int best = -1, bestRank = 0;
    for (int index = 0; index < 4; ++index) {
        if (!(plan.chosen & (1U << index))) continue;
        const int count = size(raidStates[player].groups[index].tribe, player);
        if (count >= plan.capacity[index] || (!fighter && count == 0)) continue;
        const int tier = plan.live[index] ? 0 : plan.survivor[index] ? 1 : 2;
        const int rank = tier * (static_cast<int>(nativeBindings.unitCapacity) + 1) + count;
        if (best < 0 || rank < bestRank) { best = index; bestRank = rank; }
    }
    return best;
}

// A raider joins its native raid slot through the native raid assignment, only
// when the slot for its type has room or a free group record to form its group.
// It first leaves `source`, its current group, if any. `freeGroups` caches the
// player's free group records for one update; -1 before the first query.
bool joinRaidSlot(void* aic, int player, int id, int source, int& freeGroups)
{
    const int slot = raidSlotForType(at<short>(unitAddress(id) + 0x8E));
    if (!slot) return false;
    const bool forms = !groupRangeAvailable(player, slot, 1, 0, false);
    if (forms) {
        if (freeGroups < 0) {
            TribeAvailability available;
            freeGroups = queryTribeAvailability(reinterpret_cast<const unsigned char*>(Tribes + 0x28),
                TribeCapacity, nativeBindings.tribeStride, player, available) ? available.freeSlots : 0;
        }
        if (!groupRangeAvailable(player, slot, 1, freeGroups, false)) return false;
    }
    if (source) reinterpret_cast<TwoAction>(nativeBindings.removeUnitFromTribe)(reinterpret_cast<void*>(Tribes), id, source);
    typedef void (__thiscall *AssignRaider)(void*, int);
    reinterpret_cast<AssignRaider>(nativeBindings.assignRaider)(aic, id);
    if (forms) --freeGroups;
    return true;
}

// Joins members of the group to the native raid slots: at most `limit`
// attempts, stopping at the first member that cannot join.
void returnMembers(void* aic, int player, const ReserveGroup& tribe, int limit)
{
    int attempts = 0, freeGroups = -1;
    for (int word = 0; word < static_cast<int>(nativeBindings.tribeMemberWords) && attempts < limit; ++word) {
        const unsigned int bits = at<unsigned short>(Tribes + tribe.id * nativeBindings.tribeStride + 0x60 + word * 2);
        for (int bit = 0; bit < 16 && bits && attempts < limit; ++bit) {
            const int id = word * 16 + bit;
            if (!(bits & (1U << bit)) || id <= 0 || id >= static_cast<int>(nativeBindings.unitCapacity)) continue;
            const unsigned int unit = unitAddress(id);
            if (at<short>(unit + 0x96) != player || at<short>(unit + 0x2D8) != tribe.id
                || at<unsigned int>(unit + 0x2E4) != tribe.uid || at<short>(unit + 0x8C) != 2
                || at<short>(unit + 0x2A0) != 0 || at<int>(unit + 0x3C8) <= 0) continue;
            ++attempts;
            if (!joinRaidSlot(aic, player, id, tribe.id, freeGroups)) return;
        }
    }
}

// Orders the split group home and joins at most 16 of its members to the
// native raid slots; its next turn continues.
void returnGroup(void* aic, int player, RaidGroup& group)
{
    if (group.building) {
        group.building = 0;
        group.buildingUID = 0;
        returnHome(aic, player, group.tribe);
    }
    returnMembers(aic, player, group.tribe, 16);
}

// A group whose scope has no raidable building left ends its raid.
void retire(void* aic, int player, RaidGroup& group)
{
    returnGroup(aic, player, group);
}

// Moves the raiders of the released raid slots into the chosen split groups
// within the native raid maximum: first the fighters of every released slot,
// then the other raiders. A new group is created only when the released
// raiders left after filling the chosen survivors give every new group a
// fighter and RaidMinGroupSize. A group that cannot be created leaves the plan
// and the raider tries the remaining groups; after the fighters, new groups
// without one leave the plan. Raiders without a destination stay in their slot
// as the next wave. A reinforced group with a live target receives its order
// again; a new group takes its first target after the next census.
void fillGroups(int player, const RaidConfiguration& config)
{
    RaidState& state = raidStates[player];
    Admission& plan = admissions[player];
    // The raiders that can move, fighters first, in slot and unit order; at
    // most 1024 of each.
    int raiders[2][1024], counts[2] = {0, 0};
    for (int slot = 0; slot < 6; ++slot) {
        const ReserveGroup source = raidSlot(player, slot);
        if (!(releasedSlots[player] & (1U << slot)) || !validGroup(source, player)) continue;
        for (int word = 0; word < static_cast<int>(nativeBindings.tribeMemberWords); ++word) {
            const unsigned int bits = at<unsigned short>(Tribes + source.id * nativeBindings.tribeStride + 0x60 + word * 2);
            for (int bit = 0; bit < 16 && bits; ++bit) {
                const int id = word * 16 + bit;
                if (!(bits & (1U << bit)) || id <= 0 || id >= static_cast<int>(nativeBindings.unitCapacity)) continue;
                const unsigned int unit = Units + id * 0x490;
                if (at<short>(unit + 0x96) != player || at<short>(unit + 0x42A) != 2
                    || at<short>(unit + 0x2D8) != source.id || at<unsigned int>(unit + 0x2E4) != source.uid
                    || at<short>(unit + 0x8C) != 2 || at<short>(unit + 0x2A0) != 0
                    || at<int>(unit + 0x3C8) <= 0) continue;
                const int list = combatant(at<short>(unit + 0x8E)) ? 0 : 1;
                if (counts[list] < 1024) raiders[list][counts[list]++] = id;
            }
        }
    }
    const int required = requiredSize(config, plan.maximum);
    const int supply = counts[0] + counts[1] < plan.budget ? counts[0] + counts[1] : plan.budget;
    for (;;) {
        divide(plan);
        int need = 0, fresh = 0, last = -1;
        for (int k = 0; k < plan.orders; ++k) {
            const int index = plan.order[k];
            if (!(plan.chosen & (1U << index))) continue;
            const int count = size(state.groups[index].tribe, player);
            if (!plan.survivor[index]) { ++fresh; last = index; }
            else if (plan.capacity[index] > count) need += plan.capacity[index] - count;
        }
        if (!fresh || (counts[0] - need >= fresh && supply - need >= fresh * required)) break;
        plan.chosen &= ~(1U << last);
    }
    bool changed[4] = {false,false,false,false};
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            for (int index = 0; index < 4; ++index)
                if (size(state.groups[index].tribe, player) <= 0) plan.chosen &= ~(1U << index);
            divide(plan);
        }
        for (int n = 0; n < counts[pass] && plan.budget > 0; ++n) {
            const int id = raiders[pass][n];
            const int source = at<short>(Units + id * 0x490 + 0x2D8);
            for (int index = destination(player, plan, pass == 0); index >= 0; index = destination(player, plan, pass == 0)) {
                RaidGroup& target = state.groups[index];
                if (!validGroup(target.tribe, player)) {
                    typedef int (__thiscall *Create)(void*, int);
                    const int tribe = reinterpret_cast<Create>(nativeBindings.createTribe)(reinterpret_cast<void*>(Tribes), player);
                    if (tribe <= 0 || tribe >= TribeCapacity) {
                        plan.chosen &= ~(1U << index);
                        divide(plan);
                        continue;
                    }
                    std::memset(&target, 0, sizeof(target));
                    target.tribe.id = tribe;
                    target.tribe.uid = at<unsigned int>(Tribes + tribe * nativeBindings.tribeStride + 0x34);
                    std::memset(&raidGroupCensus[player][index], 0, sizeof(RaidGroupCensus));
                    plan.live[index] = false;
                }
                reinterpret_cast<TwoAction>(nativeBindings.removeUnitFromTribe)(reinterpret_cast<void*>(Tribes), id, source);
                reinterpret_cast<TwoAction>(nativeBindings.addUnitToTribe)(reinterpret_cast<void*>(Tribes), id, target.tribe.id);
                --plan.budget;
                changed[index] = true;
                break;
            }
        }
    }
    for (int index = 0; index < 4; ++index)
        if (changed[index] && plan.live[index]) attack(state.groups[index]);
}

// Registers every player's split raid groups for the next unit pass as
// player * 4 + group + 1 and clears the share counts.
void registerSplitGroups()
{
    for (int k = 0; k < registeredCount; ++k) {
        groupIndex[registered[k]] = 0;
        groupUID[registered[k]] = 0;
    }
    registeredCount = 0;
    std::memset(shareCount, 0, sizeof(shareCount));
    for (int player = 1; player <= 8; ++player) for (int group = 0; group < 4; ++group) {
        const ReserveGroup& tribe = raidStates[player].groups[group].tribe;
        if (!validGroup(tribe, player)) continue;
        groupIndex[tribe.id] = player * 4 + group + 1;
        groupUID[tribe.id] = tribe.uid;
        registered[registeredCount++] = tribe.id;
    }
}
} // namespace

bool raidPoliciesEnabled()
{
    for (int character = 1; character <= 16; ++character)
        if (configurations[character].raids.policy != NativeRaids) return true;
    return false;
}

// The game clears a raid slot whose group it recycled, and recruitment can
// leave a raider without a group; the raid census still counts both. While the
// census exceeds the members of the groups it counts, raiders without a live
// group rejoin their native raid slots. Their orders come from the native raid
// dispatcher. The scan depends only on game state, so every machine of a match
// or replay repairs in the same update.
void rejoinStrayRaiders(void* aic, int player)
{
    if (player < 1 || player > 8) return;
    const int members = slotMembers(player) + (raidStates[player].basis ? 0 : splitMembers(player));
    if (field(player, (nativeBindings.players + 0x30EC)) <= members) return;
    int freeGroups = -1;
    for (int id = 1; id < static_cast<int>(nativeBindings.unitCapacity); ++id) {
        const unsigned int unit = unitAddress(id);
        if (at<short>(unit + 0x96) != player || at<short>(unit + 0x42A) != 2
            || at<short>(unit + 0x8C) != 2 || at<short>(unit + 0x2A0) != 0
            || at<int>(unit + 0x3C8) <= 0) continue;
        const int group = at<short>(unit + 0x2D8);
        if (group > 0 && group < TribeCapacity
            && at<unsigned int>(tribeAddress(group) + 0x34) == at<unsigned int>(unit + 0x2E4)) continue;
        joinRaidSlot(aic, player, id, 0, freeGroups);
    }
}

void resetRaidUnitCensus()
{
    registerSplitGroups();
    collecting = raidPoliciesEnabled();
    if (!collecting) return;
    std::memset(raidUnitPower, 0, sizeof(raidUnitPower));
    std::memset(raidGroupCensus, 0, sizeof(raidGroupCensus));
}

void countRaidUnit(int unit, int power)
{
    if (!collecting || unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return;
    const unsigned int address = Units + unit * 0x490;
    const int player = at<short>(address + 0x96);
    const int x = at<short>(address + 0xC4), y = at<short>(address + 0xC6);
    if (player < 1 || player > 8 || x < 0 || x >= 512 || y < 0 || y >= 512) return;
    if (power > 0) {
        // A unit standing up on a live gatehouse or tower counts twice.
        const int tile = at<short>(address + 0xBC) > 0 && nativeBindings.siegeTileMap ? tileIndex(x, y) : 0;
        const int building = tile ? tileBuilding(tile) : 0;
        const int added = building > 0 && building < 2000
            && at<short>(buildingAddress(building) + 0xD0) == 2
            && elevating(at<short>(buildingAddress(building) + 0xD2))
            ? (power > 0x3FFFFFFF ? 0x7FFFFFFF : power * 2) : power;
        int& cell = raidUnitPower[player][(y / 16) * 32 + x / 16];
        cell = added > 0x7FFFFFFF - cell ? 0x7FFFFFFF : cell + added;
    }
    const int group = at<short>(address + 0x2D8);
    if (group <= 0 || group >= 1250 || groupIndex[group] <= 0
        || at<unsigned int>(address + 0x2E4) != groupUID[group]) return;
    const int index = groupIndex[group] - 1;
    if (index / 4 != player) return;
    RaidGroupCensus& census = raidGroupCensus[player][index % 4];
    if (combatant(at<short>(address + 0x8E))) ++census.combatants;
    if (power > 0) census.power = power > 0x7FFFFFFF - census.power ? 0x7FFFFFFF : census.power + power;
}

void countRaidShare(int unit)
{
    if (!registeredCount || unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return;
    const unsigned int address = Units + unit * 0x490;
    const int player = at<short>(address + 0x96);
    const int group = at<short>(address + 0x2D8);
    if (player < 1 || player > 8 || group <= 0 || group >= 1250 || !censusRaider(address)) return;
    const int index = groupIndex[group];
    if (index > 0 && (index - 1) / 4 == player && at<unsigned int>(address + 0x2E4) == groupUID[group])
        ++shareCount[player];
}

void publishRaidShare(int player)
{
    if (player < 1 || player > 8) return;
    RaidState& state = raidStates[player];
    int& census = field(player, (nativeBindings.players + 0x30EC));
    state.share = shareCount[player];
    if (configuration(player) && state.share <= census) {
        census -= state.share;
        state.basis = 1;
    } else state.basis = 0;
}

void __cdecl normalizeRaidCount(int legacy)
{
    if (legacy) {
        // One pass with the census's own tests gives each affected player's
        // raider total and split share: the census of a split AI leaves the
        // share out, that of a Native AI counts it.
        bool affected[9] = {false}, any = false;
        for (int player = 1; player <= 8; ++player) {
            affected[player] = configuration(player) || splitMembers(player) > 0;
            any = any || affected[player];
        }
        if (!any) return;
        registerSplitGroups();
        int total[9] = {0};
        for (int id = 1; id < static_cast<int>(nativeBindings.unitCapacity); ++id) {
            const unsigned int unit = Units + id * 0x490;
            const int player = at<short>(unit + 0x96);
            if (player < 1 || player > 8 || !affected[player] || !censusRaider(unit)) continue;
            ++total[player];
            countRaidShare(id);
        }
        for (int player = 1; player <= 8; ++player) {
            if (!affected[player]) continue;
            RaidState& state = raidStates[player];
            state.share = shareCount[player];
            state.basis = configuration(player) ? 1 : 0;
            field(player, (nativeBindings.players + 0x30EC)) = total[player] - (state.basis ? state.share : 0);
        }
        return;
    }
    for (int player = 1; player <= 8; ++player) {
        RaidState& state = raidStates[player];
        if (state.basis && !configuration(player)) {
            if (state.share) field(player, (nativeBindings.players + 0x30EC)) += state.share;
            state.basis = 0;
        } else if (!state.basis && configuration(player)) {
            int& census = field(player, (nativeBindings.players + 0x30EC));
            if (state.share > census) continue;
            census -= state.share;
            state.basis = 1;
        }
    }
}

int __cdecl raidStrengthShare(int playerOffset)
{
    if (!raidCountActive || playerOffset < 0 || playerOffset % static_cast<int>(PlayerStride)) return 0;
    const int player = playerOffset / static_cast<int>(PlayerStride);
    if (player < 1 || player > 8 || !raidStates[player].basis) return 0;
    return raidStates[player].share;
}

void __cdecl resetRaidBuildingCensus()
{
    raidBuildingCensusValid = 0;
    std::memset(raidStaticDefenses, 0, sizeof(raidStaticDefenses));
    resetAllyBuildingCensus();
    countingDefenses = raidPoliciesEnabled();
}

void __cdecl countRaidBuilding(int building)
{
    if (building <= 0 || building >= 2000) return;
    countAllyBuilding(building);
    if (!countingDefenses) return;
    const unsigned int address = Buildings + 0x14 + building * 0x32C;
    // Static defenses deal damage: killing pits, pitch ditches, tower engines
    // and each dog in a war dog cage.
    const int type = at<short>(address + 0xD2);
    if (type != 67 && type != 68 && type != 86 && type != 87 && type != 99) return;
    const int player = at<short>(address + 0xD6);
    const int x = at<unsigned short>(address + 0xEE), y = at<unsigned short>(address + 0xF0);
    if (player < 1 || player > 8 || x >= 512 || y >= 512 || at<short>(address + 0xD0) != 2) return;
    int count = 1;
    if (type == 99) {
        // The cage's four dog slots: unit ID and UID; a dog in its cage has state 0xD2.
        count = 0;
        for (int slot = 0; slot < 4; ++slot) {
            const int dog = at<short>(address + 0x2E0 + slot * 2);
            if (dog <= 0 || dog >= static_cast<int>(nativeBindings.unitCapacity)) continue;
            const unsigned int unit = Units + dog * 0x490;
            if (at<unsigned int>(unit + 0x98) == at<unsigned int>(address + 0x2E8 + slot * 4)
                && at<short>(unit + 0x2C0) == 0xD2) ++count;
        }
    }
    raidStaticDefenses[player][(y / 16) * 32 + x / 16] += count;
}

void __cdecl completeRaidBuildingCensus()
{
    raidBuildingCensusTick = at<unsigned int>(nativeBindings.gameTick);
    raidBuildingCensusValid = 1;
    completeAllyBuildingCensus();
}

int __fastcall admitRaidSlot(void* aic, void*, int group, int slot, int engaged)
{
    const int busy = reinterpret_cast<Activity>(nativeBindings.raidActivity)(aic, group, slot, engaged);
    return busy ? busy : holdSlot(aic, group, slot);
}

// One group per AI update, on the saved decision cursor, goes home and joins
// at most 16 of its members to the native raid slots. The group stays the
// player's until it is empty.
void returnSplitRaidGroups(void* aic, int player)
{
    if (player < 1 || player > 8 || configuration(player)) return;
    RaidState& state = raidStates[player];
    if (state.decisionGroup < 0 || state.decisionGroup >= 4) state.decisionGroup = 0;
    RaidGroup& group = state.groups[state.decisionGroup];
    state.decisionGroup = (state.decisionGroup + 1) % 4;
    if (size(group.tribe, player) <= 0) std::memset(&group, 0, sizeof(group));
    else returnGroup(aic, player, group);
}

void updateSplitRaids(void* aic, int player)
{
    const RaidConfiguration* config = configuration(player);
    if (config) {
        RaidState& state = raidStates[player];
        for (int index = 0; index < 4; ++index) {
            if (validGroup(state.groups[index].tribe, player)) continue;
            std::memset(&state.groups[index], 0, sizeof(RaidGroup));
            std::memset(&raidGroupCensus[player][index], 0, sizeof(RaidGroupCensus));
        }
        if (releasedSlots[player]) fillGroups(player, *config);
    }
    releasedSlots[player] = 0;
    admissions[player].planned = false;
    if (!config) return;
    RaidState& state = raidStates[player];
    // The native raid update restarts its retarget counter at the interval.
    if (field(player, (nativeBindings.players + 0x2B78)) == 0) state.retargetPending = (1U << config->groups) - 1;
    if (state.decisionGroup < 0 || state.decisionGroup >= 4) state.decisionGroup = 0;
    const int index = state.decisionGroup;
    state.decisionGroup = (index + 1) % 4;
    RaidGroup& group = state.groups[index];
    if (size(group.tribe, player) <= 0) return;
    if (!group.building) {
        // A group below RaidMinGroupSize takes no target; its raiders rejoin
        // the raid slots on its turns, at most 16 each.
        if (size(group.tribe, player) < requiredSize(*config, raidMaximum(aic, player))) {
            returnGroup(aic, player, group);
            return;
        }
        // A new group takes its first target after the census has counted its
        // combatants.
        if (raidGroupCensus[player][index].combatants == 0) return;
        if (chooseTarget(aic, player, index, *config, 2)) state.retargetPending &= ~(1U << index);
    } else if (!validBuilding(player, *config, group.building, group.buildingUID)
        || (config->policy != RandomNearbyRaid && (state.retargetPending & (1U << index)))) {
        if (chooseTarget(aic, player, index, *config, 2)) state.retargetPending &= ~(1U << index);
    } else {
        // Detect lost area connectivity at this group's native decision phase.
        // Reserve the second path query for a bounded replacement attempt.
        const unsigned int building = Buildings + 0x14 + group.building * 0x32C;
        const int x = at<short>(building + 0xFE), y = at<short>(building + 0x100);
        const int leader = at<short>(Tribes + group.tribe.id * nativeBindings.tribeStride + 0x5A);
        if (leader <= 0 || leader >= static_cast<int>(nativeBindings.unitCapacity)) return;
        const unsigned int unit = Units + leader * 0x490;
        if (at<short>(unit + 0x2D8) != group.tribe.id || at<unsigned int>(unit + 0x2E4) != group.tribe.uid) return;
        const int tile = x < 0 || x >= 400 || y < 0 || y >= 400 ? 0 : at<int>(nativeBindings.mapRows + y * 12) + x;
        if (tile <= 0 || tile >= 160000 || !reinterpret_cast<TwoQuery>(nativeBindings.tribePath)(aic, group.tribe.id, tile))
            chooseTarget(aic, player, index, *config, 1);
    }
}

} // namespace SHC141
} // namespace AicTactics
