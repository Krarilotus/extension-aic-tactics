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
    // Not used; part of the saved record.
    int unused[2];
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
void __cdecl resetRaidBuildingCensus();
void __cdecl countRaidBuilding(int building);
void __cdecl completeRaidBuildingCensus();
// While it lasts, the native raid census of an AI with a raid policy counts
// only the raiders not detached into its split groups: the native raid update
// and recruitment decide the next wave with it. Other readers see the native
// census.
class RaidGateCensus {
public:
    explicit RaidGateCensus(int player);
    ~RaidGateCensus();
private:
    RaidGateCensus(const RaidGateCensus&);
    RaidGateCensus& operator=(const RaidGateCensus&);
    int owner;
    int native;
};
// The same count for the native raid maximum check of the recruitment role
// choice, by the player's offset in the player records.
int __cdecl raidGateCensus(int playerOffset);
// The native activity check before a raid slot's target choice and raid order.
// For an AI with a raid policy, an idle slot that does not keep pursuing its
// live native target is released to the split groups when its update admits a
// wave; it then gets no native target, order or countdown.
int __fastcall admitRaidSlot(void* aic, void*, int group, int slot, int engaged);
// The native activity check before a moving raid slot's raid move. An idle
// slot is released to the split groups as at the target choice and gets no move.
int __fastcall divertRaidMove(void* aic, void*, int group, int slot, int engaged);
// Hands back the split raid groups of an AI that now raids natively.
void returnNativeRaidGroups(void* aic, int player);
// After the native raid update: moves the admitted raiders of the released
// raid slots into the split groups and runs one group's target decision.
void updateSplitRaids(void* aic, int player);

} // namespace SHC141
} // namespace AicTactics
#endif
