#ifndef AIC_TACTICS_LORD_HUNT_HPP
#define AIC_TACTICS_LORD_HUNT_HPP

namespace AicTactics {
namespace SHC141 {

// Lord hunt settings, indexed by installed AIC character 1..16. Each value is
// 0 (use the module setting) or the character's choice + 1:
// lordHuntRetarget 0 off, 1 on; lordHuntSiege 0 hiding castle, 1 home castle;
// lordHuntSwitch, lordHuntShare and lordHuntSplit are percentages 0..100.
extern int lordHuntRetarget[17];
extern int lordHuntSiege[17];
extern int lordHuntSwitch[17];
extern int lordHuntShare[17];
extern int lordHuntSplit[17];
extern int lordHuntRetargetFallback;
extern int lordHuntSiegeFallback;
extern int lordHuntSwitchFallback;
extern int lordHuntShareFallback;
extern int lordHuntSplitFallback;

enum LordHuntPhase {
    LordHuntHidingDecided = 1,  // the attack follows the lord to a hiding castle
    LordHuntSwitchedBack = 2,   // the attack left a hiding castle at least once
    LordHuntOver = 4,           // both hunt waves are spent
    LordHuntLaunched = 8        // followed from its launch (state 2), not yet judged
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
    int peak;                   // largest attack army of this attack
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

// The area pairs the lord hunt tested per player. A sweep tests every pair
// asked for again; one that needs more than an AI update's budget goes on at
// the next update, and until then the pairs it has not tested again keep their
// last result. Every load, new game and attack end clears them.
const int LordHuntReachPairs = 64;
struct LordHuntReach {
    int player;
    int queries;                          // pairs tested in this AI update
    int skipped;                          // a pair never tested was left for the budget
    int pending;                          // the sweep left a pair for the budget
    unsigned int since;                   // tick the sweep started
    int count;
    int from[LordHuntReachPairs];
    int to[LordHuntReachPairs];
    int result[LordHuntReachPairs];       // 1: a walking route, 2: a route with climbing links
    unsigned int tick[LordHuntReachPairs];
};
extern LordHuntReach lordHuntReach[9];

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
// The castle an attack on `opponent` sieges: the hiding castle while a
// redirect for that opponent is active, otherwise the opponent's own.
int lordHuntSiegeCastle(int player, int opponent);
// The native breached castle orders failed to move the first attack group to
// the target's lord: 1 sends that group and the next ones against the castle
// of an attack lord hunt follows while the native keep tests find it open;
// 0 keeps the native end of the orders.
int __cdecl lordHuntBreachOpen(int player);

} // namespace SHC141
} // namespace AicTactics
#endif
