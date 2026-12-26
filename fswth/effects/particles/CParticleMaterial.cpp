#include "fswth/effects/particles/CParticleMaterial.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/particles/CParticleDesc.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/ParticleSheets.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/Sides.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"
#include "render/gpu.h"

namespace fswth {

static float s_aRotTable[5120];  // 4096 steps make a turn
static const float *s_pSinTable = s_aRotTable;
static const float *s_pCosTable = s_aRotTable + 1024;
float CParticleHeatTextureRenderer::_aDistortion[256];
int CParticleRenderer::_nRenderers;
bool CParticleHeatTextureRenderer::_bDistortion;
ZeroMaterial *CParticleHeatTextureRenderer::_pHeatTextureRenderer;
ZeroRenderDescriptor *CParticleHeatTextureRenderer::_pPrimitive;
CParticleHeatTextureRenderer *CParticleHeatTextureRenderer::_pInstance;
ZeroList<CParticleTextureRenderer *> CParticleTextureRenderer::_aTextureRenderers;
ZeroList<CParticleMeshRenderer *> CParticleMeshRenderer::_aMeshRenderers;

// The colour's floats have the bytes' range; what goes over it wraps as in the original
static ZeroColor ToColour(const ZeroColorValue &c) {
    const auto byte = [](float f) { return static_cast<unsigned char>(static_cast<int>(f)); };
    return ZeroColor(byte(c.r), byte(c.g), byte(c.b), byte(c.a));
}

// A square of a texture around p; a and b are its half sides
static ParticleCorner *AddQuad(ParticleCorner *pOut, const ZeroVector3 &p, const ZeroVector3 &a, const ZeroVector3 &b, ZeroColor kColor) {
    pOut[0] = {a.x + b.x + p.x, a.y + b.y + p.y, a.z + b.z + p.z, kColor, 0, 0};
    pOut[1] = {a.x + p.x - b.x, a.y + p.y - b.y, a.z + p.z - b.z, kColor, 0x7ff, 0};
    pOut[2] = {p.x - a.x - b.x, p.y - a.y - b.y, p.z - a.z - b.z, kColor, 0x7ff, 0x7ff};
    pOut[3] = {p.x - a.x + b.x, p.y - a.y + b.y, p.z - a.z + b.z, kColor, 0, 0x7ff};
    return pOut + 4;
}

// Of the same square only a part, in as many squares as it takes. The corners have the places that belong to their rounded texture
// coordinates, so every texel stays where it is
static ParticleCorner *AddShape(ParticleCorner *pOut, const ZeroVector3 &p, const ZeroVector3 &a, const ZeroVector3 &b,
        const fsw::render::Cutout::Shape &shape, ZeroColor kColor) {
    constexpr size_t MOST = std::extent_v<decltype(fsw::render::Cutout::Shape::at)>;
    ParticleCorner corners[MOST];
    for (int i = 0; i < shape.count; i++) {
        const int u = static_cast<int>(std::lround(shape.at[i][0] * 2047.0f));
        const int v = static_cast<int>(std::lround(shape.at[i][1] * 2047.0f));
        const ZeroVector3 at = p + a * (1.0f - static_cast<float>(2 * v) / 2047.0f) + b * (1.0f - static_cast<float>(2 * u) / 2047.0f);
        corners[i] = {at.x, at.y, at.z, kColor, static_cast<short>(u), static_cast<short>(v)};
    }
    static_assert(CParticleRenderer::MOST_CORNERS >= 4 * ((MOST - 1) / 2));
    for (int k = 1; k + 1 < shape.count; k += 2)
        for (int corner : {0, k, k + 1, std::min(k + 2, shape.count - 1)})
            *pOut++ = corners[corner];
    return pOut;
}

void CParticleRenderer::InitTables() {
    for (int i = 0; i < 5120; i++)
        s_aRotTable[i] = std::sin(static_cast<float>(i) * 0.0015339808f);
}

CParticleTextureRenderer *CParticleTextureRenderer::Get(CRC texture, unsigned int lBlendMode, int eType) {
    for (auto it = _aTextureRenderers.GetHead(); it; ++it) {
        CParticleTextureRenderer *renderer = *it;
        if (renderer->_lTexture == texture && renderer->_lBlendMode == lBlendMode && renderer->_lType == eType) {
            renderer->AddRef();
            return renderer;
        }
    }
    if (texture == CRC(static_cast<int>(0xf123331c)))  // "heat"
        return new CParticleHeatTextureRenderer();
    if (eType == 4)
        return new CParticleFlatTextureRenderer(texture, lBlendMode, eType);
    return new CParticleStandardTextureRenderer(texture, lBlendMode, eType);
}

CParticleTextureRenderer::CParticleTextureRenderer(CRC texture, unsigned int lBlendMode, int lType)
    : _lType(lType), _lTexture(texture), _lBlendMode(lBlendMode) {
    _aTextureRenderers.Append(this);
}

CParticleTextureRenderer::~CParticleTextureRenderer() {
    _aTextureRenderers.Remove(this);
}

CParticleStandardTextureRenderer::CParticleStandardTextureRenderer(CRC texture, unsigned int lBlendMode, int lType)
    : CParticleTextureRenderer(texture, lBlendMode, lType), _pMaterial(nullptr) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    _pSurface = video->UseSurface(texture);
    if (lBlendMode == 0)
        _pMaterial = video->CreateMaterial(
                ZeroMaterialDesc(CalcLowerCRC("ParticleNormal"), AttribData(0x534), 0, &_pSurface, 1));
    else if (lBlendMode == 1)
        _pMaterial = video->CreateMaterial(
                ZeroMaterialDesc(CalcLowerCRC("ParticleAdditive"), AttribData(0xf34), 0, &_pSurface, 1));
    if (_pMaterial)
        static_cast<XBMaterial *>(_pMaterial)->SetShader(XBShaderFactory::Get().FindShader(VSH_T1_RGB, PSH_T1),
                GFXMODE_NORMAL, 0);
    bool test = false;
    unsigned limit = 0;
    const ZeroStateGroup *states = _pMaterial ? _pMaterial->GetStateGroup(GFXMODE_NORMAL) : nullptr;
    for (const ZeroRenderState *s = states ? states->_pRStates : nullptr; s && s->state != ZERO_RENDERSTATE_END; s++) {
        if (s->state == ZERO_RENDERSTATE_ALPHATESTENABLE)
            test = s->value != 0;
        else if (s->state == ZERO_RENDERSTATE_ALPHAREF)
            limit = s->value;
    }
    _nLimit = test ? limit : 0;
}

CParticleStandardTextureRenderer::~CParticleStandardTextureRenderer() {
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
    if (_pSurface)
        _pSurface->Release();
    _pSurface = nullptr;
}

// The half sides of a particle that turns to the camera
static void BillboardSides(const CParticle &particle, const ZeroMatrix &kCameraMatrix, ZeroVector3 &up, ZeroVector3 &right) {
    const ZeroVector4 &r = kCameraMatrix.right___, &u = kCameraMatrix.up___;
    const float size = particle._fSize;
    if (particle._lRotation == 0) {
        right.Set(r.x * size, r.y * size, r.z * size);
        up.Set(u.x * size, u.y * size, u.z * size);
    } else {
        const int angle = particle._lRotation & 0xfff;
        const float cosine = s_pCosTable[angle] * size, sine = s_pSinTable[angle] * size;
        right.Set(u.x * sine + r.x * cosine, u.y * sine + r.y * cosine, u.z * sine + r.z * cosine);
        up.Set(u.x * cosine - r.x * sine, u.y * cosine - r.y * sine, u.z * cosine - r.z * sine);
    }
}

// The outline of a particle's square
static void DrawOutline(const ZeroVector3 &p, const ZeroVector3 &up, const ZeroVector3 &right, const ZeroColor &kColor) {
    Debug::Line(p + up - right, p + up + right, kColor, false);
    Debug::Line(p + up + right, p - up + right, kColor, false);
    Debug::Line(p - up + right, p - up - right, kColor, false);
    Debug::Line(p - up - right, p + up - right, kColor, false);
}

// From blue-green to yellow, the denser the particle
static ZeroColor OutlineColour(const CParticle &particle) {
    const unsigned char alpha = ToColour(particle._kColor).a;
    return ZeroColor(alpha, 255, static_cast<unsigned char>(255 - alpha), 255);
}

ParticleView ParticleView::Now() {
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    ParticleView view{video._pCamera->_WorldMtx, 0.0f};
    // (The pictures between two steps are made of the same corners in both)
    if (!picture::g_Options.smokeShape || fsw::gpu::Get().Following())
        return view;
    const auto &target = static_cast<const XBSurface &>(*XBVideo::GetVideo()->GetRenderTarget());
    const ZeroMatrix &projection = video._mProjMatrix;
    const ZeroViewport &port = video._pCamera->viewport;
    const float across = port.width2 * static_cast<float>(target.GetPixelWidth()) / static_cast<float>(target.GetWidth());
    const float down = port.height2 * static_cast<float>(target.GetPixelHeight()) / static_cast<float>(target.GetHeight());
    view.pixels = std::min(projection.right___.x * across, projection.up___.y * down);
    return view;
}

// The alpha test takes a pixel away again where there is little smoke, but the chip has worked it out by then: in thick smoke more
// than half of all it does. The squares face the camera, so what is cut is the same part of the texture everywhere
const fsw::render::Cutout::Shape *CParticleStandardTextureRenderer::GetShape(const fsw::render::Cutout &kCutout,
        const CParticle &particle, const ParticleView &kView) const {
    const ZeroMatrix &eye = kView.camera;
    const float depth = (particle._kPosition - ZeroVector3(eye.posit___)).Dot(ZeroVector3(eye.front___));
    // Drawn smaller than half its size the texture has its next level mixed in (stage 0's bias is -1), whose texels reach further.
    // And small ones aren't worth the corners
    const float least = std::max(32.0f, 0.5f * static_cast<float>(std::max(kCutout.width(), kCutout.height())));
    if (2.0f * particle._fSize * kView.pixels < least * depth)
        return nullptr;
    // The texel's alpha times this one, rounded to a byte, has to be above the limit
    const unsigned alpha = ToColour(particle._kColor).a;
    return &kCutout.shape(alpha ? ((2 * _nLimit + 1) * 255 + 2 * alpha - 1) / (2 * alpha) : 256);
}

ParticleCorner *CParticleStandardTextureRenderer::AddQuads(const CParticleEmitter &kEmitter, const ZeroMatrix &,
        const ParticleView &kView, ParticleCorner *pOut) const {
    const fsw::render::Cutout *cutout =
            kView.pixels != 0.0f && _pSurface ? static_cast<const XBSurface *>(_pSurface)->GetCutout() : nullptr;
    for (const CParticle *particle = kEmitter._pFirstParticle; particle; particle = particle->_pNext) {
        const auto *shape = cutout ? GetShape(*cutout, *particle, kView) : nullptr;
        if (shape && !shape->count)
            continue;
        ZeroVector3 right, up;
        BillboardSides(*particle, kView.camera, up, right);
        const ZeroColor colour = ToColour(particle->_kColor);
        pOut = shape ? AddShape(pOut, particle->_kPosition, up, right, *shape, colour)
                     : AddQuad(pOut, particle->_kPosition, up, right, colour);
    }
    return pOut;
}

void CParticleStandardTextureRenderer::DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &,
        const ZeroMatrix &kCameraMatrix) {
    CParticle *particle = nullptr;
    while ((particle = pEmitter->GetNextParticle(particle)) != nullptr) {
        ZeroVector3 right, up;
        BillboardSides(*particle, kCameraMatrix, up, right);
        DrawOutline(particle->_kPosition, up, right, OutlineColour(*particle));
    }
}

// These do not turn to the camera: they lie in one of the emitter's three planes
static void FlatSides(const CParticle &particle, const ZeroMatrix &kMatrix, ZeroVector3 &a, ZeroVector3 &b) {
    const auto turn = [&kMatrix](float front, float up, float right) {
        const ZeroVector4 &f = kMatrix.front___, &u = kMatrix.up___, &r = kMatrix.right___;
        return ZeroVector3(f.x * front + r.x * right + u.x * up, f.y * front + r.y * right + u.y * up,
                f.z * front + r.z * right + u.z * up);
    };
    const float size = particle._fSize;
    const uint32_t rotation = particle._lRotation * 3u % 0x3000;
    const uint32_t angle = (rotation >= 0x1000 && rotation < 0x2000 ? rotation + 0x400 : rotation) & 0xfff;
    const float cosine = s_pCosTable[angle] * size, sine = s_pSinTable[angle] * size;
    if (rotation < 0x1000) {
        a = turn(0.0f, sine, cosine);
        b = turn(-size, 0.0f, 0.0f);
    } else if (rotation < 0x2000) {
        a = turn(sine, 0.0f, cosine);
        b = turn(0.0f, -size, 0.0f);
    } else {
        a = turn(cosine, sine, 0.0f);
        b = turn(0.0f, 0.0f, -size);
    }
}

ParticleCorner *CParticleFlatTextureRenderer::AddQuads(const CParticleEmitter &kEmitter, const ZeroMatrix &kMatrix,
        const ParticleView &, ParticleCorner *pOut) const {
    for (const CParticle *particle = kEmitter._pFirstParticle; particle; particle = particle->_pNext) {
        ZeroVector3 a, b;
        FlatSides(*particle, kMatrix, a, b);
        pOut = AddQuad(pOut, particle->_kPosition, a, b, ToColour(particle->_kColor));
    }
    return pOut;
}

void CParticleFlatTextureRenderer::DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &kMatrix,
        const ZeroMatrix &) {
    CParticle *particle = nullptr;
    while ((particle = pEmitter->GetNextParticle(particle)) != nullptr) {
        ZeroVector3 a, b;
        FlatSides(*particle, kMatrix, a, b);
        DrawOutline(particle->_kPosition, a, b, OutlineColour(*particle));
    }
}

CParticleHeatTextureRenderer::CParticleHeatTextureRenderer()
    : CParticleTextureRenderer(CalcLowerCRC("heat"), 0, 0), _lUSize(0.0f), _lVSize(0.0f), _iVertex(0), _iIndex(0) {
    if (!_pInstance)
        _pInstance = this;
    if (!_bDistortion) {
        for (float &distortion : _aDistortion)
            distortion = CRandomManager::Get()._effectsRand.GetRandFloat() * 16.0f - 8.0f;
        _bDistortion = true;
    }
    if (!_pHeatTextureRenderer) {
        ZeroSurface *surface = XBVideo::GetVideo()->_pBlurTexture;
        _lUSize = static_cast<float>(surface->widthInPixels);
        _lVSize = static_cast<float>(surface->heightInPixels);
        _pHeatTextureRenderer = ZeroVideo::GetVideo()->CreateMaterial(
                ZeroMaterialDesc(CalcLowerCRC("ParticleHeat"), AttribData(0x10cc0), 0, &surface, 1));
    }
}

CParticleHeatTextureRenderer::~CParticleHeatTextureRenderer() {
    if (_pInstance == this)
        _pInstance = nullptr;
    Cleanup();  // inlined
}

CParticleHeatTextureRenderer *CParticleHeatTextureRenderer::Get() {
    return _pInstance;
}

bool CParticleHeatTextureRenderer::BeginRenderImmediate(int nParticles) {
    if (!nParticles)
        return false;
    if (!_pPrimitive)
        _pPrimitive = new ZeroRenderDescriptor();
    _iVertex = 0;
    _iIndex = 0;
    _pPrimitive->vertexCount = static_cast<unsigned int>(nParticles * 5) & 0x1ffff;
    _pPrimitive->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    _pPrimitive->format = 0x100;
    _pPrimitive->indexCount = nParticles * 12;
    if (!_pPrimitive->Lock(9, _kRecord))
        return false;
    XBRenderCookie::BeginElements(*_pPrimitive, 5, true);
    return true;
}

// The picture behind the particle, with its middle pulled aside
void CParticleHeatTextureRenderer::RenderImmediate(CParticleEmitter *pEmitter, const ZeroMatrix &,
        const ZeroMatrix &kCameraMatrix) {
    if (!pEmitter->_nParticles)
        return;
    const ZeroMatrix &m = kCameraMatrix, &projection = ZeroVideo::GetVideo()->_mProjMatrix;
    const auto add = [&](const ZeroVector3 &v, float du, float dv) {
        _kRecord.AddVertexPos(v);
        const ZeroVector3 d(v.x - m.posit___.x, v.y - m.posit___.y, v.z - m.posit___.z);
        const float w = 1.0f / (m.front___.x * d.x + m.front___.y * d.y + m.front___.z * d.z);
        const float x = w * (m.right___.x * d.x + m.right___.y * d.y + m.right___.z * d.z) * projection.right___.x;
        const float y = w * (m.up___.x * d.x + m.up___.y * d.y + m.up___.z * d.z) * projection.up___.y;
        _kRecord.AddVertexUV(du + (x + 1.0f) * 0.5f * _lUSize, dv + (0.0f - y + 1.0f) * 0.5f * _lVSize);
    };
    CParticle *particle = nullptr;
    while ((particle = pEmitter->GetNextParticle(particle)) != nullptr) {
        const float size = particle->_fSize;
        const ZeroVector3 &p = particle->_kPosition;
        const ZeroVector3 up(m.up___.x * size, m.up___.y * size, m.up___.z * size);
        const ZeroVector3 right(m.right___.x * size, m.right___.y * size, m.right___.z * size);
        add(p + up + right, 0.0f, 0.0f);
        add(p + up - right, 0.0f, 0.0f);
        add(p - up - right, 0.0f, 0.0f);
        add(p - up + right, 0.0f, 0.0f);
        const float strength = particle->_kColor.a * 0.003921569f;
        add(p, _aDistortion[(particle->_lIndex & 0x7f) * 2] * strength,
                _aDistortion[(particle->_lIndex * 2 + 1) & 0xff] * strength);
        static const unsigned short corners[12] = {0, 1, 4, 1, 2, 4, 2, 3, 4, 3, 0, 4};
        for (unsigned short corner : corners)
            _kRecord.indexArray[_iIndex++] = static_cast<unsigned short>(_iVertex + corner);
        _iVertex = static_cast<unsigned short>(_iVertex + 5);
        static_cast<XBRenderCookie *>(_pPrimitive->cookie)->AddElement(pEmitter, static_cast<uint32_t>(particle->_lIndex));
    }
}

void CParticleHeatTextureRenderer::EndRenderImmediate() {
    _pPrimitive->Unlock();
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(*_pPrimitive, _pHeatTextureRenderer);
}

void CParticleHeatTextureRenderer::DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &,
        const ZeroMatrix &kCameraMatrix) {
    CParticle *particle = nullptr;
    while ((particle = pEmitter->GetNextParticle(particle)) != nullptr) {
        const ZeroVector3 &p = particle->_kPosition;
        const ZeroVector3 up = ZeroVector3(kCameraMatrix.up___) * particle->_fSize;
        const ZeroVector3 right = ZeroVector3(kCameraMatrix.right___) * particle->_fSize;
        const unsigned char alpha = ToColour(particle->_kColor).a;
        const ZeroColor kColor(alpha, static_cast<unsigned char>(255 - alpha), 255, 255);
        DrawOutline(p, up, right, kColor);
        for (const ZeroVector3 &corner : {p + up - right, p + up + right, p - up + right, p - up - right})
            Debug::Line(corner, p, kColor, false);
    }
}

void CParticleHeatTextureRenderer::Cleanup() {
    if (_pHeatTextureRenderer)
        _pHeatTextureRenderer->Release();
    _pHeatTextureRenderer = nullptr;
    delete _pPrimitive;
    _pPrimitive = nullptr;
}

CParticleMeshRenderer *CParticleMeshRenderer::Get(CRC mesh, unsigned int lBlendMode, int eType) {
    for (auto it = _aMeshRenderers.GetHead(); it; ++it) {
        CParticleMeshRenderer *renderer = *it;
        if (renderer->_lMesh == mesh && renderer->_lBlendMode == lBlendMode && renderer->_lType == eType) {
            renderer->AddRef();
            return renderer;
        }
    }
    return new CParticleStandardMeshRenderer(mesh, lBlendMode, eType);
}

CParticleMeshRenderer::CParticleMeshRenderer(CRC mesh, unsigned int lBlendMode, int lType)
    : _lType(lType), _lMesh(mesh), _lBlendMode(lBlendMode) {
    _aMeshRenderers.Append(this);
}

CParticleMeshRenderer::~CParticleMeshRenderer() {
    _aMeshRenderers.Remove(this);
}

CParticleStandardMeshRenderer::CParticleStandardMeshRenderer(CRC mesh, unsigned int lBlendMode, int lType)
    : CParticleMeshRenderer(mesh, lBlendMode, lType) {
    _pMesh = LoadMesh(nullptr, mesh, false);
}

CParticleStandardMeshRenderer::~CParticleStandardMeshRenderer() {
    if (_pMesh)
        _pMesh->Release();
    _pMesh = nullptr;
}

static ZeroMatrix MeshMatrix(const CParticle &particle) {
    const uint32_t rotation = particle._lRotation * 3u % 0x3000;
    const float angle = static_cast<float>(rotation) * 0.0015339808f;
    ZeroMatrix matrix = rotation < 0x1000 ? RollMatrix(angle) :
                        rotation < 0x2000 ? YawMatrix(angle) : PitchMatrix(angle);
    const float size = particle._fSize;
    for (ZeroVector4 *axis : {&matrix.front___, &matrix.up___, &matrix.right___})
        axis->Set(axis->x * size, axis->y * size, axis->z * size, 1.0f);
    matrix.posit___.Set(particle._kPosition.x, particle._kPosition.y, particle._kPosition.z, 1.0f);
    return matrix;
}

void CParticleStandardMeshRenderer::RenderSolid(CParticleEmitter *pEmitter, const ZeroMatrix &, ZeroCamera *) {
    if (!pEmitter->_nParticles || !_pMesh || !_pMesh->child)
        return;
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroColor tweak = video->_TweakColor;
    XBDrawState &state = XBVideo::GetVideo()->_State;
    const Sides sides;
    const float reach = GetReach(*static_cast<ZeroObject *>(_pMesh->child));
    CParticle *particle = nullptr;
    while ((particle = pEmitter->GetNextParticle(particle)) != nullptr) {
        if (sides.IsBeside(particle->_kPosition, reach * particle->_fSize))
            continue;
        video->_TweakColor = ToColour(particle->_kColor);
        const ZeroMatrix matrix = MeshMatrix(*particle);
        state.BeginNames(pEmitter, static_cast<uint32_t>(particle->_lIndex));
        static_cast<ZeroObject *>(_pMesh->child)->RenderDynamic(matrix, 0);
        state.EndNames();
    }
    video->_TweakColor = tweak;
}

void CParticleStandardMeshRenderer::DebugRender(CParticleEmitter *pEmitter, const ZeroMatrix &, const ZeroMatrix &) {
    CParticle *particle = nullptr;
    while ((particle = pEmitter->GetNextParticle(particle)) != nullptr) {
        const ZeroMatrix matrix = MeshMatrix(*particle);
        const ZeroVector3 &p = particle->_kPosition;
        Debug::Line(p, p + ZeroVector3(matrix.right___), ZeroColor::RED, false);
        Debug::Line(p, p + ZeroVector3(matrix.front___), ZeroColor::GREEN, false);
        Debug::Line(p, p + ZeroVector3(matrix.up___), ZeroColor::BLUE, false);
    }
}

void CParticleMeshRenderer::Cleanup() {
    while (_aMeshRenderers.GetCount() > 0)
        delete _aMeshRenderers.GetFirst()->info;
}

void CParticleTextureRenderer::Cleanup() {
    while (_aTextureRenderers.GetCount() > 0)
        delete _aTextureRenderers.GetFirst()->info;
    ParticleSheets::Get().Cleanup();
}

void CParticleTextureRenderer::SetBlendMode(unsigned int value) {
    _lBlendMode = value;  // inlined
}

unsigned int CParticleTextureRenderer::GetBlendMode() const {
    return _lBlendMode;  // inlined
}

CRC CParticleTextureRenderer::GetTexture() const {
    return _lTexture;  // inlined
}

int CParticleTextureRenderer::GetType() const {
    return _lType;  // inlined
}

void CParticleMeshRenderer::SetBlendMode(unsigned int value) {
    _lBlendMode = value;  // inlined
}

unsigned int CParticleMeshRenderer::GetBlendMode() const {
    return _lBlendMode;  // inlined
}

CRC CParticleMeshRenderer::GetMesh() const {
    return _lMesh;  // inlined
}

int CParticleMeshRenderer::GetType() const {
    return _lType;  // inlined
}

CParticleRenderer::RENDERTYPE CParticleHeatTextureRenderer::GetRenderType() const {
    return RENDERTYPE_POSTRENDER;
}

CParticleRenderer::RENDERTYPE CParticleStandardTextureRenderer::GetRenderType() const {
    return RENDERTYPE_RENDER;
}

int CParticleRenderer::GetActiveRenderers() {
    return _nRenderers;  // inlined
}

ZeroMaterial *CParticleRenderer::GetMaterial() {
    return nullptr;
}

void CParticleRenderer::RenderSolid(CParticleEmitter *, const ZeroMatrix &, ZeroCamera *) {}

ParticleCorner *CParticleRenderer::AddQuads(const CParticleEmitter &, const ZeroMatrix &, const ParticleView &,
        ParticleCorner *pOut) const {
    return pOut;
}

bool CParticleRenderer::BeginRender(ZeroRenderDescriptor &, int) {
    return false;
}

void CParticleRenderer::Render(ZeroRenderDescriptor &, CParticleEmitter *, const ZeroMatrix &, const ZeroMatrix &) {}

void CParticleRenderer::EndRender(ZeroRenderDescriptor &) {}

bool CParticleRenderer::BeginRenderImmediate(int) {
    return false;
}

void CParticleRenderer::RenderImmediate(CParticleEmitter *, const ZeroMatrix &, const ZeroMatrix &) {}

void CParticleRenderer::EndRenderImmediate() {}

CParticleRenderer::CParticleRenderer() {
    _nRenderers++;  // inlined
}

CParticleRenderer::RENDERTYPE CParticleStandardMeshRenderer::GetRenderType() const {
    return RENDERTYPE_PRERENDER;
}

CParticleFlatTextureRenderer::CParticleFlatTextureRenderer(CRC texture, unsigned int lBlendMode, int lType)
    : CParticleStandardTextureRenderer(texture, lBlendMode, lType) {}  // inlined

CParticleRenderer::RENDERTYPE CParticleFlatTextureRenderer::GetRenderType() const {
    return RENDERTYPE_RENDER;
}

CParticleRenderer::~CParticleRenderer() {
    _nRenderers--;
}

ZeroMaterial *CParticleStandardTextureRenderer::GetMaterial() {
    return _pMaterial;
}

ZeroMaterial *CParticleHeatTextureRenderer::GetMaterial() {
    return _pHeatTextureRenderer;
}

}  // namespace fswth
