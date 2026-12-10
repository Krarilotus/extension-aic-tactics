#include "aic_tactics/patrols.hpp"
#include "aic_tactics/combat.hpp"
#include "aic_tactics/diagnostics.hpp"
#include "aic_tactics/patrol_geometry.hpp"
#include "aic_tactics/runtime.hpp"
#include <cstring>

namespace AicTactics {
namespace SHC141 {

int patrolMode[17];
int patrolExtraGroups[17];
int patrolMinSize[17];
int patrolRadius[17];
int siegeScreen[17];
int siegeScreenForward[17];
int siegeScreenExtraGroups[17];
int patrolModeFallback = RoutePatrols;
int patrolExtraGroupsFallback = 0;
int patrolMinSizeFallback = 4;
int patrolRadiusFallback = 12;
int siegeScreenFallback = 1;
int siegeScreenForwardFallback = 4;
int siegeScreenExtraGroupsFallback = 0;
PatrolRoute patrolRoutes[9][PatrolRoutesPerPlayer];

namespace {
const unsigned int PlayerStride = 0x39F4;
const int FirstPatrolSlot = 15;
const int SecondPatrolSlot = 16;
// Route entries 0 and 1 belong to slots 15 and 16; detached record i has entry 2 + i.
const int FirstDetachedRoute = 2;
const int FirstSiegeDefenceSlot = 190;
const int SecondSiegeDefenceSlot = 191;
const int PatrolRole = 16;
const int SiegeDefenceRole = 19;
// Per-player pathing state stride holding each AI's distance layer index.
const unsigned int DistanceLayerPlayerStride = 0x177BC;
// Unit field the native siege-defence rally reads as "busy fighting" when <= 0x60.
const unsigned int UnitClosestEnemy = 0x2A6;
const int FightRange = 0x60;
// Smarter Patrols' tested route timing and tolerances.
const unsigned int PatrolStepTicks = 800;
const int PatrolArrived = 5;
const int PatrolRingSlack = 6;
// Logic flags the native distance fill does not walk on from: sea, border,
// border edge, river (OpenSHC Logic1).
const int NoWalkFlags = 0x100031;
// Fixed work per AI update across every non-native patrol group.
const int PatrolPathBudget = 6;
const int PatrolOrderBudget = 3;
const int PatrolMoveBudget = 16;
const int PatrolReturnBudget = 16;
const int PatrolRetreatBudget = 64;
template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
typedef void (__thiscall *PlayerAction)(void*, int);
typedef void (__thiscall *TribeAction)(void*, int);
typedef void (__thiscall *TribeReturn)(void*, int, int);
typedef int (__thiscall *TribeQuery)(void*, int, int);
typedef int (__thiscall *TribeTest)(void*, int);
typedef int (__thiscall *TribeMove)(void*, int, int, int, int, int, int);

// `field`: the defence field is built for this update.
struct Budget { int paths; int orders; int moves; bool field; };
// One patrol group in fixed order: slot 15, slot 16, then detached records by index.
struct Group { int tribe; TilePoint leader; int route; };
// A split pool entry: a native slot (record -1) or a detached patrol record.
struct Pool { int tribe; int record; int size; int word; int bit; };

unsigned int playerAddress(int player) { return nativeBindings.players + player * PlayerStride; }
unsigned int tick() { return at<unsigned int>(nativeBindings.gameTick); }
int tribeSize(int tribe) { return at<short>(tribeAddress(tribe) + 0x5C); }

int character(int player)
{
    return at<int>(playerAddress(player) + 0x2300) - 1;
}

bool patrolsOn(int player, int& ai)
{
    ai = character(player);
    return ai >= 1 && ai <= 16 && setting(patrolMode, ai, patrolModeFallback) != VanillaPatrols;
}

// A living leader whose unit record links back to its tribe and player.
bool leaderPosition(int player, int tribe, TilePoint& position)
{
    const unsigned int address = tribeAddress(tribe);
    const int leader = at<short>(address + 0x5A);
    if (leader <= 0 || leader >= static_cast<int>(nativeBindings.unitCapacity)) return false;
    const unsigned int unit = unitAddress(leader);
    if (at<short>(unit + 0x2D8) != tribe || at<unsigned int>(unit + 0x2E4) != at<unsigned int>(address + 0x34)
        || at<short>(unit + 0x96) != player || at<short>(unit + 0x8C) != 2
        || at<short>(unit + 0x2A0) != 0 || at<int>(unit + 0x3C8) <= 0) return false;
    position.x = at<short>(unit + 0xC4);
    position.y = at<short>(unit + 0xC6);
    return position.x > 0 && position.x < 399 && position.y > 0 && position.y < 399;
}

// The native dispatcher's slot checks (UID still matches) plus owner and lifecycle.
int slotTribe(int player, int slot)
{
    const int tribe = at<short>(playerAddress(player) + 0x310C + slot * 2);
    if (tribe <= 0 || tribe >= TribeCapacity) return 0;
    const unsigned int address = tribeAddress(tribe);
    if (at<unsigned int>(address + 0x34) != at<unsigned int>(playerAddress(player) + 0x329C + slot * 4)
        || at<int>(address + 0x2C) != player || at<short>(address + 0x40) != 2) return 0;
    return tribe;
}

// A valid slot tribe with a valid leader, so a recycled record or a dying
// leader is never used.
int patrolTribe(int player, int slot, TilePoint& leader)
{
    const int tribe = slotTribe(player, slot);
    return tribe && leaderPosition(player, tribe, leader) ? tribe : 0;
}

bool patrolRecord(int player, int index)
{
    return detachedGroups[player][index].duty == PatrolDuty && detachedGroupValid(player, index);
}

// The keep's entrance tile (BuildingEntryInfo x/y), as the AI's home checks use.
bool keepPosition(int player, TilePoint& position)
{
    if (player < 1 || player > 8 || at<int>(playerAddress(player) + 0x94) == 0) return false;
    position.x = at<int>(playerAddress(player) + 0x98);
    position.y = at<int>(playerAddress(player) + 0x9C);
    return position.x > 0 && position.x < 399 && position.y > 0 && position.y < 399;
}

bool playable(int x, int y)
{
    return nativeBindings.playableTiles && x > 0 && x < 399 && y > 0 && y < 399
        && at<unsigned char>(nativeBindings.playableTiles + y * 400 + x) != 0;
}

// The packed tile when it passes the playable-map test the native move
// instruction applies first; 0 otherwise.
int playableTile(int x, int y) { return playable(x, y) ? tileIndex(x, y) : 0; }
int stationTile(TilePoint station) { return playableTile(station.x, station.y); }

void nativeDestination(int tribe)
{
    reinterpret_cast<TribeAction>(nativeBindings.attackPatrolDestination)(
        reinterpret_cast<void*>(nativeBindings.troopValueState), tribe);
}

enum Attempt { Ordered, Rejected, OutOfBudget };

// One candidate station: playable map, the group's own path query, then the
// group move.
Attempt tryStation(void* owner, int tribe, TilePoint station, Budget& budget)
{
    const int tile = stationTile(station);
    if (!tile) return Rejected;
    if (budget.paths <= 0 || budget.orders <= 0) return OutOfBudget;
    --budget.paths;
    if (!reinterpret_cast<TribeQuery>(nativeBindings.tribePath)(owner, tribe, tile)) return Rejected;
    --budget.orders;
    return moveGroup(tribe, station.x, station.y) ? Ordered : Rejected;
}

// A distance layer holds one byte per packed tile.
unsigned int distanceLayer(int player)
{
    const int index = at<int>(nativeBindings.distanceLayerIndex + player * DistanceLayerPlayerStride);
    return index >= 0 && index <= 8 ? nativeBindings.distanceLayers + index * TileCapacity : 0;
}

bool onMap(TilePoint point) { return point.x >= 0 && point.x < 400 && point.y >= 0 && point.y < 400; }

bool defenceOf(int tile, int player) { return wallOf(tile, player, false) || towerOf(tile, player); }

// Walking distance from the target castle's defences. distance[tile] is the
// distance + 1 up to `bound`, else 0. start[direction] is the ray step from the
// keep past which ring points lie: the outermost defence on the ray, else the
// outermost tile of the castle area (the native distance layer's value 1), else 0.
struct DefenceField {
    int start[PatrolRingDirections];
    unsigned char distance[TileCapacity];
};
DefenceField defenceField;
int fieldQueue[TileCapacity];
// With defenceDistances, counted with the field: the target's ranged troops
// standing up on its defences and the native combat value of each ranged type.
const int StopDefenders = 2048;
DefenceTroop stopDefenders[StopDefenders];
int stopDefenderCount;
int stopValues[80];

// The field's seeds into fieldQueue (as y * 400 + x): every defence tile of
// the target, else every castle area tile (the distance layer's value 1).
// Returns their count.
int fieldSeeds(int target, unsigned int layer, bool& defences)
{
    int count = 0;
    defences = false;
    for (int y = 1; y < 399; ++y)
        for (int x = 1; x < 399; ++x) {
            const int tile = playableTile(x, y);
            if (!tile) continue;
            if (defenceOf(tile, target)) {
                if (!defences) count = 0;
                defences = true;
                fieldQueue[count++] = y * 400 + x;
            } else if (!defences && at<unsigned char>(layer + tile) == 1) {
                fieldQueue[count++] = y * 400 + x;
            }
        }
    return count;
}

// The native distance fill's walk: the four neighbours along x and y, on from
// every tile without NoWalkFlags; the seeds in fieldQueue[0, count) always.
void fillDistance(int count, int bound)
{
    DefenceField& field = defenceField;
    std::memset(field.distance, 0, sizeof(field.distance));
    for (int index = 0; index < count; ++index)
        field.distance[playableTile(fieldQueue[index] % 400, fieldQueue[index] / 400)] = 1;
    static const int sides[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int head = 0; head < count; ++head) {
        const int x = fieldQueue[head] % 400, y = fieldQueue[head] / 400;
        const int tile = playableTile(x, y);
        const int value = field.distance[tile];
        if (value > bound) continue;
        if (value > 1 && (at<int>(nativeBindings.tileLogic + tile * 4) & NoWalkFlags)) continue;
        for (int side = 0; side < 4; ++side) {
            const int next = playableTile(x + sides[side][0], y + sides[side][1]);
            if (!next || field.distance[next]) continue;
            field.distance[next] = static_cast<unsigned char>(value + 1);
            fieldQueue[count++] = (y + sides[side][1]) * 400 + x + sides[side][0];
        }
    }
}

// The target's field for walking distances up to `bound`, from the game state
// alone, so a reload, a replay and every peer order the same points.
void buildDefenceField(int target, TilePoint keep, unsigned int layer, int bound)
{
    DefenceField& field = defenceField;
    bool defences;
    const int count = fieldSeeds(target, layer, defences);
    for (int direction = 0; direction < PatrolRingDirections; ++direction) {
        int outer = 0, area = 0;
        for (int step = 1;; ++step) {
            const TilePoint ray = patrolRingStep(keep, direction, step);
            if (!onMap(ray)) break;
            const int tile = stationTile(ray);
            if (!tile) continue;
            if (defences && defenceOf(tile, target)) outer = step;
            if (at<unsigned char>(layer + tile) == 1) area = step;
        }
        field.start[direction] = outer ? outer : area;
    }
    fillDistance(count, bound);
}

// The first playable tile with a path area outward along a ring direction, past
// the field's start, whose walking distance from the target's defences lies
// within the ring. `step` is its step from the keep.
bool ringPoint(TilePoint keep, int direction, int radius, TilePoint& out, int& step)
{
    const DefenceField& field = defenceField;
    for (step = field.start[direction] + 1;; ++step) {
        const TilePoint point = patrolRingStep(keep, direction, step);
        if (!onMap(point)) return false;
        const int tile = stationTile(point);
        const int value = tile && area(tile) ? field.distance[tile] - 1 : -1;
        if (value >= radius && value <= radius + PatrolRingSlack) {
            out = point;
            return true;
        }
    }
}

// Stop ranks, best first; NoStop: the direction has no ring point.
enum StopRank { NoStop = 0, BeatableStop = 1, ClearStop = 2, DangerousStop = 3 };

// The stop on a ring direction for a group of ranged power `power`. Without
// `danger` the ring point, ranked BeatableStop. With it, the defenders in
// reach of a tile are the counted troops within the ring's outer distance
// (radius + PatrolRingSlack): troops on defences count four times, so the
// group beats them when its power exceeds four times theirs. The stop is the
// first tile from the ring point outward, up to that distance further, whose
// defenders in reach the group beats (BeatableStop) or that no defender
// reaches (ClearStop); else the ring point (DangerousStop).
int ringStop(TilePoint keep, int direction, int radius, bool danger, __int64 power, TilePoint& out)
{
    int step;
    if (!ringPoint(keep, direction, radius, out, step)) return NoStop;
    if (!danger) return BeatableStop;
    const int reach = radius + PatrolRingSlack;
    for (int further = 0; further <= reach; ++further) {
        const TilePoint point = patrolRingStep(keep, direction, step + further);
        if (!onMap(point)) break;
        const int tile = stationTile(point);
        if (!tile || !area(tile)) continue;
        __int64 defenders = 0;
        for (int index = 0; index < stopDefenderCount && (!defenders || power > 4 * defenders); ++index) {
            TilePoint troop;
            troop.x = stopDefenders[index].x;
            troop.y = stopDefenders[index].y;
            if (patrolDistance(point, troop) <= reach) defenders += stopDefenders[index].power;
        }
        if (!defenders || power > 4 * defenders) {
            out = point;
            return defenders ? BeatableStop : ClearStop;
        }
    }
    return DangerousStop;
}

// The native combat value of the group's living ranged members.
__int64 groupPower(int player, int tribe)
{
    __int64 power = 0;
    const int words = static_cast<int>(nativeBindings.tribeMemberWords);
    for (int word = 0; word < words; ++word) {
        const unsigned int bits = at<unsigned short>(tribeAddress(tribe) + 0x60 + word * 2);
        for (int bit = 0; bit < 16; ++bit) {
            const int unit = word * 16 + bit;
            if (!(bits & (1U << bit)) || !liveMember(player, unit, tribe)) continue;
            const int type = at<short>(unitAddress(unit) + 0x8E);
            if (type >= 0 && type < 80) power += stopValues[type];
        }
    }
    return power;
}

int routeDirection(int kind, int front, int point)
{
    return kind == FrontSweepRoute ? frontSweepDirection(front, point) : point;
}

// The route point nearest the group's leader: where a new route starts, and
// where it resumes after the native search had the group.
void nearestRoutePoint(int kind, int front, TilePoint keep, TilePoint leader, PatrolRoute& route)
{
    const int direction = patrolRingDirection(leader.x - keep.x, leader.y - keep.y);
    if (kind != FrontSweepRoute) {
        route.point = direction < 0 ? front : direction;
        return;
    }
    int offset = direction < 0 ? 0 : patrolRingWrap(direction - front + PatrolRingDirections / 2)
        - PatrolRingDirections / 2;
    if (offset < -FrontSweepSpan) offset = -FrontSweepSpan;
    if (offset > FrontSweepSpan) offset = FrontSweepSpan;
    route.point = offset + FrontSweepSpan;
}

// Smarter Patrols' routes: the next point on arrival; after PatrolStepTicks
// in which the leader stood on one tile (not counting time in a fight) one
// alternate point; after a second stall, or when both tried candidates are
// rejected, the native search for PatrolStepTicks before the route resumes
// from the point nearest the leader. `round` is the Routes round, or for
// SpreadRoute the ring direction the group is sent to (spreadPoints). A Spread
// route keeps that direction as its point and is ordered again only when it
// changes; at its station the group stays. Its station is the first ring point
// from that direction on that no other group's station (`taken`) holds. A
// group whose station another group holds moves on as on arrival. With
// `danger` (defenceDistances) every station is the group's ringStop, and
// Routes tries the BeatableStop directions first, then ClearStop, then
// DangerousStop, each in route order.
void routeGroup(void* aic, int player, int ai, int kind, int round, const Group& group, unsigned int taken,
    Budget& budget)
{
    TilePoint keep, home;
    const int target = at<int>(playerAddress(player) + 0x2BD8);
    const unsigned int layer = distanceLayer(player);
    if (target == player || !keepPosition(target, keep) || !layer) {
        nativeDestination(group.tribe);
        return;
    }
    if (!keepPosition(player, home)) home = group.leader;
    int front = patrolRingDirection(home.x - keep.x, home.y - keep.y);
    if (front < 0) front = 0;
    const unsigned int uid = at<unsigned int>(tribeAddress(group.tribe) + 0x34);
    const unsigned int now = tick();
    PatrolRoute& route = patrolRoutes[player][group.route];
    if (route.uid != uid || route.target != target) {
        std::memset(&route, 0, sizeof(route));
        route.uid = uid;
        route.target = target;
        if (kind == SpreadRoute) {
            route.step = 1;
            route.point = round;
        } else if (kind == FrontSweepRoute && round % 2) {
            // A later round sweeps from the other end.
            route.point = FrontSweepPositions - 1;
            route.step = -1;
        } else {
            route.step = kind == CounterclockwiseRoute ? -1 : 1;
            nearestRoutePoint(kind, front, keep, group.leader, route);
            if (kind != FrontSweepRoute) route.point = patrolRingWrap(route.point - route.step * RouteLag * round);
        }
    }
    // A group whose route changed (an earlier group is gone) keeps its saved point.
    if (kind == FrontSweepRoute && (route.point < 0 || route.point >= FrontSweepPositions))
        nearestRoutePoint(kind, front, keep, group.leader, route);
    if (kind == ClockwiseRoute || kind == SpreadRoute) route.step = 1;
    if (kind == CounterclockwiseRoute) route.step = -1;
    if (route.stalls >= 2) {
        if (now - route.tick < PatrolStepTicks) {
            nativeDestination(group.tribe);
            return;
        }
        route.stalls = 0;
        route.x = route.y = 0;
        if (kind == SpreadRoute) route.point = round;
        else nearestRoutePoint(kind, front, keep, group.leader, route);
    }
    unsigned int visited = 0;
    // The route before it moves on, restored when the budget defers the order.
    PatrolRoute held = route;
    if (route.x) {
        TilePoint point;
        point.x = route.x;
        point.y = route.y;
        const int distance = patrolDistance(group.leader, point);
        const int ordered = patrolRingDirection(route.x - keep.x, route.y - keep.y);
        const bool shared = ordered >= 0 && (taken & (1U << ordered));
        const int closest = at<short>(unitAddress(at<short>(tribeAddress(group.tribe) + 0x5A)) + UnitClosestEnemy);
        // A detour round terrain may lead away from the point: any step counts.
        if (group.leader.x != route.leaderX || group.leader.y != route.leaderY || closest <= FightRange)
            route.tick = now;
        route.leaderX = group.leader.x;
        route.leaderY = group.leader.y;
        if (kind == SpreadRoute) {
            if (round == route.point && !shared) {
                if (distance <= PatrolArrived) {
                    route.stalls = 0;
                    route.tick = now;
                    return;
                }
                if (now - route.tick <= PatrolStepTicks) return;
                held = route;
                if (++route.stalls >= 2) {
                    route.tick = now;
                    nativeDestination(group.tribe);
                    return;
                }
                // The alternate passes over the station it stalled on.
                visited = 1U << patrolRingDirection(route.x - keep.x, route.y - keep.y);
            } else {
                held = route;
            }
            route.point = round;
            route.x = route.y = 0;
        } else {
            if (distance > PatrolArrived && !shared && now - route.tick <= PatrolStepTicks) return;
            held = route;
            if (distance <= PatrolArrived || shared) route.stalls = 0;
            else if (++route.stalls >= 2) {
                route.tick = now;
                nativeDestination(group.tribe);
                return;
            }
            visited = 1U << routeDirection(kind, front, route.point);
            nextRoutePoint(kind, route.point, route.step);
            route.x = route.y = 0;
        }
    }
    if (budget.paths <= 0 || budget.orders <= 0) {
        route = held;
        return;
    }
    const int radius = setting(patrolRadius, ai, patrolRadiusFallback);
    const bool danger = setting(defenceDistances, ai, defenceDistancesFallback) != 0;
    if (!budget.field) {
        buildDefenceField(target, keep, layer, radius + PatrolRingSlack);
        stopDefenderCount = 0;
        if (danger) {
            __int64 attack = 0;
            rangedTroopValues(stopValues);
            stopDefenderCount = defenceTroops(player, target, stopValues, stopDefenders, StopDefenders, attack);
        }
    }
    budget.field = true;
    const __int64 power = danger ? groupPower(player, group.tribe) : 0;
    const int ranks = danger && kind != SpreadRoute ? DangerousStop : BeatableStop;
    int tried = 0;
    // Each direction's stop, weighed at most once per order; -1 not yet.
    int stops[PatrolRingDirections];
    TilePoint stations[PatrolRingDirections];
    for (int direction = 0; direction < PatrolRingDirections; ++direction) stops[direction] = -1;
    // Directions without a ring point (terrain) or held by another group are
    // passed over, up to one full ring. Each direction is tried once; the point
    // just left is not tried again.
    visited |= taken;
    for (int rank = BeatableStop; rank <= ranks && tried < 2; ++rank) {
        int point = route.point, step = route.step;
        unsigned int seen = visited;
        for (int walked = 0; walked < PatrolRingDirections && tried < 2; ++walked) {
            const int direction = routeDirection(kind, front, point);
            const bool fresh = !(seen & (1U << direction));
            seen |= 1U << direction;
            if (fresh && stops[direction] < 0)
                stops[direction] = ringStop(keep, direction, radius, danger, power, stations[direction]);
            const int stop = fresh ? stops[direction] : NoStop;
            if (stop != NoStop && (ranks == BeatableStop || stop == rank)) {
                const TilePoint station = stations[direction];
                ++tried;
                const Attempt attempt = tryStation(aic, group.tribe, station, budget);
                if (attempt == OutOfBudget) {
                    route = held;
                    return;
                }
                if (attempt == Ordered) {
                    if (kind != SpreadRoute) route.point = point;
                    route.step = step;
                    route.x = station.x;
                    route.y = station.y;
                    route.leaderX = group.leader.x;
                    route.leaderY = group.leader.y;
                    route.tick = now;
                    if (group.route >= FirstDetachedRoute) {
                        detachedGroups[player][group.route - FirstDetachedRoute].x = station.x;
                        detachedGroups[player][group.route - FirstDetachedRoute].y = station.y;
                    }
                    return;
                }
            }
            nextRoutePoint(kind, point, step);
        }
    }
    route.stalls = 2;
    route.tick = now;
    nativeDestination(group.tribe);
}

// Spread: group i of the n groups first..count-1 has its place
// i * PatrolRingDirections / n directions on from the first group's leader
// direction (the front without one). While a group's leader stands more than
// one direction off the way from its place to its station, every group is sent
// to its place; otherwise each is sent one direction past it, so they circle
// together.
void spreadPoints(int player, const Group* groups, int first, int count, int* directions)
{
    TilePoint keep, home;
    const int target = at<int>(playerAddress(player) + 0x2BD8);
    if (!keepPosition(target, keep)) return;
    if (!keepPosition(player, home)) home = groups[first].leader;
    int front = patrolRingDirection(home.x - keep.x, home.y - keep.y);
    if (front < 0) front = 0;
    const int n = count - first;
    int reference = front;
    bool away = false;
    for (int index = 0; index < n; ++index) {
        const Group& group = groups[first + index];
        int direction = patrolRingDirection(group.leader.x - keep.x, group.leader.y - keep.y);
        if (direction < 0) direction = front;
        if (!index) reference = direction;
        const int place = patrolRingWrap(reference + index * PatrolRingDirections / n);
        directions[first + index] = place;
        // The group's station, when it lies at most to the next place: past
        // directions without a ring point it can lie further on than its place.
        int station = place;
        const PatrolRoute& route = patrolRoutes[player][group.route];
        if (route.x && route.target == target && route.uid == at<unsigned int>(tribeAddress(group.tribe) + 0x34)) {
            const int ordered = patrolRingDirection(route.x - keep.x, route.y - keep.y);
            if (ordered >= 0 && patrolRingWrap(ordered - place) <= PatrolRingDirections / n) station = ordered;
        }
        // Away: more than one direction off the way from its place to its station.
        if (patrolRingWrap(direction - place + 1) > patrolRingWrap(station - place) + 2) away = true;
    }
    if (!away)
        for (int index = first; index < count; ++index) directions[index] = patrolRingWrap(directions[index] + 1);
}

// The ring directions of the stations the other groups hold on the current
// target.
unsigned int takenStations(int player, const Group* groups, int first, int count, int self)
{
    TilePoint keep;
    const int target = at<int>(playerAddress(player) + 0x2BD8);
    if (!keepPosition(target, keep)) return 0;
    unsigned int taken = 0;
    for (int index = first; index < count; ++index) {
        const PatrolRoute& route = patrolRoutes[player][groups[index].route];
        if (index == self || !route.x || route.target != target
            || route.uid != at<unsigned int>(tribeAddress(groups[index].tribe) + 0x34)) continue;
        const int direction = patrolRingDirection(route.x - keep.x, route.y - keep.y);
        if (direction >= 0) taken |= 1U << direction;
    }
    return taken;
}

// Routes: group g = index + 1 (native slot 15 is index 0) takes route
// index % 3 in round index / 3. Spread: the group is sent to its direction
// from spreadPoints. In both no two groups hold one station.
void orderGroup(void* aic, int player, int ai, int mode, const Group* groups, int first, int index, int count,
    int direction, Budget& budget)
{
    const Group& group = groups[index];
    // The native dispatcher sets this stance on its patrol tribe before ordering it.
    at<short>(tribeAddress(group.tribe) + nativeBindings.tribeStance) = 1;
    const unsigned int taken = takenStations(player, groups, first, count, index);
    if (mode == RoutePatrols) routeGroup(aic, player, ai, index % 3, index / 3, group, taken, budget);
    else routeGroup(aic, player, ai, SpreadRoute, direction, group, taken, budget);
}

const char* dutyName(int duty) { return duty == SiegeDefenceDuty ? "siege defence" : "patrol"; }

// Returns the members handed back.
int handBack(void* aic, int player, int index, int budget)
{
    const int before = detachedGroupSize(player, index);
    const char* const name = dutyName(detachedGroups[player][index].duty);
    const int left = returnDetachedGroup(aic, player, index, budget);
    if (detachedGroups[player][index].duty == NoDuty) {
        std::memset(&patrolRoutes[player][FirstDetachedRoute + index], 0, sizeof(PatrolRoute));
        diagnostic("player %d: extra %s group %d is back in the AI's troops", player, name, index + 1);
    }
    return before > left ? before - left : 0;
}

// The highest-numbered member of the role below the entry's cursor, except the leader.
int nextMember(Pool& entry, int role)
{
    const int leader = at<short>(tribeAddress(entry.tribe) + 0x5A);
    for (; entry.word >= 0; --entry.word, entry.bit = 15) {
        const unsigned int bits = at<unsigned short>(tribeAddress(entry.tribe) + 0x60 + entry.word * 2);
        for (; entry.bit >= 0; --entry.bit) {
            if (!(bits & (1U << entry.bit))) continue;
            const int unit = entry.word * 16 + entry.bit;
            if (unit == leader || unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)
                || at<short>(unitAddress(unit) + 0x2D8) != entry.tribe
                || at<short>(unitAddress(unit) + 0x42A) != role) continue;
            --entry.bit;
            return unit;
        }
    }
    return 0;
}

// Splits the two native slots of a role (patrol 15-16, siege defence 190-191)
// into `extra` detached groups of the duty and keeps them balanced (Smarter
// Patrols' sizing: at most the wanted number of groups while each keeps the
// minimum size; tight balance while a group is still below it, then within
// the minimum). Units only move into detached groups: the native slots refill
// from the game's own recruitment. Surplus groups go back to the native
// slots, smallest first.
void organizeDetachedGroups(void* aic, int player, int ai, int duty, int firstSlot, int role, int extra,
    Budget& budget)
{
    int minimum = setting(patrolMinSize, ai, patrolMinSizeFallback);
    if (minimum < 1) minimum = 1;
    Pool pool[2 + DetachedGroupsPerPlayer];
    int count = 0, slots = 0, live = 0, total = 0;
    const int words = static_cast<int>(nativeBindings.tribeMemberWords);
    for (int slot = firstSlot; slot <= firstSlot + 1; ++slot) {
        const int tribe = slotTribe(player, slot);
        if (!tribe) continue;
        const Pool entry = {tribe, -1, tribeSize(tribe), words - 1, 15};
        pool[count++] = entry;
        total += entry.size;
        ++slots;
    }
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        if (detachedGroups[player][index].duty != duty) continue;
        if (!detachedGroupValid(player, index) || detachedGroups[player][index].returning) {
            budget.moves -= handBack(aic, player, index, budget.moves);
            continue;
        }
        const Pool entry = {detachedGroups[player][index].tribe, index,
            detachedGroupSize(player, index), words - 1, 15};
        pool[count++] = entry;
        total += entry.size;
        ++live;
    }
    int desired = 0, opened = -1;
    if (extra > 0 && slots > 0) {
        int wanted = slots + extra;
        const int fit = total / minimum > 1 ? total / minimum : 1;
        if (wanted > fit) wanted = fit;
        desired = wanted > slots ? wanted - slots : 0;
    }
    if (live > desired) {
        int smallest = -1;
        for (int entry = 0; entry < count; ++entry)
            if (pool[entry].record >= 0 && (smallest < 0 || pool[entry].size <= pool[smallest].size))
                smallest = entry;
        budget.moves -= handBack(aic, player, pool[smallest].record, budget.moves);
        pool[smallest] = pool[--count];
        --live;
    } else if (live < desired) {
        const int index = openDetachedGroup(player, duty);
        if (index >= 0) {
            opened = index;
            detachedGroups[player][index].target = at<int>(playerAddress(player) + 0x2BD8);
            const Pool entry = {detachedGroups[player][index].tribe, index, 0, words - 1, 15};
            pool[count++] = entry;
            ++live;
        }
    }
    if (!live) return;
    int tolerance = minimum;
    for (int entry = 0; entry < count; ++entry)
        if (pool[entry].record >= 0 && pool[entry].size < minimum) tolerance = 1;
    while (budget.moves > 0) {
        int big = 0, small = -1;
        for (int entry = 0; entry < count; ++entry) {
            if (pool[entry].size > pool[big].size) big = entry;
            if (pool[entry].record >= 0 && (small < 0 || pool[entry].size < pool[small].size)) small = entry;
        }
        if (small < 0 || pool[big].size - pool[small].size <= tolerance) break;
        const int unit = nextMember(pool[big], role);
        if (!unit) break;
        --budget.moves;
        if (!moveUnitToDetachedGroup(player, pool[small].record, unit)) continue;
        --pool[big].size;
        ++pool[small].size;
    }
    if (opened >= 0)
        diagnostic("player %d: extra %s group %d opens (%d troops)", player, dutyName(duty), opened + 1,
            detachedGroupSize(player, opened));
}

bool recordsExist(int player, int duty)
{
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index)
        if (detachedGroups[player][index].duty == duty) return true;
    return false;
}

bool siegeDefenceRecord(int player, int index)
{
    return detachedGroups[player][index].duty == SiegeDefenceDuty && detachedGroupValid(player, index)
        && !detachedGroups[player][index].returning;
}

// A siege-defence group's stations at `engine`: in front of it toward the
// target keep for a melee leader, then, with `atEngine`, the engine itself.
// Returns their count.
int siegeDefenceStations(int player, int ai, int tribe, TilePoint engine, bool atEngine, TilePoint candidates[2])
{
    TilePoint keep, station;
    int count = 0;
    const int type = at<short>(unitAddress(at<short>(tribeAddress(tribe) + 0x5A)) + 0x8E);
    if (!rangedTroop(type) && keepPosition(at<int>(playerAddress(player) + 0x2BD8), keep)
        && siegeScreenStation(engine, keep, setting(siegeScreenForward, ai, siegeScreenForwardFallback), station))
        candidates[count++] = station;
    if (atEngine) candidates[count++] = engine;
    return count;
}

// One siege-defence group's station at `engine`. Returns true when ordered.
bool stationSiegeDefence(void* tribes, int player, int ai, int tribe, TilePoint engine, bool atEngine)
{
    TilePoint candidates[2];
    const int count = siegeDefenceStations(player, ai, tribe, engine, atEngine, candidates);
    Budget budget = {2, 2, 0};
    for (int candidate = 0; candidate < count; ++candidate)
        if (tryStation(tribes, tribe, candidates[candidate], budget) == Ordered) return true;
    return false;
}

// The siege-defence groups: the two native slots and the live detached ones.
int siegeDefenceGroups(int player)
{
    int groups = 2;
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index)
        if (siegeDefenceRecord(player, index)) ++groups;
    return groups;
}

// The engine of group `order` (0 = slot 190) of `groups`: the groups spread
// evenly over the tribe's rally list from its current entry.
TilePoint rallyEngine(int tribe, int order, int groups, TilePoint current)
{
    const int points = at<short>(tribeAddress(tribe) + nativeBindings.tribeRallyCount);
    const int index = at<short>(tribeAddress(tribe) + nativeBindings.tribeRallyCount - 2);
    if (points <= 1 || points > 10 || index < 0 || index >= points) return current;
    const unsigned int entry = tribeAddress(tribe) + nativeBindings.tribeRallyPoints
        + ((index + order * points / groups) % points) * 4;
    TilePoint engine;
    engine.x = at<short>(entry);
    engine.y = at<short>(entry + 2);
    return engine;
}

// Slot 190 moved on along its rally list: every detached siege-defence group
// that is not fighting takes its own engine after slot 191's.
void moveDetachedSiegeDefence(void* tribes, int player, int ai, int tribe, int groups, TilePoint current)
{
    int order = 2;
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        if (!siegeDefenceRecord(player, index)) continue;
        DetachedGroup& group = detachedGroups[player][index];
        const TilePoint engine = rallyEngine(tribe, order++, groups, current);
        TilePoint leader;
        if (!leaderPosition(player, group.tribe, leader)
            || at<short>(unitAddress(at<short>(tribeAddress(group.tribe) + 0x5A)) + UnitClosestEnemy) <= FightRange)
            continue;
        // The native rally sets this stance on the slot tribes it orders.
        at<short>(tribeAddress(group.tribe) + nativeBindings.tribeStance) = 2;
        if (stationSiegeDefence(tribes, player, ai, group.tribe, engine, true)) {
            group.x = engine.x;
            group.y = engine.y;
        }
    }
}

// The native rally walks the groups round the team's built catapults,
// trebuchets and fire ballistas only. While its list is empty, the current
// wave's siege tents get the groups instead, spread evenly in the rally's
// order: a group whose members all stand at their point, not fighting and
// not yet at its tent goes to that tent's entrance.
void guardSiegeTents(int player, int ai)
{
    if (!nativeBindings.tribeArrived) return;
    for (int slot = FirstSiegeDefenceSlot; slot <= SecondSiegeDefenceSlot; ++slot) {
        const int tribe = slotTribe(player, slot);
        if (tribe && at<short>(tribeAddress(tribe) + nativeBindings.tribeRallyCount) > 0) return;
    }
    void* const tribes = reinterpret_cast<void*>(nativeBindings.tribes);
    const TribeTest arrived = reinterpret_cast<TribeTest>(nativeBindings.tribeArrived);
    const int groups = siegeDefenceGroups(player);
    int tents[16], count = -1, order = 0;
    for (int entry = 0; entry < 2 + DetachedGroupsPerPlayer; ++entry) {
        const int record = entry - 2;
        if (record >= 0 && !siegeDefenceRecord(player, record)) continue;
        const int place = order++;
        const int tribe = record < 0 ? slotTribe(player, FirstSiegeDefenceSlot + entry)
            : detachedGroups[player][record].tribe;
        TilePoint leader;
        if (!tribe || !leaderPosition(player, tribe, leader)
            || at<short>(unitAddress(at<short>(tribeAddress(tribe) + 0x5A)) + UnitClosestEnemy) <= FightRange
            || !arrived(tribes, tribe)) continue;
        if (count < 0) count = siegeTents(player, tents, 0, 16);
        if (!count) return;
        const unsigned int tent = buildingAddress(tents[place * count / groups]);
        TilePoint entrance, stations[2];
        entrance.x = at<short>(tent + 0xFE);
        entrance.y = at<short>(tent + 0x100);
        const int choices = siegeDefenceStations(player, ai, tribe, entrance, true, stations);
        bool there = false;
        for (int choice = 0; choice < choices; ++choice)
            if (patrolDistance(leader, stations[choice]) <= PatrolArrived) there = true;
        if (there) continue;
        // The native rally sets this stance on the slot tribes it orders.
        at<short>(tribeAddress(tribe) + nativeBindings.tribeStance) = 2;
        stationSiegeDefence(tribes, player, ai, tribe, entrance, true);
    }
}
} // namespace

void __fastcall dispatchAttackPatrols(void* aic, void*, int player)
{
    int ai = 0;
    const bool on = player >= 1 && player <= 8 && patrolsOn(player, ai);
    Group groups[PatrolRoutesPerPlayer];
    std::memset(groups, 0, sizeof(groups));
    if (on) groups[0].tribe = patrolTribe(player, FirstPatrolSlot, groups[0].leader);
    const int mode = on ? setting(patrolMode, ai, patrolModeFallback) : VanillaPatrols;
    // Native slot 15 keeps its original order, timing and searches in Vanilla.
    // The native dispatcher only sets the stance and runs the native search,
    // which a route falls back to.
    const int first = groups[0].tribe ? 0 : 1;
    if (first) reinterpret_cast<PlayerAction>(nativeBindings.attackPatrolDispatch)(aic, player);
    if (!on) return;
    // A running match fixes the configuration, as the census does for others.
    configurationLocked = 1;
    Budget budget = {PatrolPathBudget, PatrolOrderBudget, PatrolMoveBudget};
    organizeDetachedGroups(aic, player, ai, PatrolDuty, FirstPatrolSlot, PatrolRole,
        setting(patrolExtraGroups, ai, patrolExtraGroupsFallback), budget);
    int count = 1;
    for (int entry = 1; entry < PatrolRoutesPerPlayer; ++entry) {
        const int record = entry - FirstDetachedRoute;
        const int tribe = entry < FirstDetachedRoute ? slotTribe(player, SecondPatrolSlot)
            : patrolRecord(player, record) && !detachedGroups[player][record].returning
            ? detachedGroups[player][record].tribe : 0;
        Group& group = groups[count];
        if (!tribe || !leaderPosition(player, tribe, group.leader)) continue;
        group.tribe = tribe;
        group.route = entry;
        ++count;
    }
    int directions[PatrolRoutesPerPlayer] = {0};
    if (mode == SpreadPatrols) spreadPoints(player, groups, first, count, directions);
    for (int index = first; index < count; ++index)
        orderGroup(aic, player, ai, mode, groups, first, index, count, directions[index], budget);
}

void __cdecl finishAttackPatrols(void* aic, int player)
{
    if (player < 1 || player > 8) return;
    int ai;
    const int state = at<int>(playerAddress(player) + 0x2BA4);
    if (state >= 3 && state <= 5 && patrolsOn(player, ai)) return;
    std::memset(patrolRoutes[player], 0, FirstDetachedRoute * sizeof(PatrolRoute));
    if (!recordsExist(player, PatrolDuty)) return;
    int budget = PatrolReturnBudget;
    for (int index = 0; index < DetachedGroupsPerPlayer && budget > 0; ++index)
        if (detachedGroups[player][index].duty == PatrolDuty) budget -= handBack(aic, player, index, budget);
}

void __cdecl retreatAttackPatrols(void* aic, int player)
{
    if (player < 1 || player > 8) return;
    std::memset(patrolRoutes[player], 0, FirstDetachedRoute * sizeof(PatrolRoute));
    if (!recordsExist(player, PatrolDuty) && !recordsExist(player, SiegeDefenceDuty)) return;
    int budget = PatrolRetreatBudget;
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        const int duty = detachedGroups[player][index].duty;
        if (duty == PatrolDuty || duty == SiegeDefenceDuty) budget -= handBack(aic, player, index, budget);
    }
    // Members beyond the budget walk home as a group and rejoin at later updates.
    for (int index = 0; index < DetachedGroupsPerPlayer; ++index) {
        const int duty = detachedGroups[player][index].duty;
        if ((duty == PatrolDuty || duty == SiegeDefenceDuty) && detachedGroupValid(player, index)
            && detachedGroupSize(player, index) > 0)
            reinterpret_cast<TribeReturn>(nativeBindings.returnTribe)(aic, detachedGroups[player][index].tribe, player);
    }
}

void __cdecl organizeSiegeDefence(void* aic, int player)
{
    if (player < 1 || player > 8) return;
    const int ai = character(player);
    const int state = at<int>(playerAddress(player) + 0x2BA4);
    const bool screen = state >= 3 && state <= 4 && ai >= 1 && ai <= 16
        && setting(siegeScreen, ai, siegeScreenFallback) == 1;
    const int extra = screen ? setting(siegeScreenExtraGroups, ai, siegeScreenExtraGroupsFallback) : 0;
    if (screen) configurationLocked = 1;
    if (extra > 0) {
        Budget budget = {0, 0, PatrolMoveBudget};
        organizeDetachedGroups(aic, player, ai, SiegeDefenceDuty, FirstSiegeDefenceSlot, SiegeDefenceRole,
            extra, budget);
    } else if (recordsExist(player, SiegeDefenceDuty)) {
        // The whole group at once, so the wall assault orders every member.
        for (int index = 0; index < DetachedGroupsPerPlayer; ++index)
            if (detachedGroups[player][index].duty == SiegeDefenceDuty)
                handBack(aic, player, index, static_cast<int>(nativeBindings.unitCapacity));
    }
    if (screen) guardSiegeTents(player, ai);
}

int __fastcall screenSiegeDefenceMove(void* tribes, void*, int tribe, int x, int y, int rally, int store, int speed)
{
    const TribeMove move = reinterpret_cast<TribeMove>(nativeBindings.siegeGroupMove);
    if (tribe <= 0 || tribe >= TribeCapacity) return move(tribes, tribe, x, y, rally, store, speed);
    const int player = at<int>(tribeAddress(tribe) + 0x2C);
    const int ai = player >= 1 && player <= 8 ? character(player) : 0;
    if (ai < 1 || ai > 16 || setting(siegeScreen, ai, siegeScreenFallback) != 1)
        return move(tribes, tribe, x, y, rally, store, speed);
    configurationLocked = 1;
    const int slot = slotTribe(player, FirstSiegeDefenceSlot) == tribe ? FirstSiegeDefenceSlot
        : slotTribe(player, SecondSiegeDefenceSlot) == tribe ? SecondSiegeDefenceSlot : 0;
    TilePoint leader;
    if (!slot) return move(tribes, tribe, x, y, rally, store, speed);
    if (!leaderPosition(player, tribe, leader)) return move(tribes, tribe, x, y, rally, store, speed);
    TilePoint engine;
    engine.x = x;
    engine.y = y;
    // The second group and the detached ones walk the same native rally list
    // ahead of the first (half a lap with two groups), so they cover different
    // engines.
    const int groups = siegeDefenceGroups(player);
    if (slot == FirstSiegeDefenceSlot) moveDetachedSiegeDefence(tribes, player, ai, tribe, groups, engine);
    else engine = rallyEngine(tribe, 1, groups, engine);
    // At the native destination itself the native move keeps its rally arguments.
    if (stationSiegeDefence(tribes, player, ai, tribe, engine, engine.x != x || engine.y != y)) return 1;
    return move(tribes, tribe, x, y, rally, store, speed);
}

int validSlotTribe(int player, int slot, TilePoint& leader) { return patrolTribe(player, slot, leader); }
bool tribeLeaderTile(int player, int tribe, TilePoint& position) { return leaderPosition(player, tribe, position); }
int movableTile(TilePoint point) { return stationTile(point); }

} // namespace SHC141
} // namespace AicTactics
