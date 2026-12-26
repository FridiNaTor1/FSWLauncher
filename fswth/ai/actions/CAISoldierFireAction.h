#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TIdlePosture : int {
    IDLE_NONE = -1, IDLE_STD, IDLE_STD_SIGHT, IDLE_KNL, IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_SHIFT_L,
    IDLE_KNL_SIGHT_SHIFT_R, IDLE_STD_SIGHT_SHIFT_L, IDLE_STD_SIGHT_SHIFT_R, IDLE_KNL_SIGHT_OC, IDLE_KNL_SIGHT_OC_L,
    IDLE_KNL_SIGHT_OC_R, IDLE_STD_SIGHT_OC, IDLE_STD_SIGHT_OC_L, IDLE_STD_SIGHT_OC_R, IDLE_KNL_SIGHT_PIN,
    IDLE_STD_SIGHT_PIN, IDLE_STD_SIGHT_PIN_L, IDLE_STD_SIGHT_PIN_R, IDLE_KNL_PASS_L, IDLE_KNL_PASS_R, IDLE_STD_PASS_L,
    IDLE_STD_PASS_R, IDLE_RECOVER, IDLE_KNL_CARRY, IDLE_STD_CARRY, IDLE_STD_TAGGED, IDLE_GNR, IDLE_GNR_HUMVEE,
    IDLE_GNR_HUMVEE_OC, IDLE_GNR_HUMVEE_ROT_L, IDLE_GNR_HUMVEE_ROT_R, IDLE_AID, IDLE_KNL_RADIO, IDLE_KNL_RADIO_LISTEN,
    IDLE_STD_RADIO, IDLE_STD_RADIO_LISTEN, IDLE_KNL_MAP, IDLE_FIX_MID, IDLE_STD_ATTN, IDLE_KNL_MORTAR, IDLE_DRAG,
    IDLE_WND, SLD_IDLE_POSTURES, SLD_IDLE_SECONDARY = 4, SLD_IDLE_ADDITIONAL = 4, CIV_IDLE_STD_SORROW = 1,
    CIV_IDLE_CWR, CIV_IDLE_KNL, CIV_IDLE_KNL_SORROW, CIV_IDLE_POSTURES, CIV_IDLE_SECONDARY = 2,
};
enum TFiring : int {
    FIRE_NORMAL, FIRE_SECONDARY, FIRE_SECONDARY_LEFT, FIRE_SECONDARY_RIGHT, FIRE_NONE,
};
enum TBulletType : int {
    BT_ANY, BT_NORMAL, BT_SUPPRESS,
};
enum TMode : int {
    MODE_POINT, MODE_CORNER, MODE_COVER,
};

class CAISoldierFireActionSetup : public CAIActionSetup {
public:
    CAISoldierFireActionSetup(const CAISoldierFireActionSetup &) = default;
    CAISoldierFireActionSetup(CAISoldier *pSoldier, const ZeroVector3 &Target, TMode Mode,
            const ZeroVector3 &InitialFiringPosition, bool bStanding, bool *pbFlipped, float MinBurstTime,
            ZeroVector3 *pCorner, bool bCheckInitialPos, bool bAllowReadjust, bool bFullAuto, bool bSuppression,
            CAICellEdge *pCoverEdge, float focusDot, ZeroVector3 *pRushFacing, TBulletType bulletType,
            bool bFindCover, bool bGetLOS, bool bWhileMoving, bool bReturnWhenFinished, bool bStopIfShotLost,
            bool bFireAtPointOnly, WEAPON_TYPE DesiredWeapon, bool bExternalPostureChoice, int nShots,
            TFiring FiringMode, bool bForceInitialFacing, bool bHoldFire, bool bUsePool, bool bThreatLock,
            bool bStopWhenDoneMoving, bool bLoseCover, bool bPrecision, float Accuracy, bool bAllowGetLOSMovement,
            bool bStopWhenShotsFired, float fMaxPrecisionTime, CAIActor *pThreatLock, bool bAllowSidestepping,
            ZeroVector3 *pReturnPos, ZeroVector3 *pReturnDir, TIdlePosture *pReturnPosture);
    CAISoldierFireActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierFireActionSetup &operator=(const CAISoldierFireActionSetup &) = default;

    CAISoldierFireAction *_pType{};
    float _MinBurstTime{};
    ZeroVector3 _Target{};
    ZeroVector3 _InitialPos{};
    CAICellEdge *_pCoverEdge{};
    ZeroVector3 _CoverCorner{};
    float _FocusDot{};
    TBulletType _BulletType{};
    ZeroVector3 _RushFacing{};
    TMode _Mode{};
    WEAPON_TYPE _DesiredWeapon{};
    int _nShots{};
    TFiring _FiringMode{};
    float _Accuracy{};
    float _MaxPrecisionTime{};
    CAIActor *_pThreatLock{};
    ZeroVector3 _ReturnPos{};
    ZeroVector3 _ReturnDir{};
    TIdlePosture _ReturnPosture{};
    CAIManager::ActionData _ActionData{};
    CAIActionHandle _AvoiderAction{};
    union {
        struct {
            unsigned int _bStanding : 1;
            unsigned int _bFlipped : 1;
            unsigned int _bForceFlipped : 1;
            unsigned int _bHaveCorner : 1;
            unsigned int _bCheckInitialPos : 1;
            unsigned int _bAllowReadjust : 1;
            unsigned int _bFullAuto : 1;
            unsigned int _bSuppression : 1;
            unsigned int _bUseRushFacing : 1;
            unsigned int _bFindCover : 1;
            unsigned int _bGetLOS : 1;
            unsigned int _bWhileMoving : 1;
            unsigned int _bReturnWhenFinished : 1;
            unsigned int _bStopIfShotLost : 1;
            unsigned int _bFireAtPointOnly : 1;
            unsigned int _bExternalPostureChoice : 1;
            unsigned int _bUseDesiredWeapon : 1;
            unsigned int _bForceInitialFacing : 1;
            unsigned int _bHoldFire : 1;
            unsigned int _bUsePool : 1;
            unsigned int _bThreatLock : 1;
            unsigned int _bStopWhenDoneMoving : 1;
            unsigned int _bLoseCover : 1;
            unsigned int _bPrecision : 1;
            unsigned int _bAllowGetLOSMovement : 1;
            unsigned int _bStopWhenShotsFired : 1;
            unsigned int _bAllowSidestepping : 1;
            unsigned int _bUseReturnData : 1;
            unsigned int _bStopWhenClipDone : 1;
            unsigned int _bHaveActionData : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierFireAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVINGINTOPOS, STATE_IDLE, STATE_INCOVER, STATE_BEGINLEANOUT, STATE_LEANOUT,
        STATE_BEGINPOSTSUPPRESSIONLEANIN, STATE_POSTSUPPRESSION, STATE_BEGINPOSTRECOVERYLEANIN, STATE_BEGINLEANIN,
        STATE_LEANIN, STATE_BEGINFIRE, STATE_FIRE, STATE_AIRSTRIKE, STATE_BEGINCORNERPOTSHOTALIGNMENT,
        STATE_CORNERPOTSHOTALIGNMENT, STATE_BEGINFRIENDLYFIRE, STATE_FRIENDLYFIRE,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierFireActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual void Resume() override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual CAISoldierFireAction *GetSoldierFirePtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierPathAction *GetPathAction();
    bool InPosition();
    bool MadePositionDecision();
    bool IsHolding();
    bool IsFriendlyHolding();
    void SetHolding(bool b);
    bool IsSuppressing();
    void SetSuppression(bool b);
    void SetStopWhenClipDone(bool b);
    void SetAccuracy(float);
    int GetShotsFired();
    void SetStopWhenShotsFired(bool b);
    bool IsCorner();
    bool IsStanding();
    bool IsFlipped();
    void SetFiringMode(TFiring);
    virtual bool PlanningToMove() override;
    void ForceDuck();
    CAICellEdge *GetCoverEdge();
    ZeroVector3 GetCoverDir();
    void SetAvoiderAction(const CAIActionHandle &);
    bool IsPrecision();
    static ZeroVector3 ComputeHighVisibilityCornerPos(const ZeroVector3 &kCorner, CAICellEdge *pEdge);
    static bool ComputeAroundCornerTarget(CAICellEdge *pCornerEdge, bool bHiV, ZeroVector3 &outTarget,
            ZeroVector3 &outOrigin, float fMaxLookAhead);
    void SetNewTarget(const ZeroVector3 &kTarget, float fDotArc);
    void ForceRecovery();
    void CornerRecovery();
    ZeroVector3 ComputeStandingCornerRecoveryPos();
    bool Begin_CornerMode();
    bool Begin_CoverMode();
    bool Begin_PointMode();
    bool Begin_Target();
    bool NeedDownwardAim(ZeroVector3 &lastKnownPos);
    TIdlePosture ChooseInPosture(bool bUnderSuppression, bool bNeedRecovery, bool bAllowPotShots);
    TIdlePosture ChooseOutPosture(ZeroVector3 &lastKnownPos);
    void MoveIntoFiringPosition();
    bool InFiringPosition();
    ZeroVector3 ComputeBasicPosition();
    bool CanUseCornerFireAnimation();
    bool ChooseCornerPos(ZeroVector3 &outPos, ZeroVector3 &outFacing);
    void SetPrevData();
    CAISoldier *GetPartner();
    void SetTargetShift();
    void UpdateSector(float dt);
    void ApplyOurFirepower(float dt, const ZeroVector3 &vRefVec, float fArc, CAIThreat *pThreat);
    void UpdateFriendlyFire();

    CAISoldierFireActionSetup _Data{};
    int _FrameStall{};
    float _LeanTimer{};
    float _StartDelayLeft{};
    float _BurstTimeLeft{};
    float _ReadjustTime{};
    TIdlePosture _PrevPosture{};
    ZeroVector3 _PrevFacing{};
    CAIActor *_pLastThreat{};
    ZeroVector3 _CoverDir{};
    ZeroVector3 _LastTargetPos{};
    ZeroVector3 _CoverLineA{};
    ZeroVector3 _CoverLineB{};
    ZeroVector3 _FromTargetRay{};
    ZeroVector3 _FirePosStopFacing{};
    CAISoldierFireAction::TState _State{};
    float _StateTime{};
    ZeroList<ZeroVector3> _Vlist{};
    CAIActionHandle _PointFireEnRoute{};
    CAIActionHandle _FirePositionAction{};
    CAIActionHandle _GetPositionAction{};
    CAIActionHandle _GetLOSAction{};
    float _ShotDecayTime{};
    ZeroVector3 _ReturnPos{};
    ZeroVector3 _ReturnDir{};
    TIdlePosture _ReturnPosture{};
    TIdlePosture _FiringPosture{};
    int _ShotsFired{};
    float _SectorTime{};
    ZeroList<CCore *> _FriendlyFireList{};
    float _FriendlyFireAnimTime{};
    union {
        struct {
            unsigned int _bInPosition : 1;
            unsigned int _bOhCrap : 1;
            unsigned int _bTargetWasKnown : 1;
            unsigned int _bWasUnderSuppression : 1;
            unsigned int _bReadyToShift : 1;
            unsigned int _bUrgent : 1;
            unsigned int _bFocus : 1;
            unsigned int _bWasFiringWhileMoving : 1;
            unsigned int _bRecoveryReload : 1;
            unsigned int _bOldWeaponsFree : 1;
            unsigned int _bForceThreatUpdate : 1;
            unsigned int _bMadePositionDecision : 1;
            unsigned int _bPrevRateByAngle : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
