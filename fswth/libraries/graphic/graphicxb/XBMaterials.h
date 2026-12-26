#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMaterial.h"

namespace fswth {

enum TGfxMode : int {
    GFXMODE_NORMAL, GFXMODE_AMBIENT, GFXMODE_LIGHT, GFXMODE_COLOR, GFXMODE_COLOR_FB, GFXMODE_SHADOWVOLUME,
    GFXMODE_SPECULAR,
    GFXMODE_WHOLE, GFXMODE_SHADE,  // the port's (XBWhole.cpp): the passes in one draw, and the same where a shadow lies
    GFXMODE_COVERED,               // and nothing but how bright its light is, for a decal that hides the rest (CSceneManager::RenderCovered)
    GFXMODE_COUNT,
};

struct MtlPrio {
    MtlPrio(MaterialTypes, uint32_t);

    MaterialTypes MtlType;
    uint32_t Prio;
};

struct XBDepthSort {
    unsigned int Depth : 32;
};

struct XBStateSort {
    unsigned int Prio4 : 6;
    unsigned int Prio3 : 10;
    unsigned int Prio2 : 8;
    unsigned int Prio1 : 8;
};

union XBRenderPriority {
    union {
        XBStateSort State;
        XBDepthSort Depth;
        uint32_t Value;
    };
};

class CLoadData {
public:
    int data;
};

class XBShaderGroup {
public:
    XBShaderGroup();
    XBShader *getShader(TGfxMode mode, uint32_t dwNumLights) const;
    void setShader(XBShader *lpShader, TGfxMode mode, uint32_t dwNumLights);
    void setShaders(XBShader *, XBShader *, XBShader *, XBShader *, XBShader *, TGfxMode);

    XBShader *_lpShaders[34];
    KnownMark _Known;
};

class XBMaterial : public ZeroMaterial {
public:
    XBMaterial(const XBMaterial &Mtl);
    XBMaterial();
    virtual ~XBMaterial();
    virtual void Render(const ZeroRenderDescriptor &Desc);
    bool IsFixedPipeline();
    uint32_t GetCaps() const;
    uint32_t GetStatePrio() const;
    XBShader *GetShader(uint32_t) const;
    void SetShader(XBShader *, TGfxMode, uint32_t);
    virtual uint32_t GetRenderPriority(ZeroObject &Obj, unsigned int &bucket, bool bMerged) override;
    uint32_t GetFlagsXB();
    static ZeroTexGroup *GetLightmap();
    static void InitAll();
    static void Cleanup();
    virtual uint32_t GetBucket() override;
    virtual void OverrideBucket(uint32_t bucket) override;
    void Setup(ZeroStateGroup *pStates, bool bAlphaBlend, bool bAlphaTest, bool bDecal);
    void SetLightShaders(TGfxMode Mode, XBShader *pShader, uint32_t ShaderCode);
    void UpdatePrio(uint32_t Bucket);
    // Draws made from it are kept (XBKnownDraws). False: it changes too often for that
    bool MarkKnown(bool bStands = false) {
        if (_Known.ChangesOften() || _ShaderGroup._Known.ChangesOften())
            return false;
        _Known.Set(bStands), _ShaderGroup._Known.Set();
        return true;
    }
    // What Render does beside the draw: nothing, it moves the coordinates (XBScrollingMaterial::GetScroll), or more
    enum TOwnRender { RENDER_DRAW, RENDER_SCROLL, RENDER_OWN };
    virtual TOwnRender GetOwnRender() const { return _dwFlags & 4 ? RENDER_OWN : RENDER_DRAW; }
    void SetupWhole(ZeroStateGroup *pStates, uint32_t Bucket, bool bSecond, ZeroSurface *pLightmap, ZeroSurface *pNormals);
    // This piece is lit at its corners (picture::Options::evenLight), by a program of its own
    bool IsEven(const ZeroRenderDescriptor &Desc) const;
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    XBMaterial &operator=(const XBMaterial &) = default;

    XBShaderGroup _ShaderGroup;
    uint32_t _Caps[GFXMODE_COUNT];
    XBRenderPriority _Prio;
    uint32_t _Bucket;
    uint32_t _dwFlags;
    static constexpr uint32_t FLAG_EVEN = 8;  // a wall whose flat pieces are
    static ZeroTexGroup *s_pLightmap;
    static ZeroTexGroup *s_pDiffuseTexGroups[4];
    static ZeroStateGroup *s_pDiffuseStateGroups[4];
    static ZeroStateGroup *s_pDiffuseStateGroupsNM[3];
    static ZeroTexGroup *s_pSpecTexGroups[4];
    static ZeroStateGroup *s_pSpecStateGroups[4];
    static const ZeroRttiInfo rtti;
};

class XBGenericMaterial : public XBMaterial {
public:
    XBGenericMaterial(const XBGenericMaterial &__that);
    XBGenericMaterial();
    virtual void Create(const ZeroMaterialDesc &Desc) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    virtual TOwnRender GetOwnRender() const override { return RENDER_DRAW; }
    virtual ZeroUnknown *CreateClone() override;
    XBGenericMaterial &operator=(const XBGenericMaterial &) = default;
};

class XBCustomMaterial : public XBMaterial {
public:
    XBCustomMaterial(const XBCustomMaterial &__that);
    XBCustomMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc) override;
    virtual void AttachShader(const VertexProgram *pVSH, const PixelProgram *pPSH, uint32_t ZeroFmt) override;
    virtual void AttachShader(XBShader *pShader, uint32_t Caps);
    virtual void AttachShader(uint32_t VSH, const PixelProgram *pPSH, uint32_t ZeroFmt) override;
    virtual void AttachShader(const VertexProgram *pVSH, uint32_t PSH, uint32_t ZeroFmt) override;
    virtual void AttachShader(uint32_t VSH, uint32_t PSH) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    XBCustomMaterial &operator=(const XBCustomMaterial &) = default;
};

class XBWaterMaterial : public XBMaterial {
public:
    XBWaterMaterial(const XBWaterMaterial &__that);
    XBWaterMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    XBWaterMaterial &operator=(const XBWaterMaterial &) = default;
};

class XBVolumetricMaterial : public XBMaterial {
public:
    XBVolumetricMaterial(const XBVolumetricMaterial &__that);
    XBVolumetricMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    XBVolumetricMaterial &operator=(const XBVolumetricMaterial &) = default;
};

class XBSpecMaterial : public XBMaterial {
public:
    XBSpecMaterial(const XBSpecMaterial &__that);
    XBSpecMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc) override;
    XBSpecMaterial &operator=(const XBSpecMaterial &) = default;
};

class XBDamageMaterial : public XBMaterial {
public:
    XBDamageMaterial(const XBDamageMaterial &__that);
    XBDamageMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    virtual TOwnRender GetOwnRender() const override { return RENDER_DRAW; }
    void Init();
    XBDamageMaterial &operator=(const XBDamageMaterial &) = default;
};

class XBBumpMaterial : public XBMaterial {
public:
    XBBumpMaterial(const XBBumpMaterial &__that);
    XBBumpMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    void Init();
    XBBumpMaterial &operator=(const XBBumpMaterial &) = default;
};

class XBSkinMaterial : public XBMaterial {
public:
    XBSkinMaterial(const XBSkinMaterial &__that);
    XBSkinMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    void Init();
    XBSkinMaterial &operator=(const XBSkinMaterial &) = default;
};

class XBNormalMaterial : public XBMaterial {
public:
    XBNormalMaterial(const XBNormalMaterial &__that);
    XBNormalMaterial(XBMaterial &, AttribData, uint32_t);
    XBNormalMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    static void InitAll();
    XBNormalMaterial &operator=(const XBNormalMaterial &) = default;
};

class XBDecalMaterial : public XBMaterial {
public:
    XBDecalMaterial(const XBDecalMaterial &__that);
    XBDecalMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    static void InitAll();
    void Init();
    XBDecalMaterial &operator=(const XBDecalMaterial &) = default;
};

class XBBlurMaterial : public XBCustomMaterial {
public:
    XBBlurMaterial(const XBBlurMaterial &__that);
    XBBlurMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    virtual bool ValidateFormat(unsigned int nZeroFormat);
    void SetBrightness(float);
    static void InitAll();
    void Init();
    XBBlurMaterial &operator=(const XBBlurMaterial &) = default;

    float _Power;
    static XBShader *s_pShader[2];
};

class XBAlphaMaterial : public XBMaterial {
public:
    XBAlphaMaterial(const XBAlphaMaterial &__that);
    XBAlphaMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    static void InitAll();
    XBAlphaMaterial &operator=(const XBAlphaMaterial &) = default;
};

class XBScrollingMaterial : public XBMaterial {
public:
    XBScrollingMaterial(const XBScrollingMaterial &__that);
    XBScrollingMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    virtual TOwnRender GetOwnRender() const override { return _dwFlags & 4 ? RENDER_SCROLL : RENDER_DRAW; }
    // How far it has moved, two ways in a row of the constants; `fScale` of its speed
    void GetScroll(float fScale, float (&Ways)[4][4]) const;
    static void InitAll();
    XBScrollingMaterial &operator=(const XBScrollingMaterial &) = default;

    uint32_t _dwScrollFlags;
    uint32_t _dwScrollDiffuse_Detail;
    uint32_t _dwScrollSpec_Bump;
    static ZeroStateGroup *s_pAlpha;
    static ZeroStateGroup *s_pSolid;
    static ZeroStateGroup *s_pAlphaDecal;
    static ZeroStateGroup *s_pSolidDecal;
};

class XBAnimatedMaterial : public XBScrollingMaterial {
public:
    XBAnimatedMaterial(const XBAnimatedMaterial &) = default;
    XBAnimatedMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    virtual void Render(const ZeroRenderDescriptor &Desc) override;
    virtual TOwnRender GetOwnRender() const override { return RENDER_OWN; }
    XBAnimatedMaterial &operator=(const XBAnimatedMaterial &) = default;
};

class XBEnvMaterial : public XBMaterial {
public:
    XBEnvMaterial(const XBEnvMaterial &__that);
    XBEnvMaterial(XBMaterial &, AttribData);
    XBEnvMaterial();
    virtual ZeroUnknown *CreateClone() override;
    virtual void Create(const ZeroMaterialDesc &Desc2) override;
    static void InitAll();
    XBEnvMaterial &operator=(const XBEnvMaterial &) = default;
};

extern bool g_DebugBufferingAllowed;
extern ZeroRenderState g_DefaultNMRStates[2];

}  // namespace fswth
