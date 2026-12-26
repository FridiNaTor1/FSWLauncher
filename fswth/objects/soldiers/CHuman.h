#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/gameobject/AnimObject.h"
#include "fswth/import/text.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum TBodyPart : int {
    BODYPART_HEAD, BODYPART_TORSO, BODYPART_UPPER_LEFTARM, BODYPART_LOWER_LEFTARM, BODYPART_UPPER_RIGHTARM,
    BODYPART_LOWER_RIGHTARM, BODYPART_UPPER_LEFTLEG, BODYPART_LOWER_LEFTLEG, BODYPART_UPPER_RIGHTLEG,
    BODYPART_LOWER_RIGHTLEG, BODYPART_COUNT,
};
enum VO_TABLE : int {
    VO_TABLE_MAIN, VO_TABLE_LEVEL, VO_TABLE_COMMON,
};

struct VOVariation {
    CRC key;
    import::VOVariations of;
};

class CVOTable {
public:
    explicit CVOTable(const void *data);
    CVOTable(const CVOTable &) = delete;
    CVOTable &operator=(const CVOTable &) = delete;
    VO_TABLE GetType();
    void Init(const wchar *text);
    void Init(const wchar *data, int size);
    void Init();
    void Free();
    const VOLine *FindLine(CRC);
    const VOVariation *FindVariation(CRC);
    bool HasLine(const VOLine *line) const;

    // Was {type, counts, text} with the lines, the variations and the lip data behind it in the pak
    VO_TABLE _Type;
    std::vector<VOLine> _Lines;            // sorted by key
    std::vector<VOVariation> _Variations;  // sorted by key
    std::vector<wchar> _Text;
};

class CHuman : public CAnimObject {
public:
    enum TWeaponLocation : int {
        LOCATION_NONE, LOCATION_HANDS, LOCATION_BACK,
    };
    enum TStairsDir : int {
        STAIRS_NONE, STAIRS_UP, STAIRS_DOWN,
    };
    enum TTurn : int {
        TURN_NONE, TURN_0, TURN_90L, TURN_90R, TURN_180L, TURN_180R, TURN_COUNT,
    };
    enum TAnimMode : int {
        MODE_IDLE, MODE_TRANSITION, MODE_TRIGGER, MODE_TURN, MODE_START, MODE_STOP, MODE_MOVE, MODE_ADJUST,
        MODE_DEATH, MODE_CUSTOM, MODE_CUSTOM_IDLE, MODE_CIN_IDLE,
    };
    enum TAnimBlend : int {
        BLEND_NORMAL, BLEND_STAIRS, BLEND_MOVEAIM,
    };
    struct CAnim;
    struct CWaypoint;
    class CSmokingObjects;
    struct CAnim {
        CHuman::TAnimMode _Mode;
        TIdlePosture _Idle;
        float _Time;
        CAnimation *_pAnim;
        CAnimation *_pAnim2;
        float _Blend;
        float _Duration;
        CHuman::CAnim *_Next;
        float _InBlend;
        float _OutBlend;
        float _TurnScale;
        float _MoveScale;
        int _Lf;
        CHuman::TAnimBlend _BlendType;
        float _StartAngle;
        float _MoveAngle;
        ZeroVector3 _TransLeft;
        float _TurnLeft;
        TTriggerAnim _Trigger;
    };
    struct CWaypoint {
        ZeroVector3 _Pos;
        ZeroVector3 _Normal;
        float _Distance;
    };
    class CSmokingObjects {
    public:
        enum TCigOffset : int {
            CIG_HAND, CIG_MOUTH,
        };
        enum TPackOffset : int {
            PACK_HAND,
        };

        CSmokingObjects();
        ~CSmokingObjects();
        void Update(float fElapsedTime);
        void CreateCig();
        void DestroyCig();
        void AttachCig(ZeroObject *pNewParent);
        void DetachCig();
        void SetCigOffset(CHuman::CSmokingObjects::TCigOffset offset);
        void CreatePack();
        void DestroyPack();
        void AttachPack(ZeroObject *pNewParent);
        void DetachPack();
        void SetPackOffset(CHuman::CSmokingObjects::TPackOffset offset);
        void CreateFlameFX(ZeroObject *pParent);
        void CreateExhaleSmokeFX(ZeroObject *pParent);
        void CreateSecondarySmokeFX();
        void DestroyAllParticleFX();
        void DestroySecondarySmokeFX();
        void CreateFlameLight(ZeroObject *pParent);
        void DestroyFlameLight();
        void UpdateFlameLight();

        ZeroObject *_pCigMesh;
        ZeroObject *_pPackMesh;
        CParticleEffect *_pFlameFX;
        CParticleEffect *_pExhaleFX;
        CParticleEffect *_pSecondaryFX;
        CSceneLight *_pFlameLight;
    };
    typedef ZeroList<CHuman::CWaypoint> CWaypointList;

    static void CheckMem();
    void QueueAnim(CHuman::TAnimMode mode, TIdlePosture idle, float inBlend, float outBlend, CAnimation *pAnim,
            CAnimation *pAnim2, float blend, float turnScale, float moveScale);
    bool CheckNextAnim(CHuman::TAnimMode mode, TIdlePosture idle, float inBlend, float outBlend, CAnimation *pAnim,
            CAnimation *pAnim2, float blend, float turnScale, float moveScale);
    void RemoveAnim();
    void Turn(float angle);
    void ApplyAnimation(float t);
    virtual CAnimation *FindLoadAnimation(CRC) = 0;
    CHuman(CHuman &) = default;
    CHuman();
    void InitInstance(CRC, CRC, CRC, const char *, const char *);
    void SetupLODs();
    void Reset();
    void ReInit(CRC, CRC, const char *, const char *);
    virtual void HandleEvent(CRC, CRC);
    virtual ~CHuman();
    ZeroID GetAISoldierID();
    CAISoldier *GetAISoldier();
    virtual void SetAISoldier(CAISoldier *pAISoldier);
    const char *GetDisplayName();
    const char *GetVoice();
    virtual CSoldier *GetSoldier();
    virtual CCivilian *GetCivilian();
    void ForceLowDetail();
    void ClearQueue();
    void ClearTail();
    virtual float GetBaseHitProbability();
    virtual float GetBaseDamageProbability();
    virtual float GetAttackScoreModifier();
    virtual float GetUnderFireDuckTimeModifier();
    virtual float GetUnderFireDuckChanceModifier();
    virtual float GetUnderFireAttackWindowModifier();
    virtual float GetEngagedDuckTimeModifier();
    virtual float GetEngagedDuckChanceModifier();
    virtual float GetEngagedAttackWindowModifier();
    virtual void SetInitialPosition(const ZeroVector3 &kPos);
    virtual void SetInitialOrientation(const ZeroVector3 &) = 0;
    void SetupHeadsAndWeaponLods();
    void SetDummyVisible(bool bDummyVisible, CRC);
    virtual bool IsEnteringVehicle();
    virtual void SetEnteringVehicle(bool bEntering);
    virtual bool IsExitingVehicle();
    virtual void SetExitingVehicle(bool bExiting);
    virtual bool IsRidingInVehicle();
    virtual void SetRidingInVehicle(bool bRiding);
    void SetProp(CRC);
    CProp *GetProp() const;
    void EnterVehicleInstant(const char *sAnimationName, AnimationSet *pAnimSet);
    void MoveWeapon(CHuman::TWeaponLocation location);
    bool SwingDoor(const char *sDoor, const ZeroVector3 &vAxis, float fTotalRotation, float fVel, bool bSilent);
    bool SwingDoorOpen(const char *sDoor, const ZeroVector3 &vAxis, float fTotalRotation, float fVel, bool bSilent);
    bool SwingDoorClose(const char *sDoor, bool bSilent, float fVelocity);
    virtual void SetTweakDirection(TTweakPoint, ZeroVector3, float) = 0;
    virtual ZeroVector3 GetTweakDirection() = 0;
    virtual ZeroVector3 GetCurTweakDirection() = 0;
    virtual void ClearTweakDirection() = 0;
    virtual bool IsTweakCleared() = 0;
    void SetLOD(int);
    int GetLOD() const;
    void DisableGunLOD();
    void ForceTopLOD(bool);
    virtual void SetIdlePosture(TIdlePosture posture);
    TIdlePosture GetIdlePosture() const;
    TMovePosture GetMovePosture() const;
    bool HasOrientation() const;
    float GetOrientation() const;
    float GetCurrOrientation() const;
    const ZeroVector3 &GetCurrPosition() const;
    void SetCurrPosition(const ZeroVector3 &pos);
    bool IsIdle();
    bool IsIdle(TIdlePosture idle);
    bool IsTransition();
    bool IsCustomIdle();
    bool IsCinematicIdle();
    bool IsModeCustom();
    virtual bool IsPlayingTrigger();
    bool IsQueuedTrigger(TTriggerAnim trigger);
    bool IsInRadioPosture();
    void ExitRadioPosture();
    virtual void SetOrientation(const float angle);
    virtual void SetOrientation(const ZeroVector3 &Dir);
    virtual void SetTransitionBlend(float blend);
    virtual bool IsSighted() = 0;
    virtual bool ExitCinIdle(AnimationSet *) = 0;
    virtual bool QueueCinAnimation(CRC, AnimationSet *, float *, float, bool) = 0;
    void SetSpawnable(bool bSpawnable);
    bool IsSpawnable();
    bool IsMoving();
    ZeroVector3 GetWaypoint();
    ZeroList<CHuman::CWaypoint>::Iterator GetWaypointIT();
    bool ReachedWaypoint();
    void SetStairsInfo(CHuman::TStairsDir dir, float yStart, float yStop);
    virtual void StopMoving() = 0;
    virtual bool SetPath(ZeroList<ZeroVector3> &, TMovePosture, TIdlePosture, const ZeroVector3 &, bool) = 0;
    virtual float CalcETA(const ZeroVector3 &, TMovePosture) = 0;
    void SetInvincibility(bool);
    bool GetInvincibility() const;
    virtual bool ReadyToShoot() = 0;
    virtual bool FireGun(const ZeroVector3 &, CAIActor *) = 0;
    virtual bool ReloadGun() = 0;
    virtual void FireAbort() = 0;
    virtual bool IsFiring() = 0;
    virtual bool IsOutOfAmmo() = 0;
    void UpdateLimbMovement(float dt);
    void UpdateDeadGuy(float dt);
    TDamageState GetDamageState();
    bool IsFunctional();
    bool IsDead();
    virtual void SetDamageState(TDamageState) = 0;
    virtual void PlayDamage();
    virtual void BulletHit(const ZeroVector3 &kFrom, const ZeroVector3 &kTo);
    static void SetTransparencies(bool);
    static bool GetTransparencies();
    virtual void ActivateRagdoll();
    virtual void DeactivateRagdoll(bool bSetAnimModeToIdle);
    virtual void ResetRagdoll();
    CRagdoll *GetRagdoll(bool) const;
    CInventory *GetInventory();
    CWeapon *GetWeapon();
    CWeapon *GetPrimaryWeapon();
    const ZeroVector3 &GetGroinPosition() const;
    ZeroObject *GetCog() const;
    ZeroObject *GetCtGround() const;
    ZeroObject *GetCtHead() const;
    ZeroObject *GetCtRightHand() const;
    ZeroObject *GetCtLeftHand() const;
    ZeroObject *GetCtNeck() const;
    ZeroVector3 GetHeadPos();
    bool IsHeadPosKept() const;  // GetHeadPos() would change nothing
    CPhysicalCharacter *GetPhysChar();
    CCollisionBone *GetCollionBones();
    bool IsActive() const;
    virtual void Activate();
    virtual void DeActivate();
    virtual void Update(float) = 0;
    virtual void PreRender();
    void UpdateHuman(float dt, bool aObj);
    void UpdateBound();
    virtual void UpdateAlpha(float dt);
    // Split screen: one before a player's camera is seen through in that player's window only
    float &ShownAlpha();
    void UpdateShownAlpha(float &fAlpha, float dt);
    virtual void UpdateHead(float dt);
    void SmokeGetPack(bool left);
    void SmokeMouthCigarette();
    void SmokeReleasePack();
    void SmokeLightMatch(bool left);
    void SmokeLightCigarette();
    void SmokeThrowMatch();
    void SmokeThrowCigarette();
    void SmokeGrabCigarette(bool left);
    void SmokeExhale();
    float CalcCameraProximity();
    virtual bool TriggerAnimation(TTriggerAnim, float &) = 0;
    virtual bool CornerFire(TCornerFire) = 0;
    virtual bool CornerRecover(TCornerFire, const ZeroVector3 &, const ZeroVector3 &) = 0;
    virtual bool StairsBreach(const ZeroVector3 &, const ZeroVector3 &, bool) = 0;
    virtual bool QueueCustomAnim(CRC, CRC, float, AnimationSet *, TIdlePosture, TIdlePosture, bool, bool,
            float *) = 0;
    virtual bool QueueCustomAnim(CRC, AnimationSet *, TIdlePosture, TIdlePosture, bool, bool, float *) = 0;
    virtual bool SetCustomIdle(CRC, AnimationSet *) = 0;
    virtual void ResetIdle() = 0;
    void SetDetected(bool);
    bool IsDetected() const;
    virtual ZeroVector3 GetGrenadePos(TTriggerAnim, bool) const = 0;
    virtual bool ThrowGrenade(const ZeroVector3 *origin, const ZeroVector3 &velocity, const ZeroVector3 *target,
            bool bHighToss, TFiring fireType, GRENADE_TYPE grenadeType);
    virtual CSoundSource *GetSoundSource();
    virtual uint32_t HashState();
    ZeroObject *GetBoneFromBodyPart(TBodyPart eBodyPart);
    void SetAnimHead(CRC);
    float PlayHeadAnim(CRC, float);
    bool HasHeadAnim();
    CRC GetCurrentAnimCRC() const;
    float GetCurrentAnimTimeLeft() const;
    void SetHeadVisible(bool bVisible, int delay);
    static void CheckCustomAnims(AnimationSet *anims);
    static void CheckHeadAnims(CVOTable *table);
    static bool IsAnimationSetUsed(AnimationSet *anims);
    static void FreeTables();
    void DetachHead();
    void AttachHead();
    virtual void Render(uint32_t flags) override;
    float GetAlpha();
    void SetAlpha(float);
    virtual void OnStepEvent(const ZeroVector3 &kPos, CRC);
    virtual const char *GetAnimationSoundPrefix() const;
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void SetCinematicAnimSet(CRC);
    ZeroVector3 GetNeckPos();
    void ReleaseSoundSource();
    void UpdateSoundSource(float fDelta);
    CHuman &operator=(const CHuman &) = default;

    float _CurAngle;
    ZeroVector3 _CurPos;
    ZeroVector3 _lasFramePos;
    CHuman::CAnim *_pAnim;
    CHuman::CAnim *_pAnimLast;
    ZeroVector3 *_OldPos;
    ZeroQuaternion *_OldRot;
    float _StairsBlend;
    ZeroStrT<128> _DisplayName;
    ZeroStrT<128> _Voice;
    CAISoldier *_pAISoldier;
    bool _bHumanActive;
    CRC _crcProp;
    ZeroMatrix _RidingMat;
    bool _bIsExitingVehicle;
    bool _bIsEnteringVehicle;
    bool _bIsRidingInVehicle;
    bool _bSkipAllEvents;
    ZeroObject *_pCellphone;
    ZeroObject *_pLod1;
    ZeroObject *_pLod2;
    ZeroObject *_pLod3;
    ZeroObject *_pShadowLod1;
    ZeroObject *_pShadowLod2;
    ZeroObject *_pHeadLod1;
    ZeroObject *_pHeadLod2;
    ZeroObject *_pHeadLod3;
    ZeroObject *_pHelmetLod1;
    ZeroObject *_pHeadShadowLod1;
    ZeroObject *_pHeadShadowLod2;
    ZeroObject *_pHeadShadowLod3;
    ZeroObject *_pGunLod1;
    ZeroObject *_pGunLod2;
    int _CurLOD;
    bool _bForceLOD;
    hkAabbPhantom *_pPhantom;
    float _TweakSpeed;
    TIdlePosture _IdleReq;
    float _RequestedDir;
    bool _HasRequestedDir;
    TMovePosture _MoveReq;
    float _RequestedStopDir;
    TIdlePosture _StopIdleReq;
    bool _Stopping;
    ZeroList<CHuman::CWaypoint> _Path;
    ZeroList<CHuman::CWaypoint>::Iterator _CurWaypoint;
    CHuman::TStairsDir _StairsDir;
    float _StairsStart;
    float _StairsEnd;
    ZeroVector3 _EndDir;
    float _LastSpeed;
    bool _bInflictsDamage;
    bool _bIsInvincible;
    bool _bIsSpawnable;
    TDamageState _DmgState;
    float _DmgValue;
    float _DmgGroup;
    float _fStiffTime;
    float _fRagdollTime;
    ZeroVector3 _aLimbPositions[6];
    float _fAccumulatedLimbMovement;
    float _fLimbMovementTimer;
    CRagdoll *_pRagdoll;
    bool _bUseRagdoll;
    CHavokBody *_pKeyframedCharacterBox;
    CHavokBody *_pKeyframedCharacterBox2;
    CWeapon *_pPrimaryWeapon;
    CHuman::TWeaponLocation _PrimaryLocation;
    CWeapon *_pCurrentWeapon;
    ZeroObject *_pCog;
    ZeroObject *_pCtGround;
    ZeroObject *_pCtHead;
    ZeroObject *_pCtRightHand;
    ZeroObject *_pCtLeftHand;
    ZeroObject *_pCtNeck;
    ZeroObject *_pCtRightFoot;
    ZeroObject *_pCtLeftFoot;
    ZeroObject *_pCtRightGrabBone;
    ZeroObject *_pCtLeftGrabBone;
    CCollisionBone _collBones[11];
    CPhysicalCharacter *_pPhysics;
    ZeroVector3 _GroinPos;
    ZeroVector3 _HeadPos;
    TIdlePosture _HeadIdle;
    float _MovingTimeScale;
    bool _bPhysical;
    CHuman::CSmokingObjects _smokingObjects;
    bool _bDetected;
    CAnimation *_CustomIdle;
    CAnimHead *_AnimHead;
    ZeroObject *_pExtents[5];
    float _Alpha;
    float _OthersAlpha[local_players::kMax - 1] = {1.0f, 1.0f, 1.0f};
    int _HideHeadDelay;
    bool _HideHead;
    uint8_t _HeadHider = 0;  // the local player in whose window it is hidden
    CRC _cCinematicAnimSet;
    CSoundSource *_pSoundSource;
    float _fSoundSourceIdleTime;
    static local_players::PerPlayer<bool> _bNoTransparencies;
    static const ZeroRttiInfo rtti;
};

class CAnimHead : public CAnimObject {
public:
    enum : int {
        LIP_FRAME_BASE, LIP_FRAME_AA, LIP_FRAME_AE, LIP_FRAME_AW, LIP_FRAME_EL, LIP_FRAME_ER, LIP_FRAME_IY,
        LIP_FRAME_NG, LIP_FRAME_UW, LIP_FRAME_V, LIP_FRAME_W, LIP_FRAME_COUNT,
    };
    enum TBoneType : int {
        BONE_NONE, BONE_MOUTH, BONE_EYES, BONE_EYELIDS,
    };

    static CAnimation *FindAnim(CRC);
    static int FindBone(CRC);
    static void InitTables();
    void Init();
    void Setup(ZeroObject *owner);
    void InitInstance(CRC);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAnimHead(CAnimHead &) = default;
    CAnimHead();
    virtual ~CAnimHead();
    virtual void Update(float dt, bool TweakAlpha);
    float PlayAnimation(CRC, float);
    bool HasAnimation();
    void StopAnimation();
    // Not in the original, where the picture of the mouth is asked: whether a man still speaks, the same on all machines
    void StartTalking(CRC line, float time);
    void UpdateTalking(float dt);
    bool IsTalking() const { return _Line.NotEmpty(); }
    bool CheckAnim(CVOTable *table);
    void BindAnim();
    static void FreeTables();
    CAnimHead &operator=(const CAnimHead &) = default;

    float _BlinkTimer;
    float _Time;
    const VOLine *_pAnim;
    CRC _Line;
    float _TalkTime;
    static int s_EyeBones[4];
    static CAnimHead::TBoneType s_BoneTypes[64];
    static CAnimation *s_Animations[16];
    static CAnimation *s_AnimDefault;
    static CAnimation *s_EyeTweakUp;
    static CAnimation *s_EyeTweakDown;
    static CAnimation *s_EyeBlink;
    static bool s_bTblInit;
};

CVOTable *LoadVOTable(const void *data, const void *lngData);
void FreeVOTable(CVOTable *table);
CVOTable *LoadLipData(const char *table, const void *data, int size);
const ZeroList<CVOTable *> &GetVOTables();
const VOLine *GetSubtitleLine(CRC, VO_TABLE &, int &);
// This copy has not all of the ways to say something; how many there are of a line; what it says when `var` is said
bool LacksWordings();
const VOLine *FindSubtitleLine(CRC key);  // no way of several is drawn
int CountLipFrames(CRC key);  // -1: the line has no mouth in this copy
int CountLipFrames(const void *lipData);
int CountWordings(CRC key);
int GetOwnWording(CRC key, int var);
const wchar *GetSubtitleText(CRC, VO_TABLE &, int &);

extern float g__forceGroup;
extern float g_HumanFadeInSpeed;
extern float g_HumanFadeOutSpeed;
extern float g_HumanMinAlpha;
extern bool g__bForceBloody;
extern bool g__bResetBlood;
extern int g_nHumanZeroObjects;
extern int g_nHumanObjects;

}  // namespace fswth
