#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamCoverPortalActionSetup : public CAIActionSetup {
public:
    CAITeamCoverPortalActionSetup(const CAITeamCoverPortalActionSetup &) = default;
    CAITeamCoverPortalActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData, bool bNearPortal);
    CAITeamCoverPortalActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamCoverPortalActionSetup &operator=(const CAITeamCoverPortalActionSetup &) = default;

    CAITeamCoverPortalAction *_pType{};
    CAIManager::ActionData _ActionData{};
    union {
        struct {
            unsigned int _bNearPortal : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamCoverPortalAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamCoverPortalActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void ChildDied(CAIAction *pAction, TActionEndReason kReason) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual CAITeamCoverPortalAction *GetCoverPortalPtr() override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    CAICell *GetCoveredCell();
    bool IsSingle();
    CAITeam *GetRootTeam();
    CAITeam *GetWorkingTeam();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool ComputePortalCoveringData(const ZeroVector3 &vFiringPos, CAICellEdge *pFiringEdge, ZeroVector3 &outTarget,
            CFireSectorCone &outCone);
    bool ComputeDestination();
    bool ComputeNearDestination();
    void CoveringFire(CAISoldier *pSoldier, int iHandleIndex);
    bool CoveringFireInPosition();
    bool IsAtPortal(CAITeam *pTeam);
    CAIFormationManager::TFormationType ChooseFormationType(CAICellEdge *pEdge);
    ZeroVector3 ChoosePortalSide(CAICellEdge *pEdge, bool &bOutHiV, CAICellEdge **ppOutEdge,
            CAICellEdge *pFireFromEdge, bool bPretendFar);

    CAITeamCoverPortalActionSetup _Data{};
    ZeroVector3 _PortalCorner{};
    CAICellEdge *_pPortalEdge{};
    CAICellEdge *_pFarPortalEdge{};
    CAICell *_pPortalCell{};
    CAIFormation _TargetFormation{};
    CAICellEdge *_pOriginalPortalEdge{};
    CAICellEdge *_pOriginalFireFromEdge{};
    ZeroVector3 _OriginalTarget{};
    ZeroVector3 _OriginalFormationTarget{};
    CAIActionHandle _CornerF1H{};
    CAIActionHandle _CornerF2H{};
    CAIActionHandle _LastMovementH{};
    ZeroVector3 _StartPos{};
    CAICellEdge *_pStartEdge{};
    int _StartBreachIndex{};
    CCore *_pSwapper{};
    bool _bFiring[5]{};
    union {
        struct {
            unsigned int _bCovering : 1;
            unsigned int _bSingle : 1;
            unsigned int _bReturnedControl : 1;
            unsigned int _bKillProof : 1;
            unsigned int _bWaitingToRegroup : 1;
            unsigned int _bRegroupWhenDone : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
