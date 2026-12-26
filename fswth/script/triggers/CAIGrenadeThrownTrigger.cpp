#include "fswth/script/triggers/CAIGrenadeThrownTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CAIGrenadeThrownTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CAIGrenadeThrownTrigger::CreateInstance, "CAIGrenadeThrownTrigger");

CTrigger CAIGrenadeThrownTrigger::CreateTrigger(CProjectile::TYPE grenadeType, ZeroVector3 *dir, float DotThreshHold) {
    return CTrigger(new CAIGrenadeThrownTrigger(grenadeType, dir, DotThreshHold));
}

CAIGrenadeThrownTrigger::CAIGrenadeThrownTrigger(CProjectile::TYPE grenadeType, ZeroVector3 *dir,
        float DotThreshHold) : CAIGrenadeThrownTrigger() {
    _GrenadeType = grenadeType;
    if (dir)
        _Direction = *dir;
    _DotThreshHold = DotThreshHold;
}

void CAIGrenadeThrownTrigger::Clear() {
    _bGotMessage = false;
    _Direction = ZeroVector3(0.0f, 0.0f, 1.0f);
    _DotThreshHold = -1.0f;
    ClearMessage(nullptr);
}

void CAIGrenadeThrownTrigger::HandleMessage(MAIGrenadeThrown &msg) {
    _RecvMessage = msg;
    _bGotMessage = true;
}

void CAIGrenadeThrownTrigger::ClearMessage(MActionsKilled *msg) {
    _bGotMessage = false;
}

bool CAIGrenadeThrownTrigger::Update(float fDelta) {
    if (!_bGotMessage || _GrenadeType != _RecvMessage.grenadeType)
        return false;
    return _DotThreshHold == -1.0f || _RecvMessage.InitialV.Dot(_Direction) >= _DotThreshHold;
}

void CAIGrenadeThrownTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bGotMessage);
        if (_bGotMessage) {
            pStream->WriteI8(_RecvMessage.grenadeType);
            pStream->WriteVector3(_RecvMessage.InitialV);
        }
        pStream->WriteVector3(_Direction);
        pStream->WriteI8(_GrenadeType);
        pStream->WriteF32(_DotThreshHold);
    } else if (pass == LSP_LOAD) {
        _bGotMessage = pStream->ReadBit();
        if (_bGotMessage) {
            _RecvMessage.grenadeType = static_cast<CProjectile::TYPE>(pStream->ReadI8());
            _RecvMessage.InitialV = pStream->ReadVector3();
        }
        _Direction = pStream->ReadVector3();
        _GrenadeType = static_cast<CProjectile::TYPE>(pStream->ReadI8());
        _DotThreshHold = pStream->ReadF32();
    }
}

CAIGrenadeThrownTrigger::CAIGrenadeThrownTrigger()
    : CMsgExpression(true), _bGotMessage(), _RecvMessage(), _GrenadeType(), _Direction(0.0f, 0.0f, 1.0f),
      _DotThreshHold(-1.0f) {}

CExpression *CAIGrenadeThrownTrigger::CreateInstance(CBitStream *pStream) {
    return new CAIGrenadeThrownTrigger();
}

CRC CAIGrenadeThrownTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CAIGrenadeThrownTrigger::GetDebugName() const {
    return "CAIGrenadeThrownTrigger";
}

}  // namespace fswth
