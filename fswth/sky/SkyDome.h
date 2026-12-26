#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/managers/SceneManager.h"

namespace fswth {

struct _SkyLightSound_t {
    ZeroVector3 position;
    float delay;
    CRC soundCRC;
};

struct _SkyLight_t {
    float time;
    float azim;
    float elev;
    float dist;
    float range;
    float att1;
    ZeroVector3 position;
    ZeroColorValue color;
    bool bSunRelative;
};

struct _SkyDynLight_t {
    ZeroPointLight light;
    ZeroColorValue color;
    ZeroVector3 pos;
    float range;
    float age;
    float time;
    CRC soundCrc;
    float soundDelay;
    bool bInUse;
};

struct _SkyLightInfo_t {
    _SkyLight_t lights[32];
    int numLights;
};

class CSkyDomeEnvironment {
public:
    static CSkyDomeEnvironment &Get();
    ~CSkyDomeEnvironment();
    void cleanup();
    int getNumPolys();
    int getVertexCount();
    int getIndexCount();
    int getDomeSize();
    float getDomeU();
    const char *getTextureName();
    float getIntensityScale();
    float *getAmbient();
    _SkyLightInfo_t *getLightInfo();
    ZeroObject *getObject();
    ZeroMesh *getMesh();
    ZeroRenderDescriptor *getDescriptor();
    XBVertexShader *getVertexShader();
    XBShader *getShader();
    XBCustomMaterial *getMaterial();
    void setVertexShader(XBVertexShader *);
    void setShader(XBShader *);
    void setMaterial(XBCustomMaterial *);
    bool useFixedFunction();
    void setDomeSize(int);
    void setTextureName(const char *lpszName);
    void setDomeU(float);
    void setIntensityScale(float);
    void setAmbient(float, float, float);
    void setObject(ZeroObject *);
    void setMesh(ZeroMesh *);
    void setDescriptor(ZeroRenderDescriptor *);
    void setFixedFunction(bool);
    void addScatterObject(ZeroObject *lpObject);
    void patchScatterObjects();
    void commitScatterConstants();
    void commitLights();
    void setSunIntensity(float intensity);
    void setRayleighMultiplier(float mul);
    void setMieMultiplier(float mul);
    void setGValue(float g);
    void setExtinctionScale(float scale);
    void setInScatterScale(float scale);
    void setSunColor(float r, float g, float b);
    float getSunIntensity();
    float getRayleighMultiplier();
    float getMieMultiplier();
    float getGValue();
    float getExtinctionScale();
    float getInScatterScale();
    const ZeroColorValue *getSunColor();
    bool reserveDynLight(ZeroColorValue &color, float range, float theta_degs, float phi_degs, float age, CRC, float);
    bool reserveRealtimeLight(ZeroColorValue &color, ZeroVector3 &pos, float range, float age, CRC, float);
    bool enableDynLights();
    void enableDynLights(bool);
    void setDynLightDelay(float);
    float getDynLightDelay();
    void bloomLights(bool);
    bool bloomLights();
    void addSound(ZeroVector3 *lpPosition, float delay, CRC);
    void updateLights();
    void updateSounds();
    CSkyDomeEnvironment(const CSkyDomeEnvironment &) = default;
    CSkyDomeEnvironment();
    void init();
    void patchScatterObject(ZeroObject *lpObject);
    void patchScatterMesh(ZeroMesh *lpMesh);
    void updateScatterConstants();
    void selectLights();
    CSkyDomeEnvironment &operator=(const CSkyDomeEnvironment &) = default;

    int _domeSize;
    char _lpszTextureName[256];
    float _domeU;
    float _intensityScale;
    float _ambient[3];
    _SkyLightInfo_t _lightInfo;
    ZeroObject *_lpObj;
    ZeroMesh *_lpMesh;
    ZeroRenderDescriptor *_lpDesc;
    XBVertexShader *_lpVertexShader;
    XBShader *_lpShader;
    XBCustomMaterial *_lpMaterial;
    XBShader *_lpATM_T1_Sun;
    XBShader *_lpATM_T1_TL;
    XBShader *_lpATM_T1_VL;
    XBShader *_lpATM_T1_Sun_AT;
    XBShader *_lpATM_T1_TL_AT;
    XBShader *_lpATM_T1_VL_AT;
    XBShader *_lpATM_T1_VL_Own;  // the last two for the one-pass way: the light isn't in the picture there
    XBShader *_lpATM_T1_TL_Own;
    XBShader *_lpDome[2][4];  // of the port: the dome's for 0 to 3 flashes that are lit, and only the alpha
    bool _bFixedFunction;
    ZeroObject *_scatterObjects[128];
    unsigned int _dwNumScatters;
    float _mulRal;
    float _mulMie;
    float _g;
    float _extScale;
    float _inScale;
    float _sunIntensity;
    ZeroColorValue _sunColor;
    ZeroVector4 _sunValues;
    ZeroVector4 _betaRal;
    ZeroVector4 _betaMie;
    ZeroVector4 _betaRalDash;
    ZeroVector4 _betaMieDash;
    ZeroVector4 _betaRM;
    ZeroVector4 _invBetaRM;
    ZeroVector4 _hg;
    ZeroVector4 _muls;
    _SkyLightSound_t _sounds[32];
    _SkyDynLight_t _dynLightsPool[32];
    _SkyDynLight_t _realtimeLightsPool[32];
    _SkyDynLight_t _currDynSet[4];
    ZeroPointLight *_dynLighting[4];
    unsigned int _dwDynLightsFlags;
    unsigned int _dwLightsInPool;
    unsigned int _dwRealtimeLightsInPool;
    float _dynLightDelay;
    unsigned short _nLighting;
    bool _bDynLighting;
    bool _bBloomLights;
    int _nLit;  // of the port: the flashes that are lit are the first so many of _dynLighting
};

class SkyDome {
public:
    static void Init();
    static int Build();
    static void Close();
    static void Submit(ZeroCamera *lpCamera, bool bOnlyGlow);
};

void ProcessScatterInfo(FScope *fScope);
void SaveScatterInfo(ZeroFile &file);
void ProcessDomeInfo(FScope *fScope);
void SaveDomeInfo(ZeroFile &file);

extern int domeLightIndex;

}  // namespace fswth
