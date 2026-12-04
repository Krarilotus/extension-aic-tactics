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
unsigned int raidCensusPending;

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
int groupIndex[1250];
unsigned int groupUID[1250];
typedef void (__thiscall *TwoAction)(void*, int, int);
typedef int (__thiscall *TwoQuery)(void*, int, int);
typedef int (__thiscall *Activity)(void*, int, int, int);
// Raid slots (bits 0 to 5) released to the split groups in this raid update.
unsigned int releasedSlots[9];
// Raid slots (bits 0 to 5) whose wave raids natively in this raid update, and
// those of them whose raid move the native update made.
unsigned int fallbackSlots[9];
unsigned int movedSlots[9];
// The admission of one raid update, planned at its first release request.
struct Admission {
    bool planned;
    bool wave;         // the fresh raiders at home reach the native raid maximum
    bool open;         // the planned groups had headroom for the wave
    int headroom;      // raiders the planned groups can still take
    bool live[4];      // the split group's target still stands
    int capacity[4];   // planned size per split group; 0 is no destination
    int admitted[6];   // raiders admitted from each released slot
};
Admission admissions[9];

const RaidConfiguration* configuration(int player)
{
    if (player < 1 || player > 8) return 0;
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
        && (config.scope == AnyRaidEnemy || field(player, (nativeBindings.players + 0x2BD8)) == owner);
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
        if (!enemies[enemy] || (config.scope == PrimeRaidTarget && field(player, (nativeBindings.players + 0x2BD8)) != enemy)) continue;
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

// Plans the admission of one raid update. A wave is admitted when the fresh
// raiders at home, the raid census without slots whose raid continues
// natively, reach the native raid maximum; during the native raid update the
// census field counts the raiders not detached into split groups. The raid's
// full strength is that maximum, divided into up to RaidGroupCount groups of
// at least RaidMinGroupSize raiders, with the remainder going to the first
// planned groups. Surviving groups with a live target are planned first, then
// the other survivors; new groups form while free group records last.
Admission& admission(void* aic, int player, const RaidConfiguration& config)
{
    Admission& plan = admissions[player];
    if (plan.planned) return plan;
    std::memset(&plan, 0, sizeof(plan));
    plan.planned = true;
    const int maximum = raidMaximum(aic, player);
    plan.wave = maximum > 0 && field(player, (nativeBindings.players + 0x30EC)) - raidStates[player].nativeRaiders >= maximum;
    if (!plan.wave) return plan;
    int groups = maximum / config.minimumSize;
    if (groups < 1) groups = 1;
    if (groups > config.groups) groups = config.groups;
    const RaidState& state = raidStates[player];
    for (int index = 0; index < 4; ++index)
        plan.live[index] = state.groups[index].building != 0 && validBuilding(player, config,
            state.groups[index].building, state.groups[index].buildingUID);
    int planned = 0, free = -1;
    for (int pass = 0; pass < 3; ++pass) {
        for (int index = 0; index < 4 && planned < groups; ++index) {
            const int members = size(state.groups[index].tribe, player);
            if (pass < 2 ? members <= 0 || plan.live[index] != (pass == 0) : members > 0) continue;
            if (pass == 2) {
                if (free < 0) {
                    TribeAvailability available;
                    free = queryTribeAvailability(reinterpret_cast<const unsigned char*>(Tribes + 0x28), TribeCapacity,
                        nativeBindings.tribeStride, player, available) ? available.freeSlots : 0;
                }
                if (free == 0) break;
                --free;
            }
            plan.capacity[index] = maximum / groups + (planned < maximum % groups ? 1 : 0);
            if (plan.capacity[index] > members) plan.headroom += plan.capacity[index] - members;
            ++planned;
        }
    }
    // The split groups together hold at most the native raid maximum; the
    // planned sizes divide it.
    const int room = maximum - splitMembers(player);
    if (plan.headroom > room) plan.headroom = room > 0 ? room : 0;
    plan.open = plan.headroom > 0;
    return plan;
}

// Decides an idle raid slot of an AI with a raid policy before its native
// target choice or raid move: 0 continues the native order, 1 skips the slot
// and 2 takes the native gathering branch. Fresh raiders gather at home until
// they form a wave, also while the player's raid shares wait for the census.
// A wave's raiders are admitted up to the planned groups' headroom and the
// rest gather at home as the next wave; a wave raids natively only when the
// planned groups have no headroom and the slot has no fallback group out.
int holdSlot(void* aic, int group, int slot)
{
    if (group <= 0 || group >= TribeCapacity || slot < 0 || slot >= 6) return 0;
    const int player = at<int>(Tribes + group * nativeBindings.tribeStride + 0x2C);
    const RaidConfiguration* config = configuration(player);
    if (!config) return 0;
    const ReserveGroup source = raidSlot(player, slot);
    if (source.id != group || !validGroup(source, player)) return 0;
    if (raidCensusPending & (1U << player)) return 2;
    Admission& plan = admission(aic, player, *config);
    if (!plan.wave) return 2;
    if (!plan.open) {
        if (raidStates[player].fallbacks[slot].id) return 2;
        fallbackSlots[player] |= 1U << slot;
        return 0;
    }
    const int members = size(source, player);
    const int admitted = members < plan.headroom ? members : plan.headroom;
    if (admitted <= 0) return 2;
    plan.headroom -= admitted;
    plan.admitted[slot] = admitted;
    releasedSlots[player] |= 1U << slot;
    return 1;
}

// Moves the admitted raiders of the released slots into the split groups,
// fighters first: a group needs a combatant before other raiders join it.
// Groups whose target still stands take them first, then the smallest group,
// each up to its planned size. Raiders without a destination stay in their
// slot as the next wave. A reinforced group with a live target receives its
// order again; a new group takes its first target at its next decision.
void fillGroups(int player)
{
    RaidState& state = raidStates[player];
    Admission& plan = admissions[player];
    bool* live = plan.live;
    bool changed[4] = {false,false,false,false};
    for (int pass = 0; pass < 2; ++pass) for (int slot = 0; slot < 6; ++slot) {
        const ReserveGroup source = raidSlot(player, slot);
        if (!(releasedSlots[player] & (1U << slot)) || !validGroup(source, player)) continue;
        for (int word = 0; word < static_cast<int>(nativeBindings.tribeMemberWords) && plan.admitted[slot] > 0; ++word) {
            const unsigned int bits = at<unsigned short>(Tribes + source.id * nativeBindings.tribeStride + 0x60 + word * 2);
            for (int bit = 0; bit < 16 && plan.admitted[slot] > 0; ++bit) {
                const int id = word * 16 + bit;
                if (!(bits & (1U << bit)) || id <= 0 || id >= static_cast<int>(nativeBindings.unitCapacity)) continue;
                const unsigned int unit = Units + id * 0x490;
                if (at<short>(unit + 0x96) != player || at<short>(unit + 0x42A) != 2
                    || at<short>(unit + 0x2D8) != source.id || at<unsigned int>(unit + 0x2E4) != source.uid
                    || at<short>(unit + 0x8C) != 2 || at<short>(unit + 0x2A0) != 0
                    || at<int>(unit + 0x3C8) <= 0) continue;
                const bool fighter = combatant(at<short>(unit + 0x8E));
                if (pass == 0 && !fighter) continue;
                int destination = -1, best = 0;
                for (int group = 0; group < 4; ++group) {
                    const int count = size(state.groups[group].tribe, player);
                    if (count >= plan.capacity[group] || (!fighter && count == 0)) continue;
                    const int rank = (live[group] ? 0 : static_cast<int>(nativeBindings.unitCapacity)) + count;
                    if (destination < 0 || rank < best) { destination = group; best = rank; }
                }
                if (destination < 0) continue;
                RaidGroup& target = state.groups[destination];
                if (!validGroup(target.tribe, player)) {
                    typedef int (__thiscall *Create)(void*, int);
                    const int tribe = reinterpret_cast<Create>(nativeBindings.createTribe)(reinterpret_cast<void*>(Tribes), player);
                    if (tribe <= 0 || tribe >= TribeCapacity) { plan.capacity[destination] = 0; continue; }
                    target.tribe.id = tribe;
                    target.tribe.uid = at<unsigned int>(Tribes + tribe * nativeBindings.tribeStride + 0x34);
                    target.building = 0; target.buildingUID = 0; target.pathCursor = 0;
                    live[destination] = false;
                }
                reinterpret_cast<TwoAction>(nativeBindings.removeUnitFromTribe)(reinterpret_cast<void*>(Tribes), id, source.id);
                reinterpret_cast<TwoAction>(nativeBindings.addUnitToTribe)(reinterpret_cast<void*>(Tribes), id, target.tribe.id);
                if (censusRaider(unit)) ++state.detachedRaiders;
                --plan.admitted[slot];
                changed[destination] = true;
            }
        }
    }
    for (int index = 0; index < 4; ++index)
        if (changed[index] && live[index]) attack(state.groups[index]);
}

// A raider joins its native raid slot through the native raid assignment, only
// when the slot for its type has room or a free group record to form its group.
// It first leaves `source`, its current group, if any, and the raid share of
// the split or fallback group it was counted in. `freeGroups` caches the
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
    const unsigned int unit = unitAddress(id);
    if (censusRaider(unit)) {
        RaidState& state = raidStates[player];
        const int group = at<short>(unit + 0x2D8);
        const unsigned int uid = at<unsigned int>(unit + 0x2E4);
        for (int index = 0; index < 4; ++index)
            if (state.groups[index].tribe.id == group && state.groups[index].tribe.uid == uid
                && state.detachedRaiders > 0) --state.detachedRaiders;
        for (int index = 0; index < 6; ++index)
            if (state.fallbacks[index].id == group && state.fallbacks[index].uid == uid
                && state.nativeRaiders > 0) --state.nativeRaiders;
    }
    if (source) reinterpret_cast<TwoAction>(nativeBindings.removeUnitFromTribe)(reinterpret_cast<void*>(Tribes), id, source);
    typedef void (__thiscall *AssignRaider)(void*, int);
    reinterpret_cast<AssignRaider>(nativeBindings.assignRaider)(aic, id);
    if (forms) --freeGroups;
    return true;
}

// Joins at most `limit` members of the group to the native raid slots.
// Returns the number of members that joined.
int returnMembers(void* aic, int player, const ReserveGroup& tribe, int limit, int& freeGroups)
{
    int moved = 0;
    for (int word = 0; word < static_cast<int>(nativeBindings.tribeMemberWords) && moved < limit; ++word) {
        const unsigned int bits = at<unsigned short>(Tribes + tribe.id * nativeBindings.tribeStride + 0x60 + word * 2);
        for (int bit = 0; bit < 16 && bits && moved < limit; ++bit) {
            const int id = word * 16 + bit;
            if (!(bits & (1U << bit)) || id <= 0 || id >= static_cast<int>(nativeBindings.unitCapacity)) continue;
            const unsigned int unit = unitAddress(id);
            if (at<short>(unit + 0x96) != player || at<short>(unit + 0x2D8) != tribe.id
                || at<unsigned int>(unit + 0x2E4) != tribe.uid || at<short>(unit + 0x8C) != 2
                || at<short>(unit + 0x2A0) != 0 || at<int>(unit + 0x3C8) <= 0) continue;
            if (joinRaidSlot(aic, player, id, tribe.id, freeGroups)) ++moved;
        }
    }
    return moved;
}

// Orders the split group home and joins at most `limit` of its members to the
// native raid slots.
int returnMembers(void* aic, int player, RaidGroup& group, int limit, int& freeGroups)
{
    if (group.building) {
        group.building = 0;
        group.buildingUID = 0;
        returnHome(aic, player, group.tribe);
    }
    return returnMembers(aic, player, group.tribe, limit, freeGroups);
}

// A group without any target ends its raid: it goes home and all its members
// join the native raid slots.
void retire(void* aic, int player, RaidGroup& group)
{
    int freeGroups = -1;
    returnMembers(aic, player, group, static_cast<int>(nativeBindings.unitCapacity), freeGroups);
}

// A fallback group raids natively until the native activity check of its raid
// slot finds it idle. It then goes home and its members join the native raid
// slots; a group with members left is ordered home again at its next check.
void returnFallbacks(void* aic, int player)
{
    int freeGroups = -1;
    for (int slot = 0; slot < 6; ++slot) {
        ReserveGroup& fallback = raidStates[player].fallbacks[slot];
        if (!fallback.id) continue;
        if (size(fallback, player) > 0) {
            if (reinterpret_cast<Activity>(nativeBindings.raidActivity)(aic, fallback.id, slot, 0)) continue;
            returnHome(aic, player, fallback);
            returnMembers(aic, player, fallback, static_cast<int>(nativeBindings.unitCapacity), freeGroups);
            if (size(fallback, player) > 0) continue;
        }
        fallback.id = 0;
        fallback.uid = 0;
    }
}

// Split raid groups of an AI that now raids natively: each group returns home,
// and its members join the native raid slots, at most 16 per update. The group
// stays the player's until it is empty.
void returnSplitRaiders(void* aic, int player)
{
    RaidState& state = raidStates[player];
    int moved = 0, freeGroups = -1;
    for (int index = 0; index < 4; ++index) {
        RaidGroup& group = state.groups[index];
        if (size(group.tribe, player) <= 0) {
            std::memset(&group, 0, sizeof(group));
            continue;
        }
        moved += returnMembers(aic, player, group, 16 - moved, freeGroups);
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
// census exceeds the members of the player's raid groups, raiders without a
// live group rejoin their native raid slots. Their orders come from the native
// raid dispatcher. The scan depends only on game state, so every machine of a
// match or replay repairs in the same update.
void rejoinStrayRaiders(void* aic, int player)
{
    if (player < 1 || player > 8) return;
    int members = slotMembers(player) + splitMembers(player);
    for (int slot = 0; slot < 6; ++slot) members += size(raidStates[player].fallbacks[slot], player);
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
    collecting = raidPoliciesEnabled();
    if (!collecting) return;
    std::memset(raidUnitPower, 0, sizeof(raidUnitPower));
    std::memset(raidGroupCensus, 0, sizeof(raidGroupCensus));
    std::memset(groupIndex, 0, sizeof(groupIndex));
    std::memset(groupUID, 0, sizeof(groupUID));
    for (int player = 1; player <= 8; ++player) {
        raidStates[player].detachedRaiders = 0;
        raidStates[player].nativeRaiders = 0;
    }
    // Split groups are registered as player * 4 + group + 1, fallback groups
    // as -player.
    for (int player = 1; player <= 8; ++player) if (configuration(player)) {
        for (int group = 0; group < 4; ++group) {
            const ReserveGroup& tribe = raidStates[player].groups[group].tribe;
            if (!validGroup(tribe, player)) continue;
            groupIndex[tribe.id] = player * 4 + group + 1;
            groupUID[tribe.id] = tribe.uid;
        }
        for (int slot = 0; slot < 6; ++slot) {
            const ReserveGroup& tribe = raidStates[player].fallbacks[slot];
            if (!validGroup(tribe, player)) continue;
            groupIndex[tribe.id] = -player;
            groupUID[tribe.id] = tribe.uid;
        }
    }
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

namespace {
// The native raid census without the raiders detached into the split groups
// of an AI with a raid policy, as the census counted them.
int raidStaging(int player)
{
    const int census = field(player, (nativeBindings.players + 0x30EC));
    if (!configuration(player)) return census;
    const int detached = raidStates[player].detachedRaiders;
    return census > detached ? census - detached : 0;
}

// The fresh raiders at home: the staging count without the fallback groups.
// While the player's raid shares wait for the census, `maximum`.
int raidWave(int player, int maximum)
{
    const int staging = raidStaging(player);
    if (!configuration(player)) return staging;
    if (raidCensusPending & (1U << player)) return maximum;
    const int native = raidStates[player].nativeRaiders;
    return staging > native ? staging - native : 0;
}
} // namespace

void countRaidShare(int unit)
{
    if (!collecting || unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return;
    const unsigned int address = Units + unit * 0x490;
    const int player = at<short>(address + 0x96);
    const int group = at<short>(address + 0x2D8);
    if (player < 1 || player > 8 || group <= 0 || group >= 1250 || !censusRaider(address)) return;
    const int index = groupIndex[group];
    if (index == 0 || at<unsigned int>(address + 0x2E4) != groupUID[group]) return;
    if (index > 0 && (index - 1) / 4 == player) ++raidStates[player].detachedRaiders;
    else if (index == -player) ++raidStates[player].nativeRaiders;
}

int __cdecl raidGateCensus(int playerOffset, int maximum)
{
    return raidWave(playerOffset / PlayerStride, maximum);
}

RaidGateCensus::RaidGateCensus(void* aic, int player, bool nextWave) : owner(player), native(0)
{
    if (owner < 1 || owner > 8) return;
    int& census = field(owner, (nativeBindings.players + 0x30EC));
    const int gate = !nextWave ? raidStaging(owner)
        : raidWave(owner, raidCensusPending & (1U << owner) ? raidMaximum(aic, owner) : 0);
    native = census;
    census = gate;
}

RaidGateCensus::~RaidGateCensus()
{
    if (owner >= 1 && owner <= 8) field(owner, (nativeBindings.players + 0x30EC)) = native;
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

void __cdecl recordRaidMove(int group, int moved)
{
    if (!moved || group <= 0 || group >= TribeCapacity) return;
    const int player = at<int>(Tribes + group * nativeBindings.tribeStride + 0x2C);
    if (player < 1 || player > 8) return;
    for (int slot = 0; slot < 6; ++slot)
        if ((fallbackSlots[player] & (1U << slot)) && raidSlot(player, slot).id == group) movedSlots[player] |= 1U << slot;
}

void returnNativeRaidGroups(void* aic, int player)
{
    if (player < 1 || player > 8) return;
    returnFallbacks(aic, player);
    if (!configuration(player)) returnSplitRaiders(aic, player);
}

void updateSplitRaids(void* aic, int player)
{
    const RaidConfiguration* config = configuration(player);
    if (!config) return;
    RaidState& state = raidStates[player];
    // A slot whose wave raids natively keeps its group on the native order: a
    // target from the raid order, or the raid move of the two moving slots
    // (181 and 182). That group becomes the slot's fallback group and the slot
    // forms a new group for its next raiders.
    for (int slot = 0; slot < 6; ++slot) {
        const ReserveGroup source = raidSlot(player, slot);
        if (!(fallbackSlots[player] & (1U << slot)) || !validGroup(source, player)) continue;
        if (slot == 1 || slot == 2 ? !(movedSlots[player] & (1U << slot))
            : !at<short>(Tribes + source.id * nativeBindings.tribeStride + nativeBindings.tribeTargetBuilding)) continue;
        state.fallbacks[slot] = source;
        at<short>((nativeBindings.players + 0x310C) + player * PlayerStride + (180 + slot) * 2) = 0;
        at<unsigned int>((nativeBindings.players + 0x329C) + player * PlayerStride + (180 + slot) * 4) = 0;
        raidCensusPending |= 1U << player;
    }
    fallbackSlots[player] = 0;
    movedSlots[player] = 0;
    for (int index = 0; index < 4; ++index) {
        RaidGroup& group = state.groups[index];
        if (!validGroup(group.tribe, player)) {
            std::memset(&group, 0, sizeof(group));
            std::memset(&raidGroupCensus[player][index], 0, sizeof(RaidGroupCensus));
        }
    }
    if (releasedSlots[player]) fillGroups(player);
    releasedSlots[player] = 0;
    admissions[player].planned = false;
    // The native raid update restarts its retarget counter at the interval.
    if (field(player, (nativeBindings.players + 0x2B78)) == 0) state.retargetPending = (1U << config->groups) - 1;
    if (state.decisionGroup < 0 || state.decisionGroup >= 4) state.decisionGroup = 0;
    const int index = state.decisionGroup;
    state.decisionGroup = (index + 1) % 4;
    RaidGroup& group = state.groups[index];
    if (size(group.tribe, player) <= 0) return;
    if (!group.building) {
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
