#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamClimbStairsActionSetup : public CAIActionSetup {
public:
    CAITeamClimbStairsActionSetup(const CAITeamClimbStairsActionSetup &) = default;
    CAITeamClimbStairsActionSetup(CAITeam *pTeam, CAIManager::ActionData *pData, bool bMoveToOnly,
            bool bClimbStairs, CAIFormation *pTargetFormation, bool bUseTargetFormationAtTop);
    CAITeamClimbStairsActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamClimbStairsActionSetup &operator=(const CAITeamClimbStairsActionSetup &) = default;

    CAITeamClimbStairsAction *_pType{};
    CAIManager::ActionData _ActionData{};
    CAIFormation _TargetFormation{};
    union {
        struct {
            unsigned int _bMoveToOnly : 1;
            unsigned int _bClimbStairs : 1;
            unsigned int _bUseTargetFormation : 1;
            unsigned int _bUseTargetFormationAtTop : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamClimbStairsAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamClimbStairsActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual CAIFormation *GetTargetFormation() override;
    static void BreachKill(CAISoldier *pSoldier);
    static bool AtStairs(CAITeam *pTeam, CAICellEdge *pStairEdge);
    static void FindLandingData(bool bClimbing, CAICellEdge *pStairEdge, CAICellEdge **ppOutExitEdge,
            ZeroVector3 *pOutTarget);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool Setup_MoveToStairs();
    bool Setup_ClimbStairs();
    bool GoingDown();

    CAITeamClimbStairsActionSetup _Data{};
    CAICellEdge *_pStairEdge{};
    CAICellEdge *_pExitEdge{};
    ZeroVector3 _ExitPoint{};
    CAIActionHandle _MoveActionH{};
    union {
        struct {
            unsigned int _bClimbStairs : 1;
            unsigned int _bUseTargetFormation : 1;
            unsigned int _bUseTargetFormationAtTop : 1;
            unsigned int _bMadeReservation : 1;
            unsigned int _bStartedBreachAnim1 : 1;
            unsigned int _bStartedBreachAnim2 : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
