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
    // Raiders in the split groups that the last native raid census counted,
    // kept current as raiders transfer.
    int detachedRaiders;
    // Raid slots (bits 0 to 5) whose raid continues natively.
    unsigned int nativeSlots;
    unsigned int retargetPending;
    RaidGroup groups[4];
    // Raiders in those slots that the last native raid census counted, kept
    // current as slots go native.
    int nativeRaiders;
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
// Counts a unit of the native unit census that the native raid census counts
// and that belongs to a split raid group or a raid slot raiding natively.
void countRaidShare(int unit);
void __cdecl resetRaidBuildingCensus();
void __cdecl countRaidBuilding(int building);
void __cdecl completeRaidBuildingCensus();
// While it lasts, the native raid census of an AI with a raid policy counts
// only the raiders not detached into its split groups; with `nextWave`, also
// without the slots whose raid continues natively. The native raid update
// decides with the first count, recruitment with the second. Other readers see
// the native census.
class RaidGateCensus {
public:
    RaidGateCensus(int player, bool nextWave);
    ~RaidGateCensus();
private:
    RaidGateCensus(const RaidGateCensus&);
    RaidGateCensus& operator=(const RaidGateCensus&);
    int owner;
    int native;
};
// The next-wave count for the native raid maximum check of the recruitment
// role choice, by the player's offset in the player records.
int __cdecl raidGateCensus(int playerOffset);
// The native activity check before a raid slot's target choice and raid order,
// and before a moving raid slot's raid move. For an AI with a raid policy, an
// idle slot whose raid does not continue natively waits at home until the
// fresh raiders form a wave, then is released to the split groups; such a slot
// gets no native target, order, move or countdown. A wave without headroom in
// the planned groups raids natively.
int __fastcall admitRaidSlot(void* aic, void*, int group, int slot, int engaged);
// Hands back the split raid groups of an AI that now raids natively.
void returnNativeRaidGroups(void* aic, int player);
// After the native raid update: moves the admitted raiders of the released
// raid slots into the split groups and runs one group's target decision.
void updateSplitRaids(void* aic, int player);

} // namespace SHC141
} // namespace AicTactics
#endif
