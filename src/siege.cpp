#include "aic_tactics/runtime.hpp"
#include "aic_tactics/groups.hpp"

namespace AicTactics {
namespace SHC141 {

int safePlacementFallback = 1;
int siegePaymentFallback = 0;
int siegePaymentPolicy[17];
int largeSiegeFallback = 0;
int siegeForceMaximumFallback = 0;
int largeSiegePolicy[17];
int siegeForceMaximum[17];

namespace {
typedef int (__thiscall *TileCheck)(void*, int, int, int, int);
typedef int (__thiscall *ResourceCheck)(void*, int, int, int);
typedef int (__thiscall *PlaceTent)(void*, int, int, unsigned int, int);
typedef int (__thiscall *PopUnit)(void*, int);
typedef void (__thiscall *RemoveUnit)(void*, int, int);
typedef int (__thiscall *AddUnit)(void*, unsigned int, int);
typedef void (__thiscall *AssaultBatch)(void*, int);
int activeForcePlayer;
int activeForceMaximum;
int activeForceCount;
int activeForceCrewed;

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

int configuredForceMaximum(int player)
{
    const int encoded = siegeForceMaximum[siegeCharacter(player) - 1];
    return encoded ? encoded - 1 : siegeForceMaximumFallback;
}

int existingWaveEquipment(void* aic, int player, int wave)
{
    typedef int (__thiscall *CountEngines)(void*, int);
    int count = reinterpret_cast<CountEngines>(nativeBindings.siegeUnitCount)(aic, player);
    const int buildingLimit = *reinterpret_cast<const int*>(nativeBindings.buildings + 8);
    for (int id = 1; id < buildingLimit && id < static_cast<int>(nativeBindings.buildingCapacity); ++id) {
        const unsigned int address = nativeBindings.buildings + 0x14 + id * 0x32C;
        const int type = *reinterpret_cast<const short*>(address + 0xD2);
        if ((type == 29 || type == 54 || (type >= 80 && type <= 84))
            && *reinterpret_cast<const short*>(address + 0xD6) == player
            && *reinterpret_cast<const short*>(address + 0xD0) != 3
            && *reinterpret_cast<const int*>(address + 0x2AC) == wave) ++count;
    }
    return count;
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
    int count = 0;
    for (int id = 1250 - player; id > 0; id -= 8) {
        const unsigned int group = nativeBindings.tribes + id * nativeBindings.tribeStride;
        if (*reinterpret_cast<const short*>(group + 0x40) == 0) ++count;
    }
    return count;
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
int ensureAttackEngineerGroup(int player, int excludeTribe)
{
    if (const int source = attackEngineerGroup(player)) return source == excludeTribe ? 0 : source;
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
    int units[64];
};

bool captureSourceCrew(int player, SourceCrew& crew)
{
    crew.source = attackEngineerGroup(player);
    if (!crew.source) return false;
    const unsigned int group = nativeBindings.tribes + crew.source * nativeBindings.tribeStride;
    crew.uid = *reinterpret_cast<const unsigned int*>(group + 0x34);
    crew.count = *reinterpret_cast<const short*>(group + 0x5C);
    if (crew.count <= 0 || crew.count > 64) return false;
    crew.available = 0;
    typedef int (__thiscall *IndexedUnit)(void*, int, int);
    for (int index = 0; index < crew.count; ++index) {
        const int unit = reinterpret_cast<IndexedUnit>(nativeBindings.siegeGetUnitForIndex)(
            reinterpret_cast<void*>(nativeBindings.tribes), crew.source, index);
        if (unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return false;
        crew.units[index] = unit;
        const unsigned int record = nativeBindings.unitRecords + unit * 0x490;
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
    return true;
}

void restoreUnselectedCrew(int player, const SourceCrew& crew)
{
    int target = 0;
    for (int index = 0; index < crew.count; ++index) {
        const unsigned int unit = nativeBindings.unitRecords + crew.units[index] * 0x490;
        if (*reinterpret_cast<const short*>(unit + 0x8C) != 2
            || *reinterpret_cast<const short*>(unit + 0x8E) != 30
            || *reinterpret_cast<const short*>(unit + 0x96) != player
            || *reinterpret_cast<const short*>(unit + 0x42A) != 10
            || *reinterpret_cast<const short*>(unit + 0x2D8) != 0) continue;
        if (!target) {
            target = ensureAttackEngineerGroup(player, 0);
            if (!target) return;
        }
        reinterpret_cast<AddUnit>(nativeBindings.addUnitToTribe)(
            reinterpret_cast<void*>(nativeBindings.tribes), crew.units[index], target);
    }
}

bool siegeConstruction(int command)
{
    return command == 94 || (command >= 190 && command <= 194)
        || command == 210 || command == 211 || command == 358;
}

// A member the native tent order admitted: it targets the placed tent and
// either already stands within the native arrival distance of one tile, or
// the destination setter accepted its walk to the entrance during this order:
// its final goal is the entrance, it walks (state 2) and its current route leg
// starts where it stands. The setter writes the goal before it knows whether a
// path exists, and order 8 is written either way.
bool admittedToTent(int unit, int tent)
{
    const unsigned int record = nativeBindings.unitRecords + unit * 0x490;
    const unsigned int building = buildingAddress(tent);
    const short entryX = *reinterpret_cast<const short*>(building + 0xFE);
    const short entryY = *reinterpret_cast<const short*>(building + 0x100);
    const short x = *reinterpret_cast<const short*>(record + 0xC4);
    const short y = *reinterpret_cast<const short*>(record + 0xC6);
    if (*reinterpret_cast<const short*>(record + 0x2C0) != 8
        || *reinterpret_cast<const short*>(record + 0x336) != tent
        || *reinterpret_cast<const unsigned int*>(record + 0xA0)
            != *reinterpret_cast<const unsigned int*>(building + 0xD8)) return false;
    if (x - entryX <= 1 && entryX - x <= 1 && y - entryY <= 1 && entryY - y <= 1) return true;
    return *reinterpret_cast<const short*>(record + 0xF6) == 2
        && *reinterpret_cast<const short*>(record + 0xEC) == entryX
        && *reinterpret_cast<const short*>(record + 0xEE) == entryY
        && *reinterpret_cast<const short*>(record + 0xCC) == x
        && *reinterpret_cast<const short*>(record + 0xCE) == y;
}

} // namespace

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
// a site, then orders each member into the tent. Its caller ignores a failed
// placement and members the order did not admit, which stay in a tribe with
// no order. Return them to the attack engineer tribe through the native
// membership owner; the next tent or attack can use them. Every placed tent
// counts toward a larger force; a batch continues only while crews get in.
int __fastcall placeSiegeTentAndRecoverEngineers(void* troopValue, void*, int tribe,
    int command, unsigned int distance, int instruction)
{
    if (tribe <= 0 || tribe >= 1250)
        return reinterpret_cast<PlaceTent>(nativeBindings.siegePlaceTent)(
            troopValue, tribe, command, distance, instruction);
    const unsigned int group = nativeBindings.tribes + tribe * nativeBindings.tribeStride;
    const int player = *reinterpret_cast<const int*>(group + 0x2C);
    int result = 0;
    if (!activeForcePlayer || player != activeForcePlayer
        || activeForceCount < activeForceMaximum)
        result = reinterpret_cast<PlaceTent>(nativeBindings.siegePlaceTent)(
            troopValue, tribe, command, distance, instruction);
    if (result && player == activeForcePlayer) ++activeForceCount;
    if (player < 1 || player > 8) return result;
    const int offset = player * 0x39F4;
    if (player != activeForcePlayer && !siegePlacementPolicyEnabled(player)
        && !siegePaymentEnabledForGoldOffset(offset)) return result;
    int size = *reinterpret_cast<const short*>(group + 0x5C);
    if (*reinterpret_cast<const short*>(group + 0x40) != 2 || size <= 0 || size > 16) size = 0;
    int units[16];
    typedef int (__thiscall *IndexedUnit)(void*, int, int);
    for (int index = 0; index < size; ++index) {
        units[index] = reinterpret_cast<IndexedUnit>(nativeBindings.siegeGetUnitForIndex)(
            reinterpret_cast<void*>(nativeBindings.tribes), tribe, index);
        if (units[index] <= 0 || units[index] >= static_cast<int>(nativeBindings.unitCapacity)) {
            size = 0;
            break;
        }
        const unsigned int record = nativeBindings.unitRecords + units[index] * 0x490;
        if (*reinterpret_cast<const short*>(record + 0x8E) != 30
            || *reinterpret_cast<const short*>(record + 0x96) != player
            || *reinterpret_cast<const short*>(record + 0x42A) != 10) {
            size = 0;
            break;
        }
    }
    int stranded = size;
    if (result) {
        const int tent = *reinterpret_cast<const int*>(nativeBindings.siegeAnglePlacedBuilding);
        if (tent <= 0 || tent >= static_cast<int>(nativeBindings.buildingCapacity)) size = 0;
        stranded = 0;
        for (int index = 0; index < size; ++index)
            if (!admittedToTent(units[index], tent)) units[stranded++] = units[index];
        if (player == activeForcePlayer && stranded < size) ++activeForceCrewed;
    }
    if (stranded == 0) return result;
    const int source = ensureAttackEngineerGroup(player, tribe);
    if (!source) return result;
    for (int index = 0; index < stranded; ++index) {
        int unit = units[index];
        if (result)
            reinterpret_cast<RemoveUnit>(nativeBindings.removeUnitFromTribe)(
                reinterpret_cast<void*>(nativeBindings.tribes), unit, tribe);
        else
            unit = reinterpret_cast<PopUnit>(nativeBindings.popUnitFromTribe)(
                reinterpret_cast<void*>(nativeBindings.tribes), tribe);
        if (unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) break;
        reinterpret_cast<AddUnit>(nativeBindings.addUnitToTribe)(
            reinterpret_cast<void*>(nativeBindings.tribes), unit, source);
    }
    return result;
}

// The game's assault batch consumes the eight authored composition entries
// once at the state-2 rally transition. Repeat that same native owner only
// while it constructs equipment and the opted-in AI has wave engineers and
// native tribe capacity left. No array bound, pool or placement owner changes.
void __fastcall buildLargerSiegeForce(void* aic, void*, int player)
{
    const AssaultBatch original = reinterpret_cast<AssaultBatch>(nativeBindings.siegeAssaultBatch);
    if (!largerForceEnabled(player)) { original(aic, player); return; }
    const int configuredMaximum = configuredForceMaximum(player);
    const int character = siegeCharacter(player);
    const int composition = siegeCompositionSize(character);
    if (!composition) { original(aic, player); return; }
    const unsigned int owner = nativeBindings.players + player * 0x39F4;
    const int wave = *reinterpret_cast<const int*>(owner + 0x3924);
    if (wave <= 0) { original(aic, player); return; }
    const int existing = existingWaveEquipment(aic, player, wave);
    if (activeForcePlayer || freePlayerTribes(player) == 0) return;
    SourceCrew crew;
    if (!captureSourceCrew(player, crew)) return;
    const int availableEngineers = crew.available;
    // One engine needs at least one of the currently unassigned attack
    // engineers. The native batch and crew owner decide the actual mix.
    int maximum = existing + availableEngineers;
    if (configuredMaximum > 0 && maximum > configuredMaximum) maximum = configuredMaximum;
    if (existing >= maximum) return;
    activeForcePlayer = player;
    activeForceMaximum = maximum;
    activeForceCount = existing;
    for (int batch = 0; batch < availableEngineers && activeForceCount < maximum; ++batch) {
        // Native placement can use the remaining slots for a partial batch.
        if (freePlayerTribes(player) == 0) break;
        if (batch > 0 && !captureSourceCrew(player, crew)) break;
        const int before = activeForceCrewed;
        original(aic, player);
        restoreUnselectedCrew(player, crew);
        if (activeForceCrewed == before) break;
    }
    activeForcePlayer = 0;
    activeForceMaximum = 0;
    activeForceCount = 0;
    activeForceCrewed = 0;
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
