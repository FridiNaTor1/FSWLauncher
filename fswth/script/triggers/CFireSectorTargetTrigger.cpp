#include "fswth/script/triggers/CFireSectorTargetTrigger.h"

#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CFireSectorTargetTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CFireSectorTargetTrigger::CreateInstance, "CFireSectorTargetTrigger");

CTrigger CFireSectorTargetTrigger::CreateTrigger(ZeroVector3 &TargetPos, float threshhold) {
    return CTrigger(new CFireSectorTargetTrigger(TargetPos, threshhold));
}

CFireSectorTargetTrigger::CFireSectorTargetTrigger(ZeroVector3 &TargetPos, float threshhold)
    : CTriggerExpression(true), _TargetPos(TargetPos), _DotThreshHold(threshhold) {}

void CFireSectorTargetTrigger::Clear() {
    _DotThreshHold = 0.0f;
}

bool CFireSectorTargetTrigger::Update(float fDelta) {
    return player_view::Any([&](const player_view::View &view) {
        const ZeroVector3 aim = view.aimFrom + view.aim * s_TargetDist;
        ZeroVector3 toTarget = _TargetPos - view.cameraPos, toAim = aim - view.cameraPos;
        toTarget.Normalize();
        toAim.Normalize();
        return !(toTarget.Dot(toAim) < _DotThreshHold);
    }, player_view::AIM | player_view::CAMERA);
}

void CFireSectorTargetTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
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

CFireSectorTargetTrigger::CFireSectorTargetTrigger()
    : CTriggerExpression(true), _TargetPos(), _DotThreshHold() {}  // inlined

CExpression *CFireSectorTargetTrigger::CreateInstance(CBitStream *pStream) {
    return new CFireSectorTargetTrigger();
}

CRC CFireSectorTargetTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CFireSectorTargetTrigger::GetDebugName() const {
    return "CFireSectorTargetTrigger";
}

}  // namespace fswth
