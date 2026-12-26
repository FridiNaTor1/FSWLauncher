#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEmitter.h"
#include "fswth/gameobject/AnimObject.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"

namespace fswth {

class CBirdEmitter : public CEmitter, public CLoadSave {
public:
    static CBirdEmitter *Create(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, CRC, bool);
    virtual bool Update(float fDelta) override;
    virtual void Render(ZeroCamera *pCamera) override;
    static void GrenadeNotifyAll(const ZeroVector3 &pos);
    static void BulletHitNotifyAll(const ZeroVector3 &pos);
    static void FireGunNotifyAll(const ZeroVector3 &pos);
    static void FrameTick();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CBirdEmitter(const CBirdEmitter &) = default;
    CBirdEmitter();
    void Init(const ZeroSphere &kSphere);
    virtual ~CBirdEmitter();
    CBird *CreateBird(CCore **lplpCores, unsigned int dwCount, CRC);
    void DestroyBird(CBird *pBird);
    bool ValidatePos(CCore **lplpCores, unsigned int dwCount, const ZeroVector3 &kPosition);
    bool ValidatePos(ZeroList<CCore *> &, const ZeroVector3 &);
    void GrenadeNotification(const ZeroVector3 &pos);
    void BulletHitNotification(const ZeroVector3 &pos);
    void FireGunNotification(const ZeroVector3 &pos);
    CBirdEmitter &operator=(const CBirdEmitter &) = default;

    ZeroList<CBird *> _kBirds;
    bool _bGrenadeNotification;
    ZeroVector3 _grenadePos;
    bool _bBulletHitNotification;
    ZeroVector3 _bulletHitPos;
    bool _bFireGunNotification;
    ZeroVector3 _FireGunPos;
    float _fTimeWithoutNotifications;
    bool _bPointEmitter;
    unsigned char _flags;
};

class CBird : public CAnimObject {
public:
    enum STATE : int {
        STATE_NONE, STATE_IDLE, STATE_TAKEOFF, STATE_FLY, STATE_WALK, STATE_DO_NOTHING, STATE_DIE, STATE_DEAD,
    };

    static CBird *Create(CRC);
    CBird(CBird &) = default;
    CBird();
    virtual ~CBird();
    void InitInstance(CRC, const ZeroVector3 &, CBirdEmitter *);
    bool Update(CCore **lplpCores, unsigned int dwCount, float fDelta);
    bool Update(ZeroList<CCore *> &, float);
    void Init();
    void StartAnimation(CAnimation *pAnimation, bool bLoop);
    void SetNextAnimation(CAnimation *pAnimation, bool bLoop);
    void UpdateState(float fDelta);
    void UpdateAnimation(float fDelta);
    virtual void ShowPose() override;
    bool HandleThreats(CCore **lplpCores, unsigned int dwCount);
    bool HandleThreats(ZeroList<CCore *> &);
    char GetAnimID(CAnimation *pAnim);
    CAnimation *GetAnim(char id);
    CBird &operator=(const CBird &) = default;

    ZeroMatrix _kDeathMatrix;
    ZeroVector3 _animationDeltaPos;
    ZeroVector3 _pos;
    CBirdEmitter *_pEmitter;
    ZeroObject *_pRoot;
    float _fTimeInState;
    ZeroVector3 _animRootPos;
    float _fGroundY;
    float _fCastRayY;
    float _fSpontaneousFlyoff;
    CBird::STATE _eState;
    CBird::STATE _eNextState;
    float _yRot;
    float _fAnimationTime;
    CAnimation *_pAnimation;
    bool _bAnimationLoop;
    bool _bKeepOnGround;
    float _fBlendTime;
    float _fLastAnimationTime;
    CAnimation *_pLastAnimation;
    bool _bLastAnimationLoop;
    ZeroVector3 _LastAnimRootPos;
    ZeroVector3 _LastAnimationDeltaPos;
    CAnimation *_pNextAnimation;
    bool _bNextAnimationLoop;
    bool _bStartAnim;
    char _cBird;
    char _cNeedsToTurn;
    float _fFarThreatDist;
    float _fShadowSize;
    float _fTimeSinceSound;
    CRC _crcMesh;
    float _fThreatLevel;
    ZeroVector3 _threatPos;
    struct {
        CAnimation *pAnim = nullptr, *pLast = nullptr;  // the one before goes on below it; none: the bones are where they belong
        float fTime = 0.0f, fLast = 0.0f, fPart = 1.0f;
    } _kPose;
    bool _bPoseWaits = false;  // a step has moved it since the bones were put where they belong
    struct {
        CAnimation *pLook;
        CAnimation *pPeck;
        CAnimation *pBreath;
        CAnimation *pWingFlop;
        CAnimation *pWalk;
        CAnimation *pHop;
        CAnimation *pTakeOff;
        CAnimation *pFlyUp;
        CAnimation *pFlyStraight;
        CAnimation *pSoar;
    } _anim;
};

}  // namespace fswth
