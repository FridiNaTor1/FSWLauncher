#pragma once
#include <cstdint>
#include <unordered_map>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CReplacementTracker.h"

namespace fswth {

class CSpawnMapCharacter {
public:
    CCore *_pCore;
    CSpawnEncounter *_pSpawnEncounter;
};

class CSpawnNode {
public:
    enum SpawnNodeStatus : int {
        ACTIVE, INACTIVE, DESTROYED,
    };

    CSpawnNode(const CSpawnNode &__that) = default;
    CSpawnNode(CPath *pPath);
    CSpawnNode();
    virtual ~CSpawnNode();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void ClearData();
    void Update(float fElapsedTime);
    CLocator *GetStartLocator();
    CLocator *GetEndLocator(int iNode);
    CLocator *GetOpenEndLocator(CCore *pCore, int iNode);
    CPath *GetPath() const;
    bool CoreDespawningHere(CCore *pCore);
    float GetDeactivationRadius();
    CRC GetName();
    void DestroyNode();
    bool IsDestroyed();
    CSpawnNode::SpawnNodeStatus GetStatus();
    void SetStatus(CSpawnNode::SpawnNodeStatus);
    bool IsUsed();
    void SetUsed(bool);
    void SetDestructible(bool bDestructible);
    bool IsDestructible();
    void SetOwnerFaction(CRC);
    CRC GetOwnerFaction();
    void SetCASEVAC(bool);
    bool IsCASEVAC();
    void SetCapturable(bool);
    bool IsCapturable();
    void SetCubbyHole(bool bCubbyHole);
    bool IsCubbyHole();
    void SetScoreZone(bool);
    bool IsScoreZone();
    void SetFodderGroup(CRC);
    CRC GetFodderGroup();
    void SetFodderFaction(CRC);
    CRC GetFodderFaction();
    void SetManualDespawn(bool);
    bool IsManualDespawn();
    void SetAlwaysOnMap(bool);
    bool GetAlwaysOnMap();
    void SetAttritionAmount(int);
    int GetAttritionAmount();
    void SetChangeOnCap(int);
    int GetChangeOnCap();
    void SetChangeOnLoss(int);
    int GetChangeOnLoss();
    void SetInitialReserves(int);
    int GetInitialReserves();
    void SetAttritionDelay(float);
    float GetAttritionDelay();
    void ChangeInternalReserves(int iDelta);
    int GetInternalReserves();
    void SetCaptureArea(CRC);
    void SetCaptureGroup(CRC);
    void SetDestroyedTrigger(CRC);
    void SetCapturedTrigger(CRC);
    CRC GetCapturedTrigger();
    void SetScoreZoneObjectiveData(bool bShowObjective, CRC, bool);
    bool DespawnOnScore();
    bool FactionCanSpawnHere(CRC);
    bool CoreCanSpawnHere(CCore *pCore);
    bool CoreCanDespawnHere(CCore *pCore);
    bool CoreCanScoreHere(CCore *pCore);
    void SetOwnershipProp(CRC);
    void CapturedByFaction(CRC);
    void UpdateAttrition(float fElapsedTime);
    CSpawnNode &operator=(const CSpawnNode &) = default;

    CPath *_pPath;
    CSpawnNode::SpawnNodeStatus _eStatus;
    float _fUpdateCounter;
    CRC _cOwnerFaction;
    CRC _cFodderGroup;
    CRC _cFodderFaction;
    int _iAttritionAmount;
    float _fAttritionDelay;
    float _fAttritionDelayCounter;
    int _iChangeOnCap;
    int _iChangeOnLoss;
    int _iInitialReserves;
    int _iCurrentInternalReserves;
    CBoxTrigger *_pCaptureArea;
    CGroupDefinition *_pCaptureGroupDef;
    CScoreZoneObjective *_pZoneObjective;
    CProp *_pOwnershipProp;
    CRC _cScoreObjectiveMsg;
    CRC _cNodeDestroyedTrigger;
    CRC _cNodeCapturedTrigger;
    bool _bUsed;
    bool _bDestructible;
    bool _bCASEVAC;
    bool _bCapturable;
    bool _bCubbyHole;
    bool _bScoreZone;
    bool _bManualDespawn;
    bool _bDespawnOnScore;
    bool _bAlwaysOnMap;
};

class CSpawnManager {
public:
    class CNodeOwnerPreset;
    struct SpawnDisplaySettings;
    class CNodeOwnerPreset {
    public:
        CRC _cNode;
        CRC _cOwner;
    };
    struct SpawnDisplaySettings {
        bool _bOn;
        bool _bNodes;
        bool _bStats;
        CRC _cSelectedEncounter;
        bool _bQueue;
        bool _bActiveCores;
        bool _bSwitches;
        bool _bTickets;
    };
    typedef ZeroList<CAIActor *> TAIActorList;
    typedef ZeroList<CSpawnManager::CNodeOwnerPreset> CNodeOwnerPresetList;

    CSpawnManager(const CSpawnManager &) = default;
    CSpawnManager();
    ~CSpawnManager();
    static CSpawnManager &Get();
    void ClearData();
    void Update(float fElapsedTime, bool bForceUpdate);
    bool ForceUpdate();
    void AddEncounter(CRC, CRC, bool, ZeroList<CRC> &, int, int, int, float, bool, CRC, int, CRC);
    void AddSpawnNode(CPath *pPath);
    ZeroList<CSpawnNode> &GetSpawnNodeList();
    CSpawnNode *GetSpawnNode(CRC);
    void PreactivateEncounter(CRC);
    void ActivateInitialEncounters();
    void PresetNodeOwner(CRC, CRC);
    void PresetInitialNodes();
    void InitializeSpawnPools();
    void InitializeActiveCharacters();
    void InitializeEncounterParentSlots();
    void InitializeCores();
    void LoadReplacementData();
    void SaveReplacementData();
    CReplacementTracker &GetReplacementTracker();
    CReplacementNetworkPacket &GetReplacementPacket();
    void SetupReplacementPacket();
    void Shutdown();
    void ActivateEncounter(CRC);
    void DeactivateEncounter(CRC);
    CSpawnNode *FindNearestDespawnNode(const ZeroVector3 &vPosition, CRC);
    CLocator *FindNearestSpawnLocator(const ZeroVector3 &vPosition);
    CSpawnNode *FindSpawnNode(CRC);
    CSpawnEncounter *FindEncounter(CRC);
    CGroupMemberScript *FindGroupMemberScript(CRC);
    void CopyCharacterNames(ZeroList<CRC> &destList, ZeroList<CRC> &sourceList);
    void AddCharacterNames(ZeroList<CRC> &destList, ZeroList<CRC> &sourceList);
    CGroupMemberScript *GetNearestDownAndScreaming(const ZeroVector3 &vPosition);
    int GetActiveCharacterCount();
    int GetCharacterCountByPlayer(CPlayer *pPlayer);
    float GetMaxEntityCost();
    float GetActiveEntityCost();
    float GetAvailableEntityCost();
    float GetActivationQueueCost();
    void SetRespawnDelay(float);
    bool SpawnFrom(CSpawnEncounter *pEncounter, CCore *pCore, CSpawnNode *pNode, int iDestinationID);
    bool SpawnFrom(CSpawnEncounter *pEncounter, int iSpawnDestination);
    void GetAllSpawnEncounterNames(ZeroList<CRC> &spawnEncounters);
    ZeroList<CSpawnEncounter *> &GetSpawnEncounterList();
    void GetFinalDeadCoreList(ZeroList<CRC> &deadCoreList);
    int GetCoreListByFaction(CCore **lplpOutList, int bufSize, CRC);
    void GetCoreListByFaction(ZeroList<CCore *> &coreList, CRC);
    const ZeroList<CCore *> &GetCoreList();
    void GetCoreList(ZeroList<CCore *> &coreList);
    CCore *GetCore(CRC);
    void SpawnCore(CCore *pCore, const ZeroVector3 &vSpawnLocation);
    void SpawnCore(CCore *pCore, CLocator *pStart, CLocator *pEnd, bool bReplacement, bool bPlayVO);
    void SpawnCore(CCore *pCore);
    void SpawnReplacementCore(CCore *pCore, CLocator *pStart, CLocator *pEnd);
    void DespawnCore(CCore *pCore);
    void KillCore(CCore *pCore, bool bUseDeathDelay);
    void DespawnAll();
    void AddCubbyRubbleLocator(ZeroObject *);
    void ExplosionNotify(CAICell *pCell, CCore *pShooter);
    void ExplosionNotify(const ZeroVector3 &vPos, CCore *pShooter);
    ZeroObject *FindCubbyRubbleLocator(const ZeroVector3 &vPos);
    void MarkCubbyCells();
    CCore *ReplaceSoldier(CCore *pOriginalCore, CLocator *pStart, CLocator *pEnd);
    int GetSoldiersReplaced();
    void AddCore(CCore *pCore);
    void AddSoldierCore(WLDSoldier *pWLDSoldier);
    void AddCivilianCore(WLDCivilian *pWLDCivilian);
    void AddVehicleCore(WLDVehicle *pVehicle);
    bool BelowMultiplayerSpawnLimit(CCore *pCore);
    void SetSpawnCountLimit(int iNewLimit);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void EndgameAutoHeal();
    ZeroList<CAIActor *> &GetAIActorList();
    void UpdateSpawnNodes(float fElapsedTime);
    void UpdateCoreDeactivations(float fElapsedTime);
    void UpdateActiveEncounters(float fElapsedTime, bool bForceUpdate);
    void ClearActorList();
    CSpawnEncounter *CreateEncounter(int iPriority);
    int GetEncounterActiveCharacterCount(CRC);
    void DeleteEncounter(CRC);
    int GetDespawningCharacterCount();
    bool CanSpawnOverMin(bool bForceUpdate);
    void RequestDespawns(int iDespawns);
    bool IsEncounterAtMinLevel(CSpawnEncounter *pEncounter);
    void SpawnEntities(float fElapsedTime);
    void QueueSoldier(CCore *pCore);
    void DequeueSoldiers(CRC);
    CSpawnManager &operator=(const CSpawnManager &) = default;

    ZeroList<CSpawnNode> _SpawnNodeList;
    ZeroList<CCore *> _CoreList;
    std::unordered_map<uint32_t, CCore *> _CoresByName;  // the same
    ZeroList<CCore *> _DespawnList;
    ZeroList<CCore *> _KillList;
    ZeroList<CSpawnEncounter *> _encounterList;
    ZeroList<CAIActor *> _aiActorList;
    ZeroList<CCore *> _coreActivationQueue;
    float _fMaxEntityCost;
    float _fRespawnDelay;
    signed char _iSoldiersReplaced;
    ZeroList<ZeroObject *> _CubbyRubbleLocators;
    ZeroList<ZeroObject *> _CubbyRubbles;
    ZeroList<CRC> _preactivateList;
    ZeroList<CSpawnManager::CNodeOwnerPreset> _presetNodeList;
    CReplacementTracker _replacementTracker;
    CReplacementNetworkPacket _repNetPacket;
    static CSpawnManager *s_pThis;
    static CSpawnManager::SpawnDisplaySettings _disp;
};

class CSpawnEncounter : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCore *SelectNextCharacter(int iCurrentValue);
    int GetMinPriority();
    CSpawnNode *GetRandomSpawnNode(CRC);
    CSpawnNode *GetRandomSpawnNode(CCore *pCore);
    ZeroList<CRC> &GetSpawnNodeList();
    CSpawnNode *PickSpawnNode(CCore *pCore, int &iDestPointOut);
    void CoreIsSpawning(CCore *pCore);
    void CoreIsDespawning(CCore *pCore);
    void RemoveCharacterFromPool(CRC);
    void AddCharacterToPool(CRC);
    int GetSlotTicketCount();
    int GetFactionReserves();
    ZeroList<CCore *> &GetCharacterList();
    int GetPriority();
    CRC GetName();
    void SetMax(int iMax);
    bool CanSpawn(bool bForceUpdate);
    bool MP_CanSpawn();
    void Update(float fElapsedTime);
    void ResetSpawnCounter();
    CRC GetGroupName();
    int GetCurrentSpawnValue();
    void GetSpawnableCoreList(ZeroList<CCore *> &coreList);
    void AddSpawnNode(CRC);
    void RemoveSpawnNode(CRC);
    void SetLocalPlayerSpawn(bool);
    bool IsLocalPlayerSpawn() const;
    void ChangeSpawnPoolSize(int iDelta);
    void SetSpawnPoolSize(int iNewSize);
    int GetSpawnPoolSize();
    void SetParentSlot(CSlot *);
    CSlot *GetParentSlot();
    void UpdatePoolZeroTrigger();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual ~CSpawnEncounter();
    CSpawnEncounter();
    bool SwitchOn();
    bool SwitchOff();

    int _iPoolSize;
    ZeroList<CCore *> _characterList;
    CRC _encounterName;
    CRC _cGroupName;
    CRC _cOnOffTrigger;
    CRC _cPoolAtZeroTrig;
    CSlot *_pParentSlot;
    ZeroList<CRC> _spawnNodeList;
    int _iPriority;
    int _iMaxValue;
    int _iMinValue;
    float _fDelay;
    bool _bInfinite;
    bool _bActive;
    bool _bAutoSpawnOff;
    CTrigger _tOnSwitch;
    bool _bUseOnSwitch;
    bool _bOnSwitchValue;
    float _fSpawnCounter;
    bool _bLocalPlayerSpawn : 1;
    static CRC crcSwitchOn;
    static CRC crcSwitchOff;
};

class CSpawnMapData {
public:
    CSpawnMapData(const CSpawnMapData &) = default;
    CSpawnMapData();
    ~CSpawnMapData();
    void Cleanup();
    ZeroList<CSpawnMapNode *> &GetSpawnNodeList(CPlayer *pPlayer);
    void GetCharacterList(CSpawnMapNode *pMapNode, ZeroList<CSpawnMapCharacter> &listOut);
    void SpawnCore(CSpawnMapCharacter *pMapCharacter, CSpawnMapNode *pMapNode);
    void UpdateNodeList(CPlayer *pPlayer);
    bool PlayerOwnsSlot(CPlayer *pPlayer, CRC);
    CSpawnMapNode *FindMapNode(CSpawnNode *pNode);
    bool CoreInCharacterList(CCore *pCore, ZeroList<CSpawnMapCharacter> &charList);
    CSpawnMapData &operator=(const CSpawnMapData &) = default;

    ZeroList<CSpawnMapNode *> _spawnNodeList;
};

bool EncounterSort(CSpawnEncounter *const &a, CSpawnEncounter *const &b);

}  // namespace fswth
