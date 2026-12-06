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
    // The target search position, with RaidSearchFailed after a search that
    // found no reachable target.
    int pathCursor;
};
const int RaidSearchFailed = 0x1000;
struct RaidState {
    int decisionGroup;
    // One byte for each ordinary native raid slot (180, 183, 184, 185): the
    // position in the opponent's building list where the search for a
    // reachable target continues, and 0x80 after a search that found none.
    unsigned int nativeSearch;
    // Saved as 0.
    int spare;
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
// 1 once the native raid building choice is hooked and the module setting is on.
extern int raidRetargetFallback;
bool raidPoliciesEnabled();
// A live gatehouse, gate or tower; troops stand up on it.
bool elevatingBuilding(int building);
void rejoinStrayRaiders(void* aic, int player);
void resetRaidUnitCensus();
void countRaidUnit(int unit, int power);
void __cdecl resetRaidBuildingCensus();
void __cdecl countRaidBuilding(int building);
void __cdecl completeRaidBuildingCensus();
// The native activity check before a raid slot's target choice and raid order,
// and before a moving raid slot's raid move. For an AI whose raid policy acts,
// an idle slot is released to new split groups (1) when the raiders at home
// reach two thirds of the native raid maximum and a new group can form;
// otherwise it takes the native gathering branch (2).
int __fastcall admitRaidSlot(void* aic, void*, int group, int slot, int engaged);
// Hands back the split raid groups of an AI whose raid policy does not act.
void returnSplitRaidGroups(void* aic, int player);
// After the native raid update: moves the released raiders into new split
// groups and runs one group's target decision.
void updateSplitRaids(void* aic, int player);
// The native building choice of an ordinary raid slot (180, 183 to 185) of an
// AI that raids natively. A choice the group cannot walk to gives way to a
// reachable raidable building of the same opponent; without one the group
// goes home and the raid gets no building.
int __fastcall chooseRaidBuilding(void* aic, int group, int opponent);

} // namespace SHC141
} // namespace AicTactics
#endif
