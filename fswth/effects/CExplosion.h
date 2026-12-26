#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CExplosion : public CEffect {
public:
    enum FLAGS : int {
        FLAG_NONE, FLAG_CREATEPARTICLES, FLAG_CREATEWIND, FLAG_CREATESCORCHMARK = 4, FLAG_PLAYSOUND = 8,
        FLAG_APPLYTORIGIDBODIES = 16, FLAG_APPLYTOCHARACTERS = 32, FLAG_APPLYTOBREAKABLES = 64,
        FLAG_APPLYTOPROPS = 128, FLAG_RUMBLE = 256, FLAG_ALL = -1,
    };
    enum TYPE : int {
        TYPE_M67GRENADE, TYPE_M67GRENADE_AIR, TYPE_M203GRENADE, TYPE_M203GRENADE_AIR, TYPE_T72SHELL,
        TYPE_BRADLEYSHELL, TYPE_MORTAR, TYPE_HARMLESS_MORTAR, TYPE_RPGGRENADE, TYPE_RPGGRENADE_GROUND, TYPE_DYNAMITE,
        TYPE_INVISIBLE, TYPE_AIRSTRIKE, NUM_TYPES,
    };

    static bool Setup();
    static bool CreateExplosion(const ZeroVector3 &kPos, CExplosion::TYPE eType, CExplosion::FLAGS eFlags,
            CCore *pOwner, ZeroVector3, CRC, CRC);
    virtual bool Update(float fDelta) override;
    virtual void Render(ZeroCamera *pCamera) override;
    CExplosion(const CExplosion &) = default;
    CExplosion(const ZeroVector3 &kPos);
    virtual ~CExplosion();
    void CreateParticles();
    void CreateWind();
    void CreateScorchMark();
    void PlaySound();
    void ApplyForce(float fDelta, float fForceFactor);
    void InflictDamage();
    bool DamageBreakables();
    void NotifyProps();
    void Rumble(bool bExtraRumble);
    void RumblePlayer(bool bExtraRumble);
    void BodyChunks();
    CExplosion &operator=(const CExplosion &) = default;

    float _fAge;
    float _fMaxAge;
    int _lFrame;
    CExplosion::TYPE _eType;
    ZeroVector3 _kPos;
    ZeroVector3 _kDirection;
    float _fRadius;
    CExplosion::FLAGS _eFlags;
    CRC _crcParticleEffect;
    TDecalMotif _decalMotif;
    CRC _crcSound;
    DAMAGE _eDamage;
    DAMAGE_SCORE_TYPE _eDamageScoreType;
    CCore *_pOwner;
    bool _bCone;
    bool _bInstaDeath;
    float _fWindFactor;
    float _fRigidBodyFactor;
    float _fCharacterFactor;
    float _fBreakableFactor;
    float _fBreakableRadius;
    float _fRumbleFactor;
    static CRC s_crcGrenadeParticleEffects[3];
    static CRC s_crcShellParticleEffect;
    static CRC s_crcMortarParticleEffect;
    static CRC s_crcAirstrikeParticleEffect;
    static CRC s_crcRPGParticleEffects[2];
    static CRC s_crcBradleyShellParticleEffect;
    static CRC s_crcM67GrenadeSound;
    static CRC s_crcM203GrenadeSound;
    static CRC s_crcT72ShellSound;
    static CRC s_crcBradleyShellSound;
};

}  // namespace fswth
