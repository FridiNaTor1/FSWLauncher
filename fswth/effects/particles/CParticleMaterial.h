#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "render/quad_cutout.h"

namespace fswth {

// A corner of a particle's square as the graphics chip takes it
struct ParticleCorner {
    static constexpr uint32_t FORMAT = 0x1000110, CODEC = 0x50001;

    float x, y, z;
    ZeroColor colour;
    short u, v;
};

// What the squares hang on beside the particles
struct ParticleView {
    static ParticleView Now();

    ZeroMatrix camera;
    float pixels;  // of the display for a length of 1 at a distance of 1; 0: nothing is cut
};

class CParticleRenderer : public ZeroUnknown {
public:
    enum RENDERTYPE : int {
        RENDERTYPE_NONE, RENDERTYPE_PRERENDER, RENDERTYPE_RENDER, RENDERTYPE_POSTRENDER,
    };

    static int GetActiveRenderers();
    static void InitTables();
    virtual CParticleRenderer::RENDERTYPE GetRenderType() const = 0;
    virtual ZeroMaterial *GetMaterial();
    virtual void RenderSolid(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix, ZeroCamera *pCamera);
    virtual bool BeginRender(ZeroRenderDescriptor &kDesc, int nParticles);
    virtual void Render(ZeroRenderDescriptor &kDesc, CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix);
    virtual void EndRender(ZeroRenderDescriptor &kDesc);
    virtual bool BeginRenderImmediate(int nParticles);
    virtual void RenderImmediate(CParticleEmitter *pEmiter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix);
    virtual void EndRenderImmediate();
    virtual void DebugRender(CParticleEmitter *, const ZeroMatrix &, const ZeroMatrix &) = 0;
    // The squares of an emitter's particles, written to pOut, which has room for MOST_CORNERS of each. Returns their end. It
    // changes nothing else: two cores do it at once. (The original writes them between BeginRender and EndRender, into the
    // descriptor that is drawn right after)
    static constexpr int MOST_CORNERS = 12;
    virtual ParticleCorner *AddQuads(const CParticleEmitter &kEmitter, const ZeroMatrix &kMatrix, const ParticleView &kView,
            ParticleCorner *pOut) const;
    CParticleRenderer(const CParticleRenderer &) = default;
    CParticleRenderer();
    virtual ~CParticleRenderer();
    CParticleRenderer &operator=(const CParticleRenderer &) = default;

    static int _nRenderers;
};

class CParticleTextureRenderer : public CParticleRenderer {
public:
    static CParticleTextureRenderer *Get(CRC, unsigned int, int);
    static void Cleanup();
    void SetBlendMode(unsigned int);
    unsigned int GetBlendMode() const;
    CRC GetTexture() const;
    int GetType() const;
    CParticleTextureRenderer(const CParticleTextureRenderer &) = default;
    CParticleTextureRenderer(CRC, unsigned int, int);
    virtual ~CParticleTextureRenderer();
    CParticleTextureRenderer &operator=(const CParticleTextureRenderer &) = default;

    int _lType;
    CRC _lTexture;
    unsigned int _lBlendMode;
    static ZeroList<CParticleTextureRenderer *> _aTextureRenderers;
};

class CParticleStandardTextureRenderer : public CParticleTextureRenderer {
public:
    CParticleStandardTextureRenderer(const CParticleStandardTextureRenderer &) = default;
    CParticleStandardTextureRenderer(CRC, unsigned int, int);
    virtual ~CParticleStandardTextureRenderer();
    virtual CParticleRenderer::RENDERTYPE GetRenderType() const override;
    virtual ZeroMaterial *GetMaterial() override;
    virtual void DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix) override;
    virtual ParticleCorner *AddQuads(const CParticleEmitter &kEmitter, const ZeroMatrix &kMatrix, const ParticleView &kView,
            ParticleCorner *pOut) const override;
    CParticleStandardTextureRenderer &operator=(const CParticleStandardTextureRenderer &) = default;

    ZeroSurface *_pSurface;
    ZeroMaterial *_pMaterial;

private:
    // What of the particle's square can be seen; null: all of it counts
    const fsw::render::Cutout::Shape *GetShape(const fsw::render::Cutout &kCutout, const CParticle &particle,
            const ParticleView &kView) const;
    unsigned _nLimit = 0;  // a pixel needs an alpha above it to be seen
};

class CParticleHeatTextureRenderer : public CParticleTextureRenderer {
public:
    CParticleHeatTextureRenderer(const CParticleHeatTextureRenderer &) = default;
    CParticleHeatTextureRenderer();
    virtual ~CParticleHeatTextureRenderer();
    static CParticleHeatTextureRenderer *Get();
    virtual CParticleRenderer::RENDERTYPE GetRenderType() const override;
    virtual ZeroMaterial *GetMaterial() override;
    virtual bool BeginRenderImmediate(int nParticles) override;
    virtual void RenderImmediate(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix) override;
    virtual void EndRenderImmediate() override;
    virtual void DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix) override;
    static void Cleanup();
    CParticleHeatTextureRenderer &operator=(const CParticleHeatTextureRenderer &) = default;

    ZeroVertexRecord _kRecord;
    float _lUSize;
    float _lVSize;
    unsigned short _iVertex;
    int _iIndex;
    static bool _bDistortion;
    static float _aDistortion[256];
    static ZeroMaterial *_pHeatTextureRenderer;
    static ZeroRenderDescriptor *_pPrimitive;
    static CParticleHeatTextureRenderer *_pInstance;
};

class CParticleFlatTextureRenderer : public CParticleStandardTextureRenderer {
public:
    CParticleFlatTextureRenderer(const CParticleFlatTextureRenderer &) = default;
    CParticleFlatTextureRenderer(CRC, unsigned int, int);
    virtual CParticleRenderer::RENDERTYPE GetRenderType() const override;
    virtual void DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix) override;
    virtual ParticleCorner *AddQuads(const CParticleEmitter &kEmitter, const ZeroMatrix &kMatrix, const ParticleView &kView,
            ParticleCorner *pOut) const override;
    CParticleFlatTextureRenderer &operator=(const CParticleFlatTextureRenderer &) = default;
};

class CParticleMeshRenderer : public CParticleRenderer {
public:
    static CParticleMeshRenderer *Get(CRC, unsigned int, int);
    static void Cleanup();
    void SetBlendMode(unsigned int);
    unsigned int GetBlendMode() const;
    CRC GetMesh() const;
    int GetType() const;
    CParticleMeshRenderer(const CParticleMeshRenderer &) = default;
    CParticleMeshRenderer(CRC, unsigned int, int);
    virtual ~CParticleMeshRenderer();
    CParticleMeshRenderer &operator=(const CParticleMeshRenderer &) = default;

    int _lType;
    CRC _lMesh;
    unsigned int _lBlendMode;
    static ZeroList<CParticleMeshRenderer *> _aMeshRenderers;
};

class CParticleStandardMeshRenderer : public CParticleMeshRenderer {
public:
    CParticleStandardMeshRenderer(const CParticleStandardMeshRenderer &) = default;
    CParticleStandardMeshRenderer(CRC, unsigned int, int);
    virtual ~CParticleStandardMeshRenderer();
    virtual CParticleRenderer::RENDERTYPE GetRenderType() const override;
    virtual void RenderSolid(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix, ZeroCamera *pCamera) override;
    virtual void DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
            const ZeroMatrix &kCameraMatrix) override;
    CParticleStandardMeshRenderer &operator=(const CParticleStandardMeshRenderer &) = default;

    ZeroObject *_pMesh;
};

}  // namespace fswth
