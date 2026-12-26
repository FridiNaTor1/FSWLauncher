#include "fswth/effects/particles/CParticleAmbientWindEx.h"

#include <algorithm>
#include <cmath>

#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth {

const int CParticleWindCell::_nCells = 4;
CParticleWindCell CParticleWindCell::_akWindCells[4][4];

void CParticleWindCell::ResetAll() {
    for (auto &row : _akWindCells)
        for (CParticleWindCell &cell : row)
            cell.Reset();
}

void CParticleWindCell::Reset() {
    ZeroRandom &random = CRandomManager::Get().GetProjectileRand();
    _fAngleSpeed = 0.0f;
    _fAngle = random.GetRandFloat() * 6.2831855f;
    _fAcceleration = 0.0f;
    _fSpeed = random.GetRandFloat();
    Update(0.0f);
}

// The cells are 250 m wide and repeat; each level is a grid of a quarter of the size and strength
CParticleWindPoint CParticleWindCell::GetWind(float fXPos, float fZPos, int nLevels) {
    CParticleWindPoint sum(0.0f, 0.0f);
    fXPos = fXPos * 0.001f + 1024.0f;
    fZPos = fZPos * 0.001f + 1024.0f;
    float scale = 1.0f;
    for (int i = 0; i < nLevels; i++, scale *= 0.25f) {
        fXPos *= 4.0f;
        fZPos *= 4.0f;
        double wholeX, wholeZ;
        const auto x = static_cast<float>(std::modf(fXPos, &wholeX)), z = static_cast<float>(std::modf(fZPos, &wholeZ));
        const float nearX = x <= 0.5f ? x + 0.5f : 1.5f - x, nearZ = z <= 0.5f ? z + 0.5f : 1.5f - z;
        const int x0 = static_cast<int>(wholeX) & 3, z0 = static_cast<int>(wholeZ) & 3;
        const int x1 = (x >= 0.5f ? x0 + 1 : x0 - 1) & 3, z1 = (z >= 0.5f ? z0 + 1 : z0 - 1) & 3;
        const auto add = [&sum, scale](CParticleWindPoint point,
                float fWeight) { sum += point * (fWeight * scale * 0.5f); };
        add(_akWindCells[x0][z0], nearX * nearZ);
        add(_akWindCells[x1][z0], (1.0f - nearX) * nearZ);
        add(_akWindCells[x0][z1], nearX * (1.0f - nearZ));
        add(_akWindCells[x1][z1], (1.0f - nearX) * (1.0f - nearZ));
    }
    return sum * (1.0f / static_cast<float>(nLevels));
}

void CParticleWindCell::UpdateGrid(float dt) {
    for (auto &row : _akWindCells)
        for (CParticleWindCell &cell : row)
            cell.Update(dt);
}

void CParticleWindCell::Update(float dt) {
    ZeroRandom &random = CRandomManager::Get().GetProjectileRand();
    _fAngleSpeed = std::clamp(random.GetRandCentered() * dt + _fAngleSpeed, -0.5f, 0.5f);
    _fAngle += _fAngleSpeed * dt;
    _fAcceleration = std::clamp(random.GetRandCentered() * dt + _fAcceleration, -1.0f, 1.0f);
    _fSpeed = std::clamp(_fAcceleration * dt + _fSpeed, 0.0f, 1.0f);
    _fX = std::cos(_fAngle) * _fSpeed;
    _fZ = std::sin(_fAngle) * _fSpeed;
}

CParticleAmbientWindEx::CParticleAmbientWindEx(float, float) : _pSoundController(nullptr) {
    CParticleWindCell::ResetAll();
    if (CSoundEngine *engine = CSoundEngine::_pInstance)
        _pSoundController = engine->InternalPlayControlled(engine->_p2DSoundSource, CRC(static_cast<int>(0xdf3e9c7e)));
    UpdateSound();
}

CParticleAmbientWindEx::~CParticleAmbientWindEx() {
    if (_pSoundController)
        _pSoundController->Release();
    _pSoundController = nullptr;
}

bool CParticleAmbientWindEx::Update(float dt) {
    CParticleWindCell::UpdateGrid(dt);
    UpdateSound();
    return true;
}

void CParticleAmbientWindEx::UpdateParticle(CParticle *pParticle, float dt) {
    const ZeroVector3 &position = pParticle->_kPosition;
    const CParticleWindPoint wind = CParticleWindCell::GetWind(position.x, position.z, 1);
    pParticle->_kExternalVelocity.x += wind._fX * dt;
    pParticle->_kExternalVelocity.z += wind._fZ * dt;
}

void CParticleAmbientWindEx::DebugRender(ZeroCamera *pCamera) {
    const ZeroVector4 &kCenter = pCamera->_WorldMtx.posit___;
    for (int iXCell = 0; iXCell < 50; iXCell++) {
        const float x = (static_cast<float>(iXCell) * 0.02f - 0.5f) * 100.0f + kCenter.x;
        for (int iZCell = 0; iZCell < 50; iZCell++) {
            const float z = (static_cast<float>(iZCell) * 0.02f - 0.5f) * 100.0f + kCenter.z;
            const CParticleWindPoint wind = CParticleWindCell::GetWind(x, z, 1);
            Debug::Line(ZeroVector3(x, 1.0f, z), ZeroVector3(x + wind._fX, 1.0f, z + wind._fZ), ZeroColor::BLUE, false);
        }
    }
}

void CParticleAmbientWindEx::UpdateSound() {
    if (!_pSoundController)
        return;
    const ZeroVector4 &centre = ZeroVideo::GetVideo()->GetCamera()->_WorldMtx.posit___;
    ZeroVector3 wind = CParticleWindCell::GetWind(centre.x, centre.z, 1);
    if (CSoundCue *cue = _pSoundController->GetCue())
        cue->SetParameter("wind_strength", std::min(wind.GetLength(), 1.0f));
}

// inlined
CParticleWindCell::CParticleWindCell()
    : CParticleWindPoint(0.0f, 0.0f), _fAngle(0.0f), _fAngleSpeed(0.0f), _fSpeed(0.0f), _fAcceleration(0.0f) {}

CParticleWindCell::operator CParticleWindPoint() const {
    return CParticleWindPoint(_fX, _fZ);  // inlined
}

CParticleWindPoint::CParticleWindPoint() : _fX(0.0f), _fZ(0.0f) {}  // inlined

CParticleWindPoint::CParticleWindPoint(float fX, float fZ) : _fX(fX), _fZ(fZ) {}  // inlined

CParticleWindPoint::operator ZeroVector3() {
    return ZeroVector3(_fX, 0.0f, _fZ);  // inlined
}

CParticleWindPoint CParticleWindPoint::operator+(const CParticleWindPoint &kPoint) {
    return CParticleWindPoint(_fX + kPoint._fX, _fZ + kPoint._fZ);  // inlined
}

void CParticleWindPoint::operator+=(const CParticleWindPoint &kPoint) {
    _fX += kPoint._fX;  // inlined
    _fZ += kPoint._fZ;
}

CParticleWindPoint CParticleWindPoint::operator*(float f) {
    return CParticleWindPoint(_fX * f, _fZ * f);  // inlined
}

void CParticleWindPoint::operator/=(float f) {
    *this *= 1.0f / f;  // inlined
}

void CParticleWindPoint::operator*=(float f) {
    _fX *= f;  // inlined
    _fZ *= f;
}

}  // namespace fswth
