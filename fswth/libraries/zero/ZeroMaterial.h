#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

enum MaterialTypes : int {
    MTL_TYPE_GENERIC, MTL_TYPE_EMISSIVE, MTL_TYPE_SCROLLING, MTL_TYPE_SCROLLING_DECAL, MTL_TYPE_WINDOW,
    MTL_TYPE_ALPHABLEND, MTL_TYPE_ALPHATEST, MTL_TYPE_ALPHAKILL, MTL_TYPE_SKIN, MTL_TYPE_NORMAL, MTL_TYPE_DECAL,
    MTL_TYPE_BLUR, MTL_TYPE_HEAT, MTL_TYPE_ANIMATED, MTL_TYPE_ANIMATED_DECAL, MTL_TYPE_ALPHAADD, MTL_TYPE_DECAL_CLAMP,
    MTL_TYPE_ENVMAP, MTL_TYPE_CUSTOM, MTL_TYPE_SKIN_ALPHATEST, MTL_TYPE_BUMP, MTL_TYPE_BUMPSKIN, MTL_TYPE_BUMPSPEC,
    MTL_TYPE_BUMPSPECSKIN, MTL_TYPE_SPEC, MTL_TYPE_SPECSKIN, MTL_TYPE_DMG, MTL_TYPE_FLESH, MTL_TYPE_BUMPFLESH,
    MTL_TYPE_NORMAL_AMBIENT, MTL_TYPE_SKIN_AMBIENT, MTL_TYPE_ALPHA_AMBIENT, MTL_TYPE_WATER, MTL_TYPE_VOLUMETRIC,
    MTL_TYPE_MAX,
};
enum MaterialFlags : int {
    MTL_FLAG_NONE, MTL_FLAG_LIGHTING_NONE = 0, MTL_FLAG_LIGHTING_RT, MTL_FLAG_LIGHTING_VCOLOR,
    MTL_FLAG_LIGHTING_TEXTURE, MTL_FLAG_VCOLOR, MTL_FLAG_CUSTOM = 8, MTL_FLAG_TRANSLUCENT = 16,
    MTL_FLAG_DOUBLESIDED = 32, MTL_FLAG_DISABLEFOG = 64, MTL_FLAG_DISABLEZWRITE = 128,
};
enum MaterialData : int {
    MTL_DATA_NONE, MTL_DATA_ENVMAP, MTL_DATA_SPECMAP, MTL_DATA_TERRAIN_TEX1 = 1, MTL_DATA_TERRAIN_TEX2,
    MTL_DATA_TERRAIN_BUMP = 4, MTL_DATA_TRUEALPHABLEND = 234,
};

union AttribData {
    AttribData(MaterialTypes, MaterialFlags, MaterialData, unsigned char);
    AttribData(const unsigned int);
    AttribData();
    bool operator==(const AttribData &);
    bool operator!=(const AttribData &);

    union {
        unsigned int value;
        struct {
            unsigned char flags;
            unsigned char type;
            unsigned char data;
            unsigned char arg;
        };
    };
};

class ZeroShader : public ZeroUnknown {
public:
};

struct ZeroMaterialDesc {
    ZeroMaterialDesc(ZeroMaterial *pMaterial);
    ZeroMaterialDesc(CRC, AttribData, uint32_t, ZeroSurface *const *, int);
    ZeroMaterialDesc(const ZeroMaterialDesc &Desc);
    ZeroMaterialDesc &operator=(const ZeroMaterialDesc &) = default;

    CRC crc;
    AttribData attrib;
    uint32_t attribFlags;
    int nTextures;
    ZeroSurface *pTextures[8];
};

class ZeroMaterial : public ZeroUnknown {
public:
    ZeroMaterial(const ZeroMaterial &mtl);
    ZeroMaterial(CLoadData *data);
    ZeroMaterial();
    static ZeroMaterial *UseDefaultMaterial();
    virtual ZeroUnknown *CreateClone() override = 0;
    virtual void Create(const ZeroMaterialDesc &Desc);
    AttribData GetAttrib();
    uint32_t GetAttribFlags();
    void SetAttrib(AttribData);
    void SetAttrib(uint32_t);
    void SetAttribFlags(uint32_t);
    uint32_t GetFVF();
    ZeroStateGroup *GetStateGroup(uint32_t);
    ZeroStateGroup *GetStateGroup();
    ZeroTexGroup *GetTexGroup(uint32_t);
    ZeroTexGroup *GetTexGroup();
    ZeroSurface *GetTexture(int);
    ZeroSurface *const *GetTextures();
    int GetNumTextures();
    ZeroMatrix *GetTexturesMatrix(int);
    void SetTexGroup(ZeroTexGroup *);
    void SetTexGroup(ZeroTexGroup *, uint32_t);
    void SetStateGroup(ZeroStateGroup *);
    void SetStateGroup(ZeroStateGroup *, uint32_t);
    ZeroSurface *GetTextureFromGroup(uint32_t, int);
    ZeroSurface *const *GetTexturesFromGroup(uint32_t);
    int GetNumTexturesFromGroup(uint32_t);
    void ReplaceTexture(CRC, ZeroSurface *);
    void AttachSurfaceMatrix(ZeroMatrix *matrixArg, int stage);
    ZeroMatrix *AllocateSurfaceMatrix(int stage);
    virtual bool ValidateFormat(uint32_t Format);
    virtual uint32_t GetRenderPriority(ZeroObject &Obj, unsigned int &bucket, bool bMerged);
    const ZeroColor &GetDiffuse() const;
    void SetDiffuse(const ZeroColor &);
    static uint32_t CalcStateVersion(TGfxMode, uint32_t);
    virtual uint32_t GetBucket() = 0;
    virtual void OverrideBucket(uint32_t) = 0;
    void FixUp(CLoadData *data);
    virtual void AttachShader(const VertexProgram *pVSH, const PixelProgram *pPSH, uint32_t ZeroFmt);
    virtual void AttachShader(ZeroShader *pShader, uint32_t Caps);
    virtual void AttachShader(uint32_t VSH, const PixelProgram *pPSH, uint32_t ZeroFmt);
    virtual void AttachShader(const VertexProgram *pVSH, uint32_t PSH, uint32_t ZeroFmt);
    virtual void AttachShader(uint32_t VSH, uint32_t PSH);
    virtual ~ZeroMaterial();
    ZeroMaterial &operator=(const ZeroMaterial &) = default;

    ZeroStateGroup *_pStateGroups[9];
    ZeroTexGroup *_pTexGroups[9];
    ZeroSurface *_pTextures[8];
    ZeroMatrix *surfaceMatrix[8];
    ZeroColor _Diffuse;
    unsigned int allocFlags;
    AttribData _Attrib;
    uint32_t _AttribFlags;
    uint32_t _fvf;
    int _NumTextures;
    KnownMark _Known;
    static int s_StateVersionLookup[10][2];
};

}  // namespace fswth
