#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CEffectsManager {
public:
    enum : int {
        BULLET_HIT_CEMENT, BULLET_HIT_METAL, BULLET_HIT_GLASS, BULLET_HIT_WOOD, BULLET_HIT_GRAVEL, BULLET_HIT_STONE,
        BULLET_HIT_CEMENT_DARK, BULLET_HIT_CONCRETE_RED, BULLET_HIT_CONCRETE_YELLOW, BULLET_HIT_FLESH,
        BULLET_HIT_WATER, BULLET_HIT_HV_METAL, BULLET_HIT_HV_GLASS, BULLET_HIT_HV_CEMENT, BULLET_HIT_HV_CEMENT_DARK,
        BULLET_HIT_HV_CONCRETE_RED, BULLET_HIT_HV_CONCRETE_YELLOW, BULLET_HIT_HV_WOOD, BULLET_HIT_HV_STONE,
        BULLET_HIT_HV_DIRT, BULLET_HIT_HV_DIRT_DARK, BULLET_HIT_HV_WATER, COLLISION_S, COLLISION_M, COLLISION_L,
        COLLISION_XL, NUM_PARTICLES,
    };

    static CEffectsManager &Get();
    bool Setup();
    void CleanUp();
    void Update(float t);
    void Render(ZeroCamera *pCam);
    void RenderBuffered(ZeroCamera *pCam);
    void AttachEffect(CEffect *);
    void AttachBufferedEffect(CEffect *pEffect);
    bool FireGun(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, bool bStreak, CRC crcEffect, bool bSound,
            bool bFlash);
    void BulletHit(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, const ZeroVector3 &kHitNormal,
            HK_MATERIAL eMaterial, float fHitRadius, bool bPlaySound);
    void HavokCollisionHit(CRC soundCRC, ZeroVector3 point, float relVel, float masses);
    void StartChopperRumble(ZeroObject *pChopper);
    void StopChopperRumble();
    void CreateBloodSplash(const ZeroVector3 &hitPos, const ZeroVector3 &bulletDir, bool bKiller);
    void CreateBodyChunks(const ZeroVector3 &kPos);
    bool CreateShell(const ZeroVector3 &kFrom, const ZeroVector3 &kFacing, const ZeroVector3 &kDirection,
            float fSpeed);
    void RenderCylinder(ZeroVector3 &pos, ZeroColor &color0, float radius0, ZeroColor &color1, float radius1,
            float height);
    CEffectsManager(const CEffectsManager &) = default;
    CEffectsManager();
    ~CEffectsManager();
    void SetupCylinder();
    CEffectsManager &operator=(const CEffectsManager &) = default;

    ZeroList<CEffect *> _effects;
    ZeroList<CEffect *> _beffects;
    ZeroList<ZeroSurface *> _surfaces;
    int _nCurrentNumCollisions;
    CRC _crcEffects[26];
    float _fCollisionRemoveWait;
    ZeroObject *_pShell;
    ZeroList<CShellCase *> _kShellList;
    CRC _crcTestEffects[4];
    CParticleEffect *_apTestEffects[4];
    bool _bChooperRumbleOn;
    ZeroObject *_pRumbleChopper;
    ZeroVector3 _lpCylinderVerts[42];
    ZeroRenderDescriptor *_lpCylDesc;
    ZeroMaterial *_lpCylMtl;
    ZeroList<CBodyChunks *> _kBodyChunksList;
    static bool s_DebugEffectsEnabled;
};

}  // namespace fswth
