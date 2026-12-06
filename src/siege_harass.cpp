#include "aic_tactics/runtime.hpp"
#include "aic_tactics/groups.hpp"
#include "aic_tactics/patrol_geometry.hpp"
#include <cstring>

namespace AicTactics {
namespace SHC141 {

int siegeHarassFallback = 0;
int siegeCatapultRange = 0;
int siegeHarassMinimumFallback = 3;
int siegeHarassPolicy[17];
int siegeHarassMinimum[17];
SiegeHarassCensus siegeHarassCensus[9];
SiegeHarassPlan siegeHarassPlans[9];

namespace {
const unsigned int PlayerStride = 0x39F4;
bool collecting;
template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
int playerValue(int player, unsigned int offset)
{
    return at<int>(nativeBindings.players + player * PlayerStride + offset);
}
int character(int player)
{
    if (player < 1 || player > 8) return 0;
    const int value = playerValue(player, 0x2300);
    return value >= 2 && value <= 17 ? value : 0;
}
bool enabled(int player)
{
    const int value = character(player);
    if (!value) return false;
    const int policy = siegeHarassPolicy[value - 1];
    return policy == 1 || (policy == 0 && siegeHarassFallback != 0);
}
int minimum(int characterID)
{
    const int encoded = siegeHarassMinimum[characterID - 1];
    return encoded ? encoded - 1 : siegeHarassMinimumFallback;
}
bool validEngine(int player, const SiegeHarassEngine& engine)
{
    if (engine.unit <= 0 || engine.unit >= static_cast<int>(nativeBindings.unitCapacity)
        || engine.tribe <= 0 || engine.tribe >= 1250) return false;
    const unsigned int unit = nativeBindings.unitRecords + engine.unit * 0x490;
    const unsigned int tribe = nativeBindings.tribes + engine.tribe * nativeBindings.tribeStride;
    return at<short>(unit + 0x8C) == 2 && at<int>(unit + 0x98) == engine.uid
        && at<short>(unit + 0x96) == player && at<short>(unit + 0x8E) == engine.type
        && at<short>(unit + 0x2A0) == 0 && at<int>(unit + 0x3C8) > 0
        && at<short>(unit + 0x3B4) == 2 && at<short>(unit + 0x42A) == 0x15
        && at<short>(unit + 0x2D8) == engine.tribe
        && at<unsigned int>(unit + 0x2E4) == static_cast<unsigned int>(engine.tribeUID)
        && at<unsigned int>(tribe + 0x34) == static_cast<unsigned int>(engine.tribeUID)
        && at<int>(tribe + 0x2C) == player && at<short>(tribe + 0x5C) > 0;
}
bool validTarget(int player, int target)
{
    if (target < 1 || target > 8 || target == player) return false;
    return at<int>(nativeBindings.teams + player * 4)
            != at<int>(nativeBindings.teams + target * 4)
        && combatCensus[target].lord > 0;
}
int clamp(int value, int lo, int hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}
int approachRadius(int type)
{
    // Native target acquisition bounds its BFS in map tiles. Leave a quarter
    // of the range for buildings away from the target keep and terrain costs.
    const int range = type == 77 ? at<int>(nativeBindings.siegeFireRange) : siegeCatapultRange;
    return range >= 16 && range <= 240 ? clamp(range * 3 / 4, 6, 70) : 0;
}
// An engine without a known range stays with the game's own behaviour.
bool harassType(int type)
{
    return (type == 39 || type == 77) && approachRadius(type);
}
typedef int (__thiscall *Path)(void*, int, int);
// Plan phases. Any other saved phase starts a new plan.
const int Gathering = 2;
const int Engaged = 3;
// Waiting slots lie this many tiles behind the firing slots.
const int WaitTiles = 10;
// An engine this close to its slot stands on it.
const int SlotTiles = 2;
struct Side {
    int targetX, targetY, directionX, directionY, step, radius, width;
};
// Native siege groups contain one engine. Keep the group together, while
// longer-range engines stand a few tiles farther back. A slot moved `back`
// tiles away from the target stays on the map.
bool slotPoint(const Side& side, int slot, int type, int back, int& x, int& y)
{
    const int row = slot / 5;
    const int column = slot % 5 - (side.width - 1) / 2;
    const int extra = clamp((approachRadius(type) - side.radius) / 3, 0, 8);
    const int step = clamp(side.step + extra - row, 2, 70) + back;
    x = side.targetX + side.directionX * step - side.directionY * column;
    y = side.targetY + side.directionY * step + side.directionX * column;
    if (back) {
        x = clamp(x, 1, 398);
        y = clamp(y, 1, 398);
    }
    return x > 0 && x < 399 && y > 0 && y < 399;
}
int distance(unsigned int unit, int x, int y)
{
    const TilePoint position = {at<short>(unit + 0xC4), at<short>(unit + 0xC6)};
    const TilePoint slot = {x, y};
    return patrolDistance(position, slot);
}
// The firing and waiting slots of one engine type on the chosen side.
struct Layout {
    int x[20], y[20], waitX[20], waitY[20];
    bool onMap[20], taken[20];
};
void buildLayout(const Side& side, int type, Layout& layout)
{
    for (int slot = 0; slot < 20; ++slot) {
        layout.onMap[slot] = slotPoint(side, slot, type, 0, layout.x[slot], layout.y[slot]);
        slotPoint(side, slot, type, WaitTiles, layout.waitX[slot], layout.waitY[slot]);
        layout.taken[slot] = false;
    }
}
// A claimed slot also takes the other type's slots on the same tile.
void claim(Layout layouts[2], int type, int slot)
{
    const int x = layouts[type].x[slot], y = layouts[type].y[slot];
    for (int other = 0; other < 2; ++other)
        for (int index = 0; index < 20; ++index)
            if (layouts[other].x[index] == x && layouts[other].y[index] == y) layouts[other].taken[index] = true;
    layouts[type].taken[slot] = true;
}
}

void __cdecl resetSiegeHarassCensus()
{
    collecting = siegeHarassFallback != 0;
    if (!collecting) {
        for (int characterID = 1; characterID <= 16; ++characterID)
            if (siegeHarassPolicy[characterID] == 1) { collecting = true; break; }
    }
    if (collecting) std::memset(siegeHarassCensus, 0, sizeof(siegeHarassCensus));
}

void __cdecl countSiegeHarassUnit(int id)
{
    if (!collecting || id <= 0 || id >= static_cast<int>(nativeBindings.unitCapacity)) return;
    const unsigned int unit = nativeBindings.unitRecords + id * 0x490;
    const int type = at<short>(unit + 0x8E);
    if (!harassType(type) || at<short>(unit + 0x8C) != 2
        || at<short>(unit + 0x42A) != 0x15 || at<short>(unit + 0x3B4) != 2
        || at<short>(unit + 0x2A0) != 0 || at<int>(unit + 0x3C8) <= 0) return;
    const int player = at<short>(unit + 0x96);
    if (!enabled(player)) return;
    const int tribeID = at<short>(unit + 0x2D8);
    if (tribeID <= 0 || tribeID >= 1250) return;
    SiegeHarassCensus& census = siegeHarassCensus[player];
    if (census.count >= 20) return; // Native recruitment's separate hard limit.
    SiegeHarassEngine engine;
    engine.unit = id;
    engine.uid = at<int>(unit + 0x98);
    engine.tribe = tribeID;
    engine.tribeUID = at<int>(unit + 0x2E4);
    engine.type = type;
    if (validEngine(player, engine)) census.engines[census.count++] = engine;
}

int __cdecl suppressNativeSiegeHarassMove(int unitOffset)
{
    if (unitOffset < 0 || unitOffset % 0x490 != 0) return 0;
    const int id = unitOffset / 0x490;
    if (id <= 0 || id >= static_cast<int>(nativeBindings.unitCapacity)) return 0;
    const unsigned int unit = nativeBindings.unitRecords + unitOffset;
    const int type = at<short>(unit + 0x8E);
    if (!harassType(type) || at<short>(unit + 0x42A) != 0x15
        || at<short>(unit + 0x3B4) != 2) return 0;
    const int player = at<short>(unit + 0x96);
    if (!enabled(player) || !combatCensusValid) return 0;
    const int characterID = character(player);
    if (at<int>(nativeBindings.aicRecords + (characterID - 2) * 676 + 0x1EC) <= 0)
        return 0;
    return validTarget(player, playerValue(player, 0x2BD8)) ? 1 : 0;
}

void __cdecl updateSiegeHarassment(void* aic, int player)
{
    if (!enabled(player) || !combatCensusValid) return;
    const unsigned int now = at<unsigned int>(nativeBindings.gameTick);
    if (now - combatCensusTick > 1) return;
    SiegeHarassPlan& plan = siegeHarassPlans[player];
    const int target = playerValue(player, 0x2BD8);
    if (!validTarget(player, target)) {
        std::memset(&plan, 0, sizeof(plan));
        return;
    }
    const int lordUID = combatCensus[target].lordUID;
    const int targetX = playerValue(target, 0x98);
    const int targetY = playerValue(target, 0x9C);
    const int ownX = playerValue(player, 0x98);
    const int ownY = playerValue(player, 0x9C);
    if (plan.target != target || plan.lordUID != lordUID
        || (plan.phase != Gathering && plan.phase != Engaged)) {
        std::memset(&plan, 0, sizeof(plan));
        plan.target = target;
        plan.lordUID = lordUID;
        plan.phase = Gathering;
        // A new plan starts on the compass direction nearest to the attacker's keep.
        const int home = patrolOctant(ownX - targetX, ownY - targetY);
        plan.compass = (home < 0 ? 0 : home) + 1;
    } else if (!plan.compass) {
        // A plan without a compass octant numbers its sides from the axis
        // toward the attacker's keep.
        const int sideX = ownX < targetX ? -1 : 1;
        const int sideY = ownY < targetY ? -1 : 1;
        const int directionX[8] = {sideX, sideX, 0, -sideX, -sideX, -sideX, 0, sideX};
        const int directionY[8] = {0, sideY, sideY, sideY, 0, -sideY, -sideY, -sideY};
        plan.compass = patrolOctant(directionX[plan.side & 7], directionY[plan.side & 7]) + 1;
        plan.side = 0;
    }
    const int characterID = character(player);
    const int nativeMaximum = at<int>(nativeBindings.aicRecords
        + (characterID - 2) * 676 + 0x1EC);
    const SiegeHarassCensus& census = siegeHarassCensus[player];
    if (nativeMaximum <= 0 || census.count == 0) {
        plan.phaseTick = 0;
        plan.phase = Gathering;
        return;
    }
    if (plan.phaseTick == 0) plan.phaseTick = now ? now : 1;
    if (static_cast<int>(now - plan.nextDecisionTick) < 0) return;
    const int desired = clamp(minimum(characterID), 1, clamp(nativeMaximum, 1, 20));
    if (targetX < 8 || targetX >= 392 || targetY < 8 || targetY >= 392) {
        plan.nextDecisionTick = now + 400;
        return;
    }
    int radius = 70;
    for (int index = 0; index < census.count; ++index) {
        const int engineRadius = approachRadius(census.engines[index].type);
        if (engineRadius < radius) radius = engineRadius;
    }
    if (!radius) {
        plan.nextDecisionTick = now + 400;
        return;
    }
    bool member[20], firing[20];
    int firingCount = 0, memberCount = 0;
    for (int index = 0; index < census.count; ++index) {
        const SiegeHarassEngine& engine = census.engines[index];
        const unsigned int unit = nativeBindings.unitRecords + engine.unit * 0x490;
        member[index] = validEngine(player, engine) && at<short>(unit + 0x432) == target;
        firing[index] = member[index]
            && (at<int>(unit + 0x3BC) > 0 || at<short>(unit + 0x39C) == 9);
        if (member[index]) ++memberCount;
        if (firing[index]) ++firingCount;
    }
    // Shots keep an engaged plan engaged. A gathering plan engages only when
    // its required advance is met.
    if (plan.phase == Engaged && firingCount) {
        plan.phaseTick = now;
    } else if (plan.phase == Engaged && now - plan.phaseTick >= 800) {
        // A month after the advance or the last shot, no engine fires from
        // this side.
        plan.compass = (plan.compass & 7) + 1;
        plan.phase = Gathering;
        plan.phaseTick = now;
    }
    int directionX, directionY;
    patrolOctantVector(plan.compass - 1, directionX, directionY);
    const Side side = {targetX, targetY, directionX, directionY,
        directionX && directionY ? radius * 3 / 4 : radius,
        radius, census.count < 5 ? census.count : 5};
    Layout layouts[2];
    buildLayout(side, 39, layouts[0]);
    buildLayout(side, 77, layouts[1]);
    // Each firing engine takes the nearest free slot it stands on. Only those
    // on this side's firing line count toward its advance.
    int sideFiring = 0;
    for (int index = 0; index < census.count; ++index) {
        if (!firing[index]) continue;
        const SiegeHarassEngine& engine = census.engines[index];
        const unsigned int unit = nativeBindings.unitRecords + engine.unit * 0x490;
        const int type = engine.type == 77;
        const Layout& layout = layouts[type];
        int nearest = -1, nearestDistance = SlotTiles + 1;
        for (int slot = 0; slot < 20; ++slot) {
            if (layout.taken[slot] || !layout.onMap[slot]) continue;
            const int away = distance(unit, layout.x[slot], layout.y[slot]);
            if (away < nearestDistance) { nearest = slot; nearestDistance = away; }
        }
        if (nearest >= 0) { claim(layouts, type, nearest); ++sideFiring; }
    }
    // Firing engines get no order. While one fires, the others join the
    // firing line; otherwise they gather on the waiting slots behind it.
    const bool engaged = plan.phase == Engaged;
    int slot = 0, idle = 0, reachable = 0, issued = 0, ready = 0;
    int readyTribe[20], readyX[20], readyY[20];
    for (int index = 0; index < census.count; ++index) {
        if (!member[index] || firing[index]) continue;
        const SiegeHarassEngine& engine = census.engines[index];
        const int type = engine.type == 77;
        const Layout& layout = layouts[type];
        while (slot < 20 && layout.taken[slot]) ++slot;
        if (slot == 20) break;
        ++idle;
        const unsigned int unit = nativeBindings.unitRecords + engine.unit * 0x490;
        const int x = layout.x[slot], y = layout.y[slot];
        const int waitX = layout.waitX[slot], waitY = layout.waitY[slot];
        const bool onMap = layout.onMap[slot];
        if (onMap) claim(layouts, type, slot);
        ++slot;
        if (!onMap) continue;
        if (engaged && distance(unit, x, y) <= SlotTiles) {
            ++reachable;
            continue;
        }
        const bool waiting = !engaged && distance(unit, waitX, waitY) <= SlotTiles;
        const int goalX = engaged || waiting ? x : waitX;
        const int goalY = engaged || waiting ? y : waitY;
        const int tile = tileIndex(goalX, goalY);
        if (!tile || !reinterpret_cast<Path>(nativeBindings.tribePath)(aic, engine.tribe, tile)) continue;
        ++reachable;
        if (waiting) {
            readyTribe[ready] = engine.tribe;
            readyX[ready] = x;
            readyY[ready++] = y;
        } else if (moveGroup(engine.tribe, goalX, goalY)) ++issued;
    }
    if (!engaged) {
        // After the timeout, advance a smaller group: a pair when a group was
        // requested, a lone engine when it is the only one. Explicit minimum
        // 0/1 allows one. Engines already firing from this side count toward
        // the advance.
        const bool timedOut = now - plan.phaseTick >= 800;
        const int required = desired > 1 && memberCount > 1 ? 2 : 1;
        if (ready + sideFiring >= desired || (timedOut && ready + sideFiring >= required)) {
            // The group is engaged only when enough advance orders were
            // accepted; after a partial advance it gathers again.
            int advanced = 0;
            for (int index = 0; index < ready; ++index)
                if (moveGroup(readyTribe[index], readyX[index], readyY[index])) ++advanced;
            issued += advanced;
            advanced += sideFiring;
            if (advanced >= desired || (timedOut && advanced >= required)) {
                plan.phase = Engaged;
                plan.phaseTick = now;
            }
        } else if (idle && (!reachable || (timedOut && reachable < required && reachable < idle))) {
            plan.compass = (plan.compass & 7) + 1;
            plan.phaseTick = now;
        }
    }
    plan.nextDecisionTick = now + (engaged || issued ? 400 : 100);
}

} // namespace SHC141
} // namespace AicTactics
