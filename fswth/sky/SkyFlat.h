#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

class ZeroUV {
public:
    ZeroUV(const float, const float);
    ZeroUV();
    void Set(float, float);

    float u;
    float v;
};

struct _SkyFlatLayer_t {
    char lpszTextureName[256];
    ZeroUV offset;
    ZeroUV speed;
    ZeroMatrix mtx;
};

struct _SkyFlatInfo_t {
    _SkyFlatLayer_t layerInfo[2];
    ZeroSurface *textures[3];
    float heightCenter;
    float heightEdge;
    int skyModulate;
    float tileSize;
    bool bFade;
    float fadeRange[2];
};

class CSkyFlatEnvironment {
public:
    ~CSkyFlatEnvironment();
    static CSkyFlatEnvironment &Get();
    _SkyFlatInfo_t *getInfo();
    XBCustomMaterial *getMaterial();
    XBVertexShader *getVertexShader();
    XBShader *getShader();
    void setMaterial(XBCustomMaterial *);
    void setVertexShader(XBVertexShader *);
    void setShader(XBShader *);
    void setFixedFunction(bool);
    bool useFixedFunction();
    CSkyFlatEnvironment(const CSkyFlatEnvironment &) = default;
    CSkyFlatEnvironment();
    CSkyFlatEnvironment &operator=(const CSkyFlatEnvironment &) = default;

    XBCustomMaterial *_lpMaterial;
    XBVertexShader *_lpVertexShader;
    XBShader *_lpShader;
    _SkyFlatInfo_t _info;
    bool _bFixedFunction;
};

class SkyFlat {
public:
    static void Init();
    static void Build();
    static void Close();
    static void Submit(ZeroCamera *lpCamera);
    static bool IsBefore(const ZeroVector4 &sphere, const ZeroVector4 &eye, int nSkyFlags);
};

void ProcessFlatInfo(FScope *fScope);
void SaveFlatInfo(ZeroFile &file);

}  // namespace fswth
