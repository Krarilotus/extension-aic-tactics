#ifndef AIC_TACTICS_COMBAT_HPP
#define AIC_TACTICS_COMBAT_HPP

#include "aic_tactics/targets.hpp"
#include "aic_tactics/incidents.hpp"

namespace AicTactics {
namespace SHC141 {

struct CombatConfiguration {
    TargetConfig targeting;
    int activation;
    ProvocationRules provocation;
};

struct PlayerCensus {
    int troops;
    int lord;
    int lordUID;
    int homePower[9];
};

extern PlayerCensus combatCensus[9];
extern unsigned int combatCensusTick;
extern int combatCensusValid;
inline bool combatCensusFresh(unsigned int tick) { return combatCensusValid && tick - combatCensusTick <= 1; }
extern IncidentState incidents[9];
extern TargetState targetStates[9];
extern int targetLifecycle[9];
extern int legacyTargetPolicy;
extern unsigned int originalUnitDamage;
extern unsigned int originalEntityDamage;
extern unsigned int originalFireDamage;

void __cdecl resetCombatCensus();
void __cdecl countCombatUnit(int unit);
void __cdecl completeCombatCensus();
bool qualifyingHomeThreat(int player);
bool offensiveActionsAllowed(int player);
bool targetPolicyActive(int player);
bool committedAttackActive(int player);
bool readTargetContext(int player, TargetContext& context);
// The player's census lord while that unit is still alive with the same UID; 0 otherwise.
int liveCensusLord(int player);
// The opponent of an accepted ally attack order while the asker's and the opponent's lords live; 0 otherwise.
int allyOrder(int player);
int __fastcall observedUnitDamage(void* units, void*, int attacker, int victim);
int __fastcall observedEntityDamage(void* units, void*, int victim, int entity, int third);
int __fastcall observedFireDamage(void* units, void*, int victim, int owner, int third);
void __fastcall selectOpponent(void* aic, void*, int player);
void __fastcall updateOffensiveArmy(void* aic, void*, int player);
void __fastcall updateOffensiveRaids(void* aic, void*, int player);
void __fastcall returnFromAttack(void* aic, void*, int player);
int __cdecl commitOpponent(int player);
int __cdecl preserveRandomWaveRequirement(int playerOffset);
// Main attack rally settings, indexed by AIC character 1..16: 0 uses the
// module setting (0 off, 1 on), else the character's choice + 1.
extern int crossFords[17];
extern int defenceDistances[17];
extern int crossFordsFallback;
extern int defenceDistancesFallback;
// Whether the native distance fill of this player crosses fords.
int __cdecl crossesFords(int player);
// Around the native distance fill of attack state 1's approach plan (the AI's
// phase already 2), for an AI with defenceDistances: the target's dangerous
// defence patterns join its castle zone (AIZoneLayer 1) the fill starts from,
// and get their values back after it.
void __cdecl seedApproachDefences(unsigned char* zone, int player);
void __cdecl restoreApproachDefences(unsigned char* zone);

} // namespace SHC141
} // namespace AicTactics
#endif
