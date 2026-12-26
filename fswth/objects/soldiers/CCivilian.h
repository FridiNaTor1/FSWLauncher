#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

enum TCornerFire : int {
    CORNER_FIRE1_L, CORNER_FIRE1_R, CORNER_FIRE2_L, CORNER_FIRE2_R, CORNER_FIRE_COUNT,
};

// The file's record has the matrix's alignment: two names follow it at its padded end
struct alignas(16) WLDCivilian {
    ZeroMatrix matrix;
    CRC name;
    CRC mesh;
    CRC head;
    int team;
    CRC script;
    int spawnValue;
    CRC spawnPath;
    int spawnNode;
    int spawnPriority;
    int spawnDelay;
    bool active;
    bool spawnPathMandatory;
    bool female;
    bool noshadow;
};

class CCivilian : public CHuman {
public:
    void Reset();
    CCivilian(CCivilian &) = default;
    CCivilian();
    virtual ~CCivilian();
    void InitInstance(const WLDCivilian *pDesc, const char *DisplayName, const char *VoiceName);
    virtual void SetInitialOrientation(const ZeroVector3 &Dir) override;
    virtual void SetTweakDirection(TTweakPoint point, ZeroVector3, float) override;
    virtual ZeroVector3 GetTweakDirection() override;
    virtual ZeroVector3 GetCurTweakDirection() override;
    virtual void ClearTweakDirection() override;
    virtual bool IsTweakCleared() override;
    void CreateTransition(TIdlePosture from, TIdlePosture to, CHuman::TTurn turn1, CHuman::TTurn turn2, float blend,
            float inBlend);
    void ProcessIdle();
    void SkipIdles();
    TIdlePosture GetStdIdle(CRC);
    void QueueStdIdle(TIdlePosture stdIdle, AnimationSet *pCustomAnim, bool immediate);
    bool QueueCinIdle(CAnimation *anim, AnimationSet *pCustomAnim, bool immediate);
    virtual void SetIdlePosture(TIdlePosture posture) override;
    virtual bool IsSighted() override;
    virtual bool ExitCinIdle(AnimationSet *pCustomAnim) override;
    virtual bool QueueCinAnimation(CRC, AnimationSet *, float *, float, bool) override;
    virtual void UpdateMove(float dt);
    virtual void StopMoving() override;
    virtual bool SetPath(ZeroList<ZeroVector3> &path, TMovePosture move, TIdlePosture idle, const ZeroVector3 &dir,
            bool adjust) override;
    virtual float CalcETA(const ZeroVector3 &Target, TMovePosture move) override;
    virtual bool ReadyToShoot() override;
    virtual bool FireGun(const ZeroVector3 &target, CAIActor *pTarget) override;
    virtual bool ReloadGun() override;
    virtual void FireAbort() override;
    virtual bool IsFiring() override;
    virtual bool IsOutOfAmmo() override;
    void UpdateInjury(float dt);
    virtual void SetDamageState(TDamageState state) override;
    void Tick(float dt);
    virtual void HandleEvent(CRC, CRC) override;
    virtual void Update(float dt) override;
    virtual void Activate() override;
    virtual void DeActivate() override;
    virtual CCivilian *GetCivilian() override;
    void CivilianLoad();
    void CivilianShoot();
    virtual CAnimation *FindLoadAnimation(CRC) override;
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
    virtual ZeroVector3 GetGrenadePos(TTriggerAnim trigger, bool kneel) const override;
    virtual void ActivateRagdoll() override;
    virtual void ResetRagdoll() override;
    static void FreeTables();
    static CAnimation *FindAnim(CRC);
    static int FindBone(CRC);
    static int FindBone(const char *name);
    static void InitTables();
    static void RenderCallback(ZeroCamera *, ZeroRenderItem &);
    virtual const char *GetAnimationSoundPrefix() const override;
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCivilian &operator=(const CCivilian &) = default;

private:
    CAnimation *FindCustomAnim(CRC name, AnimationSet *pCustomAnim);

public:
    float _HTweak;
    float _HSpeed;
    ZeroVector3 _TargetDir;
    bool _bClearTweaks;
    float _DeathTimer;
    float _cIsMoaning;
    bool _bDead;
    ZeroObject *_pCamera;
    bool _bFemale;
    static bool s_bTblInit;
    static TIdlePosture s_Parents[5];
    static CAnimation *s_Transitions[5][5][6];
    static CAnimation *s_HeadTweaks[5];
    static CAnimation *s_MoveWeaponTweaks[4];
    static CAnimation *s_MoveHeadTweaks[4];
    static CAnimation *s_Start[5][4][6];
    static CAnimation *s_Stop[5][4][6];
    static CAnimation *s_Move[4];
    static CAnimation *s_MoveFem[4];
    static TDamageState s_DmgState[5][10];
    static float s_TurnAngles[6];
    static AnimationSet *s_CustomAnims;
    static CRC s_StdIdles[5];
    static const int _LoadSaveType;
};

}  // namespace fswth
