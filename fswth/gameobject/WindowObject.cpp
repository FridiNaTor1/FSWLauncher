#include "fswth/gameobject/WindowObject.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <vector>

#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static const float MAX_LEN = 0.4f;
static const float g_WinUV[8][6] = {{0.0f, 0.0f, 0.5f, 0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 0.5f, 0.0f, 0.5f,
        0.5f}, {0.5f, 0.0f, 1.0f, 0.5f, 0.5f, 0.5f}, {0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.5f}, {0.5f, 0.5f, 1.0f, 1.0f,
        0.5f, 1.0f}, {0.5f, 0.5f, 1.0f, 0.5f, 1.0f, 1.0f}, {0.0f, 0.5f, 0.5f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.5f, 0.5f,
        0.5f, 0.5f, 1.0f}};

// The corner of a splinter that a particle moves
static CWindowObject::Vertex &GetVertex(ZeroVector3 *pPos) {
    static_assert(offsetof(CWindowObject::Vertex, pos) == 0);
    return *reinterpret_cast<CWindowObject::Vertex *>(pPos);
}

CWindowParticleGroup::CWindowParticleGroup(ZeroObject *owner, float y)
    : CMassParticleGroup(2, owner), _Y(y), _bEvolveComplete(false) {}

bool CWindowParticleGroup::CastRay(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 *pPoint,
        ZeroVector3 *pNormal) {
    if (p0.y < _Y || p1.y > _Y || p0.y == p1.y)
        return false;
    if (pPoint)
        *pPoint = p0 + (p1 - p0) * ((p0.y - _Y) / (p0.y - p1.y));
    if (pNormal)
        *pNormal = ZeroVector3(0.0f, 1.0f, 0.0f);
    return true;
}

void CWindowParticleGroup::Evolve(float dt) {
    _bEvolveComplete = true;
    const ZeroMatrix &kWorld = _pZeroOwner->GetWorldMatrixFast();
    for (CMassParticle *p = _pRoot; p; p = p->_pNext) {
        p->Evolve(_timescale * dt);
        p->UpdateVisualObj(&kWorld);
        const CMPZeroPolyObjWrap &kPoly = *p->_pZeroPolyObjWrap;
        const ZeroVector3 kNormal = (*kPoly._pV2 - *kPoly._pV0).Cross(*kPoly._pV1 - *kPoly._pV0);
        for (ZeroVector3 *pCorner : {kPoly._pV0, kPoly._pV1, kPoly._pV2})
            GetVertex(pCorner).normal = kNormal;
        _bEvolveComplete &= p->_bEvolveComplete;
    }
    ZeroVector3 vMin(FLT_MAX, FLT_MAX, FLT_MAX), vMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (CMassParticle *p = _pRoot; p; p = p->_pNext) {
        const ZeroVector3 kLocal = kWorld.UntransformVector(p->_position);
        for (int i = 0; i < 3; i++) {
            vMin[i] = std::min(vMin[i], kLocal[i]);
            vMax[i] = std::max(vMax[i], kLocal[i]);
        }
    }
    _pZeroOwner->SetSphereExtents(vMin, vMax);
    for (CMassParticle *p = _pRoot; p; p = p->_pNext) {
        if (p->_bEvolveComplete)
            continue;
        ZeroVector3 ip, normal;
        const bool bGround = CastRay(p->_lastFramePosition, p->_position, &ip, &normal);
        p->_bInContact = bGround && p->Bounce(ip, normal, 0.01f);
    }
}

void CWindowObject::Tesselate(const ZeroVector3 &v1, const ZeroVector3 &v2, const ZeroVector3 &v3) {
    const float l1 = (v1 - v2).GetLength(), l2 = (v2 - v3).GetLength(), l3 = (v3 - v1).GetLength();
    ZeroRandom &kRand = CRandomManager::Get().GetEffectsRand();
    if (l1 <= MAX_LEN && l2 <= MAX_LEN && l3 <= MAX_LEN) {
        const ZeroVector3 *apCorners[3] = {&v1, &v2, &v3};
        const float *pUV = nullptr;
        for (int i = 0; i < 3; i++) {
            Vertex &kVertex = _Vertices[_Vertices.AddEmpty(true)];
            kVertex.pos = *apCorners[i];
            if (!pUV)
                pUV = g_WinUV[kRand.GetRand(8)];
            kVertex.u = static_cast<short>(pUV[i * 2] * 2047.9688f - 0.5f);
            kVertex.v = static_cast<short>(pUV[i * 2 + 1] * 2047.9688f - 0.5f);
        }
        return;
    }
    // Through the longest side
    const auto Between = [&](const ZeroVector3 &a, const ZeroVector3 &b) {
        return a + (b - a) * (kRand.GetRandFloat() * 0.4f + 0.3f);
    };
    if (l1 > l2 && l1 > l3) {
        const ZeroVector3 v = Between(v1, v2);
        Tesselate(v1, v, v3);
        Tesselate(v, v2, v3);
    } else if (l3 < l2) {
        const ZeroVector3 v = Between(v2, v3);
        Tesselate(v1, v2, v);
        Tesselate(v, v3, v1);
    } else {
        const ZeroVector3 v = Between(v3, v1);
        Tesselate(v1, v2, v);
        Tesselate(v, v2, v3);
    }
}

// A pane falls to splinters; from pos it is blown away, else it falls apart from a place of its own
CWindowObject::CWindowObject(ZeroObject *original, float y, const ZeroVector3 *pos)
    : _Alpha(1.0f), _Timeout(10.0f), _pParticles(nullptr), _pDesc(nullptr), _pMaterial(nullptr) {
    const ZeroMatrix matrix = original->GetWorldMatrixFast();
    CEffectsManager::Get().AttachBufferedEffect(this);
    ZeroMesh *pMesh = original->GetMesh();
    if (!pMesh)
        return;
    ZeroObject *pOwner = new ZeroObject();
    _pParticles = new CWindowParticleGroup(pOwner, y);
    for (short n = 0; n < pMesh->GetNumPrimitives(); n++) {
        ZeroRenderDescriptor *pDesc = pMesh->GetPrimitive(n);
        ZeroVertexRecord rec;
        pDesc->Lock(0, rec);
        const unsigned short *pIndices = rec.indexArray;
        if (pDesc->primitive == ZERO_PRIMITIVE_TRIANGLELIST) {
            for (int i = 0; i < pDesc->indexCount; i += 3)
                Tesselate(rec.GetPosition(pIndices[i]), rec.GetPosition(pIndices[i + 1]), rec.GetPosition(pIndices[i + 2]));
        } else if (pDesc->primitive == ZERO_PRIMITIVE_TRIANGLESTRIP && pDesc->indexCount > 2) {
            int i1 = pIndices[0], i2 = pIndices[1];
            for (int i = 2; i < pDesc->indexCount; i++) {
                // The original goes on from the last triangle that was none
                const int i3 = pIndices[i];
                if (i1 == i2 || i1 == i3 || i2 == i3)
                    continue;
                Tesselate(rec.GetPosition(i1), rec.GetPosition(i2), rec.GetPosition(i3));
                i1 = i2;
                i2 = i3;
            }
        }
        pDesc->Unlock();
    }
    ZeroRandom &kRand = CRandomManager::Get().GetEffectsRand();
    const Vertex *pStart = _Vertices.GetData() + kRand.GetRand(static_cast<uint32_t>(_Vertices.GetCount()) / 3) * 3;
    const ZeroVector3 startPos = _Vertices.GetCount()
            ? matrix.TransformVector((pStart[0].pos + pStart[1].pos + pStart[2].pos) * 0.33333334f) : ZeroVector3();
    for (int i = 0; i + 2 < _Vertices.GetCount(); i += 3) {
        Vertex *pCorners = &_Vertices[i];
        CMPZeroPolyObjWrap *pWrap = new CMPZeroPolyObjWrap{&pCorners[0].pos, &pCorners[1].pos, &pCorners[2].pos};
        COriMassParticle *pParticle = new COriMassParticle(1.0f, pWrap, 2);
        const ZeroVector3 kPos = matrix.TransformVector((*pWrap->_pV0 + *pWrap->_pV1 + *pWrap->_pV2) * 0.33333334f);
        pParticle->_position = kPos;
        pParticle->_lastFramePosition = kPos;
        if (pos) {
            ZeroVector3 kAway = kPos - *pos;
            kAway.Normalize();
            pParticle->AddImpulse(kAway * (kRand.GetRandFloat() * 5.0f));
        } else {
            ZeroVector3 kAway = (*pWrap->_pV2 - *pWrap->_pV0).Cross(*pWrap->_pV1 - *pWrap->_pV0) * -1.0f;
            kAway.Normalize();
            const float fZ = kRand.GetRandFloat(), fY = kRand.GetRandFloat(), fX = kRand.GetRandFloat();
            kAway += ZeroVector3(fX, fY, fZ) * 0.2f;
            const float fDelay = std::min((kPos - startPos).GetLength(), 2.0f);
            const float fForce = (kRand.GetRandFloat() * 0.5f + 0.1f) / std::sqrt(std::max(fDelay, 0.1f));
            pParticle->AddImpulse(kAway * fForce);
            pParticle->_startDelay = fDelay;
        }
        _pParticles->AddMassParticle(pParticle);
    }
    _pDesc = new ZeroRenderDescriptor();
    _pDesc->format = 0x1000104;
    _pDesc->_Codec = 0x50001;
    _pDesc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    _pDesc->vertexCount = static_cast<unsigned>(_Vertices.GetCount()) & 0x1ffff;
    _pDesc->indexCount = 0;
    ZeroSurface *pSurface = ZeroVideo::GetVideo()->UseSurface(CRC("VH_win_shatter"));
    _pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC("mtl"), AttribData(0x10521u), 0, &pSurface, 1));
    if (pSurface)
        pSurface->Release();
    ZeroMesh *pSplinters = new ZeroMesh();
    pOwner->AttachMesh(pSplinters);
    pSplinters->Release();
    pSplinters->AttachPrimitive(_pMaterial, _pDesc);
    pOwner->SetLocalMatrix(matrix);
    pOwner->UpdateWorldMatrix(true);
    _pParticles->_position = original->GetWorldPositionFast();
    CPhysicsManager::Get()._pPhysWorld->AddParticleGroup(_pParticles);
}

CWindowObject::~CWindowObject() {
    if (!_pParticles)
        return;
    CPhysicsManager::Get()._pPhysWorld->RemoveParticleGroup(_pParticles);
    _pParticles->_pZeroOwner->Release();
    delete _pParticles;
    _pMaterial->Release();
    _pDesc->Release();
}

bool CWindowObject::Update(float dt) {
    _Timeout -= dt;
    if (_pParticles && _pParticles->_bEvolveComplete && _Timeout > 1.0f)
        _Timeout = 1.0f;
    if (_Timeout < 0.0f)
        _Alpha -= dt;
    return !(_Alpha < 0.0f);
}

void CWindowObject::Render(ZeroCamera *pCam) {
    if (!_pParticles)
        return;
    ZeroVertexRecord rec;
    _pDesc->Lock(1, rec);
    std::memcpy(rec.data, _Vertices.GetData(), static_cast<size_t>(_Vertices.GetCount()) * sizeof(Vertex));
    _pDesc->Unlock();
    ZeroColor &kTweak = ZeroVideo::GetVideo()->_TweakColor;
    const ZeroColor kOld = kTweak;
    if (_Alpha < 1.0f)
        kTweak.a = static_cast<unsigned char>(_Alpha * 255.0f);
    _pParticles->_pZeroOwner->Render(0);
    kTweak = kOld;
}

CWindows::CWindows(const ZeroObjectData &data) : CGameObject(data), _Ground(nullptr) {}

// The copy finds its own panes when it becomes breakable
CWindows::CWindows(CWindows &Original) : CGameObject(Original), _Ground(nullptr) {}

CWindows::CWindows(CLoadData *) : _Ground(nullptr) {}

// Enough damage takes all panes, less only the one that was hit
bool CWindows::ApplyDamage(const DAMAGE, const int lDamage, const ZeroVector3 &kPosition, const DAMAGE_SCORE_TYPE, CCore *) {
    const bool bAll = lDamage >= GetAbsoluteHealth();
    for (ZeroList<Window>::Node *node = _Windows.GetFirst(); node; node = node->GetNext()) {
        const Window &kWindow = node->info;
        const ZeroVector3 kLocal = kWindow.obj->GetWorldMatrixFast().UntransformVector(kPosition);
        bool bInside = true;
        for (int i = 0; i < 3; i++)
            bInside &= kLocal[i] > kWindow.min[i] && kLocal[i] < kWindow.max[i];
        if (!bAll && !bInside)
            continue;
        kWindow.obj->SetHidden(true);
        // The effects manager owns it
        new CWindowObject(kWindow.obj, _Ground ? _Ground->GetWorldPositionFast().y : 0.0f, bAll ? &kPosition : nullptr);
        if (!bAll) {
            _Windows.Remove(node);
            return true;
        }
        CSoundEngine::Get().GetTemp3DSource(kPosition, SOUNDSOURCEPRIORITY_MEDIUM)->Play(CRC("weapons::wpn_bullet_hits_glass"));
    }
    if (bAll)
        _Windows.RemoveAll();
    return true;
}

void CWindows::SetupBreakable(int lCurrentHealth, int lMaxHealth, DAMAGE eDamage) {
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        ZeroMesh *pMesh = obj->GetMesh();
        if (!pMesh)
            continue;
        // The original takes the box of the vertices, which every copy has rounded in its own way (the PS2's by 4 mm). The
        // mesh's extents are the same box before that, in all of them the same numbers.
        const ZeroVector3 kSize(pMesh->_kExtents.x, pMesh->_kExtents.y, pMesh->_kExtents.z);
        const Window win = {obj, pMesh->_kExtentOffset - kSize, pMesh->_kExtentOffset + kSize};
        _Windows.Append(win);
    }
    _Ground = nullptr;
    for (ZeroObject *obj = GetParent()->GetChild(); obj; obj = obj->GetSibling())
        if (obj->id == CRC("p_ground_locator")) {
            _Ground = obj;
            obj->UpdateWorldMatrix(true);
            obj->SetHidden(true);
            break;
        }
    CGameObject::SetupBreakable(lCurrentHealth, lMaxHealth, eDamage);
}

void CWindows::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(static_cast<uint16_t>(_Windows.GetCount()), 16);
        for (ZeroList<Window>::Node *node = _Windows.GetFirst(); node; node = node->GetNext())
            pStream->WriteCRC(node->info.obj->id);
    } else if (pass == LSP_LOAD) {
        // The panes that are not in the save were broken
        std::vector<CRC> whole(pStream->ReadBits(16));
        for (CRC &crc : whole)
            crc = pStream->ReadCRC();
        for (ZeroList<Window>::Node *node = _Windows.GetFirst(), *next; node; node = next) {
            next = node->GetNext();
            if (std::find(whole.begin(), whole.end(), node->info.obj->id) != whole.end())
                continue;
            node->info.obj->SetHidden(true);
            _Windows.Remove(node);
        }
    }
}

CLoadSave::TSaveLoadError CWindows::IsReadyToSave() {
    return eSuccess;
}

void CWindows::Cleanup() {
    _Windows.RemoveAll();
}

ZeroUnknown *CWindows::CreateClone() {
    return new CWindows(*this);
}

const char *CWindows::GetDebugName() const {
    return "CWindows";
}

}  // namespace fswth
