#include "fswth/hud/hud_misc/CHUDRadioFlash.h"

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static const float HALF_SIZE = 0.04f;
static const float OFFSET_HEIGHT = 0.085f;

bool CHUDRadioFlash::Setup() {
    return true;
}

void CHUDRadioFlash::Update(float dt) {
    _DurationCDTimer -= dt;
    if (_DurationCDTimer <= 0.0f) {
        _DurationCDTimer = 0.0f;
        _bOn = false;
        return;
    }
    _FlashCDTimer -= dt;
    if (_FlashCDTimer < 0.0f) {
        _bOn = !_bOn;
        _FlashCDTimer = _bOn ? _OnTime : _OffTime;
    }
}

void CHUDRadioFlash::Submit(ZeroCamera *pCam) {
    if (!_bOn || !_pParent || !_Panel._pUIIconImage)
        return;
    const ZeroVector3 posit = _pParent->_WorldMtx.posit___, up = _pParent->_WorldMtx.up___;
    const ZeroVector3 pos = posit + up * OFFSET_HEIGHT;
    const ZeroVector3 eye = pCam->_WorldMtx.posit___;
    const ZeroMatrix mat = DirectionMatrix(ZeroVector4(eye.x - pos.x, eye.y - pos.y, eye.z - pos.z, 1.0f),
            ZeroVector4(0.0f, 1.0f, 0.0f, 1.0f), ZeroVector4(pos.x, pos.y, pos.z, 1.0f));
    ZeroVideo::GetVideo()->SetMatrices(&mat, 1);
    _Panel.Submit(pCam, -HALF_SIZE, -HALF_SIZE, HALF_SIZE, HALF_SIZE, ZeroColor(0xff, 0xff, 0xff, 0xff), 0.0f);
}

CHUDRadioFlash::~CHUDRadioFlash() {}

void CHUDRadioFlash::Cleanup() {
    _Panel.Cleanup();  // inlined
    _pParent = nullptr;
}

void CHUDRadioFlash::SetParent(ZeroObject *value) {
    _pParent = value;  // inlined
}

void CHUDRadioFlash::AttachToSoldierBackpack(CSoldier *pSoldier) {}

void CHUDRadioFlash::Activate(float onTime, float offTime, float duration) {
    _OnTime = onTime;  // inlined
    _OffTime = offTime;
    _FlashCDTimer = onTime;
    _DurationCDTimer = duration;
    _bOn = true;
}

void CHUDRadioFlash::Deactivate() {
    _bOn = false;  // inlined
    _DurationCDTimer = 0.0f;
}

float CHUDRadioFlash::GetDuration() {
    return _DurationCDTimer;  // inlined
}

CHUDRadioFlash::CHUDRadioFlash()
    : _pParent(nullptr), _OnTime(0.0f), _OffTime(0.0f), _bOn(false), _FlashCDTimer(0.0f), _DurationCDTimer(0.0f) {}

}  // namespace fswth
