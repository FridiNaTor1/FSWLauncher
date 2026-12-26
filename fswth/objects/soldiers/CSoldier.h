#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

enum TDownPose : int {
    DOWNPOSE_ON_BACK_LEGS_STRAIGHT, DOWNPOSE_ON_BACK_KNEES_UP, DOWNPOSE_FETAL, DOWNPOSE_ON_STOMACH,
    DOWNPOSE_NUM_DOWNPOSES,
};

class CSoldier : public CHuman {
public:
    enum TCarryRole : int {
        CARRY_NONE, CARRY_FRONT, CARRY_REAR,
    };
    enum TWound : int {
        WOUND_NONE, WOUND_MODERATE, WOUND_SERIOUS, WOUND_SEVERE, WOUND_UNCONSCIOUS, WOUND_NUM_WOUNDS,
    };
    enum TDownAndScreaming : int {
        DOWN_AND_SCREAMING_NONE, DOWN_AND_SCREAMING_FALLING_RAGDOLL, DOWN_AND_SCREAMING_ANIM, DOWN_AND_SCREAMING_IDLE,
        DOWN_AND_SCREAMING_DRAGGED, DOWN_AND_SCREAMING_DRAG_DONE, DOWN_AND_SCREAMING_ON_BACK,
        DOWN_AND_SCREAMING_NUM_STATES,
    };
    enum TAdjust : int {
        ADJUST_N, ADJUST_W, ADJUST_E, ADJUST_S, ADJUST_COUNT,
    };
    enum TCarryDir : int {
        CARRY_N, CARRY_NW, CARRY_W, CARRY_SW, CARRY_S, CARRY_SE, CARRY_E, CARRY_NE, CARRY_COUNT,
    };
    enum TCarrySpeed : int {
        CARRY_STAND, CARRY_SLOW, CARRY_FAST, CARRY_SPEED_COUNT,
    };
    enum TTweak : int {
        TWEAK_UP, TWEAK_CENTER, TWEAK_DOWN, TWEAK_COUNT,
    };
    enum TAdjustType : int {
        ADJUST_NONE, ADJUST_ALL, ADJUST_SMALLEST, ADJUST_LEAN,
    };
    typedef CAnimation *Transition[6];
    typedef CAnimation *StartAnimations[16][6][2];

    void Reset();
    CSoldier(CSoldier &) = default;
    CSoldier();
    virtual ~CSoldier();
    void InitInstance(const WLDSoldier *pDesc, bool bLevelLoad, const char *pDisplayName, const char *pVoiceName,
            bool bCASEVACed, bool bLoadSave, CCore *pCore);
    void AddInventory(CSoldierCore *pCore);
    void RemoveInventory(CSoldierCore *pCore);
    virtual void SetInitialOrientation(const ZeroVector3 &Dir) override;
    void SetPos0(const ZeroVector3 &);
    void SetRot0(const ZeroQuaternion &);
    virtual void Cleanup();
    void StartDrag(CCore *pDragger);
    void EndDrag();
    virtual void SetTweakDirection(TTweakPoint point, ZeroVector3, float) override;
    virtual ZeroVector3 GetTweakDirection() override;
    virtual ZeroVector3 GetCurTweakDirection() override;
    virtual void ClearTweakDirection() override;
    virtual bool IsTweakCleared() override;
    bool CreateTransition(TIdlePosture from0, TIdlePosture to0, CHuman::TTurn turn1, CHuman::TTurn turn2,
            float blend, float inBlend);
    void ProcessIdle();
    void SkipIdles();
    TIdlePosture GetStdIdle(CRC);
    void QueueStdIdle(TIdlePosture stdIdle, AnimationSet *pCustomAnim, bool immediate);
    bool QueueCinIdle(CAnimation *anim, AnimationSet *pCustomAnim, bool immediate);
    virtual void SetOrientation(const ZeroVector3 &Dir) override;
    virtual void SetTransitionBlend(float blend) override;
    bool IsPathing() const;
    virtual bool IsSighted() override;
    virtual bool IsPlayingTrigger() override;
    bool IsInPickUpPosition();
    bool IsGettingIntoPickupPosition();
    virtual bool ExitCinIdle(AnimationSet *pCustomAnim) override;
    virtual bool QueueCinAnimation(CRC, AnimationSet *, float *, float, bool) override;
    virtual void UpdateMove(float dt);
    virtual void StopMoving() override;
    virtual bool SetPath(ZeroList<ZeroVector3> &path, TMovePosture move, TIdlePosture idle, const ZeroVector3 &dir,
            bool adjust) override;
    virtual float CalcETA(const ZeroVector3 &Target, TMovePosture move) override;
    void UpdateFiring(float dt);
    virtual bool ReadyToShoot() override;
    virtual bool FireGun(const ZeroVector3 &target, CAIActor *pTarget) override;
    virtual bool ReloadGun() override;
    virtual void FireAbort() override;
    virtual bool IsFiring() override;
    virtual bool IsOutOfAmmo() override;
    virtual bool IsSideShooting();
    void SetReloadType(TReloadType);
    virtual bool ThrowGrenade(const ZeroVector3 *origin, const ZeroVector3 &velocity, const ZeroVector3 *target,
            bool bHighToss, TFiring fireType, GRENADE_TYPE grenadeType) override;
    float GetDeathTimer();
    void SetNeedOnBack(bool bNeedOnBack);
    bool IsOnBack();
    void SetWound(CSoldier::TWound eWound);
    void UpdateInjuryAnimationsAndSounds(float dt);
    void UpdateInjury(float dt);
    void SoldierDieComplete();
    CSoldier::TWound GetWound();
    virtual void SetDamageState(TDamageState state) override;
    virtual void PlayDamage() override;
    void SetupWeapon(CRC, CCore *);
    void DropWeapon(const ZeroMatrix *pPrevWorldMtx, float dt);
    void InitWeapons(const WLDSoldier *pDesc, CCore *pCore);
    void DestroyWeapons();
    void Tick(float dt);
    void SetIsBody(bool body, CSoldier *carrier, bool interpolate);
    void UpdateBody(const ZeroVector3 &pos, float angle, CAnimation *anim, CAnimation *anim2, float blend,
            float time, float dt);
    virtual void HandleEvent(CRC, CRC) override;
    virtual void Update(float dt) override;
    virtual void Activate() override;
    virtual void DeActivate() override;
    virtual CSoldier *GetSoldier() override;
    void SoldierReload();
    void SoldierReloadProjectile();
    void GrabGrenade(bool left);
    void TossGrenade();
    void GrabProjectile();
    void PlaceProjectile();
    void ShootProjectile(CRC);
    void HidePart(CRC);
    void UnHidePart(CRC);
    void GrabLeft(CRC);
    void ReleaseLeft();
    void GrabRight(CRC);
    void ReleaseRight();
    void TriggerMacroEvent(CRC);
    void ReleaseParts();
    CProjectile *GetGrenadeProjectile();
    void SetGrenadeProjectile(CProjectile *);
    void MountGun(bool hideGun);
    void UnmountGun();
    virtual void SetAISoldier(CAISoldier *pAISoldier) override;
    virtual bool TriggerAnimation(TTriggerAnim trigger, float &dur) override;
    virtual bool CornerFire(TCornerFire corner) override;
    virtual bool CornerRecover(TCornerFire corner, const ZeroVector3 &target, const ZeroVector3 &dir) override;
    virtual bool StairsBreach(const ZeroVector3 &target, const ZeroVector3 &dir, bool left) override;
    virtual bool QueueCustomAnim(CRC, CRC, float, AnimationSet *, TIdlePosture, TIdlePosture, bool, bool,
            float *) override;
    virtual bool QueueCustomAnim(CRC, AnimationSet *, TIdlePosture, TIdlePosture, bool, bool, float *) override;
    virtual bool SetCustomIdle(CRC, AnimationSet *) override;
    virtual void ResetIdle() override;
    virtual uint32_t HashState() override;
    ZeroMatrix GetAnimatedBoneMatrix(CAnimation *pAnim, CRC, float);
    static ZeroVector3 GetGrenadePos(CAnimation *anim, const char *joint, ZeroVector3);
    virtual ZeroVector3 GetGrenadePos(TTriggerAnim trigger, bool kneel) const override;
    static void FreeTables();
    virtual CAnimation *FindLoadAnimation(CRC) override;
    static CAnimation *FindAnim(CRC, bool, bool);
    static void AddTransition(TIdlePosture src, TIdlePosture dst, CHuman::TTurn turn, CRC, bool, bool);
    static int FindBone(CRC);
    static int FindBone(const char *name);
    static void InitTables();
    static void ConsoleProcess(CRC);
    static void RenderCallback(ZeroCamera *, ZeroRenderItem &);
    void SetCarriedBody(CCore *pBody);
    CCore *GetCarriedBody();
    void SetDropping(bool);
    bool IsDropping();
    bool IsCarriedBody();
    void SetCurAngle(float, bool);
    virtual void ActivateRagdoll() override;
    virtual void ResetRagdoll() override;
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CSoldier &operator=(const CSoldier &) = default;

private:
    // Parts of UpdateMove, Tick and UpdateInjuryAnimationsAndSounds
    void StartMove(float x, float z);
    float PlanMove(float travel, float distance, float x, float z);
    void UpdateAdjust(float travel, float distance, float x, float z);
    void UpdateCarriedBody(float dt);
    void ReachForWeapon();
    void UpdateUnderVehicle(float dt);
    void LeaveRagdoll();
    void QueueDownAnimations();

public:

    float _HTweak;
    float _VTweak;
    float _HSpeed;
    float _VSpeed;
    bool _bHead;
    bool _bTargetHead;
    ZeroVector3 _TargetDir;
    bool _bClearTweaks;
    bool _bTurnTweak;
    float _TransitionBlend;
    bool _bSideShooting;
    CSoldier::TAdjustType _Adjust;
    CAnimation *_ShootAnim;
    float _ShootTime;
    CAnimation *_HitAnim;
    float _HitTime;
    float _HoldTime;
    TReloadType _ReloadType;
    float _DeathTimer;
    CSoldier::TWound _eWound;
    CRC _crcLastDownAndScreamingAnim;
    CSoldier::TDownAndScreaming _eDownAndScreamingState;
    float _fDownAndScreamingStateTimer;
    float _fDownAndScreamingAnimIdleTime;
    TDownPose _eDownPose;
    bool _bNeedOnBack;
    bool _GrenadeHasOrigin;
    ZeroVector3 _GrenadeOrigin;
    ZeroVector3 _GrenadeVelocity;
    bool _GrenadeHasTarget;
    ZeroVector3 _GrenadeTarget;
    CProjectile *_pGrenadeProjectile;
    GRENADE_TYPE _GrenadeType;
    CProjectile *_pProjectile;
    bool _bConstrainProjectile;
    ZeroObject *_pLeftPart;
    ZeroObject *_pLeftParent;
    ZeroObject *_pRightPart;
    ZeroObject *_pRightParent;
    ZeroMatrix _LeftMatrix;
    ZeroMatrix _RightMatrix;
    bool _bDropping;
    bool _bBody;
    float _BodyTime;
    bool _bDropped;
    bool _bUpdateCalled;
    CCore *_pDragger;
    hkConstraintInstance *_pDraggerConstraint;
    CCore *_pCarriedBody;
    bool _bPathing;
    float _timeUnderVehicle;
    static ZeroTree<CAnimation *,CRC> s_BodyAnims;
    static ZeroTree<CRC,CRC> s_BodyCinAnims;
    static bool s_bTblInit;
    static CAnimation *s_TransDummy[6];
    static CAnimation *(*s_Transitions[42][42])[6];
    static CAnimation *s_Transitions60[42][42];
    static CAnimation *s_Triggers[42][43];
    static CAnimation *s_StartKnl[16][6][2];
    static CAnimation *s_StartStd[16][6][2];
    static CAnimation *s_StartKnlSight[16][6][2];
    static CAnimation *s_StartStdSight[16][6][2];
    static CAnimation *s_StartDrag[16][6][2];
    static CAnimation *s_StartStdCarry[16][6][2];
    static CAnimation *s_StartStdTagged[16][6][2];
    static CAnimation *s_StartDummy[16][6][2];
    static CAnimation *(*s_Start[42])[16][6][2];
    static CAnimation *s_StopKnl[16][6][2];
    static CAnimation *s_StopStd[16][6][2];
    static CAnimation *s_StopKnlSight[16][6][2];
    static CAnimation *s_StopStdSight[16][6][2];
    static CAnimation *s_StopDrag[16][6][2];
    static CAnimation *s_StopStdCarry[16][6][2];
    static CAnimation *(*s_Stop[42])[16][6][2];
    static ZeroVector3 s_GrenadePos[4][2];
    static TIdlePosture s_Parents[42];
    static CAnimation *s_WeaponTweaks[42][3];
    static CAnimation *s_HeadTweaks[42];
    static CAnimation *s_MoveWeaponTweaks[16];
    static CAnimation *s_MoveWeaponTweaksV[16][2][2];
    static CAnimation *s_MoveHeadTweaks[16];
    static TIdlePosture s_TriggerParents[42];
    static CAnimation *s_Shoot[42];
    static CAnimation *s_ShootRsh;
    static CAnimation *s_HoldTriggers[16];
    static CAnimation *s_Move[16][2];
    static CAnimation *s_MoveUp[16][2];
    static CAnimation *s_MoveDown[16][2];
    static CAnimation *s_KnlAdjusts[4][5];
    static CAnimation *s_StdAdjusts[4][5];
    static CAnimation *s_IdleHitAnims[42];
    static CAnimation *s_MoveHitAnims[16];
    static CAnimation *s_CornerFire[4];
    static TIdlePosture s_CornerFireIdle[4];
    static CAnimation *s_CornerRecover[4][5];
    static bool s_LODBones[64];
    static TDamageState s_DmgState[5][10];
    static int s_iGun;
    static int s_iClav;
    static int s_iShoulder;
    static int s_iElbow;
    static int s_iWrist;
    static int s_iIK;
    static int s_iCog;
    static float s_TurnAngles[6];
    static float s_AdjustAngles[6];
    static float s_MoveAngles[16];
    static CRC s_StdIdles[42];
    static const ZeroRttiInfo rtti;
    static const int _LoadSaveType;
};

}  // namespace fswth
