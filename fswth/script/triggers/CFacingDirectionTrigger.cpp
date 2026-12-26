#include "fswth/script/triggers/CFacingDirectionTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CFacingDirectionTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CFacingDirectionTrigger::CreateInstance, "CFacingDirectionTrigger");

CTrigger CFacingDirectionTrigger::CreateTrigger(CCore *pCore, ZeroVector3 &Direction, float threshhold) {
    return CTrigger(new CFacingDirectionTrigger(pCore, Direction, threshhold));
}

CFacingDirectionTrigger::CFacingDirectionTrigger(CCore *pCore, ZeroVector3 &Direction, float threshhold)
    : CTriggerExpression(true), _pCore(pCore), _Direction(Direction), _DotThreshHold(threshhold) {}

void CFacingDirectionTrigger::Clear() {
    _pCore = nullptr;
    _DotThreshHold = 0.0f;
}

bool CFacingDirectionTrigger::Update(float fDelta) {
    CAISoldier *pSoldier = _pCore ? _pCore->GetAISoldier() : nullptr;
    if (!pSoldier || pSoldier->IsOut() || !pSoldier->CAIActor::_bActive)
        return false;
    return _DotThreshHold == -1.0f || !(pSoldier->GetStopFacing().Dot(_Direction) < _DotThreshHold);
}

void CFacingDirectionTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE:
        pStream->WriteVector3(_Direction);
        pStream->WriteF32(_DotThreshHold);
        break;
    case LSP_LOAD:
        _Direction = pStream->ReadVector3();
        _DotThreshHold = pStream->ReadF32();
        break;
    default: break;
    }
}

CFacingDirectionTrigger::CFacingDirectionTrigger()
    : CTriggerExpression(true), _pCore(), _Direction(), _DotThreshHold() {}  // inlined

CExpression *CFacingDirectionTrigger::CreateInstance(CBitStream *pStream) {
    return new CFacingDirectionTrigger();
}

CRC CFacingDirectionTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CFacingDirectionTrigger::GetDebugName() const {
    return "CFacingDirectionTrigger";
}

}  // namespace fswth
