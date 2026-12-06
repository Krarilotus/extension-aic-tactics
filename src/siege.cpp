#include "aic_tactics/runtime.hpp"
#include "aic_tactics/groups.hpp"
#include "aic_tactics/shc141_groups.hpp"

namespace AicTactics {
namespace SHC141 {

int safePlacementFallback = 1;
int siegePaymentFallback = 0;
int siegePaymentPolicy[17];
int largeSiegeFallback = 0;
int largeSiegePolicy[17];
// Engineers of the last rejected assault crew; the batch's crew budget takes
// them back after the placement call (native.lua).
int releasedSiegeCrew;

namespace {
typedef int (__thiscall *TileCheck)(void*, int, int, int, int);
typedef int (__thiscall *ResourceCheck)(void*, int, int, int);
typedef int (__thiscall *PlaceTent)(void*, int, int, unsigned int, int);
typedef int (__thiscall *PopUnit)(void*, int);
typedef void (__thiscall *RemoveUnit)(void*, int, int);
typedef int (__thiscall *AddUnit)(void*, unsigned int, int);
typedef void (__thiscall *AssaultBatch)(void*, int);
typedef int (__thiscall *AreaRoute)(void*, int, int, int, int);
typedef int (__thiscall *ResourceGain)(void*, int, int, int);
typedef void (__thiscall *RefundBuilding)(void*, int, int, int);
typedef void (__thiscall *PlacementCharge)(void*, int, int, int);
typedef void (__thiscall *DestroyBuilding)(void*, int);
// The resources of the native building cost table: wood, stone, iron, pitch, gold.
const int costResources[5] = {2, 4, 6, 7, 15};
int activeForcePlayer;
int activeForcePlacements;
// Entries since the last tent that got its full crew.
int activeForceIdle;
// The destination setter's result for each engineer instruction 15 sends into
// the tent the assault constructor is placing.
int tentWalkRecording;
int tentWalkCount;
int tentWalkUnits[16];
int tentWalkResults[16];
// The attack engineer tribe's members, at most one per unit record.
const int maximumUnits = 10000;
int sourceUnits[maximumUnits];
// Engineers rejected crews released during the running batch, at most eight
// crews of sixteen.
int releasedUnits[8 * 16];
int releasedCount;
// The player of the running assault placement attempt, and what its placement
// charge took per cost resource.
int chargePlayer;
int chargeTaken[5];

int siegeCharacter(int player)
{
    if (player < 1 || player > 8) return 0;
    const unsigned int owner = nativeBindings.players + player * 0x39F4;
    const int character = *reinterpret_cast<const int*>(owner + 0x2300);
    return character >= 2 && character <= 17 ? character : 0;
}

bool largerForceEnabled(int player)
{
    const int character = siegeCharacter(player);
    if (!character) return false;
    const int choice = largeSiegePolicy[character - 1];
    return choice == 1 || (choice == 0 && largeSiegeFallback != 0);
}

int siegeCompositionSize(int character)
{
    const unsigned int aic = nativeBindings.aicRecords + (character - 2) * 676;
    int count = 0;
    while (count < 8 && *reinterpret_cast<const int*>(aic + 0x214 + count * 4) > 0)
        ++count;
    return count;
}

int freePlayerTribes(int player)
{
    TribeAvailability available;
    return queryTribeAvailability(reinterpret_cast<const unsigned char*>(nativeBindings.tribes + 0x28),
        TribeCapacity, nativeBindings.tribeStride, player, available) ? available.freeSlots : 0;
}

// The player's ledger entry of a resource that the native debit updates:
// stock, or the separate Siege That (game mode 6) account.
int ledgerOf(int player, int resource)
{
    const int account = *reinterpret_cast<const int*>(nativeBindings.gameMode) == 6 ? 0x46C : 0x4D0;
    return *reinterpret_cast<const int*>(nativeBindings.players + player * 0x39F4 + account + resource * 4);
}

// The player's attack engineer tribe (slot 18) when it is live, else 0.
int attackEngineerGroup(int player)
{
    const unsigned int owner = nativeBindings.players + player * 0x39F4;
    const int source = *reinterpret_cast<const short*>(owner + 0x3130);
    if (source <= 0 || source >= 1250) return 0;
    const unsigned int group = nativeBindings.tribes + source * nativeBindings.tribeStride;
    if (*reinterpret_cast<const unsigned int*>(group + 0x34) != *reinterpret_cast<const unsigned int*>(owner + 0x32E4)
        || *reinterpret_cast<const int*>(group + 0x2C) != player
        || *reinterpret_cast<const short*>(group + 0x40) != 2) return 0;
    return source;
}

// A tribe emptied by removeUnitFromTribe stays pending deletion (state 3) and is
// deleted next tick even when units are added again; slot 18 then gets a new tribe.
int ensureAttackEngineerGroup(int player)
{
    if (const int source = attackEngineerGroup(player)) return source;
    if (freePlayerTribes(player) == 0) return 0;
    typedef int (__thiscall *CreateTribe)(void*, int);
    const int created = reinterpret_cast<CreateTribe>(nativeBindings.createTribe)(
        reinterpret_cast<void*>(nativeBindings.tribes), player);
    if (created <= 0 || created >= 1250) return 0;
    const unsigned int owner = nativeBindings.players + player * 0x39F4;
    *reinterpret_cast<short*>(owner + 0x3130) = static_cast<short>(created);
    *reinterpret_cast<unsigned int*>(owner + 0x32E4) = *reinterpret_cast<const unsigned int*>(
        nativeBindings.tribes + created * nativeBindings.tribeStride + 0x34);
    return created;
}

struct SourceCrew {
    int source;
    unsigned int uid;
    int count;
    int available;
    int* units;
};

// The native batch budgets by the attack engineer tribe's size, but its
// selection skips dying engineers and engineers on their way into a tent
// (order 8). Such engineers leave the tribe so the batch budgets only
// engineers it can select.
bool captureSourceCrew(int player, SourceCrew& crew)
{
    crew.source = attackEngineerGroup(player);
    if (!crew.source) return false;
    const unsigned int group = nativeBindings.tribes + crew.source * nativeBindings.tribeStride;
    crew.uid = *reinterpret_cast<const unsigned int*>(group + 0x34);
    crew.units = sourceUnits;
    const int size = *reinterpret_cast<const short*>(group + 0x5C);
    if (size <= 0 || size > static_cast<int>(nativeBindings.unitCapacity) || size > maximumUnits)
        return false;
    typedef int (__thiscall *IndexedUnit)(void*, int, int);
    for (int index = 0; index < size; ++index) {
        sourceUnits[index] = reinterpret_cast<IndexedUnit>(nativeBindings.siegeGetUnitForIndex)(
            reinterpret_cast<void*>(nativeBindings.tribes), crew.source, index);
        if (sourceUnits[index] <= 0 || sourceUnits[index] >= static_cast<int>(nativeBindings.unitCapacity))
            return false;
    }
    crew.count = 0;
    crew.available = 0;
    for (int index = 0; index < size; ++index) {
        const int unit = sourceUnits[index];
        const unsigned int record = nativeBindings.unitRecords + unit * 0x490;
        if (*reinterpret_cast<const short*>(record + 0x8C) == 2
            && *reinterpret_cast<const short*>(record + 0x8E) == 30
            && *reinterpret_cast<const short*>(record + 0x96) == player
            && *reinterpret_cast<const short*>(record + 0x42A) == 10
            && (*reinterpret_cast<const short*>(record + 0x2C0) == 8
                || *reinterpret_cast<const short*>(record + 0x2A0) != 0)) {
            reinterpret_cast<RemoveUnit>(nativeBindings.removeUnitFromTribe)(
                reinterpret_cast<void*>(nativeBindings.tribes), unit, crew.source);
            continue;
        }
        crew.units[crew.count++] = unit;
        if (*reinterpret_cast<const short*>(record + 0x8C) == 2
            && *reinterpret_cast<const short*>(record + 0x8E) == 30
            && *reinterpret_cast<const short*>(record + 0x96) == player
            && *reinterpret_cast<const short*>(record + 0x42A) == 10
            && *reinterpret_cast<const short*>(record + 0x2A0) == 0
            && *reinterpret_cast<const int*>(record + 0x3C8) > 0
            && *reinterpret_cast<const short*>(record + 0x2D8) == crew.source
            && *reinterpret_cast<const unsigned int*>(record + 0x2E4) == crew.uid)
            ++crew.available;
    }
    return crew.count > 0;
}

void restoreUnselectedCrew(int player, const int* units, int count)
{
    int target = 0;
    for (int index = 0; index < count; ++index) {
        const unsigned int unit = unitAddress(units[index]);
        if (*reinterpret_cast<const short*>(unit + 0x8C) != 2
            || *reinterpret_cast<const short*>(unit + 0x8E) != 30
            || *reinterpret_cast<const short*>(unit + 0x96) != player
            || *reinterpret_cast<const short*>(unit + 0x42A) != 10
            || *reinterpret_cast<const short*>(unit + 0x2D8) != 0
            || *reinterpret_cast<const short*>(unit + 0x2C0) == 8
            || *reinterpret_cast<const short*>(unit + 0x2A0) != 0) continue;
        if (!target) {
            target = ensureAttackEngineerGroup(player);
            if (!target) return;
        }
        reinterpret_cast<AddUnit>(nativeBindings.addUnitToTribe)(
            reinterpret_cast<void*>(nativeBindings.tribes), units[index], target);
    }
}

// An engineer the assault batch's selection (0x4CC680) can take: a live attack
// engineer not on its way into a tent (order 8), and not inside a tent or an
// engine (state 2 at 0x32F).
bool selectableEngineer(int player, int unit)
{
    const unsigned int record = unitAddress(unit);
    return *reinterpret_cast<const short*>(record + 0x8C) == 2
        && *reinterpret_cast<const short*>(record + 0x8E) == 30
        && *reinterpret_cast<const short*>(record + 0x96) == player
        && *reinterpret_cast<const short*>(record + 0x42A) == 10
        && *reinterpret_cast<const short*>(record + 0x2A0) == 0
        && *reinterpret_cast<const int*>(record + 0x3C8) > 0
        && *reinterpret_cast<const short*>(record + 0x2C0) != 8
        && *reinterpret_cast<const unsigned char*>(record + 0x32F) != 2;
}

// A selectable engineer without the order to man a siege engine (instruction 16).
bool tentEngineer(int player, int unit)
{
    return selectableEngineer(player, unit) && *reinterpret_cast<const short*>(unitAddress(unit) + 0x39C) != 16;
}

typedef bool (*EngineerTest)(int player, int unit);

// Appends the members of `tribe` that pass `test` in member order to `units`
// until it holds `limit` units, and returns the new count.
int selectableMembers(int player, int tribe, int* units, int count, int limit, EngineerTest test)
{
    if (tribe <= 0 || tribe >= TribeCapacity) return count;
    const unsigned int group = tribeAddress(tribe);
    for (int word = 0; word < static_cast<int>(nativeBindings.tribeMemberWords) && count < limit; ++word) {
        const unsigned int bits = *reinterpret_cast<const unsigned short*>(group + 0x60 + word * 2);
        for (int bit = 0; bit < 16 && count < limit; ++bit) {
            const int unit = word * 16 + bit;
            if ((bits & (1U << bit)) && liveMember(player, unit, tribe) && test(player, unit))
                units[count++] = unit;
        }
    }
    return count;
}

// The crews the batch's pre-pass pops for the leading entries of a list: it
// adds each engine's crew while the total fits the attack engineer tribe's
// size (0x4CEFD0). An engine outside the table keeps the crew before it. The
// engine table directly precedes the crew table.
int prePassCrew(const int* entries, int count, int size)
{
    const int* crews = reinterpret_cast<const int*>(nativeBindings.siegeTentCrews);
    const int* engines = crews - 6;
    int total = 0;
    int crew = size + 1;
    for (int index = 0; index < count && entries[index] > 0; ++index) {
        for (int kind = 0; kind < 6; ++kind)
            if (engines[kind] == entries[index]) {
                crew = crews[kind];
                break;
            }
        if (crew > size - total) break;
        total += crew;
    }
    return total;
}

// The game rebuilds the attack engineer tribe from untribed attack engineers
// only (0x4D4040) and frees idle engineers of other roles only (0x4CC5A0).
// Attack engineers idle by that function's states (0x69, 2, 1) in another
// tribe, which a save can hold without its slot, leave it for the attack
// engineer tribe. The next wave's reserve then gives engineers until that
// tribe holds the crews of the authored list once.
void reclaimIdleAttackEngineers(int player, int character)
{
    const int source = attackEngineerGroup(player);
    int count = 0;
    for (int unit = 1; unit < static_cast<int>(nativeBindings.unitCapacity) && count < maximumUnits; ++unit) {
        const unsigned int record = unitAddress(unit);
        const int tribe = *reinterpret_cast<const short*>(record + 0x2D8);
        const short state = *reinterpret_cast<const short*>(record + 0x2C0);
        if (tribe <= 0 || tribe == source || (state != 0x69 && state != 2 && state != 1)
            || *reinterpret_cast<const short*>(record + 0x8C) != 2
            || *reinterpret_cast<const short*>(record + 0x8E) != 30
            || *reinterpret_cast<const short*>(record + 0x96) != player
            || *reinterpret_cast<const short*>(record + 0x42A) != 10
            || *reinterpret_cast<const short*>(record + 0x2A0) != 0
            || isReserveUnit(unit)) continue;
        reinterpret_cast<RemoveUnit>(nativeBindings.removeUnitFromTribe)(
            reinterpret_cast<void*>(nativeBindings.tribes), unit, tribe);
        sourceUnits[count++] = unit;
    }
    const int held = count + (source ? *reinterpret_cast<const short*>(tribeAddress(source) + 0x5C) : 0);
    const int planned = prePassCrew(reinterpret_cast<const int*>(
        nativeBindings.aicRecords + (character - 2) * 676 + 0x214), siegeCompositionSize(character),
        static_cast<int>(nativeBindings.unitCapacity));
    const int reserve = reserveEngineerGroup(player);
    const int first = count;
    if (held < planned) count = selectableMembers(player, reserve, sourceUnits, count,
        planned - held < maximumUnits - count ? count + planned - held : maximumUnits, selectableEngineer);
    for (int index = first; index < count; ++index)
        reinterpret_cast<RemoveUnit>(nativeBindings.removeUnitFromTribe)(
            reinterpret_cast<void*>(nativeBindings.tribes), sourceUnits[index], reserve);
    restoreUnselectedCrew(player, sourceUnits, count);
}

// The game's batch over at most `limit` entries of the authored list from
// `cursor`. Each entry's selection takes a tribe slot; when the pre-pass can
// pop the whole attack engineer tribe, one slot stays free to rebuild it.
// Engineers rejected crews released and no later entry selected go back to the
// attack engineer tribe. The authored list is back in place afterwards.
bool runAssaultBatch(void* aic, int player, int character, const int* authored,
    int composition, int cursor, int limit)
{
    int* const list = reinterpret_cast<int*>(nativeBindings.aicRecords + (character - 2) * 676 + 0x214);
    int entries[8];
    for (int index = 0; index < composition; ++index)
        entries[index] = authored[(cursor + index) % composition];
    const int source = attackEngineerGroup(player);
    const int size = source ? *reinterpret_cast<const short*>(tribeAddress(source) + 0x5C) : 0;
    const int free = freePlayerTribes(player);
    int offered = limit < free ? limit : free;
    if (offered == free && prePassCrew(entries, offered, size) >= size) --offered;
    if (offered <= 0) return false;
    for (int index = 0; index < composition; ++index)
        list[index] = index < offered ? entries[index] : 0;
    releasedCount = 0;
    reinterpret_cast<AssaultBatch>(nativeBindings.siegeAssaultBatch)(aic, player);
    for (int index = 0; index < composition; ++index) list[index] = authored[index];
    restoreUnselectedCrew(player, releasedUnits, releasedCount);
    return true;
}

bool siegeConstruction(int command)
{
    return command == 94 || (command >= 190 && command <= 194)
        || command == 210 || command == 211 || command == 358;
}

// The native crew of a siege tent command, from the assault batch's tables.
int tentCrew(int command)
{
    const int* commands = reinterpret_cast<const int*>(nativeBindings.siegeTentCommands);
    const int* crews = reinterpret_cast<const int*>(nativeBindings.siegeTentCrews);
    if (!commands || !crews) return 0;
    for (int index = 0; index < 6; ++index)
        if (commands[index] == command) return crews[index];
    return 0;
}

bool walkAccepted(int unit)
{
    for (int index = 0; index < tentWalkCount; ++index)
        if (tentWalkUnits[index] == unit) return tentWalkResults[index] != 0;
    return false;
}

// Instruction 15's area test for each member against the lead engineer's
// area, where the placer searches the site from.
bool crewConnected(int player, const int* units, int size)
{
    int areas[16];
    for (int index = 0; index < size; ++index) {
        areas[index] = area(*reinterpret_cast<const int*>(unitAddress(units[index]) + 0xD4));
        if (!areas[index]) return false;
    }
    const AreaRoute route = reinterpret_cast<AreaRoute>(nativeBindings.areaRoute);
    for (int index = 1; index < size; ++index)
        if (!route(reinterpret_cast<void*>(nativeBindings.areaPathFinder), player, areas[0], areas[index], 0))
            return false;
    return true;
}

// Instruction 15 wrote the tent order: order 8 with the tent's ID and UID. It
// writes them whatever the destination setter returns.
bool assignedToTent(int unit, int tent)
{
    const unsigned int record = unitAddress(unit);
    return *reinterpret_cast<const short*>(record + 0x2C0) == 8
        && *reinterpret_cast<const short*>(record + 0x336) == tent
        && *reinterpret_cast<const unsigned int*>(record + 0xA0)
            == *reinterpret_cast<const unsigned int*>(buildingAddress(tent) + 0xD8);
}

// A member the native tent order admitted: it is assigned to the placed tent
// and either already stands within the native arrival distance of one tile,
// or the destination setter accepted its walk during this order.
bool admittedToTent(int unit, int tent)
{
    if (!assignedToTent(unit, tent)) return false;
    const unsigned int record = unitAddress(unit);
    const unsigned int building = buildingAddress(tent);
    const short entryX = *reinterpret_cast<const short*>(building + 0xFE);
    const short entryY = *reinterpret_cast<const short*>(building + 0x100);
    const short x = *reinterpret_cast<const short*>(record + 0xC4);
    const short y = *reinterpret_cast<const short*>(record + 0xC6);
    if (x - entryX <= 1 && entryX - x <= 1 && y - entryY <= 1 && entryY - y <= 1) return true;
    return walkAccepted(unit);
}

// A placed tent none of whose crew the tent order assigned is deleted as the
// player's delete command (29) does. While the building's refund flag is
// clear, what its placement charge took goes back: through the native gain,
// which refuses an amount without room, so that amount stays lost as in the
// command; in Siege That, whose account the command's 100% refund restores
// exactly, through that refund. Then destroyBuilding with the command's delete
// flag set.
bool cancelUnassignedTent(int player, const int* units, int size)
{
    const int tent = *reinterpret_cast<const int*>(nativeBindings.siegeAnglePlacedBuilding);
    if (tent <= 0 || tent >= static_cast<int>(nativeBindings.buildingCapacity)) return false;
    for (int index = 0; index < size; ++index)
        if (assignedToTent(units[index], tent)) return false;
    void* const buildings = reinterpret_cast<void*>(nativeBindings.buildings);
    const bool refund = *reinterpret_cast<const short*>(buildingAddress(tent) + 0x288) == 0;
    if (*reinterpret_cast<const int*>(nativeBindings.gameMode) == 6) {
        bool charged = false;
        for (int index = 0; index < 5; ++index) charged = charged || chargeTaken[index] > 0;
        if (refund && charged)
            reinterpret_cast<RefundBuilding>(nativeBindings.buildingRefund)(buildings, tent, player, 100);
    } else {
        for (int index = 0; refund && index < 5; ++index)
            if (chargeTaken[index] > 0)
                reinterpret_cast<ResourceGain>(nativeBindings.resourceGain)(
                    buildings, player, costResources[index], chargeTaken[index]);
    }
    *reinterpret_cast<int*>(nativeBindings.deleteFlag) = 1;
    reinterpret_cast<DestroyBuilding>(nativeBindings.destroyBuilding)(buildings, tent);
    return true;
}

} // namespace

// Replaces placeBuilding's call of its building charge. For the running
// assault attempt's player it records what the charge took.
void __fastcall chargeSiegePlacement(void* buildings, void*, int player, int type, int flag)
{
    const bool measured = player == chargePlayer && player >= 1 && player <= 8;
    int before[5];
    for (int index = 0; measured && index < 5; ++index) before[index] = ledgerOf(player, costResources[index]);
    reinterpret_cast<PlacementCharge>(nativeBindings.siegeCharge)(buildings, player, type, flag);
    for (int index = 0; measured && index < 5; ++index)
        chargeTaken[index] = before[index] - ledgerOf(player, costResources[index]);
}

int __cdecl recordTentWalk(int unit, int result)
{
    if (tentWalkRecording && tentWalkCount < 16) {
        tentWalkUnits[tentWalkCount] = unit;
        tentWalkResults[tentWalkCount++] = result;
    }
    return result;
}

int __cdecl siegeResourceAdmission(int player, int command)
{
    if (player < 1 || player > 8 || !siegeConstruction(command)) return 1;
    const unsigned int playerAddress = nativeBindings.players + player * 0x39F4;
    const int character = *reinterpret_cast<const int*>(playerAddress + 0x2300);
    if (character < 2 || character > 17) return 1;
    const int choice = siegePaymentPolicy[character - 1];
    if (choice == 2 || (choice == 0 && !siegePaymentFallback)) return 1;
    return reinterpret_cast<ResourceCheck>(nativeBindings.siegeResourceCheck)(
        reinterpret_cast<void*>(nativeBindings.gameState), command, player, 0) != 0;
}

int __cdecl siegePaymentEnabledForGoldOffset(int playerStrideOffset)
{
    if (playerStrideOffset < 0 || playerStrideOffset % 0x39F4 != 0) return 0;
    const int player = playerStrideOffset / 0x39F4;
    if (player < 1 || player > 8) return 0;
    const unsigned int playerAddress = nativeBindings.players + playerStrideOffset;
    const int character = *reinterpret_cast<const int*>(playerAddress + 0x2300);
    if (character < 2 || character > 17) return 0;
    const int choice = siegePaymentPolicy[character - 1];
    return choice == 1 || (choice == 0 && siegePaymentFallback != 0);
}

// The native assault constructor creates a new engineer tribe before finding
// a site, then orders each member into the tent. Its caller places a tent for
// whatever crew the native selection found and ignores a failed placement,
// which leaves the tribe with no order. A crew short of the command's native
// crew, or with a member outside the lead engineer's connected area, places
// nothing; the native pop releases its members untribed, as the batch's
// pre-pass left them, and the batch's budget takes them back for its later
// entries. A placed tent the tent order assigned none of the crew to is
// deleted and placement retried, at most three placements in all. A member
// the tent order did not assign while others were keeps the crew tribe.
int __fastcall placeSiegeTentAndRecoverEngineers(void* troopValue, void*, int tribe,
    int command, unsigned int distance, int instruction)
{
    const PlaceTent place = reinterpret_cast<PlaceTent>(nativeBindings.siegePlaceTent);
    if (tribe <= 0 || tribe >= 1250) return place(troopValue, tribe, command, distance, instruction);
    const unsigned int group = nativeBindings.tribes + tribe * nativeBindings.tribeStride;
    const int player = *reinterpret_cast<const int*>(group + 0x2C);
    if (player < 1 || player > 8 || (player != activeForcePlayer
            && !siegePlacementPolicyEnabled(player) && !siegePaymentEnabledForGoldOffset(player * 0x39F4)))
        return place(troopValue, tribe, command, distance, instruction);
    if (player == activeForcePlayer) {
        ++activeForcePlacements;
        ++activeForceIdle;
    }
    const int size = *reinterpret_cast<const short*>(group + 0x5C);
    if (*reinterpret_cast<const short*>(group + 0x40) != 2 || size < 0 || size > 16)
        return place(troopValue, tribe, command, distance, instruction);
    int units[16];
    typedef int (__thiscall *IndexedUnit)(void*, int, int);
    for (int index = 0; index < size; ++index) {
        units[index] = reinterpret_cast<IndexedUnit>(nativeBindings.siegeGetUnitForIndex)(
            reinterpret_cast<void*>(nativeBindings.tribes), tribe, index);
        if (units[index] <= 0 || units[index] >= static_cast<int>(nativeBindings.unitCapacity))
            return place(troopValue, tribe, command, distance, instruction);
        const unsigned int record = nativeBindings.unitRecords + units[index] * 0x490;
        if (*reinterpret_cast<const short*>(record + 0x8E) != 30
            || *reinterpret_cast<const short*>(record + 0x96) != player
            || *reinterpret_cast<const short*>(record + 0x42A) != 10)
            return place(troopValue, tribe, command, distance, instruction);
    }
    int result = 0;
    if (size >= tentCrew(command) && crewConnected(player, units, size))
        for (int attempt = 0; attempt < 3; ++attempt) {
            for (int index = 0; index < 5; ++index) chargeTaken[index] = 0;
            chargePlayer = player;
            tentWalkCount = 0;
            tentWalkRecording = 1;
            result = place(troopValue, tribe, command, distance, instruction);
            tentWalkRecording = 0;
            chargePlayer = 0;
            if (!result || !cancelUnassignedTent(player, units, size)) break;
            result = 0;
        }
    if (result) {
        const int tent = *reinterpret_cast<const int*>(nativeBindings.siegeAnglePlacedBuilding);
        if (player != activeForcePlayer || size == 0
            || tent <= 0 || tent >= static_cast<int>(nativeBindings.buildingCapacity)) return result;
        for (int index = 0; index < size; ++index)
            if (!admittedToTent(units[index], tent)) return result;
        activeForceIdle = 0;
        return result;
    }
    for (int index = 0; index < size; ++index) {
        const int unit = reinterpret_cast<PopUnit>(nativeBindings.popUnitFromTribe)(
            reinterpret_cast<void*>(nativeBindings.tribes), tribe);
        if (unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) break;
        ++releasedSiegeCrew;
        if (releasedCount < 8 * 16) releasedUnits[releasedCount++] = unit;
    }
    return 0;
}

// The game's assault batch crews the composition's engines in list order
// while the attack engineer tribe's size affords their crews (0x4CEFD0, crew
// table 0xB42A58), and always starts at the first entry. With a siege
// placement policy it runs once over the authored list within the free tribe
// slots. Larger Siege Forces repeats it with the list starting where the last
// batch stopped: the list rolls over until the free attack engineers cannot
// crew the next engine, or a whole round of the list gets no full crew into a
// tent. A batch then gets no more entries than the rest of that round. Idle
// attack engineers held outside the attack engineer tribe rejoin it first.
void __fastcall buildLargerSiegeForce(void* aic, void*, int player)
{
    const int character = siegeCharacter(player);
    if (character && !activeForcePlayer) reclaimIdleAttackEngineers(player, character);
    const int composition = character && siegePlacementPolicyEnabled(player)
        ? siegeCompositionSize(character) : 0;
    if (!composition) {
        reinterpret_cast<AssaultBatch>(nativeBindings.siegeAssaultBatch)(aic, player);
        return;
    }
    if (activeForcePlayer) return;
    const int* const list = reinterpret_cast<const int*>(
        nativeBindings.aicRecords + (character - 2) * 676 + 0x214);
    int authored[8];
    for (int index = 0; index < composition; ++index) authored[index] = list[index];
    SourceCrew crew;
    if (!largerForceEnabled(player) || !captureSourceCrew(player, crew)) {
        runAssaultBatch(aic, player, character, authored, composition, 0, composition);
        return;
    }
    const int batches = (crew.available + 1) * composition;
    int cursor = 0;
    activeForceIdle = 0;
    activeForcePlayer = player;
    for (int batch = 0; batch < batches; ++batch) {
        if (batch > 0 && (!captureSourceCrew(player, crew) || crew.available == 0)) break;
        activeForcePlacements = 0;
        if (!runAssaultBatch(aic, player, character, authored, composition, cursor,
                composition - activeForceIdle)) break;
        restoreUnselectedCrew(player, crew.units, crew.count);
        if (activeForcePlacements == 0 || activeForceIdle >= composition) break;
        cursor = (cursor + activeForcePlacements) % composition;
    }
    activeForcePlayer = 0;
    activeForceIdle = 0;
    activeForcePlacements = 0;
}

// While the attack runs (states 3-5), each tent of the current wave short of
// its native crew, counting its workers and the engineers on their way into it
// (order 8), gets engineers: the attack engineer tribe's, which the game uses
// only in the assault batch, then the next wave's reserve's, then untribed
// ones, except engineers ordered to man an engine. They form a tribe as the
// batch's selection does and get the tent order the assault constructor gives
// (instruction 15). A tribe slot stays free to rebuild the attack engineer
// tribe.
void crewSiegeTents(int player)
{
    if (!siegePlacementPolicyEnabled(player) || !nativeBindings.tribeInstruction
        || !nativeBindings.siegeTentCrews || !nativeBindings.buildings) return;
    const unsigned int owner = nativeBindings.players + player * 0x39F4;
    const int phase = *reinterpret_cast<const int*>(owner + 0x2BA4);
    if (phase < 3 || phase > 5) return;
    const int wave = *reinterpret_cast<const int*>(owner + 0x3924);
    // Tent building types in the order of the batch's engine table: catapult,
    // trebuchet, siege tower, ram, shield, fire ballista.
    const int tentTypes[6] = {80, 81, 83, 82, 84, 54};
    const int* crews = reinterpret_cast<const int*>(nativeBindings.siegeTentCrews);
    int tents[16], needs[16], count = 0;
    for (int building = 1; building < static_cast<int>(nativeBindings.buildingCapacity) && count < 16; ++building) {
        const unsigned int record = buildingAddress(building);
        if (*reinterpret_cast<const short*>(record + 0xD0) != 2
            || *reinterpret_cast<const short*>(record + 0xD6) != player
            || *reinterpret_cast<const int*>(record + 0x2AC) != wave) continue;
        const int type = *reinterpret_cast<const short*>(record + 0xD2);
        for (int kind = 0; kind < 6; ++kind)
            if (tentTypes[kind] == type) {
                tents[count] = building;
                needs[count++] = crews[kind] - *reinterpret_cast<const short*>(record + 0x19A);
            }
    }
    if (!count) return;
    int untribed[64], spare = 0;
    for (int unit = 1; unit < static_cast<int>(nativeBindings.unitCapacity); ++unit) {
        if (*reinterpret_cast<const short*>(unitAddress(unit) + 0x96) != player) continue;
        for (int index = 0; index < count; ++index)
            if (assignedToTent(unit, tents[index])) --needs[index];
        if (spare < 64 && *reinterpret_cast<const short*>(unitAddress(unit) + 0x2D8) == 0
            && tentEngineer(player, unit)) untribed[spare++] = unit;
    }
    void* const tribes = reinterpret_cast<void*>(nativeBindings.tribes);
    int used = 0;
    for (int index = 0; index < count; ++index) {
        if (needs[index] <= 0 || freePlayerTribes(player) < 2) continue;
        const int need = needs[index] < 16 ? needs[index] : 16;
        int crew[16];
        const int sources[2] = {attackEngineerGroup(player), reserveEngineerGroup(player)};
        int size = 0, taken[2];
        for (int source = 0; source < 2; ++source) {
            size = selectableMembers(player, sources[source], crew, size, need, tentEngineer);
            taken[source] = size;
        }
        while (size < need && used < spare) {
            const int unit = untribed[used++];
            if (*reinterpret_cast<const short*>(unitAddress(unit) + 0x2D8) == 0 && tentEngineer(player, unit))
                crew[size++] = unit;
        }
        if (!size) return;
        typedef int (__thiscall *CreateTribe)(void*, int);
        const int created = reinterpret_cast<CreateTribe>(nativeBindings.createTribe)(tribes, player);
        if (created <= 0 || created >= TribeCapacity) return;
        for (int member = 0; member < size; ++member) {
            const int source = member < taken[0] ? sources[0] : member < taken[1] ? sources[1] : 0;
            if (source) reinterpret_cast<RemoveUnit>(nativeBindings.removeUnitFromTribe)(tribes, crew[member], source);
            reinterpret_cast<AddUnit>(nativeBindings.addUnitToTribe)(tribes, crew[member], created);
        }
        const unsigned int group = tribeAddress(created);
        *reinterpret_cast<short*>(group + 0x42) = 0xB;
        *reinterpret_cast<short*>(group + 0x50) = 0x410;
        *reinterpret_cast<short*>(group + nativeBindings.tribeAttackWave) = static_cast<short>(wave);
        typedef void (__thiscall *TribeInstruction)(void*, int, int, int, unsigned int, int);
        reinterpret_cast<TribeInstruction>(nativeBindings.tribeInstruction)(tribes, created, 15, tents[index],
            *reinterpret_cast<const unsigned int*>(buildingAddress(tents[index]) + 0xD8), 0);
    }
}

int __cdecl siegePlacementPolicyEnabled(int player)
{
    if (player < 1 || player > 8) return false;
    const unsigned int playerAddress = nativeBindings.players + player * 0x39F4;
    const int character = *reinterpret_cast<const int*>(playerAddress + 0x2300);
    if (character < 2 || character > 17) return false;
    const int index = character - 1;
    if (largerForceEnabled(player)
        || siegePaymentPolicy[index] == 1
        || (siegePaymentPolicy[index] == 0 && siegePaymentFallback)
        || siegeHarassPolicy[index] == 1
        || (siegeHarassPolicy[index] == 0 && siegeHarassFallback)) return true;
    const int choice = configurations[character - 1].safeSiegePlacement;
    return choice == 1 || (choice == 0 && safePlacementFallback != 0);
}

// The attack-angle finder checks path access and tent-point reservations, but
// does not check the 3x3 construction footprint before returning its point.
// Keep its BFS and final native placeBuilding admission; this predicate only
// rejects a candidate that is already blocked by a unit or building.
int __cdecl siegeTentCandidateAllowed(int tribe, int point)
{
    // The hook is shared by every personality once enabled. Unknown native
    // records must keep the original finder's decision.
    if (tribe <= 0 || tribe >= 1250) return 1;
    const unsigned int group = nativeBindings.tribes
        + tribe * nativeBindings.tribeStride;
    const int player = *reinterpret_cast<const int*>(group + 0x2C);
    if (!siegePlacementPolicyEnabled(player)) return 1;
    if (point <= 0 || point >= 216) return 0;

    const unsigned int candidate = nativeBindings.siegeTentPointX + point * 32;
    const int x = *reinterpret_cast<const int*>(candidate);
    const int y = *reinterpret_cast<const int*>(candidate + 4);
    if (x < 1 || x >= 399 || y < 1 || y >= 399) return 0;

    const unsigned char* tileMap = reinterpret_cast<const unsigned char*>(nativeBindings.siegeTileMap);
    for (int dy = -1; dy <= 1; ++dy) {
        const int row = *reinterpret_cast<const int*>(nativeBindings.mapRows + (y + dy) * 12);
        for (int dx = -1; dx <= 1; ++dx) {
            const int tile = row + x + dx;
            if (tile < 0 || tile >= TileCapacity) return 0;
            if (*reinterpret_cast<const short*>(tileMap + nativeBindings.siegeTileOccupancyOffset + tile * 2)
                || tileBuilding(tile)) return 0;
        }
    }
    return 1;
}

// The attack-angle caller records the reservation before placeBuilding and
// otherwise orders construction even when admission fails. Roll back only its
// writes; the original finder and native construction remain the owners.
int __cdecl failedSiegeTent(int tribe, int point)
{
    if (tribe <= 0 || tribe >= 1250 || point <= 0 || point >= 216) return 0;
    unsigned char* const group = reinterpret_cast<unsigned char*>(nativeBindings.tribes
        + tribe * nativeBindings.tribeStride);
    const int player = *reinterpret_cast<const int*>(group + 0x2C);
    if (!siegePlacementPolicyEnabled(player)
        || !*reinterpret_cast<const int*>(nativeBindings.siegePlacementFail)) return 0;

    const unsigned int uid = *reinterpret_cast<const unsigned int*>(group + 0x34);
    unsigned char* const current = reinterpret_cast<unsigned char*>(
        nativeBindings.siegeTentPointX + point * 32);
    if (*reinterpret_cast<const int*>(current + 0x10) == tribe
        && *reinterpret_cast<const unsigned int*>(current + 0x14) == uid) {
        *reinterpret_cast<int*>(current + 0x10) = 0;
        *reinterpret_cast<unsigned int*>(current + 0x14) = 0;
        *reinterpret_cast<int*>(current + 0x18) = 0;
    }

    const unsigned int index = nativeBindings.siegeTribeIndexOffset;
    const unsigned short previous = *reinterpret_cast<const unsigned short*>(group + index + 2);
    *reinterpret_cast<unsigned short*>(group + index) = previous < 216 ? previous : 0;
    if (previous > 0 && previous < 216) {
        unsigned char* const old = reinterpret_cast<unsigned char*>(
            nativeBindings.siegeTentPointX + previous * 32);
        if (*reinterpret_cast<const int*>(old + 0x10) == 0
            && *reinterpret_cast<const unsigned int*>(old + 0x14) == 0) {
            *reinterpret_cast<int*>(old + 0x10) = tribe;
            *reinterpret_cast<unsigned int*>(old + 0x14) = uid;
        }
    }
    return 1;
}

// Replaces only the native footprint tile check call. All terrain, ownership,
// access and placement decisions still run through the original checker.
int __fastcall checkedSiegeTile(void* tileMap, void*, int tile, int player, int command, int flags)
{
    if (siegeConstruction(command) && tile >= 0 && tile < 160000
        && siegePlacementPolicyEnabled(player)) {
        const short unit = *reinterpret_cast<const short*>(
            reinterpret_cast<const unsigned char*>(tileMap)
                + nativeBindings.siegeTileOccupancyOffset + tile * 2);
        if (unit > 0 && unit < static_cast<int>(nativeBindings.unitCapacity)) {
            const unsigned int record = nativeBindings.unitRecords + unit * 0x490;
            const int owner = *reinterpret_cast<const short*>(record + 0x96);
            const int dying = *reinterpret_cast<const short*>(record + 0x2A0);
            // The native placement path can delete any friendly unit on the
            // footprint, including a waiting engineer or an existing engine.
            if (owner == player && dying == 0) return 1;
        }
    }
    return reinterpret_cast<TileCheck>(nativeBindings.originalSiegeTileCheck)(
        tileMap, tile, player, command, flags);
}

} // namespace SHC141
} // namespace AicTactics
