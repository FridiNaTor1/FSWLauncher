#include "fswth/script/triggers/CCameraDirectionTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCameraDirectionTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CCameraDirectionTrigger::CreateInstance, "CCameraDirectionTrigger");

CTrigger CCameraDirectionTrigger::CreateTrigger(ZeroVector3 &TargetPos, float threshhold) {
    return CTrigger(new CCameraDirectionTrigger(TargetPos, threshhold));
}

CCameraDirectionTrigger::CCameraDirectionTrigger(ZeroVector3 &TargetPos, float threshhold)
    : CTriggerExpression(true), _TargetPos(TargetPos), _DotThreshHold(threshhold) {}

void CCameraDirectionTrigger::Clear() {
    _DotThreshHold = 0.0f;
}

bool CCameraDirectionTrigger::Update(float fDelta) {
    return player_view::Any([&](const player_view::View &view) {
        ZeroVector3 front = view.cameraFront;
        ZeroVector3 toTarget(_TargetPos.x - view.cameraPos.x, _TargetPos.y - view.cameraPos.y,
                _TargetPos.z - view.cameraPos.z);
        toTarget.Normalize();
        front.Normalize();
        return !(toTarget.Dot(front) < _DotThreshHold);
    }, player_view::CAMERA);
}

void CCameraDirectionTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE:
        pStream->WriteVector3(_TargetPos);
        pStream->WriteF32(_DotThreshHold);
        break;
    case LSP_LOAD:
        _TargetPos = pStream->ReadVector3();
        _DotThreshHold = pStream->ReadF32();
        break;
    default: break;
    }
}

CCameraDirectionTrigger::CCameraDirectionTrigger()
    : CTriggerExpression(true), _TargetPos(), _DotThreshHold() {}  // inlined

CExpression *CCameraDirectionTrigger::CreateInstance(CBitStream *pStream) {
    return new CCameraDirectionTrigger();
}

CRC CCameraDirectionTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCameraDirectionTrigger::GetDebugName() const {
    return "CCameraDirectionTrigger";
}

}  // namespace fswth
