#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAILiveFormation.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAIManager {
public:
    enum tActionMode : int {
        MODE_MOVEMENT, MODE_SPECIAL,
    };
    enum tPriority : int {
        PRIORITY_LOW, PRIORITY_HIGH,
    };
    enum tDistance : int {
        DISTANCE_SHORT, DISTANCE_MEDIUM, DISTANCE_LONG,
    };
    class ActionData {
    public:
        ActionData();
        void LoadSave(CBitStream *pStream, TLoadSavePass pass);

        CAIManager::tActionMode Mode;
        CAIManager::tPriority Priority;
        CAIManager::tDistance DistCode;
        ZeroVector3 Target;
        CAICellmap::TPosCode PosCode;
        CAICellEdge *pEdge;
        CAICellEdge *pOtherEdge;
        bool bHiV;
        CCore *pSoldierCore;
        ZeroVector3 FormationDir;
        ZeroVector3 MoveFacing;
        int kBuddyTeam;
        CAIActor *pPriorityTarget;
        CCore *pIndividual;
        CAIActionHandle *pStorage;
        union {
            struct {
                unsigned int bHotMove : 1;
                unsigned int bSameWall : 1;
                unsigned int bIndoor : 1;
                unsigned int bLiveForm : 1;
                unsigned int bUseFormationDir : 1;
                unsigned int bCASEVAC : 1;
                unsigned int bWasSplit : 1;
                unsigned int bWasFullySplit : 1;
                unsigned int bPreferAtomic : 1;
                unsigned int bUseMoveFacing : 1;
                unsigned int bAllowSwapping : 1;
                unsigned int bAllowSnapping : 1;
            };
            unsigned int Flags;
        };
    };

    CAIManager();
    ~CAIManager();
    static CAIManager &Get();
    CAITeam *MakeTeam(unsigned short teamNum, CRC, CRC, CRC, CAISquad *);
    void ResurrectTeam(CRC);
    void ResurrectTeamAt(CRC, const ZeroVector3 &, const ZeroVector3 &);
    void Setup();
    void Cleanup();
    void Update(float dt);
    void Render();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void Resync();
    void AddVehicle(CCore *pVehicle);
    void RemoveVehicle(CCore *pVehicle);
    void AddSoldier(CAISoldier *pSoldier, CRC, bool, bool, bool, bool);
    void RemoveSoldier(CCore *pSoldier);
    void AddMiscActor(CCore *);
    void RemoveOPFORFromUSSoldiersThreatTrackers(CAIActor *pActor);
    CHuman *GetActiveSoldier(CRC);
    CAITeam *GetTeamByCRC(CRC, bool);
    CAIActor *GetActorByCRC(CRC);
    CSoldier *GetSoldierByCRC(CRC);
    CAISquad *GetSquad(CRC);
    ZeroList<CCore *> *GetMiscActors();
    ZeroList<CAISquad *> *GetSquads();
    void GetHumanTargetsInRadius(ZeroList<CCore *> &outList, ZeroVector3, float);
    unsigned int GetHumanTargetList(CCore **lplpOutList, int bufSize);
    void GetHumanTargetList(ZeroList<CCore *> &outList);
    CCore *FindHumanTarget(CRC Label, int bufSize);
    unsigned int GetVehicleTargetList(CCore **lplpOutList, int bufSize);
    void GetVehicleTargetList(ZeroList<CCore *> &outList);
    unsigned int GetPropTargetList(CCore **lplpOutList, int bufSize);
    void GetPropTargetList(ZeroList<CCore *> &outList);
    unsigned int GetTargetList(CCore **lplpOutList, int bufSize);
    void GetTargetList(ZeroList<CCore *> &outList);
    void GetActorList(ZeroList<CCore *> &outList);
    unsigned int GetTeamList(CAITeamHandle *lpOutList, int bufSize);
    void GetTeamList(ZeroList<CAITeamHandle> &outList);
    CAILiveFormation &GetLiveFormation();
    CCore **GetCachedHumanTargetList(int *pCount);
    CCore **GetCachedVehicleTargetList(int *pCount);
    ZeroList<CAIDynamicCell *> *GetMovingDynamicCells();
    void AddMovingDynamicCell(CAIDynamicCell *pCell);
    void UpdateMovingDynamicCellStatus();
    unsigned int GetUSSoldierList(CAISoldier **lplpOutList, int bufSize, bool bIncludeNPCs, bool bIncludeMedics);
    void GetUSSoldierList(ZeroList<CCore *> &outList, bool bIncludeNPCs, bool bIncludeMedics);
    char *TeamCallout(CAITeam *pTeam);
    bool NeedPickup(CAITeam *pTeam, CCore *pBody);
    void SetGlobalScanPermission(bool b);
    bool SetupAction(CAITeamHandle, CAIManager::ActionData *);
    void HaltTeam(CAITeam *pTeam, CAISoldier *pIndividual);
    void SnapPoint(ZeroVector3 &ioPoint, const ZeroVector3 &inComingFrom);
    void MoveToIndoorPosition(CCore *pSoldier, const ZeroVector3 &vPos, bool bAtomic);
    void GroupMove(CAISoldier *pSoldier, ZeroVector3 &vPos);
    void DrawVisibleOnly(bool bVisibleOnly);
    void TrackObjectDeleted(ZeroObject *pObject);
    static bool NeedIntraTeamSwap(const ZeroVector3 &vCursorPos, int iBuddyTeam, CCore *pSelected, CAITeam *pTeam);
    ZeroID GetID();
    ZeroMsgGroup &GetMsgGroup();
    ZeroMsgHandlerResult HandleMsg(MFakeFire &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MPosseOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MSoldierPrecisionFire &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTeamReload &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTeamSplitRegroup &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTeamRespawn &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTeamResurrect &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MFallbackOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTurnInPlaceOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTakeCoverOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MSoldierFireOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MGrenadeOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MCancelOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MCommandOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MFireOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MSoldierGPSOrder &Msg, const ZeroMsgInfo &Info);
    uint32_t HashState();
    void DeleteTeam(CAITeam *pTeam);
    void SnapSelectionPoint(ZeroVector3 &outPoint, CAICellEdge **pioEdge, ZeroVector3 &pointOnEdge,
            CAICellmap::TPosCode posCode, ZeroVector3 *pClosestV, const ZeroVector3 *pSourcePoint,
            CAISoldier *pSoldier, CAITeam *pTeam, bool bCornerFireAlignment);
    TMovePosture SetupAction_ChooseTravelPosture(CAITeamHandle, CAIManager::ActionData *);
    ZeroVector3 SetupAction_ChooseTravelFacing(CAISoldier *, CAIManager::ActionData *, const ZeroVector3 &);
    bool SetupAction_MoveToOpen(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_MoveToWall(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_MoveToCorner(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_MoveToWindow(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_ClimbStairs(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_Despawn(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_Pickup(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_CASEVAC(CAITeamHandle, CAIManager::ActionData *);
    bool SetupAction_MoveBuddyTeam(CAITeamHandle, CAIManager::ActionData *, int);
    bool SetupAction_SwapBuddyTeams(CAITeamHandle, CAITeamHandle, int, CAIManager::ActionData *);
    void UpdateActors(float dt);
    void UpdateVisibility();
    void SendVO(TVOMacroEventType eType, const ZeroVector3 &vPoint, CAITeamHandle kTeamHandle, CCore *pSoldier = nullptr);
    bool NeedBuddyTeamSwap(CAIManager::ActionData *pData, CAISoldier *pCurSoldier, CAITeamHandle, CAITeamHandle &,
            int &);
    bool EntersCASEVAC(CAITeam *pTeam, CAIManager::ActionData *pData);

    ZeroMsgHandler<CAIManager,MSoldierGPSOrder> _MSoldierGPSOrder;
    ZeroMsgHandler<CAIManager,MFireOrder> _MFireOrder;
    ZeroMsgHandler<CAIManager,MCommandOrder> _MCommandOrder;
    ZeroMsgHandler<CAIManager,MCancelOrder> _MCancelOrder;
    ZeroMsgHandler<CAIManager,MGrenadeOrder> _MGrenadeOrder;
    ZeroMsgHandler<CAIManager,MSoldierFireOrder> _MSoldierFireOrder;
    ZeroMsgHandler<CAIManager,MTakeCoverOrder> _MTakeCover;
    ZeroMsgHandler<CAIManager,MTurnInPlaceOrder> _MTurnInPlaceOrder;
    ZeroMsgHandler<CAIManager,MFallbackOrder> _MFallbackOrder;
    ZeroMsgHandler<CAIManager,MTeamResurrect> _MTeamResurrect;
    ZeroMsgHandler<CAIManager,MTeamRespawn> _MTeamRespawn;
    ZeroMsgHandler<CAIManager,MTeamSplitRegroup> _MTeamSplitRegroup;
    ZeroMsgHandler<CAIManager,MTeamReload> _MTeamReload;
    ZeroMsgHandler<CAIManager,MSoldierPrecisionFire> _MSoldierPrecisionFire;
    ZeroMsgHandler<CAIManager,MPosseOrder> _MPosseOrder;
    ZeroMsgHandler<CAIManager,MFakeFire> _MFakeFire;
    ZeroList<ZeroVector3> _ExtraPoints;
    CAISoldier *_pTrackSoldier;
    ZeroID _NextCapture;
    CAITeamHandleManager _teamHandleManager;
    ZeroID _zID;
    ZeroMsgGroup _MsgGroup;
    ZeroList<CAIDynamicCell *> _movingDynamicCells;
    CAILiveFormation _LiveFormation;
    CCore *_lplpHumans[128];
    int _humanCount;
    CCore *_lplpVehicles[128];
    int _vehicleCount;
    ZeroList<CCore *> _MiscActors;
    ZeroList<CAISquad *> _Squads;
};

extern bool g_bAIAllowScanning;
extern bool g_AIAllowSelfPreservation;
extern bool g_AIAllowThreatTracking;
extern bool g_AIAllowDeath;
extern bool g_bFormationAvoid;
extern bool g_bLiveFormations;
extern bool g_AIThreatSharing;
extern bool g_AIUSFriendlyFire;
extern bool g_AIAllowPorcupineRush;
extern bool g_bAIPanic;
extern bool g_bSyncDelay;
extern bool g_bAIFogOfWar;
extern float g_fAIFogOfWarDelay;
extern bool g_AIUseHandSignals;
extern bool g_bNoUSDamage;
extern bool g_bNoUSCER;
extern bool g_AIShowDeaths;
extern bool g_bFormationAvoidDisplay;
extern bool g_bDrawVisibleOnly;
extern bool g_AIPostureSync;
extern bool g_XAICones;
extern bool g_XAILines;
extern bool g_AIThreatPoolDisplay;
extern bool g_AITargetLock;
extern bool g_bAIDisplayShortRange;
extern bool g_bAICoverPreview;
extern bool g_bAIOPFORProxy;
extern CAIActor *g_AISelectedActor;
extern bool g_AIShowCornerCover;
extern bool g_AIShowActors;
extern bool g_AIShowSquads;
extern bool g_AISides;
extern bool g_AISoldierVO;
extern bool g_AIEvilBravo;
extern bool g_AIAllSuppress;

}  // namespace fswth
