#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct Sphere_t {
    Sphere_t(float *, float);
    Sphere_t(float, float, float, float);
    Sphere_t();

    float pos[3];
    float radius;
};

class CParticleStorm : public CEffect {
public:
    virtual bool Update(float t) override;
    virtual void Render(ZeroCamera *lpCamera) override;
    virtual ~CParticleStorm();
    static CParticleStorm &Get();
    void enable(bool bEnable);
    bool isEnabled();
    void setDefaults();
    void setVelocity(float x, float y, float z);
    void setColor0(float, float, float, float);
    void setColor1(float, float, float, float);
    void setDepthScale(float, float, float, float);
    void setDepthShift(float);
    void setMinDepthShift(float);
    void setMaxDepthShift(float);
    void setDefaultDepthShift(float);
    void setDepthAnimPeriod(float);
    void setDensityScale(float);
    void setDefaultDensityScale(float);
    void setMinDensityScale(float);
    void setMaxDensityScale(float);
    void setDensityAnimPeriod(float);
    void setVerticalShift(unsigned char);
    void enableDepthAnim(bool);
    void enableDensityAnim(bool);
    float getVelocityX();
    float getVelocityY();
    float getVelocityZ();
    ZeroColorValue *getColor0();
    ZeroColorValue *getColor1();
    ZeroColorValue *getDepthScale();
    float getDepthShift();
    float getMinDepthShift();
    float getMaxDepthShift();
    float getDefaultDepthShift();
    float getDepthAnimPeriod();
    float getDensityScale();
    float getMinDensityScale();
    float getMaxDensityScale();
    float getDefaultDensityScale();
    float getDensityAnimPeriod();
    unsigned char getVerticalShift();
    bool isDepthAnimEnabled();
    bool isDensityAnimEnabled();
    CParticleStorm(const CParticleStorm &) = default;
    CParticleStorm();
    void preInit();
    bool init();
    void clearNoiseMap(unsigned char val);
    bool buildNoiseMap();
    void buildSpheres();
    void destroySpheres();
    void buildPerlin();
    void destroyPerlin();
    float scurve(float x);
    float weight(float s, int i);
    float hash3d(int x, int y, int z);
    void shade(unsigned char *lpBase);
    void smooth(unsigned char *lpBase, uint32_t dwNumPasses);
    float sample(unsigned char *lpBits, float x, float y, float z);
    float noise(float x, float y, float z);
    Sphere_t *getSphere(uint32_t dwIndex);
    ZeroColorValue *getShiftScale();
    void updateDensity();
    void updateDepth();
    void setNoiseMap(ZeroSurface *);
    bool initShaders();
    bool initSurfaces();
    bool initMaterials();
    CParticleStorm &operator=(const CParticleStorm &) = default;

    float _tick;
    bool _bEnable;
    bool _bOnce;
    ZeroVector3 _lastPos;
    ZeroVector3 _lastDir;
    float _lastTheta;
    unsigned int _dwLastQuad;
    ZeroVector3 _volPos;
    ZeroVector3 _normVelocity;
    ZeroVector3 _velocity;
    ZeroColorValue _depthScale;
    float _minDepthShift;
    float _maxDepthShift;
    float _defaultDepthShift;
    float _depthAnimPeriod;
    ZeroColorValue _shiftScale;
    float _minDensityScale;
    float _maxDensityScale;
    float _defaultDensityScale;
    float _shiftAnimPeriod;
    ZeroColorValue _color[2];
    unsigned char _verticalShift;
    bool _bAnimDepth;
    bool _bAnimDensity;
    ZeroSurface *_lpNoiseMap;
    XBShader *_lpShaders[1];
    XBCustomMaterial *_pMtl;
    ZeroRenderDescriptor *_lpDesc;
    ZeroSurface *_lpRTBackBuffer;
    ZeroSurface *_lpRTDepth;
};

void ProcessParticleStormInfo(FScope *fScope);
void SaveParticleStormInfo(ZeroFile &file);

}  // namespace fswth
