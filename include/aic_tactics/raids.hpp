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
    int stagingGroup;
    int stagingWord;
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
bool raidPoliciesEnabled();
void rejoinStrayRaiders(void* aic, int player);
void resetRaidUnitCensus();
void countRaidUnit(int unit, int power);
// The native raid census of an AI with a raid policy counts only the raiders
// in its raid slots.
void completeRaidUnitCensus();
void __cdecl resetRaidBuildingCensus();
void __cdecl countRaidBuilding(int building);
void __cdecl completeRaidBuildingCensus();
// The native raid order of a raid slot group. For an AI with a raid policy
// whose raiders have a split group to join, the slot is released to the split
// groups instead; the native update keeps its target and countdown writes.
void __fastcall orderRaidSlot(void* units, void*, int group, int order, int building, unsigned int uid, int queued);
// The native activity check before a moving raid slot's raid move. An idle
// slot is released to the split groups as at the raid order and gets no move.
int __fastcall divertRaidMove(void* aic, void*, int group, int slot, int engaged);
// Hands back the split raid groups of an AI that now raids natively.
void returnNativeRaidGroups(void* aic, int player);
// After the native raid update: moves the troops of the released raid slots
// into the split groups and runs one group's target decision.
void updateSplitRaids(void* aic, int player);

} // namespace SHC141
} // namespace AicTactics
#endif
