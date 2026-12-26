#include "fswth/objects/foliage/CBillboardTree.h"

#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/managers/occlusion.h"
#include "fswth/objects/props/CProp.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace fswth {

const float CBillboardTree::_fFadeRange = 5.0f;
const float CBillboardTree::_fDefaultFadeDistance = 60.0f;
static int32_t s_alRotTable[5120];
static float s_afRotTable[5120];
static const float *s_pfSinTable = s_afRotTable;
static const float *s_pfCosTable = s_afRotTable + 1024;
static const int32_t *s_plSinTable = s_alRotTable;
static const int32_t *s_plCosTable = s_alRotTable + 1024;
static bool s_bRotTableInitialized;
ZeroList<CBillboardTree *> CBillboardTree::_kTrees;

CBillboardTree::CLeafGroup::CLeafGroup() : _iFirstLeaf(0), _nLeaves(0) {}

bool CBillboardTree::Create(StaticPropDescriptor *pPropDesc) {
    const bool bush = pPropDesc->subtype.crc == 0xce5162ec;  // small leaves that stand still
    auto *tree = new CBillboardTree;
    if (!tree->Build(pPropDesc->prop, pPropDesc->parameter, bush ? 0.25f : 1.0f, !bush)) {
        delete tree;
        return false;
    }
    CSceneManager::Get().AddSceneObject(tree, 0);
    _kTrees.Append(tree);
    return true;
}

void CBillboardTree::UpdateAll(float fDelta) {
    for (ZeroList<CBillboardTree *>::Iterator i(_kTrees); i; ++i)
        (*i)->Update(fDelta);
}

void CBillboardTree::InitTables() {
    if (s_bRotTableInitialized)
        return;
    for (int i = 0; i < 5120; i++) {
        s_afRotTable[i] = std::sin(static_cast<float>(i) * 0.0015339808f);
        s_alRotTable[i] = static_cast<int32_t>(s_afRotTable[i] * 4095.0f);
    }
    s_bRotTableInitialized = true;
}

void CBillboardTree::Shutdown() {
    _kTrees.ReleaseAll();
}

CBillboardTree::CBillboardTree()
    : _fTime(0.0f), _fMaxDistance(_fDefaultFadeDistance), _pObject(nullptr), _pLeafList(nullptr), _pLeaves(nullptr),
      _nLeaves(0), _pSurface(nullptr), _nTextureLevels(0), _pMaterial(nullptr), _pDesc(nullptr) {
    InitTables();
}

CBillboardTree::~CBillboardTree() {
    delete[] _pLeafList;
    delete[] _pLeaves;
    if (_pDesc)
        _pDesc->Release();
    if (_pMaterial)
        _pMaterial->Release();
    if (_pSurface)
        _pSurface->Release();
    if (_pObject)
        _pObject->Release();
}

bool CBillboardTree::Build(ZeroObject *pObject, CRC crcTexture, float fLeafScale, bool bAnimated) {
    if (_pObject || !pObject)
        return false;
    if (pObject->IsTypeID(CLODObject::rtti.typeId))
        _fMaxDistance = static_cast<float>(static_cast<CLODObject *>(pObject)->_lLODDistance) + 10.0f - _fFadeRange;
    ZeroVideo *video = ZeroVideo::GetVideo();
    _pSurface = video->UseSurface(crcTexture);
    _nTextureLevels = 3;
    _pMaterial = video->CreateMaterial(ZeroMaterialDesc(CRC("TreeMaterial"), AttribData(0x535u), 0, &_pSurface, 1));
    if (!bAnimated) {  // the light is the copy the scene kept of it (CSceneManager::Render_Xbox)
        ZeroSurface *surfaces[4] = {_pSurface, XBVideo::GetVideo()->GetBlurTexture(), nullptr, nullptr};
        ZeroTexGroup *textures = ZeroTexGroup::Create(surfaces, 2);
        XBShader *shader[5];
        for (uint32_t i = 0; i < 5; i++)
            shader[i] = XBShaderFactory::Get().FindShader(VSH_FB_T1_L0_RGB + i, PSH_FB_T1_DIFFUSE);
        static_cast<XBMaterial *>(_pMaterial)->_ShaderGroup.setShaders(shader[0], shader[1], shader[2], shader[3],
                shader[4], GFXMODE_NORMAL);
        std::fill(std::begin(_pMaterial->_pTexGroups), std::end(_pMaterial->_pTexGroups), textures);
        // In one pass (XBWhole.cpp) it comes with the decals
        XBShader *whole = XBShaderFactory::Get().FindWholeDecal(shader[0], nullptr);
        static_cast<XBMaterial *>(_pMaterial)->_ShaderGroup.setShaders(whole, whole, whole, whole, whole, GFXMODE_WHOLE);
        const OwnGroups beside;
        _pMaterial->_pTexGroups[8] = ZeroTexGroup::Create(_pSurface, nullptr, nullptr,
                fsw::gpu::Get().ReadsPicture() ? nullptr : XBVideo::GetVideo()->GetScreenCopy());
        _bLitByPicture = true;
    }
    _pDesc = new ZeroRenderDescriptor;
    ZeroRandom &random = CRandomManager::Get().GetEffectsRand();

    // The leaves are the children of up to three objects (1, 2, 3), one for each distance
    ZeroObject *groups[3];
    for (int i = 0; i < 3; i++) {
        char name[16];
        std::snprintf(name, sizeof(name), "p_lod%d", i + 1);
        groups[i] = CSceneManager::Get().FindByCRC(CRC(name), pObject);
        if (!groups[i]) {
            std::snprintf(name, sizeof(name), "p_leaf%d", i + 1);
            groups[i] = CSceneManager::Get().FindByCRC(CRC(name), pObject);
        }
        if (groups[i])
            for (ZeroObject *leaf = groups[i]->GetChild(); leaf; leaf = leaf->GetSibling())
                _nLeaves++;
    }
    if (!_nLeaves)
        return false;
    _pObject = pObject;
    pObject->AddRef();
    _pLeaves = new CLeaf[static_cast<size_t>(_nLeaves)]();
    _pLeafList = new CLeaf *[static_cast<size_t>(_nLeaves)];
    ZeroVector3 low(FLT_MAX, FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    int first = 0;
    for (int i = 0; i < 3; i++) {
        if (!groups[i] || !groups[i]->GetChild())
            continue;
        CLeafGroup &group = _akLeafGroups[i];
        group._iFirstLeaf = first;
        ZeroVector3 from(FLT_MAX, FLT_MAX, FLT_MAX), to(-FLT_MAX, -FLT_MAX, -FLT_MAX);
        for (ZeroObject *object = groups[i]->GetChild(); object; object = object->GetSibling()) {
            CLeaf &leaf = _pLeaves[first++];
            const uint32_t how = static_cast<uint32_t>(object->GetPadding2());
            int level = static_cast<int>(how & 0x3f) - 2;
            if (level < 0 || level > 2)
                level = static_cast<int>(random.GetRand(static_cast<uint32_t>(_nTextureLevels)));
            const uint32_t pictures = level == _nTextureLevels - 1 ? 4 : 3;
            leaf._iTexture = (random.GetRand(pictures) + static_cast<uint32_t>(level) * 3) & 0xff;
            const bool still = (how >> 6 & 1) != 0;
            leaf._lRotation = !still && bAnimated ? random.GetRand(0x1000) & 0xfff : 0;
            leaf._bAnimated = !still && bAnimated;
            leaf._fSize = fLeafScale / static_cast<float>(level + 1);
            leaf._kOrigo = object->GetWorldPositionSlow();
            leaf._kColor.r = static_cast<unsigned char>(random.GetRand(15) + 200);
            leaf._kColor.g = static_cast<unsigned char>(random.GetRand(15) + 200);
            leaf._kColor.b = static_cast<unsigned char>(random.GetRand(15) + 200);
            for (int k = 0; k < 3; k++) {
                from[k] = std::min(from[k], leaf._kOrigo[k]);
                to[k] = std::max(to[k], leaf._kOrigo[k]);
                low[k] = std::min(low[k], leaf._kOrigo[k] - leaf._fSize);
                high[k] = std::max(high[k], leaf._kOrigo[k] + leaf._fSize);
            }
        }
        group._nLeaves = first - group._iFirstLeaf;
        // A leaf looks away from the middle of its group, more to the side than up
        const ZeroVector3 middle = (to - from) * 0.5f + from;
        for (int n = group._iFirstLeaf; n < first; n++) {
            const ZeroVector3 way = _pLeaves[n]._kOrigo - middle;
            const float side = std::sqrt(way.x * way.x + way.z * way.z),
                    length = std::sqrt(side * side + way.y * way.y);
            const float a = side == 0.0f ? 0.0f : 1.0f / side, b = length == 0.0f ? 0.0f : 1.0f / length;
            ZeroVector3 &normal = _pLeaves[n]._kNormal;
            normal = ZeroVector3(way.x * b + way.x * a, way.y * b, way.z * b + way.z * a);
            normal.Normalize();
            normal = normal * 0.5f;
        }
    }
    const ZeroVector3 middle = (high - low) * 0.5f + low;
    SetSphereExtents(low - middle, high - middle);
    ZeroMatrix local = GetIdentityMatrix();
    local.posit___ = ZeroVector4(middle, 1.0f);
    SetLocalMatrix(local);
    UpdateWorldMatrix(true);
    for (int n = 0; n < _nLeaves; n++)
        _pLeaves[n]._kOrigo = _WorldMtx.UntransformVector(_pLeaves[n]._kOrigo);
    return true;
}

// The leaves of the texture: a quarter each for level 0, a sixteenth for 1, ..., and the last quarter of the last level
void CBillboardTree::MakeUV(float *pUV, int iTexture) {
    int level = iTexture / 3, picture = iTexture % 3;
    if (level == _nTextureLevels)
        level = _nTextureLevels - 1, picture = 3;
    const float size = 1.0f / static_cast<float>(2 << level);
    pUV[0] = picture & 1 ? 0.0f : size;
    pUV[1] = picture & 2 ? 0.0f : size;
    pUV[2] = pUV[0] + size;
    pUV[3] = pUV[1] + size;
}

bool CBillboardTree::Update(float fDelta) {
    const ZeroVector3 wind = CParticleManager::Get().CalcWind(GetWorldPositionFast(), _LocalMtx.size.w);
    _fTime += (std::sqrt(wind.x * wind.x + wind.y * wind.y + wind.z * wind.z) + 1.0f) * fDelta;
    return true;
}

void CBillboardTree::Render(uint32_t nFlags) {
    if (!_pObject || nFlags & occlusion::RENDER_NOTHING)
        return;
    for (ZeroObject *object = _pObject; object; object = object->GetParent()) {
        if (object->_Flags & 9)
            return;
        if ((object->IsTypeID(CProp::rtti.typeId) || (object->_Flags & 0x400)) && (object->_Flags & 2))
            return;
    }
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->SubmitCallback(*this, 6, video->CalcDepthPrio(GetWorldPositionFast()))._bLitByPicture = _bLitByPicture;
}

int CBillboardTree::LeafSort(const void *pLeaf1, const void *pLeaf2) {
    const float a = (*static_cast<const CLeaf *const *>(pLeaf1))->_fDistance;
    const float b = (*static_cast<const CLeaf *const *>(pLeaf2))->_fDistance;
    return a < b ? 1 : b < a ? -1 : 0;
}

void CBillboardTree::RenderSetup(ZeroRenderItem &kItem) {
    XBVideo *video = XBVideo::GetVideo();
    const ZeroCamera *camera = video->GetCamera();
    const ZeroMatrix &view = camera->GetWorldMatrixFast();
    const ZeroColor tweak = video->_TweakColor;
    video->_TweakColor = ZeroColor::WHITE;
    video->SetMatrices(&_WorldMtx, 1);
    const auto depth = [&view](const ZeroVector3 &v) {
        return (v.x - view.posit___.x) * view.front___.x + (v.y - view.posit___.y) * view.front___.y +
               (v.z - view.posit___.z) * view.front___.z;
    };
    const float distance = depth(GetWorldPositionFast()) / camera->viewport.zoomFactor;
    const auto time = static_cast<uint32_t>(static_cast<int64_t>(_fTime * 4096.0f));
    int count = 0;
    for (int i = 0; i < 3; i++) {  // the further away, the fewer groups
        const float limit = static_cast<float>(3 - i) * _fMaxDistance * 0.33333334f;
        if (distance > limit)
            continue;
        const float left = limit - distance;
        const auto alpha = static_cast<unsigned char>((left < _fFadeRange ? left * 0.2f : 1.0f) * 255.0f);
        for (int end = count + _akLeafGroups[i]._nLeaves; count < end; count++) {
            CLeaf &leaf = _pLeaves[count];
            leaf._fDistance = depth(leaf._kOrigo) - leaf._fSize;
            leaf._kColor.a = alpha;
            _pLeafList[count] = &leaf;
        }
    }
    if (count) {
        std::qsort(_pLeafList, static_cast<size_t>(count), sizeof(CLeaf *), LeafSort);
        _pDesc->primitive = ZERO_PRIMITIVE_QUADLIST;
        _pDesc->format = 0x1000114;
        _pDesc->vertexCount = static_cast<unsigned int>(count * 4) & 0x1ffff;
        _pDesc->_Codec = 0x50001;
        ZeroVertexRecord record;
        if (_pDesc->Lock(1, record)) {
            const ZeroVector3 right(view.right___.x, view.right___.y, view.right___.z), up(view.up___.x, view.up___.y,
                    view.up___.z);
            for (int n = 0; n < count; n++) {
                const CLeaf &leaf = *_pLeafList[n];
                uint32_t turn = leaf._lRotation;
                if (leaf._bAnimated)
                    turn += static_cast<uint32_t>(
                            s_plSinTable[(static_cast<uint32_t>(s_plCosTable[((time >> 4)
                                    + turn) & 0xfff]) - turn * 0x31c) & 0xfff] >> 6);
                const float c = s_pfCosTable[turn & 0xfff] * leaf._fSize, s = s_pfSinTable[turn & 0xfff] * leaf._fSize;
                const ZeroVector3 across = up * s + right * c, along = up * c - right * s;
                record.AddVertexPos(leaf._kOrigo + along + across);
                record.AddVertexPos(leaf._kOrigo + along - across);
                record.AddVertexPos(leaf._kOrigo - along - across);
                record.AddVertexPos(leaf._kOrigo - along + across);
                float uv[4];
                MakeUV(uv, static_cast<int>(leaf._iTexture));
                record.AddVertexUVCompressed(uv[0], uv[1]);
                record.AddVertexUVCompressed(uv[2], uv[1]);
                record.AddVertexUVCompressed(uv[2], uv[3]);
                record.AddVertexUVCompressed(uv[0], uv[3]);
                // The original's vertex program takes 0..1 for -1..1, but a leaf's normal has its sign already: all
                // leaves turn towards the negative axes, and a tree is lit nearly evenly.
                const ZeroVector3 normal = leaf._kNormal * 2.0f - ZeroVector3(1.0f, 1.0f, 1.0f);
                for (int k = 0; k < 4; k++) {
                    record.AddVertexNormal(normal);
                    record.AddVertexColor(leaf._kColor);
                }
            }
            _pDesc->Unlock();
        }
        video->_nLighting = static_cast<unsigned short>(kItem._nLighting);
        video->SetLighting(video->_nLighting);
        auto *material = static_cast<XBMaterial *>(_pMaterial);
        video->Update(*_pDesc, material, static_cast<uint32_t>(video->_Lighting[kItem._nLighting]._nLights));
        material->Render(*_pDesc);
    }
    video->_TweakColor = tweak;
}

}  // namespace fswth
