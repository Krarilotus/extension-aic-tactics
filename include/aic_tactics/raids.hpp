#ifndef AIC_TACTICS_RAIDS_HPP
#define AIC_TACTICS_RAIDS_HPP

#include "aic_tactics/army.hpp"

namespace AicTactics {
namespace SHC141 {

enum RaidPolicy { NativeRaids, NearestReachableRaid, OpportunisticRaid, RandomNearbyRaid };
enum RaidFocus { AnyRaidFocus, FoodRaidFocus, IndustryRaidFocus, HighValueRaidFocus };
enum RaidRisk { LowRaidRisk, MediumRaidRisk, HighRaidRisk };
enum RaidScope { PrimeRaidTarget, AnyRaidEnemy };
struct RaidConfiguration {
    int policy;
    int groups;
    int minimumSize;
    int focus;
    int risk;
    int scope;
};
struct RaidGroup {
    ReserveGroup tribe;
    int building;
    unsigned int buildingUID;
    int pathCursor;
};
struct RaidState {
    int decisionGroup;
    // Raiders in the AI's split raid groups that the last native raid census
    // counted, and whether the native raid census (+0x30EC) leaves them out.
    int share;
    int basis;
    unsigned int retargetPending;
    RaidGroup groups[4];
};
struct RaidGroupCensus { int combatants; int power; };
extern RaidState raidStates[9];
extern RaidGroupCensus raidGroupCensus[9][4];
extern int raidUnitPower[9][1024];
extern int raidStaticDefenses[9][1024];
extern unsigned int raidBuildingCensusTick;
extern int raidBuildingCensusValid;
// 1 once every raid hook is installed; the raid policies act only then.
extern int raidCountActive;
bool raidPoliciesEnabled();
void rejoinStrayRaiders(void* aic, int player);
void resetRaidUnitCensus();
void countRaidUnit(int unit, int power);
// Counts a unit of the native unit census that the native raid census counts
// and that belongs to a split raid group.
void countRaidShare(int unit);
// After the native unit census, for a player whose records stay: the native
// raid census leaves out the AI's split raiders while its raid policy acts.
void publishRaidShare(int player);
// After restoring saved raid records, once before the first AI update: brings
// each player's native raid census to its current basis. `legacy` is 1 for
// records of an earlier format, whose census counted every raider.
void __cdecl normalizeRaidCount(int legacy);
// The raiders the native strength sum adds to the native raid census of the
// player at `playerOffset` in the player records.
int __cdecl raidStrengthShare(int playerOffset);
void __cdecl resetRaidBuildingCensus();
void __cdecl countRaidBuilding(int building);
void __cdecl completeRaidBuildingCensus();
// The native activity check before a raid slot's target choice and raid order,
// and before a moving raid slot's raid move. For an AI whose raid policy acts,
// an idle slot is released to the split groups (1) when the raiders at home
// reach the native raid maximum and a split group can take them; otherwise it
// takes the native gathering branch (2).
int __fastcall admitRaidSlot(void* aic, void*, int group, int slot, int engaged);
// Hands back the split raid groups of an AI whose raid policy does not act.
void returnSplitRaidGroups(void* aic, int player);
// After the native raid update: moves the released raiders into the split
// groups and runs one group's target decision.
void updateSplitRaids(void* aic, int player);

} // namespace SHC141
} // namespace AicTactics
#endif
