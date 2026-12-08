#ifndef AIC_TACTICS_NATIVE_BINDINGS_HPP
#define AIC_TACTICS_NATIVE_BINDINGS_HPP

namespace AicTactics {
namespace SHC141 {

// Populated once from UCP/Loader-owned discovery before callbacks are installed.
// No reference addresses or fallback bindings belong in this runtime structure.
struct NativeBindings {
    unsigned int gameTick;
    unsigned int rngState;
    unsigned int rngValue;
    unsigned int rngNext;
    unsigned int initialDefenseTicks;
    unsigned int aicRecords;
    unsigned int units;
    unsigned int unitRecords;
    unsigned int unitCapacity;
    unsigned int tribes;
    unsigned int tribeStride;
    unsigned int tribeMemberWords;
    unsigned int tribeStance;
    unsigned int tribeTargetBuilding;
    unsigned int tribeTargetBuildingUID;
    unsigned int buildings;
    unsigned int buildingCapacity;
    unsigned int players;
    unsigned int createTribe;
    unsigned int addUnitToTribe;
    unsigned int tribePath;
    unsigned int entities;
    unsigned int entityCapacity;
    unsigned int teams;
    unsigned int assignMoatDigger;
    unsigned int wallDefense;
    unsigned int patrolDefense;
    unsigned int assignRaider;
    unsigned int assignAttacker;
    unsigned int findSortieGroup;
    unsigned int findAttackGroup;
    unsigned int returnTribe;
    unsigned int removeUnitFromTribe;
    unsigned int relayRaidOrder;
    unsigned int mapRows;
    unsigned int attackGroupSlots;
    unsigned int recruitUpdate;
    unsigned int rangedSortieNative;
    unsigned int meleeSortieNative;
    unsigned int recruitEuropean;
    unsigned int recruitNonEuropean;
    unsigned int scenarioMode;
    unsigned int scenarioCustom;
    unsigned int scenarioMission;
    unsigned int moat;
    unsigned int moatVacancies;
    unsigned int findRecruitmentBuilding;
    unsigned int attackRecruitType;
    unsigned int raidMaximum;
    unsigned int defenseTypes;
    unsigned int specialDefenders;
    unsigned int defenseSlots;
    unsigned int raidTypes;
    unsigned int equipmentRecipes;
    unsigned int selectAttackTarget;
    unsigned int computeNervousness;
    unsigned int updateAIPlayerState;
    unsigned int returnAttack;
    unsigned int hasNoTroopsOrAllDiggers;
    unsigned int updateRaids;
    unsigned int raidActivity;
    unsigned int combatValue;
    unsigned int troopValues;
    unsigned int marketPrice;
    unsigned int gameState;
    unsigned int originalSiegeTileCheck;
    unsigned int siegeTileOccupancyOffset;
    unsigned int siegeTileMap;
    unsigned int siegeTentPointX;
    unsigned int siegeTribeIndexOffset;
    unsigned int siegePlacementFail;
    unsigned int siegeResourceCheck;
    unsigned int siegeGroupMove;
    unsigned int clearGroupMoveFlags;
    unsigned int siegePlaceTent;
    unsigned int popUnitFromTribe;
    unsigned int siegeAssaultBatch;
    unsigned int siegeGetUnitForIndex;
    unsigned int siegeFireRange;
    unsigned int attackPatrolDispatch;
    unsigned int attackPatrolDestination;
    unsigned int troopValueState;
    unsigned int playableTiles;
    unsigned int areaMap;
    unsigned int areaRoute;
    unsigned int areaPathFinder;
    unsigned int tileLogic;
    unsigned int tileWallOwner;
    unsigned int distanceLayers;
    unsigned int distanceLayerIndex;
    unsigned int tribeRallyPoints;
    unsigned int tribeRallyCount;
    unsigned int keepWalkTest;     // canNavigateFromKeepToKeep (mode 0)
    unsigned int keepBreachTest;   // its climbing twin (mode 2)
    unsigned int climbsTowers;     // per unit type: 1 when the type climbs onto towers and walls
    unsigned int siegeAnglePlacedBuilding; // the tent both native siege placers just placed
    unsigned int siegeTentCommands; // the assault batch's six tent commands
    unsigned int siegeTentCrews;    // their native crews
    unsigned int resourceGain;      // processResourceGain(player, resource, amount)
    unsigned int destroyBuilding;
    unsigned int deleteFlag;        // set by the delete command before destroyBuilding, which clears it
    unsigned int gameMode;
    unsigned int siegeCharge;       // processPlacementResourceLossForBuildingType(player, type, flag)
    unsigned int buildingRefund;    // giveBackResourceForDestroyedBuilding(building, player, percent)
    unsigned int tribeInstruction;  // giveTribeAnInstruction(tribe, instruction, target, uid, 0)
    unsigned int tribeAttackWave;   // the tribe's attack wave (short)
    unsigned int raidChoice;        // the ordinary raid's building choice (opponent)
    unsigned int tribeArrived;      // the siege-defence rally's test that every member stands at its point
};
extern NativeBindings nativeBindings;
int nativeRandom(void*);

} // namespace SHC141
} // namespace AicTactics
#endif
