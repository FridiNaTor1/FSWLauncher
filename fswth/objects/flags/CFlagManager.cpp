#include "fswth/objects/flags/CFlagManager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Settings.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/flags/CFlag.h"

namespace fswth {

static const float MAX_FLAG_GRAVITY = 4.0f;
static const float FLAG_STEP = 1.0f / 30.0f;
static const int MAX_FLAG_STEPS = 4;

bool gFlags_Display = true;
bool gFlags_Active = true;
bool gFlags_DebugDisplay;

CFlagManager::CFlagManager() {
    // Unset in the original until Setup
    _WindPerturbAngle = 0.0f;
    _WindPerturbAngleV = 0.0f;
    _WindPerturb_H = 0.0f;
    _WindPerturb_V = 0.0f;
    _WindPerturbV_H = 0.0f;
    _WindPerturbV_V = 0.0f;
    _bFirstFrame = 0;
    _AmbientWindAngle = 0.0f;
    FLAGMESH_WIND = 0.0f;
    FLAGMESH_WINDPERTURB_DHV = 0.0f;
    FLAGMESH_WINDPERTURB_DHMAX = 0.0f;
    FLAGMESH_WINDPERTURB_DVV = 0.0f;
    FLAGMESH_WINDPERTURB_DVMAX = 0.0f;
    FLAGMESH_PARTICLEWINDSCALE = 0.0f;
    for (TFlagTuning &tuning : _Tuning)
        tuning = TFlagTuning();
    _fStepTime = 0.0f;
}

CFlagManager::~CFlagManager() {}

bool CFlagManager::Setup() {
    static const TFlagTuning tuning[6] = {
        // mean k, surface k, damp, mass, mesh, density, gravity
        {50.0f, 40.0f, 0.99f, 10.0f, 8, 6, 0.25f, 1.0f, 0.0f},    // FLAG
        {50.0f, 40.0f, 0.8f, 10.0f, 8, 6, 0.25f, 1.0f, 0.0f},     // BANNER
        {50.0f, 40.0f, 0.99f, 10.0f, 8, 2, 0.3f, 1.0f, 0.0f},     // STREAMER
        {50.0f, 40.0f, 0.99f, 10.0f, 6, 8, 0.25f, 8.0f, 0.0f},    // DRAPE
        {50.0f, 40.0f, 0.99f, 10.0f, 2, 8, 0.3f, 1.0f, 0.0f},     // PENNANT
        {50.0f, 40.0f, 0.8f, 10.0f, 10, 10, 0.5f, 1.0f, 0.0f},    // TARP
    };
    for (int i = 0; i < 6; i++)
        _Tuning[i] = tuning[i];
    FLAGMESH_WIND = 4.0f;
    FLAGMESH_WINDPERTURB_DHMAX = 0.75f;
    FLAGMESH_WINDPERTURB_DVV = 0.0125f;
    FLAGMESH_WINDPERTURB_DVMAX = 0.25f;
    FLAGMESH_WINDPERTURB_DHV = 0.0375f;
    FLAGMESH_PARTICLEWINDSCALE = 150.0f;
    _WindPerturb_H = 0.0f;
    _WindPerturb_V = 0.0f;
    _WindPerturbV_H = FLAGMESH_WINDPERTURB_DHV;
    _WindPerturbV_V = FLAGMESH_WINDPERTURB_DVV;
    _CurWindPerturb.Set(0.0f, 0.0f, 0.0f);
    _bFirstFrame = 1;
    return true;
}

void CFlagManager::Cleanup() {
    _Flags.ReleaseAll();
}

// The original takes one step of 1/30 s for each of its pictures, whatever time that took. Forces, damping and the way
// the wind turns are made for that step, so here the time makes the steps and the pictures between are blended. Slow
// motion does not slow them.
void CFlagManager::Update(float dt) {
    if (!gFlags_Active)
        return;
    const float fScale = ZeroTime::GetSimTime().GetScale();
    _fStepTime += fScale > 0.0f ? dt / fScale : dt;
    for (int i = 0; i < MAX_FLAG_STEPS && _fStepTime >= FLAG_STEP; i++) {
        _fStepTime -= FLAG_STEP;
        Step();
    }
    _fStepTime = std::min(_fStepTime, FLAG_STEP);
}

void CFlagManager::Step() {
    for (TFlagTuning &tuning : _Tuning) {
        float fGravity = MAX_FLAG_GRAVITY;
        if (FLAGMESH_WIND != 0.0f) {
            const float fLift = FLAGMESH_WIND * 0.32f;
            fGravity = std::fabs(1.0f / (fLift * fLift));
        }
        if (fGravity < 0.0f)
            fGravity = 0.0f;
        else if (fGravity > MAX_FLAG_GRAVITY)
            fGravity = MAX_FLAG_GRAVITY;
        tuning.GRAVITY = tuning.GRAVITYMULT * fGravity;
    }
    _WindPerturb_V = _WindPerturbV_V + _WindPerturb_V;
    if (_WindPerturb_V > FLAGMESH_WINDPERTURB_DVMAX || _WindPerturb_V < 0.0f - FLAGMESH_WINDPERTURB_DVMAX)
        _WindPerturbV_V *= -1.0f;
    _WindPerturb_H = _WindPerturbV_H + _WindPerturb_H;
    if (_WindPerturb_H > FLAGMESH_WINDPERTURB_DHMAX || _WindPerturb_H < 0.0f - FLAGMESH_WINDPERTURB_DHMAX)
        _WindPerturbV_H *= -1.0f;
    const float x = FLAGMESH_WIND, z = _WindPerturb_H * FLAGMESH_WIND;
    const float fSin = Zero_sin(_AmbientWindAngle), fCos = Zero_cos(_AmbientWindAngle);
    _CurWind.y = _WindPerturb_V * FLAGMESH_WIND;
    _CurWind.x = fCos * x + fSin * z;
    _CurWind.z = fCos * z - fSin * x;
    for (auto it = _Flags.GetHead(); it; ++it)
        (*it)->Update(FLAG_STEP);
}

CFlagManager &CFlagManager::Get() {
    static CFlagManager manager;
    return manager;
}

CFlag *CFlagManager::CreateFlag(WLDCloth *pClothDescriptor) {
    if (CNetState::Get().IsSession()) {
        const CRC cLevel = CSettings::_pSettings->_currentLevel;
        if (cLevel == CRC("levels.mo_end") || cLevel == CRC("campaigns.mo_mp"))
            return nullptr;
    }
    const ZeroMatrix &matrix = pClothDescriptor->matrix;
    ZeroVector3 vPos(matrix.posit___.x, matrix.posit___.y, matrix.posit___.z);
    const ZeroVector3 forward(matrix.front___.x, matrix.front___.y, matrix.front___.z);
    // A signed field of one bit is 0 or -1, so the original's "collidable > 0" never holds
    const bool bCollision = false;
    // The master's name in place of the pointer until CFlag::ResolveInstance looks it up
    CFlag *pMaster = reinterpret_cast<CFlag *>(static_cast<uintptr_t>(pClothDescriptor->instanceOf.GetCRC()));
    return CreateFlag(pClothDescriptor->name, static_cast<CFlag::TType>(pClothDescriptor->type), vPos, forward,
            bCollision, pClothDescriptor->texture, pMaster);
}

CFlag *CFlagManager::CreateFlag(const CRC &kName, CFlag::TType type, ZeroVector3 &pos, ZeroVector3 forward,
    bool bCollision, CRC texture, CFlag *pMaster) {
    const TFlagTuning &tuning = _Tuning[type];
    CFlag *pFlag = new CFlag(kName, type, tuning.MESHX, tuning.MESHY, tuning.MESHDENSITY, tuning.MESHDENSITY, nullptr,
            bCollision, pos, forward, texture, pMaster);
    _Flags.Prepend(pFlag);
    return pFlag;
}

CFlag *CFlagManager::FindFlagByName(const CRC &kName) {
    for (auto *pNode = _Flags.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->id == kName)
            return pNode->info;
    }
    return nullptr;
}

float CFlagManager::GetBlend() const {
    return _fStepTime / FLAG_STEP;
}

void CFlagManager::Render() {}

ZeroVector3 &CFlagManager::GetCurWind() {
    return _CurWind;  // inlined
}

void CFlagManager::SetAmbientWindDir(float fAngle) {
    _AmbientWindAngle = fAngle;  // inlined
}

}  // namespace fswth
