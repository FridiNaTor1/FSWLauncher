#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"

namespace fswth {

class CAITeamCASEVACActionSetup : public CAIActionSetup {
public:
    CAITeamCASEVACActionSetup(const CAITeamCASEVACActionSetup &) = default;
    CAITeamCASEVACActionSetup(CAITeam &Team, CAIManager::ActionData *pData, int casevacId);
    CAITeamCASEVACActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamCASEVACActionSetup &operator=(const CAITeamCASEVACActionSetup &) = default;

    CAITeamCASEVACAction *_pType{};
    CAIManager::ActionData _ActionData{};
    int _CasevacID{};
};

class CAITeamCASEVACAction : public CAIAction {
public:
    enum TResuppliersState : int {
        RSTATE_INIT, RSTATE_LOADUPAMMO, RSTATE_MOVEBACK, RSTATE_MOVINGBACK, RSTATE_FINISHED,
    };
    enum TDroppersState : int {
        DSTATE_INIT, DSTATE_WAIT, DSTATE_MOVINGTODEST, DSTATE_DROPPINGBODY, DSTATE_ENDINGDROP, DSTATE_MOVINGBACK,
        DSTATE_FINISHED,
    };
    enum TReplacementSoldierState : int {
        RSSTATE_SPAWNING, RSSTATE_EXITING, RSSTATE_MOVING, RSSTATE_FINISHED,
    };
    enum TState : int {
        STATE_INIT, STATE_CASEVACCHECK, STATE_DROPPINGCARRIED, STATE_TREATINGKOD, STATE_FINISHED,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamCASEVACActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual void ChildDied(CAIAction *pAction, TActionEndReason kReason) override;
    virtual bool End(TActionEndReason reason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CAIFormation *GetTargetFormation() override;
    ZeroID GetID();
    ZeroMsgHandlerResult HandleMsg(MAISoldierDied &Msg, const ZeroMsgInfo &Info);
    bool CarryingWounded(CAITeam *pTeam);
    CCore *ChooseResupplier(CAITeam *pTeam, bool bCarrying);
    bool SetupFormation();

    // Parts of Process()
    void Lock();
    void Unlock();
    void Go(CAISoldier *pSoldier, const ZeroVector3 &kTo, const ZeroVector3 &kDir, float fDistance, bool bCarrying);
    void Refill(bool bIfNobodyDoes);
    void ProcessDropper(CCASEVAC *pCASEVAC, CAISoldier *pDropper, int i, float dt);
    void Heal(CAISoldier *pBody);
    void TakeAway(CCASEVAC *pCASEVAC, CAISoldier *pBody, int i);
    void ProcessReplacement(CCASEVAC *pCASEVAC, CAISoldier *pDropper, int i);

    ZeroMsgHandler<CAITeamCASEVACAction,MAISoldierDied> _MSoldierDie{};
    CAITeamCASEVACActionSetup _Data{};
    CAITeamCASEVACAction::TState _State{};
    bool _bCarrying{};
    CAIFormation _TargetFormation{};
    ZeroMatrix _DoorMat{};
    CAITeamCASEVACAction::TResuppliersState _ResuppliersState{};
    bool _bCanRefill{};
    CCore *_pResupplier{};
    ZeroVector3 _DestPos{};
    ZeroVector3 _DestDir{};
    ZeroVector3 _ReturnPos{};
    ZeroVector3 _ReturnDir{};
    float _RefillTime{};
    int _RefillCurr{};
    int _RefillMax{};
    int _DropperCount{};
    CAITeamCASEVACAction::TDroppersState _DroppersState[4]{};
    CCore *_pDropper[4]{};
    CAITeamCASEVACAction::TReplacementSoldierState _ReplacementsState[4]{};
    CCore *_pReplacements[4]{};
    int _KOdCount{};
    CCore *_pKOd[4]{};
    int _NPCKOdCount{};
    CCore *_pNPCKOd[4]{};
    ZeroVector3 _DropReturnPos{};
    ZeroVector3 _DropReturnDir{};
    float _DropTimer{};
    int _Locked{};
    bool _bFinishedEarly{};
    bool _bCASEVACRef{};
    bool _bSetDropping{};
    CEventAnimSetPtr _AmmoEventAnimSet{};
    bool _bAmmoSourceLeft{};
    CEventAnimSetPtr _DropEventAnimSet{};
    CEventAnimSetPtr _ReplacmentEventAnimSet{};
    ZeroID _ZID{};
    static CRC _TypeName;
};

}  // namespace fswth
