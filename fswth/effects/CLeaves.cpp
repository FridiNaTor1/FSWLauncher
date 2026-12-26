#include "fswth/effects/CLeaves.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/Sides.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"

namespace fswth {

float g_MshEmitterFadeIn = 1.0f;
float g_MshEmitterFadeOut = 0.1f;
float g_PaperBoundary = 1.0f;
ZeroVector3 g_PaperWind = ZeroVector3(3.0f, 2.5f, 3.0f);
ZeroList<CLeafEmitter *> CLeafEmitter::s_EmitterList;
ZeroList<CPaperEmitter *> CPaperEmitter::s_EmitterList;

static ZeroRandom &Random() {
    return CRandomManager::Get()._effectsRand;
}

// A turn by an angle about an axis
static ZeroQuaternion Turned(float fAngle, float x, float y, float z) {
    const float s = std::sin(fAngle * 0.5f);
    return ZeroQuaternion(std::cos(fAngle * 0.5f), x * s, y * s, z * s);
}

CMshEmitter::CMshEmitter()
    : _nMeshes(0), _BoundingVolume(GetIdentityMatrix(), ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f)), _bVisible(false),
      _nParticles(0), _nMaxParticles(10), _fBirthTimer(0.0f), _fBirthDelay(5.0f), _fScale(1.0f), _pParticles(nullptr) {}

CMshEmitter::~CMshEmitter() {
    for (int i = 0; i < _nMeshes; i++)
        _pMesh[i]->Release();
    delete[] _pParticles;
}

bool CMshEmitter::Setup(WLDEmitter &Desc) {
    _nParticles = 0;
    _nMaxParticles = Desc.maxItems;
    _fBirthDelay = Desc.spawnDelay;
    _fScale = Desc.itemScale;
    _bVisible = true;
    _pParticles = new CMshParticle[_nMaxParticles]();
    _Color = Desc.tweakColor;
    _nMeshes = 0;
    for (const char *p = Desc.meshes, *end = p + strnlen(p, sizeof(Desc.meshes)); p < end && _nMeshes < 10;) {
        const char *next = p;
        while (next < end && *next != ',' && *next != ';')
            next++;
        if (next > p)
            if (ZeroObject *pMesh = LoadMesh(nullptr, CRC(CalcLowerCRC(std::string(p, next).c_str(), 0)), false))
                _pMesh[_nMeshes++] = pMesh;
        p = next + 1;
    }
    return _nMeshes > 0;
}

void CMshEmitter::Render(ZeroCamera *pCam) {
    _bVisible = false;
    const ZeroVector3 kAway = ZeroVector3(pCam->_WorldMtx.posit___) - ZeroVector3(_BoundingVolume.posit___);
    if (kAway.GetLength() > 30.0f) {
        for (int i = 0; i < _nParticles; i++)
            _pParticles[i]._Alpha = 0.0f;
        return;
    }
    if (_BoundingVolume.VisibilityTest(pCam) < 0)
        return;
    _bVisible = true;
    ZeroVideo *video = ZeroVideo::GetVideo();
    const ZeroColor tweak = video->_TweakColor;
    XBDrawState &state = XBVideo::GetVideo()->_State;
    ZeroMatrix kScale = GetIdentityMatrix();
    kScale.front___.x *= _fScale;
    kScale.up___.y *= _fScale;
    kScale.right___.z *= _fScale;
    const Sides sides;
    float reach[std::size(_pMesh)];
    for (int i = 0; i < _nMeshes; i++)
        reach[i] = GetReach(*_pMesh[i]) * _fScale;
    for (int i = 0; i < _nParticles; i++) {
        const CMshParticle &p = _pParticles[i];
        if (!p._bVisible)
            continue;
        if (const auto mesh = std::find(_pMesh, _pMesh + _nMeshes, p._pMsh); mesh != _pMesh + _nMeshes && sides.IsBeside(p._Pos, reach[mesh - _pMesh]))
            continue;
        video->_TweakColor = ZeroColorValue(_Color.r, _Color.g, _Color.b, p._Alpha * _Color.a);
        const ZeroVector4 kPosition(p._Pos.x, p._Pos.y, p._Pos.z, 1.0f);
        ZeroMatrix kWorld;
        MatrixMultiply(kWorld, kScale, ZeroMatrix(p._Rot, kPosition));
        state.BeginNames(this, static_cast<uint32_t>(i));
        p._pMsh->RenderDynamic(kWorld, 0);
        state.EndNames();
    }
    video->_TweakColor = tweak;
}

void CMshEmitter::UpdateEmitter(float dt) {
    if (_nParticles >= _nMaxParticles || (_fBirthTimer -= dt) >= 0.0f)
        return;
    SetupParticle(_pParticles[_nParticles++]);
    _fBirthTimer = Random().GetRandFloat() * _fBirthDelay;
}

// False: it is gone, and the last one has taken its place
bool CMshEmitter::UpdateParticle(CMshParticle &p, float dt) {
    if (p._FadeIn) {
        p._Alpha = std::fmin(p._Alpha + g_MshEmitterFadeIn * dt, 1.0f);
        return true;
    }
    p._Alpha -= g_MshEmitterFadeOut * dt;
    if (p._Alpha >= 0.0f)
        return true;
    p = _pParticles[--_nParticles];
    return false;
}

CLeafEmitter::CLeafEmitter() : _Origin(0.0f, 0.0f, 0.0f), _fRadius(3.0f), _fHeight(2.0f) {
    s_EmitterList.Prepend(this);
}

CLeafEmitter::~CLeafEmitter() {
    s_EmitterList.Remove(this);
}

bool CLeafEmitter::Setup(WLDEmitter &Desc) {
    if (!CMshEmitter::Setup(Desc))
        return false;
    const float x = std::fabs(Desc.extents.x), z = std::fabs(Desc.extents.z);
    _Origin = ZeroVector3(Desc.matrix.posit___);
    _fRadius = std::sqrt(z * z + x * x);
    _fHeight = Desc.extents.y;
    const float y = _fHeight * 0.5f, r = _fRadius + 3.0f;
    _BoundingVolume = ZeroSphere(GetIdentityMatrix(), ZeroVector4(x, y, r, std::sqrt(y * y + r * r + x * x)));
    _BoundingVolume.posit___ = Desc.matrix.posit___;
    _BoundingVolume.posit___.y += y;
    return true;
}

void CLeafEmitter::SetupParticle(CMshParticle &Particle) {
    ZeroVector3 &kPos = Particle._Pos;
    kPos.z = Random().GetRandFloat() * _fRadius - _fRadius * 0.5f;
    kPos.y = std::fmax(Random().GetRandFloat() - 0.5f + _fHeight, 0.0f);
    kPos.x = Random().GetRandFloat() * _fRadius - _fRadius * 0.5f;
    if (const float d2 = kPos.x * kPos.x + kPos.z * kPos.z; d2 > _fRadius * _fRadius) {
        kPos.x *= _fRadius / std::sqrt(d2);
        kPos.z *= _fRadius / std::sqrt(d2);
    }
    Particle._pMsh = _pMesh[Random().GetRand() % static_cast<unsigned int>(_nMeshes)];
    kPos += _Origin;
    Particle._Rot = Turned(Random().GetRandFloat() * 6.2831855f, 0.0f, 1.0f, 0.0f);
    Random().GetRand();  // a first friction, set anew below
    Particle._fWind = Random().GetRandFloat() + 0.2f;
    Particle._RotVelocity = Random().GetRandFloat() * 3.1415927f + 1.5707964f;
    Particle._fFriction = -((Random().GetRandFloat() + 1.0f) * 3.0f);
    Particle._Alpha = 0.0f;
    Particle._FadeIn = true;
    Particle._bVisible = true;
    Particle._Velocity = ZeroVector3(0.0f, 0.0f, 0.0f);
}

// The winds blow on a probe at the leaf's place, but the original then reads how far they moved the probe and not the
// speed they gave it, which is all that they change: leaves fall straight down, whatever the wind
bool CLeafEmitter::Update(float dt) {
    if (!_bVisible)
        return true;
    for (int i = 0; i < _nParticles; i++) {
        CMshParticle &p = _pParticles[i];
        ZeroVector3 &v = p._Velocity;
        v.y += dt * -8.0f;
        if (const float speed2 = v ^ v; speed2 > 0.0001f)
            v += v * (p._fFriction * std::sqrt(speed2) * dt);
        const ZeroVector3 kStep = v * dt;
        p._Pos += kStep;
        p._FadeIn = p._Pos.y > _Origin.y;
        if (p._FadeIn) {
            p._Rot = p._Rot * Turned(dt * p._RotVelocity, 0.0f, 1.0f, 0.0f);
        } else {
            v.y = 0.0f;
            p._Pos.y = _Origin.y;
            const bool bSlow = kStep.z * kStep.z + kStep.x * kStep.x < dt;
            p._Pos.x -= bSlow ? kStep.x : dt;
            p._Pos.z -= bSlow ? kStep.z : dt;
        }
        if (!UpdateParticle(p, dt))
            --i;
    }
    UpdateEmitter(dt);
    return true;
}

CPaperEmitter::CPaperEmitter() {
    s_EmitterList.Prepend(this);
}

CPaperEmitter::~CPaperEmitter() {
    s_EmitterList.Remove(this);
}

bool CPaperEmitter::Setup(WLDEmitter &Desc) {
    if (!CMshEmitter::Setup(Desc))
        return false;
    const ZeroVector4 &kPosition = Desc.matrix.posit___;
    const float x = std::fabs(Desc.extents.x), z = std::fabs(Desc.extents.z);
    _dx = x + x;
    _dz = z + z;
    _BottomLeft = ZeroVector3(kPosition.x - x, kPosition.y, kPosition.z - z);
    _TopRight = ZeroVector3(kPosition.x + x, kPosition.y, kPosition.z + z);
    _Timer = 0.0f;
    _nParticles = _nMaxParticles;
    _GustRadius = std::sqrt(x * x + z * z);
    _DirWind = _DeltaWind = _GustWind = _GustOrigin = ZeroVector3(0.0f, 0.0f, 0.0f);
    _BoundingVolume = ZeroSphere(GetIdentityMatrix(), ZeroVector4(x, 4.0f, z, std::sqrt(x * x + z * z + 16.0f)));
    _BoundingVolume.posit___ = ZeroVector4(kPosition.x, kPosition.y + 4.0f, kPosition.z, 1.0f);
    UpdateWind(0.0f);
    for (int i = 0; i < _nParticles; i++) {
        SetupParticle(_pParticles[i], false);
        _pParticles[i]._bVisible = true;
    }
    return true;
}

void CPaperEmitter::SetupParticle(CMshParticle &Particle, bool bEdgeSpawn) {
    ZeroVector3 &kPos = Particle._Pos;
    if (!bEdgeSpawn) {
        const float z = Random().GetRandFloat(), x = Random().GetRandFloat();
        kPos = ZeroVector3((x * 0.6f + 0.2f) * _dx, 0.0f, (z * 0.6f + 0.2f) * _dz);
    } else {
        // The fifth of the ground that the wind comes from
        const float ax = std::fabs(_DirWind.x), az = std::fabs(_DirWind.z);
        const bool bX = ax > az, bZ = az > ax;
        if (bX || bZ) {
            const float z = Random().GetRandFloat(), x = Random().GetRandFloat();
            kPos = ZeroVector3(x * _dx, 0.0f, z * _dz);
            if (bX)
                kPos.x = _DirWind.x > 0.0f ? kPos.x * 0.2f : _dx - kPos.x * 0.2f;
            else
                kPos.z = _DirWind.z > 0.0f ? kPos.z * 0.2f : _dz - kPos.z * 0.2f;
        }
    }
    Particle._pMsh = _pMesh[Random().GetRand() % static_cast<unsigned int>(_nMeshes)];
    kPos += _BottomLeft;
    Particle._Rot = Turned(Random().GetRandFloat() * 6.2831855f, 0.0f, 1.0f, 0.0f);
    Particle._fFriction = Random().GetRandFloat() * 3.0f + 1.0f;
    Particle._fWind = Random().GetRandFloat() * 0.5f + 0.4f;
    Particle._RotVelocity = Random().GetRandFloat() * 6.2831855f;
    Particle._Alpha = 1.0f;
    Particle._Timer = 5.0f;
    Particle._FadeIn = true;
    Particle._bVisible = false;
    Particle._RotAngle = 0.0f;
    Particle._YAngle = Random().GetRandFloat() * 6.2831855f;
    Particle._Velocity = ZeroVector3(0.0f, 0.0f, 0.0f);
    Particle._Front = ZeroVector3(1.0f, 0.0f, 0.0f);
}

// The original asks the ambient and the directional winds here, but reads where they moved a probe and not the speed
// they gave it, and they do not move it: the wind is always nought, and only the gusts below are felt
void CPaperEmitter::UpdateWind(float dt) {
    _DirWind = _DeltaWind = ZeroVector3(0.0f, 0.0f, 0.0f);
    _Timer -= dt;
    if (_Timer >= 0.0f)
        return;
    if (_Timer >= -3.0f) {
        _GustWind = ZeroVector3(0.0f, 0.0f, 0.0f);
        return;
    }
    _Timer = Random().GetRandFloat() * 5.0f + 4.0f;
    if (_DirWind.x * _DirWind.x + _DirWind.z * _DirWind.z < 0.001f)
        _DirWind = ZeroVector3(1.0f, 0.0f, 1.0f);
    _GustWind = ZeroVector3(1.0f, 1.0f, 1.0f);
    const float x = Random().GetRandFloat(), z = Random().GetRandFloat();
    _GustOrigin = _BottomLeft + ZeroVector3((_dx + 2.0f) * x - 1.0f, 0.0f, (_dz + 2.0f) * z - 1.0f);
}

// Slowed down near the edges of its ground; true: it lies on the ground
bool CPaperEmitter::UpdateParticleBoundary(CMshParticle &Particle, float dt) {
    ZeroVector3 &v = Particle._Velocity;
    const ZeroVector3 kNext = Particle._Pos + v * dt;
    const auto edge = [&Particle, dt](float &speed, float low, float high) {
        const float d = speed < 0.0f ? low : high;
        if (speed == 0.0f || d >= g_PaperBoundary)
            return;
        speed *= d / g_PaperBoundary - 1.0f;
        if (Particle._Timer >= 0.0f)
            Particle._Timer -= dt;
    };
    edge(v.x, kNext.x - _BottomLeft.x, _TopRight.x - kNext.x);
    edge(v.z, kNext.z - _BottomLeft.z, _TopRight.z - kNext.z);
    const bool bGround = kNext.y - _BottomLeft.y < 0.0f;
    if (bGround) {
        const float speed = std::sqrt(v.z * v.z + v.x * v.x), keep = speed <= 1.0f ? 0.0f : 1.0f - 1.0f / speed;
        v = ZeroVector3(v.x * keep, 0.0f, v.z * keep);
        Particle._Pos.y = _BottomLeft.y;
    }
    Particle._Pos += v * dt;
    return bGround;
}

// A whirl about the gust's middle
void CPaperEmitter::UpdateParticleGust(CMshParticle &Particle, float dt) {
    if (_Timer <= 0.0f)
        return;
    const ZeroVector3 d = Particle._Pos - _GustOrigin;
    const float distance = std::sqrt(d.x * d.x + d.z * d.z);
    if (distance > _GustRadius)
        return;
    float strength = 1.0f, x = 1.0f, z = 0.0f;
    if (distance >= 0.001f) {
        const float dx = d.x / distance, dz = d.z / distance;
        strength = ((_GustRadius - distance) / _GustRadius + 1.0f) * 0.5f;
        x = dz - dx * 0.2f;
        z = 0.0f - dx - dz * 0.2f;
    }
    if (_Timer < 1.0f)
        strength *= _Timer;
    float flutter = std::cos(Particle._RotVelocity) * 0.4f + std::sin(5.0f * Particle._RotVelocity) * 0.07f + 0.53f;
    if (d.y > 1.0f)
        flutter /= d.y;
    const float up = (g_PaperWind.y * 2.0f + 0.5f) * flutter;
    Particle._Velocity += ZeroVector3((g_PaperWind.x * 2.0f + flutter * 0.8f) * x, up,
            (g_PaperWind.z * 2.0f + up * 0.8f) * z) * (strength * dt);
}

bool CPaperEmitter::Update(float dt) {
    if (!_bVisible) {
        for (int i = 0; i < _nParticles; i++)
            _pParticles[i]._bVisible = true;
        return true;
    }
    UpdateWind(dt);
    for (int i = 0; i < _nParticles; i++) {
        CMshParticle &p = _pParticles[i];
        if (!p._bVisible) {
            // New ones start out of the player's sight: behind the camera, or far off and faded in
            const local_players::Scope nearest(split_screen::GetNearest(p._Pos));
            const ZeroMatrix &kCamera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
            const ZeroVector3 kAway = p._Pos - ZeroVector3(kCamera.posit___);
            if ((kAway ^ kCamera.front___) >= 0.0f) {
                if (kAway.GetLengthSq() <= 400.0f)
                    continue;
                p._Alpha = 0.0f;
            }
            p._bVisible = true;
        }
        CParticle probe{};
        probe._kPosition = p._Pos;
        for (auto it = CParticleManager::Get()._kWinds.GetHead(); it; ++it)
            if (!((*it)->_eType & (WIND_DIRECTIONAL | WIND_AMBIENT)))
                (*it)->UpdateParticle(&probe, p._fWind * dt);
        ZeroVector3 kWind = probe._kExternalVelocity;
        kWind.y *= 0.2f;
        if ((kWind ^ kWind) < 1e-5f) {
            p._Velocity.y += dt * -3.0f;
            UpdateParticleGust(p, dt);
        }
        p._Velocity += kWind;
        if (UpdateParticleBoundary(p, dt)) {
            p._RotAngle = 0.0f;
            p._Rot = Turned(p._YAngle, 0.0f, 1.0f, 0.0f);
            if (p._Velocity.y < 0.0f)
                p._Velocity.y = 0.0f;
            if (p._Timer < 0.0f && (p._Timer -= dt) < -5.0f)
                p._FadeIn = false;
        } else {
            const float height = p._Pos.y - _BottomLeft.y;
            float turn = std::cos(p._RotVelocity) * 3.0f + std::sin(p._RotVelocity) * 0.6f + 2.0f;
            turn *= height < 0.2f ? height * 5.0f * dt : dt;
            p._RotAngle += turn;
            if (height < 0.2f) {
                // Near the ground it is laid flat
                const float flat = std::floor(p._RotAngle * 0.15915494f + 0.5f) * 6.2831855f;
                p._RotAngle = (1.0f - height * 5.0f) * flat + height * 5.0f * p._RotAngle;
            }
            p._YAngle += turn;
            p._Rot = Turned(p._YAngle, 0.0f, 1.0f, 0.0f) * Turned(p._RotAngle, 0.0f - p._Front.z, 0.0f, p._Front.x);
            p._FadeIn = true;
        }
        p._RotVelocity += dt;
        p._Velocity *= 1.0f - dt;
        if (!UpdateParticle(p, dt))
            --i;
    }
    UpdateEmitter(dt);
    return true;
}

float CMshEmitter::GetBirthDelay() {
    return _fBirthDelay;  // inlined
}

float CMshEmitter::SetBirthDelay(float fDelay) {
    return _fBirthDelay = fDelay;  // inlined
}

ZeroList<CPaperEmitter *> &CPaperEmitter::GetAll() {
    return s_EmitterList;  // inlined
}

ZeroList<CLeafEmitter *> &CLeafEmitter::GetAll() {
    return s_EmitterList;  // inlined
}

void CPaperEmitter::SetupParticle(CMshParticle &Particle) {
    SetupParticle(Particle, false);
}

}  // namespace fswth
