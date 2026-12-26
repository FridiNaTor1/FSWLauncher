#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIGetLOSPrediction {
public:
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    CAISoldier *pSoldier{};
    ZeroVector3 futurePos{};
    ZeroVector3 futureDir{};
    int futurePostureHeight{};
    bool futureHaveCone{};
    bool bInitialized{};
};

class CAITeamGetLOSActionSetup : public CAIActionSetup {
public:
    CAITeamGetLOSActionSetup(const CAITeamGetLOSActionSetup &) = default;
    CAITeamGetLOSActionSetup(CAITeam &Team, CAIManager::ActionData *pActionData, ZeroVector3 *pTargetArray,
            CFireSectorCone *pFireSectors, ZeroList<CCore *> &kSkipList, bool bAllowCover, ZeroVector3 *pSearchArea,
            bool bStayInCover, CAIFormation *pFailureFormation, bool bForceFacing, bool bUseTeamAvoider,
            bool bAllowMovement, bool bStayLow, bool bLockThreatAssignments, bool bForceFailureDir,
            bool bAutoDefenders);
    CAITeamGetLOSActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamGetLOSActionSetup &operator=(const CAITeamGetLOSActionSetup &) = default;

    CAITeamGetLOSAction *_pType{};
    CAIManager::ActionData _ActionData{};
    ZeroVector3 _TargetPoints[5]{};
    CFireSectorCone _FireSectors[5]{};
    ZeroVector3 _SearchArea{};
    CAIFormation _FailureFormation{};
    ZeroList<CCore *> _SkipList{};
    union {
        struct {
            unsigned int _bAllowCover : 1;
            unsigned int _bUseSearchArea : 1;
            unsigned int _bStayInCover : 1;
            unsigned int _bUseFailureFormation : 1;
            unsigned int _bForceFacing : 1;
            unsigned int _bUseTeamAvoider : 1;
            unsigned int _bAllowMovement : 1;
            unsigned int _bStayLow : 1;
            unsigned int _bLockThreatAssignments : 1;
            unsigned int _bForceFailureDir : 1;
            unsigned int _bAutoDefenders : 1;
        };
        uint32_t _Flags;
    };
};

class CAITeamGetLOSAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamGetLOSActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual CAITeamGetLOSAction *GetTeamGetLOSPtr() override;
    virtual CAISoldierPathAction *GetPathAction(CAISoldier *pSoldier) override;
    virtual bool ClearToMove(CAISoldier *pS) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    ZeroVector3 GetFuturePos(CAISoldier *pSoldier);
    int GetFutureHeight(CAISoldier *pSoldier);
    ZeroVector3 GetFutureDir(CAISoldier *pSoldier);
    bool GetFutureHaveCone(CAISoldier *pSoldier);
    bool HavePrediction(CAISoldier *pSoldier);
    bool CanPredict(CAISoldier *pSoldier);
    CAISoldier *GetFrontShooter();
    void GetPredictedPositionList(ZeroList<ZeroVector3> &ioList);
    void SetPrediction(CAISoldier *pSoldier, const ZeroVector3 &kPos, int kPostureHeight,
            const ZeroVector3 &kFacing, bool bHaveCone);
    CAITeamAvoider *GetTeamAvoider();
    ZeroVector3 FindRearPosition(CAISoldier *pSoldier);
    CAIGetLOSPrediction *FindPrediction(CAISoldier *pSoldier);
    void BringUpRear();

    CAITeamGetLOSActionSetup _Data{};
    CAIGetLOSPrediction _Predictions[5]{};
    CAISoldier *_pFrontShooter{};
    CAITeamAvoider _TeamAvoider{};
    float _FocusDot{};
    ZeroList<CAIActionHandle> _GetLOSActions{};
    union {
        struct {
            unsigned int _bBringUp : 1;
        };
        uint32_t _Flags;
    };
    static CRC _TypeName;
};

}  // namespace fswth
