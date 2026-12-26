#include "fswth/objects/flags/CFlag.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/managers/occlusion.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/physics/CHavokManager.h"

namespace fswth {

static unsigned int ageFudge;  // no two points look at the same moment of their master's past

void CPointMass::Setup(ZeroVector3 pos, float mass, float vdamp, bool bCollision, bool bFlat, bool bEdgeCollision) {
    _Pos = _VirtualPos = _LastPos = pos;
    _pAnchorPoint = nullptr;
    _pMaster = nullptr;
    _RefCount = 0;
    _InverseMass = 1.0f / mass;
    _Vdamp = vdamp;
    _V.Set(0.0f, 0.0f, 0.0f);
    _NetForce.Set(0.0f, 0.0f, 0.0f);
    _Normal.Set(0.0f, 0.0f, 1.0f);
    _LastNormal = _Normal;
    _Age = ageFudge;
    ageFudge += 7;
    _bCollision = bCollision;
    _bFlat = bFlat;
    _bEdgeCollision = bEdgeCollision;
    for (ZeroVector3 &place : _History)
        place = pos;
}

void CPointMass::SetInstance(CPointMass *pI) {
    _pMaster = pI;
}

ZeroVector3 CPointMass::GetInstancePos(unsigned int age) {
    return _History[age % 30];
}

void CPointMass::Connect(CPointMass *pOtherMass, float k) {
    const float d = (_Pos - pOtherMass->_Pos).GetLength();
    _Links.Prepend(CPointMassLink(pOtherMass, k, d));
    pOtherMass->_Links.Prepend(CPointMassLink(this, k, d));
}

// Not of length 1: the longer the two threads, the brighter
void CPointMass::Update_Normal(float fNormalScale) {
    if (_pMaster) {
        _Normal = _pMaster->_Normal;
        return;
    }
    const auto *pLink = _Links.GetFirst();
    const ZeroVector3 a = (pLink->info._pOther->_VirtualPos - _VirtualPos) * fNormalScale;
    const ZeroVector3 b = (pLink->next->info._pOther->_VirtualPos - _VirtualPos) * fNormalScale;
    _Normal = a % b;
}

void CPointMass::Update_Forces(ZeroVector3 externalAcceleration) {
    _NetForce = externalAcceleration * _InverseMass;
    for (auto it = _Links.GetHead(); it; ++it) {
        CPointMassLink &link = *it;
        const ZeroVector3 way = link._pOther->_Pos - _Pos;
        link._curD = way.GetLength();
        if (link._d <= link._curD && !_pAnchorPoint && !_pMaster)  // threads pull, they don't push
            _NetForce += way * (1.0f / link._curD) * ((link._curD - link._d) * link._K);
    }
    ZeroRandom &random = CRandomManager::Get()._effectsRand;
    if (random.GetRandFloat() < 0.1f)
        _NetForce.x += random.GetRandCentered() * CFlagManager::Get().FLAGMESH_WIND * 0.5f;
}

// The velocity takes the force of a whole step, without dt: CFlagManager::Update
void CPointMass::Update_Position(float dt, bool, ZeroVector3 &origin) {
    _LastPos = _VirtualPos;
    _Age++;
    if (_pMaster) {
        _Pos = _VirtualPos = _pMaster->GetInstancePos(_Age);
        return;
    }
    _History[_Age % 30] = _VirtualPos;
    if (_pAnchorPoint) {
        _Pos = _VirtualPos = *_pAnchorPoint;
        return;
    }
    _V = (_V + _NetForce * _InverseMass) * _Vdamp;
    _Pos += _V * dt;
    if (!_bCollision) {
        _VirtualPos = _Pos;
        return;
    }
    // Never so on the disc (CFlagManager::CreateFlag)
    ZeroVector3 ip, normal;
    float fTime;
    if (!_bEdgeCollision) {
        const bool bHit = CPhysicsManager::Get().TraceLine(_VirtualPos + origin, _Pos + origin, &ip, &normal, &fTime);
        _VirtualPos = bHit ? ip + normal * 0.05f - origin : _Pos;
        return;
    }
    for (auto it = _Links.GetHead(); it; ++it) {
        const ZeroVector3 from = _VirtualPos + origin, to = (*it)._pOther->_VirtualPos + origin;
        if (CPhysicsManager::Get().TraceLine(from, to, &ip, &normal, &fTime))
            _VirtualPos = normal * 0.05f + (to - from) * fTime + from - origin;
        else
            _VirtualPos = _Pos;
    }
}

// Lit by the sun or, when something stands in the way of 40 m, by the ambient light
void CFlag::SampleEnvironmentLighting() {
    const ZeroVector3 p0(GetWorldMatrixSlow().posit___);
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const bool bShadow = CHavokUtils::CastRay(p0, p0 + ZeroVector3(pVideo->_SunDir) * -40.0f, HK_LAYER_STATIC, 0);
    _NormalMult = bShadow ? 0.75f : 1.0f;
    const ZeroColorValue &light = bShadow ? pVideo->_AmbientColor : pVideo->_SunColor;
    const auto part = [fScale = bShadow ? 3.0f : 4.0f](float v) {
        return static_cast<unsigned char>(std::clamp(v * fScale, 0.0f, 1.0f) * 255.0f);
    };
    _VertexColour = ZeroColor(part(light.r), part(light.g), part(light.b), 255);
    _bLightingDirty = 0;
}

ZeroVector3 *CFlag::FindAnchor(ZeroList<ZeroVector3 *> &anchors, ZeroVector3 &pos) {
    for (auto it = anchors.GetHead(); it; ++it) {
        const ZeroVector3 &anchor = **it;
        if (std::fabs(anchor.x - pos.x) <= 0.05f && std::fabs(anchor.y - pos.y) <= 0.05f &&
                std::fabs(anchor.z - pos.z) <= 0.05f)
            return *it;
    }
    return nullptr;
}

bool CFlag::NeedAnchor(CFlag::TType type, int x, int y, int width, int height) {
    switch (type) {
    case FLAG:
    case STREAMER: return x == 0;
    case BANNER: return x == 0 || x == width - 1;
    case DRAPE:
    case PENNANT: return y == 0;
    case TARP: return (x == 0 || x == width - 1) && (y == 0 || y == height - 1);
    default: return false;
    }
}

CFlag::CFlag(const CRC &kName, CFlag::TType type, int xCount, int yCount, float xSpacing, float ySpacing,
        ZeroList<ZeroVector3 *> *pAnchors, bool bCollision, ZeroVector3 origin, ZeroVector3 forward, CRC texture,
        CFlag *pMaster)
    : _Origin(origin), _BoundsOrigin(0.0f, 0.0f, 0.0f), _Acceleration(0.0f, 0.0f, 0.0f), _pExtents(), _Width(xCount),
      _Height(yCount), _Type(type), _pMaster(pMaster), _RefCount(0), _VertexColour(ZeroColor::WHITE), _NormalMult(1.0f),
      _pDesc(nullptr) {
    id = kName;
    _bCollision = bCollision;
    _bVerticalWind = type == TARP;
    _bForceUpdate = 0;
    _bLightingDirty = 1;
    _bResolveInstance = pMaster != nullptr;

    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroSurface *pSurface = pVideo->UseSurface(texture);
    _pMaterial = pVideo->CreateMaterial(ZeroMaterialDesc(CRC(""), AttribData(0x625u), 0, &pSurface, 1));
    if (pSurface)
        pSurface->Release();
    _pMasses = new CPointMass[static_cast<size_t>(_Width * _Height)];
    const CFlagManager::TFlagTuning &tuning = CFlagManager::Get()._Tuning[type];
    const bool bTarp = type == TARP;
    for (int y = 0; y < yCount; y++) {
        for (int x = 0; x < xCount; x++) {
            const float along = static_cast<float>(x) * xSpacing, across = static_cast<float>(y) * ySpacing;
            ZeroVector3 pos(forward.x * along, across, forward.z * along);
            if (bTarp)
                std::swap(pos.y, pos.z);  // it lies; that this leaves a slope for a forward along z is the original's
            CPointMass &mass = *GetMass(x, y);
            mass.Setup(pos, tuning.MASS, tuning.DAMP, _bCollision, bTarp, bTarp);
            if (pAnchors)
                mass._pAnchorPoint = FindAnchor(*pAnchors, pos);
            else if (NeedAnchor(type, x, y, xCount, yCount))
                mass._pAnchorPoint = &_Anchors.Prepend(pos)->info;
            if (!mass._pAnchorPoint && bTarp) {  // falls into its place
                mass._Pos.y += 4.0f;
                mass._VirtualPos = mass._LastPos = mass._Pos;
            }
        }
    }
    // Update_Normal takes the last two threads of a point: from the middle outwards both halves look to the same side
    if (type == BANNER || type == TARP) {
        const int half = xCount / 2;
        for (int x = 0; x < half; x++) {
            const int mirrored = xCount - 1 - x;
            for (int y = 0; y < yCount; y++) {
                GetMass(x, y)->Connect(GetMass(x + 1, y), tuning.MEANK);
                if (mirrored >= half)
                    GetMass(mirrored, y)->Connect(GetMass(mirrored - 1, y), tuning.MEANK);
                if (y < yCount - 1) {
                    GetMass(x, y)->Connect(GetMass(x, y + 1), tuning.MEANK);
                    GetMass(mirrored, y)->Connect(GetMass(mirrored, y + 1), tuning.MEANK);
                }
            }
        }
    } else {
        for (int y = 0; y < yCount; y++) {
            for (int x = 0; x < xCount; x++) {
                if (x < xCount - 1)
                    GetMass(x, y)->Connect(GetMass(x + 1, y), tuning.MEANK);
                if (y < yCount - 1)
                    GetMass(x, y)->Connect(GetMass(x, y + 1), tuning.MEANK);
            }
        }
    }
    _pExtents[0] = GetMass(0, 0)->GetVirtualPosPtr();
    _pExtents[1] = GetMass(0, yCount - 1)->GetVirtualPosPtr();
    _pExtents[2] = GetMass(xCount - 1, yCount - 1)->GetVirtualPosPtr();
    _pExtents[3] = GetMass(xCount - 1, 0)->GetVirtualPosPtr();

    SetSphereSize(ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f));
    CSceneManager::Get().AddSceneObject(this, 4);
    ChangeLocal().posit___ = ZeroVector4(_Origin.x, _Origin.y, _Origin.z, 1.0f);
}

CFlag::~CFlag() {
    if (_pMaterial)
        _pMaterial->Release();
    if (_pDesc)
        _pDesc->Release();
    delete[] _pMasses;
    if (_pMaster && !_bResolveInstance)
        _pMaster->Release();
}

// Until now _pMaster was the master's name (CFlagManager::CreateFlag)
void CFlag::ResolveInstance() {
    const CRC kMaster(static_cast<int>(reinterpret_cast<uintptr_t>(_pMaster)));
    _bResolveInstance = 0;
    _pMaster = CFlagManager::Get().FindFlagByName(kMaster);
    if (!_pMaster)
        return;
    for (int i = 0; i < _Width * _Height; i++)
        _pMasses[i].SetInstance(&_pMaster->_pMasses[i]);
    _pMaster->AddMasterRef();
    _pMaster->AddRef();
}

// By the four corners
void CFlag::UpdateBounds() {
    ZeroVector3 kMin(FLT_MAX, FLT_MAX, FLT_MAX), kMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const ZeroVector3 *pCorner : _pExtents) {
        kMin.Set(std::min(kMin.x, pCorner->x), std::min(kMin.y, pCorner->y), std::min(kMin.z, pCorner->z));
        kMax.Set(std::max(kMax.x, pCorner->x), std::max(kMax.y, pCorner->y), std::max(kMax.z, pCorner->z));
    }
    SetSphereExtents(kMin, kMax);
}

// The level's wind without what the gravity takes, and what helicopters and explosions blow
ZeroVector3 CFlag::ComputeWind(float dt) {
    const CFlagManager &manager = CFlagManager::Get();
    ZeroVector3 wind = manager._CurWind;
    wind.y -= manager._Tuning[_Type].GRAVITY;
    CParticle particle;
    std::memset(static_cast<void *>(&particle), 0, sizeof particle);
    particle._kPosition = _Origin;
    particle._bNonInteractive = _RefCount > 0;
    for (auto it = CParticleManager::Get()._kWinds.GetHead(); it; ++it)
        if ((*it)->_eType != WIND_AMBIENT)
            (*it)->UpdateParticle(&particle, dt);
    ZeroVector3 blown = particle._kExternalVelocity * manager.FLAGMESH_PARTICLEWINDSCALE;
    const float fSquare = blown ^ blown;
    if (fSquare > 400.0f)
        blown *= 20.0f / std::sqrt(fSquare);
    return wind + blown;
}

void CFlag::Update(float dt) {
    if (_bResolveInstance)
        ResolveInstance();
    UpdateBounds();
    if (!_bForceUpdate && (dt < 0.001f || _Flags & 9))
        return;
    if (_bLightingDirty)
        SampleEnvironmentLighting();
    const int nCount = _Width * _Height;
    if (_pMaster) {
        _pMaster->RequestUpdate();
    } else {
        _Acceleration = ComputeWind(dt);
        for (int i = 0; i < nCount; i++)
            _pMasses[i].Update_Forces(_Acceleration);
        _bForceUpdate = 0;
    }
    for (int i = 0; i < nCount; i++)
        _pMasses[i].Update_Position(dt, _bCollision, _Origin);
    for (int i = 0; i < nCount; i++) {
        _pMasses[i]._LastNormal = _pMasses[i]._Normal;
        _pMasses[i].Update_Normal(_NormalMult);
    }
}

void CFlag::Render(uint32_t nFlags) {
    if (gFlags_Display && !(nFlags & occlusion::RENDER_NOTHING))
        ZeroVideo::GetVideo()->SubmitCallback(*this, 8, 0);
}

void CFlag::RenderSetup(ZeroRenderItem &) {
    if (!_pDesc)
        _pDesc = new ZeroRenderDescriptor;
    _pDesc->format = 0x1000114;
    _pDesc->primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    _pDesc->vertexCount = static_cast<unsigned int>(_Width * _Height) & 0x1ffff;
    _pDesc->indexCount = (_Height - 1) * _Width * 2 + _Height - 2;
    _pDesc->_Codec = 0x50001;
    ZeroVertexRecord rec;
    if (!_pDesc->Lock(1, rec))
        return;
    // The rows' vertices run to and fro
    for (int y = 0; y < _Height - 1; y++) {
        auto a = static_cast<unsigned short>(y * _Width), b = static_cast<unsigned short>((y + 2) * _Width);
        for (int x = 0; x < _Width; x++) {
            *rec.indexArray++ = a++;
            *rec.indexArray++ = --b;
        }
        if (y < _Height - 2)
            *rec.indexArray++ = b;
    }
    const float fBlend = CFlagManager::Get().GetBlend();
    const bool bHanging = _Type == DRAPE || _Type == PENNANT;
    for (int y = 0; y < _Height; y++) {
        const float v = static_cast<float>(y) / static_cast<float>(_Height - 1);
        for (int i = 0; i < _Width; i++) {
            const int x = y & 1 ? _Width - 1 - i : i;
            const CPointMass &mass = *GetMass(x, y);
            rec.AddVertexPos(mass._LastPos + (mass._VirtualPos - mass._LastPos) * fBlend);
            rec.AddVertexNormal((mass._LastNormal + (mass._Normal - mass._LastNormal) * fBlend) * 10.0f);
            rec.AddVertexUVCompressed(static_cast<float>(x) / static_cast<float>(_Width - 1), bHanging ? v : 1.0f - v);
            rec.AddVertexColor(_VertexColour);
        }
    }
    _pDesc->Unlock();
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->SetMatrices(&_WorldMtx, 1);
    pVideo->Render(*_pDesc, _pMaterial);
}

void CFlag::AddMasterRef() {
    _RefCount++;  // inlined
}

void CFlag::AddAcceleration(const ZeroVector3 &value) {
    _Acceleration += value;  // inlined
}

void CFlag::ResetAcceleration() {
    _Acceleration.Set(0.0f, 0.0f, 0.0f);  // inlined
}

void CFlag::SetAcceleration(const ZeroVector3 &value) {
    _Acceleration = value;  // inlined
}

CFlag::TType CFlag::GetType() {
    return _Type;  // inlined
}

bool CFlag::NeedVerticalWind() {
    return _bVerticalWind;  // inlined
}

ZeroVector3 &CFlag::GetOrigin() {
    return _Origin;  // inlined
}

void CFlag::RequestUpdate() {
    _bForceUpdate = 1;  // inlined
}

CPointMass *CFlag::GetMass(int x, int y) {
    return &_pMasses[_Width * y + x];  // inlined
}

void CPointMass::SetAnchor(ZeroVector3 *pAnchor) {
    _pAnchorPoint = pAnchor;  // inlined
}

ZeroList<CPointMassLink> &CPointMass::GetLinks() {
    return _Links;  // inlined
}

ZeroVector3 CPointMass::GetPos() {
    return _Pos;  // inlined
}

ZeroVector3 &CPointMass::GetVirtualPos() {
    return _VirtualPos;  // inlined
}

ZeroVector3 *CPointMass::GetVirtualPosPtr() {
    return &_VirtualPos;  // inlined
}

ZeroVector3 CPointMass::GetNormal() {
    return _Normal;  // inlined
}

float CPointMass::GetSpringSum() {
    return _SpringSum;  // inlined
}

void CPointMass::ShiftUp(float fHeight) {
    _Pos.y += fHeight;  // inlined
    _VirtualPos = _Pos;
}

// inlined
CPointMassLink::CPointMassLink(CPointMass *pOther, float k, float d) : _pOther(pOther), _K(k), _d(d), _curD(d) {}

}  // namespace fswth
