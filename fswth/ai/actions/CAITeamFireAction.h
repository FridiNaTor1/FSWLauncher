#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamFireActionSetup : public CAIActionSetup {
public:
    CAITeamFireActionSetup(const CAITeamFireActionSetup &) = default;
    CAITeamFireActionSetup(CAITeam &Team, CAIManager::ActionData *pActionData, bool bSuppression,
            CFireSectorCone *pFireSectors, bool bAllowCorners, ZeroVector3 *pFromPoint, float *pRayLength,
            CAIFormation *pFailureFormation, bool bAllowGetLOSMovement, bool bStayLow, bool bStopIfShotLost,
            bool bExternalPostureChoice, bool bHoldFire, ZeroVector3 *pRushFacing, TBulletType bulletType,
            bool bLockThreatAssignments, bool bWhileThreatsOnly, bool bForceFailureDir, bool bAutoDefenders,
            bool bAllowClearOuts, bool bTerminateQuietly, bool bIndividualLOS, CAIActor *pPriorityTarget,
            bool bSetupOnly, bool bAllowCovers);
    CAITeamFireActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamFireActionSetup &operator=(const CAITeamFireActionSetup &) = default;

    CAITeamFireAction *_pType{};
    CAIManager::ActionData _ActionData{};
    ZeroVector3 _FromPoint{};
    float _RayLength{};
    CAIFormation _FailureFormation{};
    ZeroVector3 _RushFacing{};
    TBulletType _BulletType{};
    CFireSectorCone _FireSectors[5]{};
    CAIActor *_pPriorityTarget{};
    union {
        struct {
            unsigned int _bSuppression : 1;
            unsigned int _bUseTargetPoint : 1;
            unsigned int _bAllowCorners : 1;
            unsigned int _bUseFromPoint : 1;
            unsigned int _bUseRayLength : 1;
            unsigned int _bUseFailureFormation : 1;
            unsigned int _bAllowGetLOSMovement : 1;
            unsigned int _bStayLow : 1;
            unsigned int _bStopIfShotLost : 1;
            unsigned int _bExternalPostureChoice : 1;
            unsigned int _bHoldFire : 1;
            unsigned int _bUseRushFacing : 1;
            unsigned int _bLockThreatAssignments : 1;
            unsigned int _bWhileThreatsOnly : 1;
            unsigned int _bForceFailureDir : 1;
            unsigned int _bAutoDefenders : 1;
            unsigned int _bAllowClearOuts : 1;
            unsigned int _bTerminateQuietly : 1;
            unsigned int _bIndividualLOS : 1;
            unsigned int _bSetupOnly : 1;
            unsigned int _bAllowCovers : 1;
        };
        uint32_t _Flags;
    };
};

class CAITeamFireAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamFireActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual CAITeamFireAction *GetTeamFirePtr() override;
    virtual CAISoldierPathAction *GetPathAction(CAISoldier *pSoldier) override;
    virtual bool ClearToMove(CAISoldier *pS) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool InPosition();
    bool IsSuppression();
    static ZeroVector3 GenerateTargetPointFromRay(const ZeroVector3 &rayOrigin, const ZeroVector3 &rayDir,
            bool *pSuccess, bool bAllowGroundHits, bool bCheckCharacters, float maxRayLength);
    static bool IsCornerFire(CAISoldier *pReferenceSoldier, CFireSectorCone &kCone, bool bSuppression,
            CAICellEdge **pOutCornerEdge, bool *pOutFlipped, ZeroVector3 *pOutCorner, ZeroVector3 *pOutToCorner,
            ZeroVector3 *pOutAroundCornerTarget, bool *pOutStand, bool bAllowFarFromCorner,
            ZeroVector3 *pOutAroundCornerOrigin, bool bAllowAnyFormationPos, float fMaxLookAhead, bool bFromPoint);
    CAIFormation &GetCornerReturnFormation();
    CAICellEdge *GetCornerReturnEdge();
    bool ReturnToCorner();
    ZeroVector3 *GetFromPoint();
    ZeroVector3 Setup_FindRearPosition(CAISoldier *);
    void CastTargetRays(ZeroVector3 *pOutPoints);

    CAITeamFireActionSetup _Data{};
    ZeroVector3 _TargetPoints[5]{};
    CCore *_pFrontShooter{};
    float _SuppressTime{};
    CAITeamAvoider _TeamAvoider{};
    CAIActionHandle _TeamGetLOSAction{};
    CAICellEdge *_pCornerReturnEdge{};
    CAIFormation _CornerReturnFormation{};
    CAIFormation _CornerFireFormation{};
    union {
        struct {
            unsigned int _bReturnToCorner : 1;
            unsigned int _bTeamVulnerable : 1;
            unsigned int _bUsingTeamGetLOS : 1;
            unsigned int _bUseTeamAvoider : 1;
        };
        uint32_t _Flags;
    };
    static CRC _TypeName;
};

}  // namespace fswth
