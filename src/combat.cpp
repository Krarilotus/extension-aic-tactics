#include "aic_tactics/combat.hpp"
#include "aic_tactics/runtime.hpp"
#include "aic_tactics/shc141_damage.hpp"
#include "aic_tactics/groups.hpp"
#include "aic_tactics/lord_hunt.hpp"
#include "aic_tactics/patrols.hpp"
#include "aic_tactics/allies.hpp"
#include <cstring>

namespace AicTactics {
namespace SHC141 {

PlayerCensus combatCensus[9];
unsigned int combatCensusTick;
int combatCensusValid;
IncidentState incidents[9];
TargetState targetStates[9];
int targetLifecycle[9];
int legacyTargetPolicy;
unsigned int originalUnitDamage;
unsigned int originalEntityDamage;
unsigned int originalFireDamage;

namespace {
template<class T> T& at(unsigned int address) { return *reinterpret_cast<T*>(address); }
const unsigned int PlayerStride = 0x39F4;
const unsigned int& Units = nativeBindings.unitRecords;
int homeObservers[9];
int combatValues[80];
typedef void (__thiscall *PlayerAction)(void*, int);
typedef int (__thiscall *PlayerQuery)(void*, int);

int playerValue(int player, unsigned int address) { return at<int>(address + player * PlayerStride); }
const CharacterConfiguration* configuration(int player)
{
    if (player < 1 || player > 8) return 0;
    const int character = playerValue(player, (nativeBindings.players + 0x2300));
    return character >= 2 && character <= 17 ? &configurations[character - 1] : 0;
}

bool militaryPerson(int type)
{
    return type == 5 || (type >= 22 && type <= 30) || type == 37
        || (type >= 70 && type <= 76);
}

bool observesIncidents(int player)
{
    const CharacterConfiguration* config = configuration(player);
    if (!config) return false;
    if (config->combat.activation == AfterProvocation || config->combat.targeting.policy == LastAggressor) return true;
    if (config->recruitment.mode != WeightedRoles) return false;
    for (int index = 0; index < config->recruitment.conditionCount; ++index)
        if ((config->recruitment.conditions[index].requiredFacts
            | config->recruitment.conditions[index].forbiddenFacts) & HomeUnderThreat) return true;
    return false;
}

bool hostile(int player, int other)
{
    return player >= 1 && player <= 8 && other >= 1 && other <= 8 && player != other
        && at<int>(nativeBindings.teams + player * 4) != at<int>(nativeBindings.teams + other * 4);
}

bool atHome(int player, int x, int y)
{
    const int dx = x - playerValue(player, (nativeBindings.players + 0x98));
    const int dy = y - playerValue(player, (nativeBindings.players + 0x9C));
    return dx >= -32 && dx <= 32 && dy >= -32 && dy <= 32 && dx * dx + dy * dy <= 32 * 32;
}

DamageMemory damageMemory()
{
    DamageMemory memory;
    memory.units = reinterpret_cast<const unsigned char*>(Units);
    memory.unitCapacity = nativeBindings.unitCapacity;
    memory.entities = reinterpret_cast<const unsigned char*>(nativeBindings.entities);
    memory.entityCapacity = nativeBindings.entityCapacity;
    memory.teams = reinterpret_cast<const int*>(nativeBindings.teams);
    return memory;
}

bool beginObservedDamage(DamageSource source, int first, int second, DamageProbe& probe)
{
    const int victim = source == UnitDamage ? second : first;
    if (victim <= 0 || victim >= static_cast<int>(nativeBindings.unitCapacity)) return false;
    const int player = at<short>(Units + victim * 0x490 + 0x96);
    return observesIncidents(player) && beginDamage(damageMemory(), source, first, second, probe);
}

void finishObservedDamage(DamageProbe& probe)
{
    DamageObservation damage;
    if (!finishDamage(damageMemory(), probe, damage)) return;
    const CharacterConfiguration* config = configuration(damage.victimOwner);
    if (!config) return;
    IncidentInput input;
    input.tick = at<unsigned int>(nativeBindings.gameTick);
    input.attacker = damage.sourceOwner;
    input.hostile = hostile(damage.victimOwner, damage.sourceOwner) ? 1 : 0;
    input.healthLost = damage.healthLost;
    input.lordDamaged = damage.unitType == 55 ? 1 : 0;
    typedef int (__thiscall *CombatValue)(void*, int);
    input.militaryLossPower = damage.killed && militaryPerson(damage.unitType)
        ? reinterpret_cast<CombatValue>(nativeBindings.combatValue)(reinterpret_cast<void*>(nativeBindings.troopValues), damage.unitType) : 0;
    input.atHome = atHome(damage.victimOwner, damage.x, damage.y) ? 1 : 0;
    input.homeEnemyPower = combatCensusValid && input.tick - combatCensusTick <= 1
        ? combatCensus[damage.victimOwner].homePower[damage.sourceOwner] : 0;
    observeIncident(config->combat.provocation, incidents[damage.victimOwner], input);
}

// A commitment to another opponent ends: the native acceptance of the order
// aborted that attack. An attack under way commits to the ordered opponent.
// For a player whose target policy is active.
void commitToOrder(int player, int opponent, bool attacking, const TargetContext& context)
{
    TargetState& state = targetStates[player];
    if (state.attackActive && state.player == opponent) return;
    if (state.attackActive)
        updateTarget(configuration(player)->combat.targeting, state, FinishAttack, context, nativeRandom, 0);
    targetLifecycle[player] &= ~2;
    if (!attacking) return;
    state.player = opponent;
    state.lordUID = context.players[opponent].lordUID;
    state.attackActive = 1;
}
} // namespace

int allyOrder(int player)
{
    if (playerValue(player, nativeBindings.players + AllyRequest) != AllyAttackOrder) return 0;
    const int opponent = playerValue(player, nativeBindings.players + AllyRequestOpponent);
    return hostile(player, opponent) && liveCensusLord(opponent)
        && liveCensusLord(playerValue(player, nativeBindings.players + AllyRequestAsker)) ? opponent : 0;
}

void __cdecl resetCombatCensus()
{
    resetReserveCensus();
    resetRaidUnitCensus();
    resetSiegeHarassCensus();
    validateDetachedGroups();
    resetLordHuntCensus();
    combatCensusValid = 0;
    std::memset(combatCensus, 0, sizeof(combatCensus));
    bool needsPower = raidPoliciesEnabled();
    for (int player = 1; player <= 8; ++player) {
        homeObservers[player] = observesIncidents(player) || allyReliefWatched(player) ? 1 : 0;
        if (homeObservers[player]) needsPower = true;
        int hostilePlayers[9] = {0};
        for (int other = 1; other <= 8; ++other) hostilePlayers[other] = hostile(player, other) ? 1 : 0;
        forgetFormerEnemies(incidents[player], hostilePlayers);
    }
    if (needsPower) {
        typedef int (__thiscall *CombatValue)(void*, int);
        for (int type = 0; type < 80; ++type)
            combatValues[type] = reinterpret_cast<CombatValue>(nativeBindings.combatValue)(reinterpret_cast<void*>(nativeBindings.troopValues), type);
    }
}

void __cdecl countCombatUnit(int unit)
{
    if (unit <= 0 || unit >= static_cast<int>(nativeBindings.unitCapacity)) return;
    countReserveUnit(unit);
    countSiegeHarassUnit(unit);
    const unsigned int address = Units + unit * 0x490;
    if (at<short>(address + 0x8C) != 2 || at<short>(address + 0x2A0) != 0
        || at<int>(address + 0x3C8) <= 0) return;
    const int player = at<short>(address + 0x96);
    if (player < 1 || player > 8) return;
    const int type = at<short>(address + 0x8E);
    countLordHuntUnit(unit, player, type);
    if (type == 55 && !combatCensus[player].lord) {
        combatCensus[player].lord = unit;
        combatCensus[player].lordUID = at<int>(address + 0x98);
    }
    if (militaryPerson(type)) ++combatCensus[player].troops;
    countRaidUnit(unit, type >= 0 && type < 80 ? combatValues[type] : 0);
    if (type < 0 || type >= 80 || combatValues[type] <= 0) return;
    const int x = at<short>(address + 0xC4), y = at<short>(address + 0xC6);
    for (int observer = 1; observer <= 8; ++observer) {
        if (!homeObservers[observer] || !hostile(observer, player) || !atHome(observer, x, y)) continue;
        const int value = combatValues[type];
        int& power = combatCensus[observer].homePower[player];
        power = value > 0x7FFFFFFF - power ? 0x7FFFFFFF : power + value;
    }
}

void __cdecl completeCombatCensus()
{
    completeReserveCensus();
    configurationLocked = 1;
    combatCensusTick = at<unsigned int>(nativeBindings.gameTick);
    combatCensusValid = 1;
    for (int player = 1; player <= 8; ++player) {
        const CharacterConfiguration* config = configuration(player);
        if (config && !combatCensus[player].lord) {
            std::memset(&incidents[player], 0, sizeof(IncidentState));
            std::memset(&targetStates[player], 0, sizeof(TargetState));
            targetLifecycle[player] = 0;
            std::memset(&reserves[player], 0, sizeof(ReserveState));
            std::memset(&raidStates[player], 0, sizeof(RaidState));
            std::memset(&siegeHarassPlans[player], 0, sizeof(SiegeHarassPlan));
            std::memset(raidGroupCensus[player], 0, sizeof(raidGroupCensus[player]));
            continue;
        }
        if (!config || !targetPolicyActive(player) || !combatCensus[player].lord) continue;
        TargetContext context;
        if (!readTargetContext(player, context)) continue;
        if (targetLifecycle[player] & 2) {
            updateTarget(config->combat.targeting, targetStates[player], FinishAttack, context, nativeRandom, 0);
            targetLifecycle[player] &= ~2;
        }
        if (!(targetLifecycle[player] & 1)) {
            const TargetStatus result = updateTarget(config->combat.targeting, targetStates[player],
                InitializeTargets, context, nativeRandom, 0);
            if (result != InvalidTargetInput && result != TargetRandomFailure) targetLifecycle[player] |= 1;
        }
    }
}

bool qualifyingHomeThreat(int player)
{
    const CharacterConfiguration* config = configuration(player);
    if (!config) return false;
    int hostilePlayers[9] = {0};
    for (int other = 1; other <= 8; ++other) hostilePlayers[other] = hostile(player, other) ? 1 : 0;
    return homeUnderThreat(config->combat.provocation, incidents[player],
        at<unsigned int>(nativeBindings.gameTick), hostilePlayers);
}

bool offensiveActionsAllowed(int player)
{
    const CharacterConfiguration* config = configuration(player);
    return !config || config->combat.activation == ImmediateAttack || incidents[player].awake != 0;
}

bool targetPolicyActive(int player)
{
    const CharacterConfiguration* config = configuration(player);
    return config && (config->combat.targeting.policy != InheritTarget
        || config->combat.targeting.commitment != DefaultCommitment);
}

// A commitment counts only while the target policy is on; a save can restore
// one for an AI whose policy is now off.
bool committedAttackActive(int player)
{
    return player >= 1 && player <= 8 && targetStates[player].attackActive != 0 && targetPolicyActive(player);
}

bool readTargetContext(int player, TargetContext& context)
{
    std::memset(&context, 0, sizeof(context));
    context.owner = player;
    if (player < 1 || player > 8 || !combatCensusValid
        || at<unsigned int>(nativeBindings.gameTick) - combatCensusTick > 1) return false;
    context.nativeFallback = playerValue(player, (nativeBindings.players + 0x2BD8));
    for (int other = 1; other <= 8; ++other) {
        if (!hostile(player, other) || !liveCensusLord(other)) continue;
        const PlayerCensus& census = combatCensus[other];
        Opponent& opponent = context.players[other];
        opponent.eligible = true;
        opponent.lordUID = census.lordUID;
        opponent.population = playerValue(other, (nativeBindings.players + 0x2180));
        opponent.troops = census.troops;
        opponent.combatPower = playerValue(other, (nativeBindings.players + 0x38E8));
        opponent.qualifiedIncident = incidents[player].enemies[other].qualified != 0;
        opponent.incidentAge = at<unsigned int>(nativeBindings.gameTick) - incidents[player].enemies[other].qualifiedTick;
    }
    return true;
}

int liveCensusLord(int player)
{
    if (player < 1 || player > 8) return 0;
    const PlayerCensus& census = combatCensus[player];
    if (census.lord <= 0 || census.lord >= static_cast<int>(nativeBindings.unitCapacity)) return 0;
    const unsigned int lord = Units + census.lord * 0x490;
    if (at<short>(lord + 0x8C) != 2 || at<short>(lord + 0x8E) != 55
        || at<short>(lord + 0x96) != player || at<int>(lord + 0x98) != census.lordUID
        || at<short>(lord + 0x2A0) != 0 || at<int>(lord + 0x3C8) <= 0) return 0;
    return census.lord;
}

int __fastcall observedUnitDamage(void* units, void*, int attacker, int victim)
{
    DamageProbe probe;
    const bool observing = beginObservedDamage(UnitDamage, attacker, victim, probe);
    typedef int (__thiscall *Original)(void*, int, int);
    const int result = reinterpret_cast<Original>(originalUnitDamage)(units, attacker, victim);
    if (observing) finishObservedDamage(probe);
    return result;
}

int __fastcall observedEntityDamage(void* units, void*, int victim, int entity, int third)
{
    DamageProbe probe;
    const bool observing = beginObservedDamage(EntityDamage, victim, entity, probe);
    typedef int (__thiscall *Original)(void*, int, int, int);
    const int result = reinterpret_cast<Original>(originalEntityDamage)(units, victim, entity, third);
    if (observing) finishObservedDamage(probe);
    return result;
}

int __fastcall observedFireDamage(void* units, void*, int victim, int owner, int third)
{
    DamageProbe probe;
    const bool observing = beginObservedDamage(FireDamage, victim, owner, probe);
    typedef int (__thiscall *Original)(void*, int, int, int);
    const int result = reinterpret_cast<Original>(originalFireDamage)(units, victim, owner, third);
    if (observing) finishObservedDamage(probe);
    return result;
}

int __cdecl commitOpponent(int player)
{
    if (!offensiveActionsAllowed(player)) return 0;
    if (!targetPolicyActive(player)) {
        // A commitment restored from a save ends with the native choice.
        std::memset(&targetStates[player], 0, sizeof(TargetState));
        targetLifecycle[player] = 0;
        noteArmyLaunch(player);
        return 1;
    }
    TargetContext context;
    if (!readTargetContext(player, context)) return 0;
    const CharacterConfiguration* config = configuration(player);
    TargetState& state = targetStates[player];
    if (targetLifecycle[player] & 2) {
        updateTarget(config->combat.targeting, state, FinishAttack, context, nativeRandom, 0);
        targetLifecycle[player] &= ~2;
    }
    const int ordered = allyOrder(player);
    if (ordered) commitToOrder(player, ordered, true, context);
    else {
        const TargetStatus status = updateTarget(config->combat.targeting, state,
            state.attackActive ? MaintainAttack : LaunchAttack, context, nativeRandom, 0);
        if (status != TargetSelected && status != TargetUnchanged) return 0;
    }
    if (!state.player) return 0;
    // An ordered attack sets only the siege target, as the native order does.
    if (!ordered) at<int>((nativeBindings.players + 0x2BD4) + player * PlayerStride) = state.player;
    at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = state.player;
    noteArmyLaunch(player);
    return 1;
}

namespace {
// The native, Legacy or policy choice of an opponent for the monthly selection.
void chooseOpponent(void* aic, int player)
{
    // The native selection applies a standing ally order, and clears it once
    // the asker's or the opponent's lord is dead.
    if (!targetPolicyActive(player) || playerValue(player, nativeBindings.players + AllyRequest) == AllyAttackOrder) {
        reinterpret_cast<PlayerAction>(nativeBindings.selectAttackTarget)(aic, player);
        return;
    }
    const CharacterConfiguration* config = configuration(player);
    TargetContext context;
    if (!readTargetContext(player, context)) return;
    TargetState& state = targetStates[player];
    if (state.attackActive) {
        reinterpret_cast<PlayerAction>(nativeBindings.computeNervousness)(aic, player);
        if (updateTarget(config->combat.targeting, state, MaintainAttack, context, nativeRandom, 0)
            == TargetNeedsCleanup) {
            if (playerValue(player, (nativeBindings.players + 0x2BA4)) != 9) at<int>((nativeBindings.players + 0x2BA4) + player * PlayerStride) = 8;
            at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = 0;
        } else {
            at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = state.player;
        }
        return;
    }
    if (config->combat.targeting.commitment == UntilDefeated && state.player
        && context.players[state.player].eligible
        && context.players[state.player].lordUID == state.lordUID) {
        reinterpret_cast<PlayerAction>(nativeBindings.computeNervousness)(aic, player);
        at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = state.player;
        return;
    }
    // Preserve native nervousness and TargetChoice/request behavior for fallback.
    reinterpret_cast<PlayerAction>(nativeBindings.selectAttackTarget)(aic, player);
    context.nativeFallback = playerValue(player, (nativeBindings.players + 0x2BD8));
    if (config->combat.targeting.policy == RandomTarget) {
        if (config->combat.targeting.commitment == UntilDefeated) {
            updateTarget(config->combat.targeting, state, InitializeTargets, context, nativeRandom, 0);
            if (state.player) at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = state.player;
        }
        return; // PerAttack draws only after the admitted native readiness call.
    }
    TargetState preview = {0, 0, 0};
    const TargetStatus result = updateTarget(config->combat.targeting, preview,
        LaunchAttack, context, nativeRandom, 0);
    if (result == TargetSelected || result == NoTarget)
        at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = preview.player;
}

// The lord hunt decision after the native state update: the castle the
// attack targets, and a new plan or native cleanup when it changes castles.
void applySiegeRetarget(int player, const SiegeRetarget& change)
{
    if (change.castle) at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = change.castle;
    int& phase = at<int>((nativeBindings.players + 0x2BA4) + player * PlayerStride);
    if (change.phase == 1) phase = 1;
    else if (change.phase == 8 && phase != 9) phase = 8;
}
} // namespace

void __fastcall selectOpponent(void* aic, void*, int player)
{
    chooseOpponent(aic, player);
    if (allyOrder(player)) return;
    // A redirect to the castle where the opponent's lord hides survives the
    // selection when the selection keeps that opponent.
    int& target = at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride);
    target = lordHuntSiegeCastle(player, target);
}

void __fastcall updateOffensiveArmy(void* aic, void*, int player)
{
    AllyUpdate allies(aic, player);
    finishAttackPatrols(aic, player);
    organizeSiegeDefence(aic, player);
    // A returning reserve rejoins the native groups also while offensive
    // actions wait.
    prepareArmyUpdate(aic, player);
    if (!offensiveActionsAllowed(player)) return;
    int& phase = at<int>((nativeBindings.players + 0x2BA4) + player * PlayerStride);
    const int ordered = allyOrder(player);
    if (ordered && phase <= 6) {
        int& target = at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride);
        // A committed opponent is the castle the rally or assault under way was
        // planned for; the monthly native selection may already have set the
        // target to the ordered player.
        const bool other = target != ordered
            || (committedAttackActive(player) && targetStates[player].player != ordered);
        // An assault on another castle ends through the native cleanup; the
        // order launches after it.
        const bool elsewhere = other && phase >= 3;
        TargetContext context;
        if (targetPolicyActive(player) && readTargetContext(player, context))
            commitToOrder(player, ordered, !elsewhere && phase != 0, context);
        if (elsewhere) phase = 8;
        else if (other) {
            // A rally on another castle is planned again for the ordered one.
            target = ordered;
            if (phase != 0) phase = 1;
        }
    }
    const int phaseBefore = phase;
    if (!targetPolicyActive(player)) {
        reinterpret_cast<PlayerAction>(nativeBindings.updateAIPlayerState)(aic, player);
        finishArmyUpdate(player, phaseBefore);
        applySiegeRetarget(player, updateLordHunt(aic, player));
        crewSiegeTents(player);
        return;
    }
    TargetContext context;
    if (!readTargetContext(player, context)) return;
    const CharacterConfiguration* config = configuration(player);
    TargetState& state = targetStates[player];
    if (state.attackActive) {
        const TargetStatus status = updateTarget(config->combat.targeting, state,
            MaintainAttack, context, nativeRandom, 0);
        if (status == TargetNeedsCleanup) {
            if (playerValue(player, (nativeBindings.players + 0x2BA4)) != 9) at<int>((nativeBindings.players + 0x2BA4) + player * PlayerStride) = 8;
            at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride) = 0;
        } else at<int>((nativeBindings.players + 0x2BD8) + player * PlayerStride)
            = ordered ? state.player : lordHuntSiegeCastle(player, state.player);
    }
    // A help request uses a separate early native dispatch path. Defer its
    // dispatch while this policy owns an army.
    if (state.attackActive || config->combat.targeting.policy != InheritTarget) allies.holdHelpRequest();
    reinterpret_cast<PlayerAction>(nativeBindings.updateAIPlayerState)(aic, player);
    finishArmyUpdate(player, phaseBefore);
    applySiegeRetarget(player, updateLordHunt(aic, player));
    crewSiegeTents(player);
}

void __fastcall returnFromAttack(void* aic, void*, int player)
{
    // Detached patrol members rejoin their native slots before the native
    // retreat orders those slots home.
    retreatAttackPatrols(aic, player);
    reinterpret_cast<PlayerAction>(nativeBindings.returnAttack)(aic, player);
    const CharacterConfiguration* config = configuration(player);
    if (!config || (config->preparation == NativePreparation && !targetPolicyActive(player))) return;
    if (playerValue(player, (nativeBindings.players + 0x2B7C)) != 0
        || reinterpret_cast<PlayerQuery>(nativeBindings.hasNoTroopsOrAllDiggers)(aic, player)
        || returnArmyToCampfire(aic, player)) {
        noteArmyReturn(player);
        if (targetPolicyActive(player) && targetStates[player].attackActive) targetLifecycle[player] |= 2;
    }
}

void __fastcall updateOffensiveRaids(void* aic, void*, int player)
{
    // Split raid groups of an AI that now raids natively return also while
    // its offensive actions wait.
    returnSplitRaidGroups(aic, player);
    if (!offensiveActionsAllowed(player)) return;
    updateSiegeHarassment(aic, player);
    rejoinStrayRaiders(aic, player);
    reinterpret_cast<PlayerAction>(nativeBindings.updateRaids)(aic, player);
    updateSplitRaids(aic, player);
}

int __cdecl preserveRandomWaveRequirement(int playerOffset)
{
    if (playerOffset < 0 || playerOffset % PlayerStride) return 0;
    const CharacterConfiguration* config = configuration(playerOffset / PlayerStride);
    return config && config->combat.targeting.policy == RandomTarget
        && config->combat.targeting.commitment != UntilDefeated ? 1 : 0;
}

namespace {
// One approach plan: the target's ranged troops on its defences, the defence
// tiles connected to them in flood order with each tile's pattern + 1, and
// the AIZoneLayer tiles seeded with their former values.
const int ApproachTroops = 2048;
const int ApproachTiles = 8192;
int troopTile[ApproachTroops], troopX[ApproachTroops], troopY[ApproachTroops], troopPower[ApproachTroops];
int patternStart[ApproachTroops + 1], patternPower[ApproachTroops];
int visitedTile[ApproachTiles];
short visitedX[ApproachTiles], visitedY[ApproachTiles];
unsigned short patternOf[TileCapacity];
int seededTile[ApproachTiles];
unsigned char seededValue[ApproachTiles];
int seededCount;

// A wall, gatehouse, gate or tower tile of the player.
bool defenceTile(int tile, int player)
{
    if (wallOf(tile, player, false)) return true;
    const int building = tileBuilding(tile);
    return elevatingBuilding(building) && at<short>(buildingAddress(building) + BuildingOwner) == player;
}

// The setting of the player's AIC character, else the module setting.
int playerSetting(const int values[17], int player, int fallback)
{
    const CharacterConfiguration* config = configuration(player);
    return setting(values, config ? static_cast<int>(config - configurations) : 0, fallback);
}
} // namespace

int crossFords[17];
int defenceDistances[17];
int crossFordsFallback;
int defenceDistancesFallback;

int __cdecl crossesFords(int player)
{
    return playerSetting(crossFords, player, crossFordsFallback);
}

void __cdecl seedApproachDefences(unsigned char* zone, int player)
{
    seededCount = 0;
    if (player < 1 || player > 8 || !playerSetting(defenceDistances, player, defenceDistancesFallback)
        || playerValue(player, nativeBindings.players + 0x2BA4) != 2) return;
    const int target = playerValue(player, nativeBindings.players + 0x2BD8);
    if (target < 1 || target > 8 || target == player) return;
    typedef int (__thiscall *CombatValue)(void*, int);
    int values[80];
    for (int type = 0; type < 80; ++type)
        values[type] = rangedTroop(type) ? reinterpret_cast<CombatValue>(nativeBindings.combatValue)(
            reinterpret_cast<void*>(nativeBindings.troopValues), type) : 0;
    // The ranged power of the AI's attack troops (roles 10 to 20), and the
    // target's ranged troops standing up on its walls, gatehouses and towers.
    __int64 attack = 0;
    int troops = 0;
    for (int unit = 1; unit < static_cast<int>(nativeBindings.unitCapacity); ++unit) {
        const unsigned int address = unitAddress(unit);
        if (at<short>(address + 0x8C) != 2 || at<short>(address + 0x2A0) != 0
            || at<int>(address + 0x3C8) <= 0) continue;
        const int type = at<short>(address + 0x8E);
        if (type < 0 || type >= 80 || values[type] <= 0) continue;
        const int owner = at<short>(address + 0x96);
        if (owner == player) {
            const int role = at<short>(address + 0x42A);
            if (role >= 10 && role <= 20) attack += values[type];
        } else if (owner == target && at<short>(address + 0xBC) > 0 && troops < ApproachTroops) {
            const int x = at<short>(address + 0xC4), y = at<short>(address + 0xC6);
            const int tile = tileIndex(x, y);
            if (!tile || !defenceTile(tile, target)) continue;
            troopTile[troops] = tile;
            troopX[troops] = x;
            troopY[troops] = y;
            troopPower[troops++] = values[type];
        }
    }
    // A defence pattern: the defence tiles connected to a troop's tile.
    int visited = 0, patterns = 0;
    for (int troop = 0; troop < troops; ++troop) {
        if (!patternOf[troopTile[troop]] && visited < ApproachTiles) {
            patternStart[patterns] = visited;
            patternPower[patterns] = 0;
            patternOf[troopTile[troop]] = static_cast<unsigned short>(++patterns);
            visitedTile[visited] = troopTile[troop];
            visitedX[visited] = static_cast<short>(troopX[troop]);
            visitedY[visited++] = static_cast<short>(troopY[troop]);
            for (int index = patternStart[patterns - 1]; index < visited; ++index)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int x = visitedX[index] + dx, y = visitedY[index] + dy;
                        const int tile = x > 0 && x < 399 && y > 0 && y < 399 ? tileIndex(x, y) : 0;
                        if (!tile || patternOf[tile] || visited == ApproachTiles || !defenceTile(tile, target)) continue;
                        patternOf[tile] = static_cast<unsigned short>(patterns);
                        visitedTile[visited] = tile;
                        visitedX[visited] = static_cast<short>(x);
                        visitedY[visited++] = static_cast<short>(y);
                    }
        }
        if (patternOf[troopTile[troop]]) patternPower[patternOf[troopTile[troop]] - 1] += troopPower[troop];
    }
    patternStart[patterns] = visited;
    // Troops up on defences count four times their ground power in a ranged
    // fight: a pattern is dangerous unless a quarter of the attack's ranged
    // power exceeds its power. Its tiles join the castle zone the fill starts from.
    for (int pattern = 0; pattern < patterns; ++pattern) {
        if (attack > 4 * static_cast<__int64>(patternPower[pattern])) continue;
        for (int index = patternStart[pattern]; index < patternStart[pattern + 1]; ++index) {
            const int tile = visitedTile[index];
            if (zone[tile] == 1) continue;
            seededTile[seededCount] = tile;
            seededValue[seededCount++] = zone[tile];
            zone[tile] = 1;
        }
    }
    for (int index = 0; index < visited; ++index) patternOf[visitedTile[index]] = 0;
}

void __cdecl restoreApproachDefences(unsigned char* zone)
{
    while (seededCount > 0) {
        --seededCount;
        zone[seededTile[seededCount]] = seededValue[seededCount];
    }
}

} // namespace SHC141
} // namespace AicTactics
