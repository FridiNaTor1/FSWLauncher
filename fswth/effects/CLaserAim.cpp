#include "fswth/effects/CLaserAim.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/utility/Noise.h"

namespace fswth {

static const float TARGET_FALLOFF_LIMIT = 0.5f;
static const float TARGET_FALLOFF_TIME = 0.75f;
static float fLaserTimerInit;  // no two lasers flicker alike
ZeroMaterial *CLaserAim::s_pMaterial;

CLaserAim::CLaserAim(CWeapon *pWeapon, ZeroObject *pLaserObject)
    : _pWeapon(pWeapon), _pLaserObject(pLaserObject), _laserDir(0.0f, 0.0f, 0.0f), _laserDest(0.0f, 0.0f, 0.0f),
      _fLaserAtTarget(0.0f), _fLaserTimer(fLaserTimerInit += 5.0f), _pTargetCore(nullptr), _fTimeSinceCoreTarget(0.0f),
      _bEnabled(false) {}

CLaserAim::~CLaserAim() {
    if (_pWeapon)
        _pWeapon->_pLaserAim = nullptr;
}

void CLaserAim::SetTarget(CCore *pCore) {
    _pTargetCore = pCore;
    _fTimeSinceCoreTarget = 0.0f;
}

// The laser goes along the weapon; while the weapon fires at a man who lives, it turns to his head
bool CLaserAim::Update(float dt) {
    if (!_pWeapon || !_pLaserObject)
        return true;
    // The original takes these parts of the way in each of its steps of 1/30 s
    const float fKeep = std::pow(0.9f, dt * 30.0f);
    _fTimeSinceCoreTarget += dt;
    if (_fTimeSinceCoreTarget > TARGET_FALLOFF_TIME)
        _pTargetCore = nullptr;
    float fLimit = 1.0f;
    if (_fTimeSinceCoreTarget > TARGET_FALLOFF_LIMIT)
        fLimit = std::clamp(1.0f - (_fTimeSinceCoreTarget - TARGET_FALLOFF_LIMIT) * (1.0f / TARGET_FALLOFF_TIME), 0.0f,
                1.0f);
    if (fLimit > _fLaserAtTarget)
        _fLaserAtTarget = _fLaserAtTarget * fKeep + fLimit * (1.0f - fKeep);
    CAISoldier *pSoldier = _pTargetCore && _pTargetCore->_pActor ? _pTargetCore->_pActor->GetSoldierPtr() : nullptr;
    const bool bAlive = pSoldier && static_cast<int>(pSoldier->_pSoldier->_DmgState) < 2;
    _fLaserAtTarget = std::clamp(_fLaserAtTarget + (bAlive ? dt * 2.0f : dt * -0.4f), 0.0f, 0.98f);
    if (CHuman *pHuman = _pTargetCore ? _pTargetCore->GetHuman() : nullptr) {
        const ZeroVector3 head(pHuman->GetBoneFromBodyPart(BODYPART_HEAD)->_WorldMtx.posit___);
        const ZeroVector3 newDir = (head - ZeroVector3(_pLaserObject->_WorldMtx.posit___)).GetNormalize();
        _laserDir = _laserDir * fKeep + newDir * (1.0f - fKeep);
    }
    _fLaserTimer += dt;
    return true;
}

static ZeroMaterial *GetLaserMaterial(ZeroMaterial *&pMaterial) {
    if (!pMaterial) {
        static ZeroRenderState renderStates[8] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
            ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
            ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
            ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
            ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
        pMaterial = ZeroVideo::GetVideo()->CreateMaterial(
                ZeroMaterialDesc(CRC("LaserMat"), AttribData(0xb0u), 0, nullptr, 0));
        pMaterial->SetStateGroup(
                ZeroStateGroup::Create(0xb0, renderStates, g_TexStatesVColor, nullptr, nullptr, nullptr));
    }
    return pMaterial;
}

// Two crossed ribbons in pieces of half a metre. The dust in the air lights up in some of them; at the end the point
// on what it meets, larger the farther the eye is from it, so that it can always be seen.
void CLaserAim::Render(ZeroCamera *pCamera) {
    if (!_bEnabled)
        return;
    const ZeroMatrix &m = _pLaserObject->_WorldMtx;
    const ZeroVector3 gunDir(m.front___), laserPos(m.posit___);
    const ZeroVector3 finalDir = (_laserDir * _fLaserAtTarget + gunDir * (1.0f - _fLaserAtTarget)).GetNormalize();
    _laserDest = laserPos + finalDir * 100.0f;
    if ((finalDir ^ gunDir) < 0.8f)
        return;
    CHavokUtils::CCastResult kResult(1);
    const bool bHit = CHavokUtils::CastRay(laserPos, _laserDest, kResult, HK_LAYER_RAYCAST_BULLET, 0);
    if (bHit)
        _laserDest = kResult._kPoint;
    const float fLength = (_laserDest - laserPos).GetLength();
    if (fLength < 0.1f)
        return;
    const int nPoints = std::clamp(2 + static_cast<int>(fLength * 2.0f), 2, 128);

    ZeroRenderDescriptor desc;
    desc.format = 0x10;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    desc.vertexCount = static_cast<unsigned int>(nPoints * 4) & 0x1ffff;
    desc.indexCount = 0;
    desc._Codec = 0;
    ZeroVertexRecord rec;
    if (!desc.Lock(1, rec))
        return;
    const float fDistance = (ZeroVector3(pCamera->_WorldMtx.posit___) - _laserDest).GetLength();
    const float fPoint = bHit ? std::sqrt((fDistance + 2.0f) * 0.00033333333f) : 0.0f;
    const float fOffset = std::sin(_fLaserTimer) * 350.0f;
    unsigned char dust[128];
    const ZeroVector3 up(0.0f, 1.0f, 0.0f);
    const auto add = [&](int i, const ZeroVector3 &side) {
        const bool bEnd = i == nPoints - 1;
        const float fSize = bEnd ? fPoint : 0.025f;
        const float fAt = (bEnd ? static_cast<float>(i - 1)
                + 0.9f : static_cast<float>(i)) / static_cast<float>(nPoints - 1);
        const ZeroVector3 at = laserPos + finalDir * (fLength * fAt);
        if (&side == &up) {
            const int x = static_cast<int>(at.x * 250.0f + fOffset), y = static_cast<int>(at.z * 250.0f + fOffset);
            const uint32_t noise = NoiseStep<5, 31, 31, 2>(x, y) + NoiseStep<6, 63, 63, 4>(x, y) +
                                   NoiseStep<7, 127, 127, 6>(x, y);
            dust[i] = bEnd ? 255 : static_cast<unsigned char>((noise & 255) * (noise & 255) >> 9);
        }
        const ZeroVector3 from = at - side * (fSize * 0.5f);
        rec.AddVertexPos(from);
        rec.AddVertexColor(ZeroColor(255, 20, 20, dust[i]));
        rec.AddVertexPos(from + side * fSize);
        rec.AddVertexColor(ZeroColor(255, 20, 20, dust[i]));
    };
    for (int i = 0; i < nPoints; i++)
        add(i, up);
    const ZeroVector3 across = ZeroVector3(finalDir.z, 0.0f, -finalDir.x).GetNormalize();
    for (int i = nPoints - 1; i >= 0; i--)
        add(i, across);
    desc.Unlock();
    const ZeroMatrix identity = GetIdentityMatrix();
    ZeroVideo::GetVideo()->SetMatrices(&identity, 1);
    ZeroVideo::GetVideo()->Render(desc, GetLaserMaterial(s_pMaterial));
}

void CLaserAim::Cleanup() {
    if (s_pMaterial)
        s_pMaterial->Release();
    s_pMaterial = nullptr;
}

bool CLaserAim::IsEnabled() {
    return _bEnabled;  // inlined
}

ZeroVector3 CLaserAim::GetLaserDest() {
    return _laserDest;  // inlined
}

void CLaserAim::SetWeapon(CWeapon *value) {
    _pWeapon = value;  // inlined
}

void CLaserAim::Enable(bool bEnable) {
    _bEnabled = bEnable;
}

}  // namespace fswth
