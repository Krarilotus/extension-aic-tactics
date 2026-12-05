#include "aic_tactics/runtime.hpp"
#include <cassert>
#include <cstring>

namespace AicTactics { namespace SHC141 {
CharacterConfiguration configurations[17];
NativeBindings nativeBindings;
int siegeHarassPolicy[17];
int siegeHarassFallback;
int __cdecl isReserveUnit(int) { return 0; }
int reserveEngineerGroup(int) { return 0; }
}}

using namespace AicTactics::SHC141;

namespace {
unsigned char players[9 * 0x39F4 + 0x2304];
unsigned char units[80 * 0x490];
unsigned char tiles[0x23D7E0 + 80400 * 2];
unsigned char tribes[1250 * 0x334];
unsigned char buildings[5 * 0x32C + 0x14];
unsigned char aicRecords[16 * 676];
unsigned char points[216 * 32];
unsigned char rows[400 * 12];
int placementFail;
int originalCalls;
int resourceCalls;
int resourceResult;
int checkedPlayer;
int checkedCommand;
int placeResult;
int placeCalls;
int popCalls;
int addCalls;
int crewMembers[4];
int placedTent;
int batchCalls;
int tentCommands[6] = {190, 191, 192, 193, 194, 358};
// The batch's engine table directly precedes its crew table.
int tentTables[12] = {39, 40, 58, 59, 60, 77, 2, 3, 4, 4, 1, 2};
unsigned short areaMap[2] = {0, 1};
bool orphanMode;
void setShort(unsigned char* memory, unsigned int offset, short value);

int __fastcall originalTile(void*, void*, int, int, int, int)
{
    ++originalCalls;
    return 0;
}

int __fastcall checkResources(void*, void*, int command, int player, int sound)
{
    assert(sound == 0);
    ++resourceCalls;
    checkedPlayer = player;
    checkedCommand = command;
    return resourceResult;
}

int __fastcall originalPlace(void*, void*, int tribe, int command, unsigned int distance,
    int instruction)
{
    assert(tribe == 1 && command == 190 && distance == 60 && instruction == 15);
    ++placeCalls;
    // A placed tent (building 1) whose instruction 15 admits each member; all stand at its entrance.
    placedTent = placeResult ? 1 : 0;
    for (int index = 0; placeResult && index < *reinterpret_cast<short*>(tribes + 0x334 + 0x5C); ++index) {
        setShort(units, crewMembers[index] * 0x490 + 0x2C0, 8);
        setShort(units, crewMembers[index] * 0x490 + 0x336, 1);
    }
    return placeResult;
}

int __fastcall sameArea(void*, void*, int player, int to, int from, int mode)
{
    assert(player == 1 && to == from && mode == 0);
    return 1;
}

int __fastcall popCrew(void*, void*, int tribe)
{
    assert(tribe == 1);
    ++popCalls;
    short& size = *reinterpret_cast<short*>(tribes + 0x334 + 0x5C);
    if (size <= 0) return 0;
    const int unit = crewMembers[--size];
    setShort(units, unit * 0x490 + 0x2D8, 0);
    return unit;
}

int __fastcall addCrew(void*, void*, unsigned int unit, int tribe)
{
    assert(unit > 0 && unit < 4 && (tribe == 1 || tribe == 2));
    ++addCalls;
    short& size = *reinterpret_cast<short*>(tribes + tribe * 0x334 + 0x5C);
    ++size;
    setShort(units, unit * 0x490 + 0x2D8, static_cast<short>(tribe));
    return 1;
}

void __fastcall originalBatch(void*, void*, int player)
{
    ++batchCalls;
    if (player != 1) return;
    if (orphanMode) {
        setShort(units, 2 * 0x490 + 0x2D8, 0);
        setShort(tribes, 2 * 0x334 + 0x5C, 1);
        return;
    }
    // The batch pops its crews from the attack engineer tribe (tribe 2).
    short crew = 0;
    for (int unit = 2; unit < 80 && crew < 2; ++unit) {
        if (*reinterpret_cast<short*>(units + unit * 0x490 + 0x2D8) != 2) continue;
        crewMembers[crew++] = unit;
        setShort(units, unit * 0x490 + 0x2D8, 1);
        --*reinterpret_cast<short*>(tribes + 2 * 0x334 + 0x5C);
    }
    setShort(tribes, 0x334 + 0x5C, crew);
    for (int index = 0; index < 2; ++index)
        placeSiegeTentAndRecoverEngineers(0, 0, 1, 190, 60, 15);
}

int __fastcall indexedCrew(void*, void*, int tribe, int index)
{
    if (tribe == 1) {
        assert(index >= 0 && index < 4);
        return crewMembers[index];
    }
    assert(tribe == 2 && index >= 0 && index < 64);
    for (int unit = 2; unit < 80; ++unit)
        if (*reinterpret_cast<short*>(units + unit * 0x490 + 0x2D8) == 2 && index-- == 0) return unit;
    return 0;
}

void setShort(unsigned char* memory, unsigned int offset, short value)
{
    *reinterpret_cast<short*>(memory + offset) = value;
}
void setInt(unsigned char* memory, unsigned int offset, int value)
{
    *reinterpret_cast<int*>(memory + offset) = value;
}
// Engineers 2 and 3 as the two free members of the attack engineer tribe.
void freeSource()
{
    for (int unit = 2; unit < 4; ++unit) {
        setShort(units, unit * 0x490 + 0x2C0, 0);
        setShort(units, unit * 0x490 + 0x2D8, 2);
    }
    setShort(tribes, 2 * 0x334 + 0x5C, 2);
}
}

int main()
{
    std::memset(players, 0, sizeof(players));
    std::memset(units, 0, sizeof(units));
    std::memset(tiles, 0, sizeof(tiles));
    nativeBindings.players = reinterpret_cast<unsigned int>(players);
    nativeBindings.unitRecords = reinterpret_cast<unsigned int>(units);
    nativeBindings.unitCapacity = 80;
    nativeBindings.siegeTileOccupancyOffset = 0x23D7E0;
    nativeBindings.originalSiegeTileCheck = reinterpret_cast<unsigned int>(&originalTile);
    nativeBindings.siegeTileMap = reinterpret_cast<unsigned int>(tiles);
    nativeBindings.siegeTentPointX = reinterpret_cast<unsigned int>(points);
    nativeBindings.tribes = reinterpret_cast<unsigned int>(tribes);
    nativeBindings.tribeStride = 0x334;
    nativeBindings.mapRows = reinterpret_cast<unsigned int>(rows);
    nativeBindings.siegeTribeIndexOffset = 0x2D8;
    nativeBindings.siegePlacementFail = reinterpret_cast<unsigned int>(&placementFail);
    nativeBindings.siegeResourceCheck = reinterpret_cast<unsigned int>(&checkResources);
    nativeBindings.gameState = 1;
    nativeBindings.buildings = reinterpret_cast<unsigned int>(buildings);
    nativeBindings.buildingCapacity = 5;
    nativeBindings.aicRecords = reinterpret_cast<unsigned int>(aicRecords);
    nativeBindings.siegeAssaultBatch = reinterpret_cast<unsigned int>(&originalBatch);
    nativeBindings.siegeGetUnitForIndex = reinterpret_cast<unsigned int>(&indexedCrew);
    setInt(buildings, 8, 5);
    nativeBindings.siegePlaceTent = reinterpret_cast<unsigned int>(&originalPlace);
    nativeBindings.siegeAnglePlacedBuilding = reinterpret_cast<unsigned int>(&placedTent);
    nativeBindings.siegeTentCommands = reinterpret_cast<unsigned int>(tentCommands);
    nativeBindings.siegeTentCrews = reinterpret_cast<unsigned int>(tentTables + 6);
    nativeBindings.areaMap = reinterpret_cast<unsigned int>(areaMap);
    nativeBindings.areaRoute = reinterpret_cast<unsigned int>(&sameArea);
    nativeBindings.popUnitFromTribe = reinterpret_cast<unsigned int>(&popCrew);
    nativeBindings.addUnitToTribe = reinterpret_cast<unsigned int>(&addCrew);
    for (int unit = 1; unit < 80; ++unit) setInt(units, unit * 0x490 + 0xD4, 1);
    setInt(players, 1 * 0x39F4 + 0x2300, 2);
    setInt(players, 2 * 0x39F4 + 0x2300, 3);
    setShort(tiles, 0x23D7E0, 1);
    setShort(units, 1 * 0x490 + 0x8E, 39);
    setShort(units, 1 * 0x490 + 0x96, 1);

    // Two AIs with opposite explicit choices can coexist. An absent value
    // inherits the module fallback, and disabling never changes native calls.
    safePlacementFallback = 1;
    assert(checkedSiegeTile(tiles, 0, 0, 1, 190, 0) == 1 && originalCalls == 0);
    configurations[1].safeSiegePlacement = 2;
    assert(checkedSiegeTile(tiles, 0, 0, 1, 190, 0) == 0 && originalCalls == 1);
    configurations[2].safeSiegePlacement = 1;
    setShort(units, 1 * 0x490 + 0x96, 2);
    assert(checkedSiegeTile(tiles, 0, 0, 2, 190, 0) == 1 && originalCalls == 1);
    safePlacementFallback = 0;
    configurations[1].safeSiegePlacement = 0;
    assert(checkedSiegeTile(tiles, 0, 0, 1, 190, 0) == 0 && originalCalls == 2);
    configurations[1].safeSiegePlacement = 1;
    setShort(units, 1 * 0x490 + 0x96, 1);
    assert(checkedSiegeTile(tiles, 0, 0, 1, 190, 0) == 1 && originalCalls == 2);
    assert(checkedSiegeTile(tiles, 0, 0, 1, 210, 0) == 1 && originalCalls == 2);
    assert(checkedSiegeTile(tiles, 0, 0, 1, 358, 0) == 1 && originalCalls == 2);
    setShort(units, 1 * 0x490 + 0x8E, 30);
    assert(checkedSiegeTile(tiles, 0, 0, 1, 190, 0) == 1 && originalCalls == 2);
    setShort(units, 1 * 0x490 + 0x8E, 39);
    setShort(units, 1 * 0x490 + 0x2A0, 1);
    assert(checkedSiegeTile(tiles, 0, 0, 1, 190, 0) == 0 && originalCalls == 3);
    setShort(units, 1 * 0x490 + 0x2A0, 0);
    assert(checkedSiegeTile(tiles, 0, 0, 1, 189, 0) == 0 && originalCalls == 4);
    assert(checkedSiegeTile(tiles, 0, 160000, 1, 190, 0) == 0 && originalCalls == 5);

    // The search should skip an occupied candidate and keep searching. A
    // different personality can explicitly retain the native selector.
    setInt(tribes, 0x334 + 0x2C, 1);
    setInt(points, 32, 10);
    setInt(points, 36, 10);
    for (int y = 0; y < 400; ++y) setInt(rows, y * 12, y * 100);
    configurations[1].safeSiegePlacement = 1;
    assert(siegeTentCandidateAllowed(1, 1) == 1);
    const int neighbor = 9 * 100 + 9;
    setShort(tiles, 0x23D7E0 + neighbor * 2, 1);
    assert(siegeTentCandidateAllowed(1, 1) == 0);
    setShort(tiles, 0x23D7E0 + neighbor * 2, 0);
    setShort(tiles, 0x2029B0 + neighbor * 2, 3);
    assert(siegeTentCandidateAllowed(1, 1) == 0);
    setInt(tribes, 0x334 + 0x2C, 2);
    configurations[2].safeSiegePlacement = 2;
    assert(siegeTentCandidateAllowed(1, 1) == 1);
    assert(siegeTentCandidateAllowed(1, 216) == 1);
    assert(siegeTentCandidateAllowed(0, 216) == 1);
    configurations[2].safeSiegePlacement = 0;
    assert(siegeTentCandidateAllowed(1, 1) == 1);
    setInt(tribes, 0x334 + 0x2C, 1);
    setInt(points, 32, 0);
    assert(siegeTentCandidateAllowed(1, 1) == 0);

    // A failed final native admission must undo only the new reservation and
    // must not issue a construction order for building zero.
    setInt(tribes, 0x334 + 0x34, 42);
    setShort(tribes, 0x334 + 0x2D8, 1);
    setShort(tribes, 0x334 + 0x2DA, 2);
    setInt(points, 32 + 0x10, 1);
    setInt(points, 32 + 0x14, 42);
    setInt(points, 32 + 0x18, 3);
    placementFail = 0;
    assert(failedSiegeTent(1, 1) == 0);
    assert(*reinterpret_cast<int*>(points + 32 + 0x10) == 1);
    placementFail = 1;
    assert(failedSiegeTent(1, 1) == 1);
    assert(*reinterpret_cast<int*>(points + 32 + 0x10) == 0);
    assert(*reinterpret_cast<int*>(points + 32 + 0x14) == 0);
    assert(*reinterpret_cast<int*>(points + 32 + 0x18) == 0);
    assert(*reinterpret_cast<int*>(points + 64 + 0x10) == 1);
    assert(*reinterpret_cast<int*>(points + 64 + 0x14) == 42);
    assert(*reinterpret_cast<short*>(tribes + 0x334 + 0x2D8) == 2);
    configurations[1].safeSiegePlacement = 2;
    setInt(points, 32 + 0x10, 1);
    assert(failedSiegeTent(1, 1) == 0);
    assert(*reinterpret_cast<int*>(points + 32 + 0x10) == 1);

    siegePaymentFallback = 0;
    siegePaymentPolicy[1] = 1;
    resourceResult = 0;
    assert(siegeResourceAdmission(1, 190) == 0 && resourceCalls == 1);
    assert(checkedPlayer == 1 && checkedCommand == 190);
    assert(siegePaymentEnabledForGoldOffset(0x39F4) == 1);
    assert(siegeResourceAdmission(1, 210) == 0 && resourceCalls == 2);
    assert(checkedCommand == 210);
    siegePaymentPolicy[1] = 2;
    assert(siegeResourceAdmission(1, 190) == 1 && resourceCalls == 2);
    assert(siegePaymentEnabledForGoldOffset(0x39F4) == 0);
    siegePaymentPolicy[1] = 0;
    siegePaymentFallback = 1;
    resourceResult = 1;
    assert(siegeResourceAdmission(1, 190) == 1 && resourceCalls == 3);
    assert(siegePaymentEnabledForGoldOffset(0x39F4) == 1);
    assert(siegeResourceAdmission(1, 189) == 1 && resourceCalls == 3);
    assert(siegeResourceAdmission(0, 190) == 1 && resourceCalls == 3);
    assert(siegePaymentEnabledForGoldOffset(0x39F4 + 1) == 0);

    // The assault caller ignores a failed placement. Release only its newly
    // selected engineer crew back to the batch, and leave successful
    // construction and explicit native policy untouched.
    siegePaymentFallback = 0;
    siegePaymentPolicy[1] = 2;
    safePlacementFallback = 0;
    configurations[1].safeSiegePlacement = 1;
    setInt(tribes, 0x334 + 0x2C, 1);
    setShort(tribes, 0x334 + 0x40, 2);
    setInt(tribes, 2 * 0x334 + 0x2C, 1);
    setInt(tribes, 2 * 0x334 + 0x34, 77);
    setShort(tribes, 2 * 0x334 + 0x40, 2);
    setShort(players, 0x39F4 + 0x3130, 2);
    setInt(players, 0x39F4 + 0x32E4, 77);
    setShort(units, 2 * 0x490 + 0x8E, 30);
    setShort(units, 2 * 0x490 + 0x8C, 2);
    setShort(units, 2 * 0x490 + 0x96, 1);
    setShort(units, 2 * 0x490 + 0x42A, 10);
    setShort(units, 2 * 0x490 + 0x2D8, 2);
    setInt(units, 2 * 0x490 + 0x3C8, 100);
    setInt(units, 2 * 0x490 + 0x2E4, 77);
    setShort(units, 3 * 0x490 + 0x8E, 30);
    setShort(units, 3 * 0x490 + 0x8C, 2);
    setShort(units, 3 * 0x490 + 0x96, 1);
    setShort(units, 3 * 0x490 + 0x42A, 10);
    setShort(units, 3 * 0x490 + 0x2D8, 2);
    setInt(units, 3 * 0x490 + 0x3C8, 100);
    setInt(units, 3 * 0x490 + 0x2E4, 77);
    crewMembers[0] = 2;
    crewMembers[1] = 3;
    setShort(tribes, 0x334 + 0x5C, 2);
    setShort(tribes, 2 * 0x334 + 0x5C, 0);
    placeResult = 0;
    assert(placeSiegeTentAndRecoverEngineers(0, 0, 1, 190, 60, 15) == 0);
    assert(placeCalls == 1 && popCalls == 2 && addCalls == 0 && releasedSiegeCrew == 2);
    assert(*reinterpret_cast<short*>(tribes + 0x334 + 0x5C) == 0);
    assert(*reinterpret_cast<short*>(units + 2 * 0x490 + 0x2D8) == 0);
    setShort(tribes, 0x334 + 0x5C, 2);
    placeResult = 1;
    assert(placeSiegeTentAndRecoverEngineers(0, 0, 1, 190, 60, 15) == 1);
    assert(placeCalls == 2 && popCalls == 2 && addCalls == 0 && releasedSiegeCrew == 2);
    placeResult = 0;
    configurations[1].safeSiegePlacement = 2;
    assert(placeSiegeTentAndRecoverEngineers(0, 0, 1, 190, 60, 15) == 0);
    assert(placeCalls == 3 && popCalls == 2 && addCalls == 0);
    releasedSiegeCrew = 0;

    // A two-entry native composition repeats while free attack engineers
    // remain; a complete batch with no successful construction stops.
    setInt(aicRecords, 0x214, 39);
    setInt(aicRecords, 0x218, 39);
    setInt(aicRecords, 0x21C, 0);
    largeSiegeFallback = 0;
    largeSiegePolicy[1] = 1;
    freeSource();
    placeResult = 1;
    batchCalls = 0;
    const int before = placeCalls;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 1 && placeCalls - before == 2);
    largeSiegePolicy[1] = 2;
    batchCalls = 0;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 1);
    largeSiegePolicy[2] = 1;
    batchCalls = 0;
    buildLargerSiegeForce(0, 0, 2);
    assert(batchCalls == 1); // Player two has no authored siege composition.
    largeSiegePolicy[1] = 1;
    setShort(tribes, 2 * 0x334 + 0x5C, 0);
    batchCalls = 0;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 1); // Without a source roster the game's batch runs once.
    freeSource();
    placeResult = 0;
    batchCalls = 0;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 1);
    placeResult = 1;
    freeSource();
    orphanMode = true;
    batchCalls = 0;
    const int beforeRestore = addCalls;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 1 && addCalls == beforeRestore + 1);
    assert(*reinterpret_cast<short*>(units + 2 * 0x490 + 0x2D8) == 2);
    orphanMode = false;
    // Fifty living attack engineers admit fifty successful engines without a
    // global cap. The native batch still chooses each engine.
    setShort(tribes, 2 * 0x334 + 0x5C, 50);
    for (int id = 2; id < 52; ++id) {
        setShort(units, id * 0x490 + 0x8C, 2);
        setShort(units, id * 0x490 + 0x8E, 30);
        setShort(units, id * 0x490 + 0x96, 1);
        setShort(units, id * 0x490 + 0x42A, 10);
        setShort(units, id * 0x490 + 0x2D8, 2);
        setInt(units, id * 0x490 + 0x2E4, 77);
        setInt(units, id * 0x490 + 0x3C8, 100);
    }
    batchCalls = 0;
    const int beforeFifty = placeCalls;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 25 && placeCalls - beforeFifty == 50);
    freeSource();
    for (int id = 1249; id > 0; id -= 8)
        setShort(tribes, id * 0x334 + 0x40, 2);
    batchCalls = 0;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls == 0);
    // Two free native tribes hold a partial authored batch; one of them stays
    // free for the attack engineer tribe.
    setShort(tribes, 1 * 0x334 + 0x40, 0);
    setShort(tribes, 1249 * 0x334 + 0x40, 0);
    batchCalls = 0;
    buildLargerSiegeForce(0, 0, 1);
    assert(batchCalls > 0);
    return 0;
}
