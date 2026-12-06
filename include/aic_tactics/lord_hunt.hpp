#ifndef AIC_TACTICS_LORD_HUNT_HPP
#define AIC_TACTICS_LORD_HUNT_HPP

namespace AicTactics {
namespace SHC141 {

// Lord hunt settings, indexed by installed AIC character 1..16. Each value is
// 0 (use the module setting) or the character's choice + 1:
// lordHuntRetarget 0 off, 1 on; lordHuntSiege 0 hiding castle, 1 home castle;
// lordHuntShare and lordHuntSplit are percentages 0..100;
// lordHuntBreachBuildings 0 off, 1 on.
extern int lordHuntRetarget[17];
extern int lordHuntSiege[17];
extern int lordHuntShare[17];
extern int lordHuntSplit[17];
extern int lordHuntBreachBuildings[17];
extern int lordHuntRetargetFallback;
extern int lordHuntSiegeFallback;
extern int lordHuntShareFallback;
extern int lordHuntSplitFallback;
extern int lordHuntBreachBuildingsFallback;
// Building parts of the wall assault, indexed by installed AIC character
// 1..16: 0 uses attackWaveFallback, else the parts + 1. Of every 6 + parts
// target picks, 4 attack walls, 2 towers or gatehouses and the parts
// buildings.
extern int attackBuildingParts[17];
// The module setting: the cycle length 6 + parts, or 0 for the native wall search.
extern int attackWaveFallback;
// Each player's step in its cycle, saved.
extern int attackWaveSteps[9];
// The native searches of the wall assault, thiscall on the troop value state
// with a unit: walls, towers or gatehouses, buildings.
extern unsigned int attackWaveSearches[3];
// The native per-unit wall assault assignment (tribes, tribe, kind), and the
// two native steps that refresh the wall assault's target lists
// (aic, player, 0) and (aic, player).
extern unsigned int lordHuntCycle[3];
// The native target lists rams and siege towers search when their target
// falls (towers and gatehouses, then walls): player 0's list count, each
// player's 0x177BC bytes further.
extern unsigned int siegeEngineLists[2];

enum LordHuntPhase {
    LordHuntHidingDecided = 1,  // the attack has followed the lord to a shelter
    LordHuntKeepsPlace = 2,     // the next attack state 1 leaves the army where it stands
    LordHuntOver = 4,           // both hunt waves fell while they reached the lord
    LordHuntSkipsWait = 8,      // the next attack state 2 marches without waiting for the groups to stand
    LordHuntBreachSplit = 16    // this stay in attack state 6 has split its building share off
};

enum LordHuntSplitOrder { NoSplitOrder, SplitAttacksBuilding, SplitAttacksWall, SplitMoves };

// One AI attack on a human player. Group fields hold a detached group record
// index + 1 (0 = none); `returning` has one bit per detached record this
// feature is handing back to the native role slots.
struct LordHuntState {
    int origin;                 // human player the attack is against
    int originLordUID;
    int host;                   // ally whose castle got the siege; 0 = origin's own
    int splitTo;                // castle the split troops attack; 0 = no split
    int phase;
    int unused;                 // keeps the saved record layout
    int huntGroup;
    int splitGroup;             // melee split troops
    int shooterGroup;           // ranged split troops
    int huntWave;               // 1 the first share, 2 the rest of that army
    int huntSource;             // LordHuntSource of the current hunt
    unsigned int huntOrderTick;
    unsigned int huntClosedTick; // 0 while the way to the lord is open
    int splitOrder;
    int splitSize;
    int returning;
    unsigned int splitSearchTick; // last target search while the split troops walk
    unsigned int shelterTick;   // first update the lord's hiding changed; 0 while it holds
    int shelterHost;            // the castle that change is about
};

enum LordHuntSource { MainArmySource = 0, SplitTroopSource = 1 };

// Filled by the combat census for AIs in attack states 1..6. Candidates are
// unit IDs in census (unit ID) order, tagged with their LordHuntSource.
const int LordHuntCandidateCapacity = 384;
struct LordHuntCensus {
    int attackTroops;
    int candidateCount;
    int candidates[LordHuntCandidateCapacity];
};

extern LordHuntState lordHunts[9];
extern LordHuntCensus lordHuntCensus[9];
extern int lordHuntUnits[9];     // living units other than the lord, per player

// What the target owner writes after the lord hunt update: the castle to
// target (0 leaves it) and the AI attack state to request (0 leaves it,
// 1 plans the attack again, 8 asks for native cleanup).
struct SiegeRetarget {
    int castle;
    int phase;
};

void resetLordHuntCensus();
// Called by the combat census for every living unit of players 1..8.
void countLordHuntUnit(int unit, int player, int type);
// Runs after the native attack state update of an AI player. Under an ally
// order it ends a hunt and returns no change.
SiegeRetarget updateLordHunt(void* aic, int player);
// The wall assault cycle length of an AI player: 6 + its building parts, the
// module setting, or 0 (a human player, or the native wall search).
int __cdecl attackWaveLength(int player);
// Replaces the wall search of the wall assault (thiscall on the troop value
// state, ret 4). With a cycle, the unit's owner takes its next step: steps 0
// to 3 search walls, 4 and 5 towers or gatehouses, the rest buildings.
int __fastcall attackWaveSearch(void* troops, void*, int unit);
// The castle an attack on `opponent` sieges: the hiding castle while a
// redirect for that opponent is active, otherwise the opponent's own.
int lordHuntSiegeCastle(int player, int opponent);
// The native breached castle orders failed to move an attack group to the
// target's lord: 1 lets that group raid the castle and the next groups move
// to him, in an attack lord hunt follows while a native keep test finds the
// castle open and a unit of the attack reaches him; 0 keeps the native end of
// the orders.
int __cdecl lordHuntBreachOpen(int player);
// A native keep test of attack states 4 to 6 found `castle` open to `player`,
// or the orders of attack state 6 are about to start: 1 makes the test fail or
// the orders end with 0, in an attack lord hunt follows while no unit of the
// attack reaches the lord (off his keep), so the wall assault of state 5 goes on.
int __cdecl lordHuntKeepShut(int player, int castle);
// Native attack state 1 is about to move every attack group to the rally by
// the AI's own castle: 1 leaves them where they stand, once, after lord hunt
// moved a marching or assaulting attack to another castle.
int __cdecl lordHuntKeepsPlace(int player);
// Native attack state 2 asks whether enough attack groups stand: 1 once after
// lordHuntKeepsPlace left them where they were, so state 3 marches them from
// there. Their old orders keep them walking, so the native test would wait.
int __cdecl lordHuntSkipsWait(int player);

} // namespace SHC141
} // namespace AicTactics
#endif
