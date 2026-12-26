#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamMoveFormationActionSetup : public CAIActionSetup {
public:
    CAITeamMoveFormationActionSetup(const CAITeamMoveFormationActionSetup &) = default;
    CAITeamMoveFormationActionSetup(CAITeam &Team, CAIManager::ActionData *pActionData,
            CAIFormationManager::TFormationType newFormation, bool bHandSignal, bool bFlipFormations,
            bool bWantReforming, CAICellmap::TPosCode *pPosCode, bool bAllowPathfinding, bool bForceFullPath,
            bool bQuietFinish, bool bFormationOnly, CAIFormation *pTargetFormation, bool bPeek,
            ZeroVector3 *pForceFinalDir, bool bVirtualFormation, bool bAvoidTeammates, bool bCrossThresholds,
            float fExtraFitment, bool bAllowLocalFitment, bool bCustomFormationPositions,
            TIdlePosture ePostureRequest, bool bTightAvoider, bool bStayPseudoSplit);
    CAITeamMoveFormationActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamMoveFormationActionSetup &operator=(const CAITeamMoveFormationActionSetup &) = default;

    CAITeamMoveFormationAction *_pType{};
    ZeroVector3 _ForceFinalDir{};
    CAIFormation _TargetFormation{};
    CAICellmap::TPosCode _ForcePosCode{};
    CAIFormationManager::TFormationType _FormationType{};
    float _ExtraFitment{};
    CAIManager::ActionData _ActionData{};
    TIdlePosture _PostureRequest{};
    union {
        struct {
            unsigned int _bAllowPathfinding : 1;
            unsigned int _bHandSignal : 1;
            unsigned int _bQuietFinish : 1;
            unsigned int _bComputeFormationOnly : 1;
            unsigned int _bPeek : 1;
            unsigned int _bForcePosCode : 1;
            unsigned int _bForceFullPath : 1;
            unsigned int _bForceFinalDir : 1;
            unsigned int _bVirtualFormation : 1;
            unsigned int _bUseTargetFormation : 1;
            unsigned int _bFlipFormations : 1;
            unsigned int _bAvoidTeammates : 1;
            unsigned int _bCrossThresholds : 1;
            unsigned int _bAllowLocalFitment : 1;
            unsigned int _bCustomFormationPositions : 1;
            unsigned int _bTightAvoider : 1;
            unsigned int _bStayPseudoSplit : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamMoveFormationAction : public CAIAction {
public:
    enum TState : int {
        POSTURESYNC, HANDSIGNAL, RUNNING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    virtual CAITeamMoveFormationAction *GetTeamMoveFormationPtr() override;
    bool Init(CAITeamMoveFormationActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual void ChildDied(CAIAction *pAction, TActionEndReason kReason) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual CAISoldierPathAction *GetPathAction(CAISoldier *pSoldier) override;
    ZeroVector3 &GetExternalDir();
    CAITeamAvoider *GetTeamAvoider();
    const ZeroVector3 &GetTarget();
    virtual bool ClearToMove(CAISoldier *pS) override;
    virtual bool PlanningToMove() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void Update_DirDist();
    float CalculateFitment();
    bool Setup_Formations();

    CAITeamMoveFormationActionSetup _Data{};
    CAITeamMoveFormationAction::TState _State{};
    ZeroVector3 _InternalDir{};
    ZeroVector3 _ExternalDir{};
    float _Dist{};
    CAICellmap::TPosCode _DestPosCode{};
    CAITeamAvoider _TeamAvoider{};
    ZeroList<CAIActionHandle> _PathActions{};
    union {
        struct {
            unsigned int _bEarlyFinish : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
