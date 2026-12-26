#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum WIND : int {
    WIND_NONE, WIND_DIRECTIONAL, WIND_AMBIENT, WIND_EXPLOSION = 4, WIND_TUNNEL = 8, WIND_ALL = -1,
};
enum ECMODE : int {
    EC_NONE, EC_FLAT, EC_FULL,
};

// Two lines of the PS Vita's cache. What is known needs only the first
struct alignas(32) ZeroRenderItem {
    ZeroRenderItem();

    ZeroObject *_pObject;
    XBKnownPiece *_pKnown;         // how it was drawn before, or nothing (XBKnownDraws)
    uint32_t _nPlace;              // of the known one: where its object's rows are among the constants of the picture
    short _nPrim;
    unsigned short _nLighting;
    ZeroRenderDescriptor *_pDesc;  // what is drawn, none: the object draws itself
    XBMaterial *_pMaterial;
    ZeroColor _Color;
    ZeroColor _MtlPaint;
    float _DmgValue;
    float _ScrollingOverride;
    ZeroVector3 _SunDir;
    uint16_t _nStanding = NOT_STANDING;  // the number of the part that stands (StandingScene), where the two are compared
    uint8_t _nLayer = 0;                 // of a decal: StandingScene::GetLayer
    bool _bLitByPicture = false;         // foliage that stands still has no light of its own. Where there is no _pDesc
    static constexpr uint16_t NOT_STANDING = 0xffff;
};

class CParticleEffect : public ZeroObject {
public:
    struct CRenderGroup {
        CRenderGroup();
        ~CRenderGroup() = default;

        CParticleEffect::CRenderGroup *_pNext;
        int _nEmitters;
        CParticleRenderer *_pRenderer;
    };

    CParticleEffect(const CParticleEffect &) = default;
    CParticleEffect();
    virtual ~CParticleEffect();
    static int GetActiveEffects();
    void Kill();
    float GetLifeTime();
    float GetStopTime() const;
    CRC GetDescCRC() const;
    float GetBirthRateFactor() const;
    void SetBirthRateFactor(float);
    void SetBirthRateRange(float, float);
    bool IsManualUpdate() const;
    void SetMatrix(const ZeroMatrix &kMatrix);
    void SetManualUpdate(bool);
    void EnableEnvironmentCollisions(ECMODE eMode);
    void EnableParticleCollisions(float fEnable);
    void EnableWinds(float fEnable);
    void EnableWindsEx(WIND eWinds, float fEnable);
    void EnableInheritSpeed(float fEnable);
    void EnableOptimization(bool bEnable);
    bool TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroVector3 *pIntersection,
            ZeroVector3 *pNormal);
    void Load(CBitStream *pStream);
    void Save(CBitStream *pStream);
    void Setup();
    bool Update(const ZeroMatrix &kCameraMatrix, float dt, bool bUpdateExtents);
    void Reset();
    void PreRender(ZeroCamera *pCamera);
    void Render(ZeroCamera *pCamera);
    void PostRender(ZeroCamera *pCamera);
    int GetPostRenderParticleCount();
    void AttachEmitter(CParticleEmitter *pEmitter);
    virtual void RenderSetup(ZeroRenderItem &kItem) override;
    CParticleEffect::CRenderGroup *CreateRenderGroup(ZeroList<CParticleEmitter *> &kEmitters);
    CParticleEffect &operator=(const CParticleEffect &) = default;

    ZeroList<CParticleEmitter *> _kEmitters;
    ZeroList<CParticleEmitter *> _kPreRenderEmitters;
    ZeroList<CParticleEmitter *> _kRenderEmitters;
    ZeroList<CParticleEmitter *> _kPostRenderEmitters;
    CParticleEffect::CRenderGroup *_pRenderGroups;
    float _fBirthRateFactor;
    bool _bBirthRateRange;
    float _fBirthRateRangeNear;
    float _fBirthRateRangeFar;
    bool _bManualUpdate;
    bool _bOptimized;
    ZeroVector3 _kLastPos;
    uint32_t _nSheet = 0;  // its number among the manager's, for ParticleSheets
    static int _nEffects;
};

}  // namespace fswth
