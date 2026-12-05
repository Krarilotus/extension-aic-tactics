#ifndef AIC_TACTICS_ARMY_HPP
#define AIC_TACTICS_ARMY_HPP

namespace AicTactics {
namespace SHC141 {

enum AttackPreparation { NativePreparation, PrepareDuringAttack };
struct ReserveGroup { int id; unsigned int uid; };
struct ReserveState {
    int deployed;
    int returning;
    int recruitCursor;
    int transferSlot;
    int transferWord;
    ReserveGroup groups[22];
};
extern ReserveState reserves[9];
extern int reserveGroupOwner[1250];
extern unsigned int reserveGroupUID[1250];
bool reserveRecruitmentActive(int player);
bool reserveRoleAvailable(void* aic, int player, int role);
// A reserve member, or a relief member away through its helper's attacks:
// the native attack army census and tunneller cleanup leave it alone.
int __cdecl isReserveUnit(int unit);
// The reserve's engineer group (slot 18) while it is live, else 0.
int reserveEngineerGroup(int player);
void resetReserveCensus();
void __cdecl restoreReserves();
// After a save is restored whose AIC gave role `from` the unit type that the
// current AIC gives role `to`: the live members of that type in the native
// groups of `from` join the group of `to` that the native selector picks,
// while the native limit and groups of `to` have room; then they take role
// `to` in the native role counters.
void __cdecl reassignRole(int character, int from, int to, int type);
void countReserveUnit(int unit);
void completeReserveCensus();
void prepareArmyUpdate(void* aic, int player);
void finishArmyUpdate(int player, int phaseBefore);
void noteArmyLaunch(int player);
void noteArmyReturn(int player);
bool returnArmyToCampfire(void* aic, int player);
void __fastcall recruitWithReserve(void* aic, void*, int player);
int __fastcall reserveRecruitType(void* aic, void*, int player, int role);

} // namespace SHC141
} // namespace AicTactics
#endif
