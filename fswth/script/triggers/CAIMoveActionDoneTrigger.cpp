#include "fswth/script/triggers/CAIMoveActionDoneTrigger.h"

#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CAIMoveActionDoneTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CAIMoveActionDoneTrigger::CreateInstance, "CAIMoveActionDoneTrigger");

CTrigger CAIMoveActionDoneTrigger::CreateTrigger(CRC FireTeam, ZeroVector3 &pos, ZeroVector3 &dir, float DistThreshHold,
        float DotThreshHold, CAIFormationManager::TFormationType formation) {
    return CTrigger(new CAIMoveActionDoneTrigger(FireTeam, pos, dir, DistThreshHold, DotThreshHold, formation, false));
}

CTrigger CAIMoveActionDoneTrigger::CreateTrigger(CRC FireTeam, CRC crcLocator, float DistThreshHold,
        float DotThreshHold,
        CAIFormationManager::TFormationType formation) {
    return CreateTrigger(FireTeam, CScriptManager::Get().GetLocator(crcLocator), DistThreshHold, DotThreshHold,
            formation);
}

CTrigger CAIMoveActionDoneTrigger::CreateTrigger(CRC FireTeam, CLocator *pLocator, float DistThreshHold,
        float DotThreshHold,
        CAIFormationManager::TFormationType formation) {
    ZeroVector3 pos, dir;
    if (pLocator) {
        pos = pLocator->_position;
        dir = pLocator->_direction;
    }
    return CTrigger(new CAIMoveActionDoneTrigger(FireTeam, pos, dir, DistThreshHold, DotThreshHold, formation, false));
}

CTrigger CAIMoveActionDoneTrigger::CreateTrigger(CRC FireTeam, CAIFormationManager::TFormationType formation) {
    ZeroVector3 pos, dir;
    return CTrigger(new CAIMoveActionDoneTrigger(FireTeam, pos, dir, -1.0f, -1.0f, formation, true));
}

CAIMoveActionDoneTrigger::CAIMoveActionDoneTrigger(CRC FireTeam, ZeroVector3 &pos, ZeroVector3 &dir,
        float DistThreshHold,
        float DotThreshHold, CAIFormationManager::TFormationType FormationType, bool formationOnly)
    : CMsgExpression(true), _bGotMessage(), _RecvMessage(), _crcFireTeam(FireTeam), _Target(pos),
      _FormationType(FormationType),
          _FinalDir(dir),
      _DotThreshHold(DotThreshHold), _DistThreshHold(DistThreshHold), _bFormationOnly(formationOnly) {
    _FinalDir.Normalize();
}

void CAIMoveActionDoneTrigger::Clear() {
    _bGotMessage = false;
    _crcFireTeam = CRC();
    _Target = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FinalDir = ZeroVector3(0.0f, 0.0f, 1.0f);
    _DotThreshHold = 0.0f;
    _DistThreshHold = 0.0f;
    ClearMessage(nullptr);
}

void CAIMoveActionDoneTrigger::HandleMessage(MAIMoveActionDone &msg) {
    if (_crcFireTeam.GetCRC() &&
            _crcFireTeam != CAIManager::Get()._teamHandleManager.FindAITeam(msg._hAITeam)->_Label)
        return;
    _RecvMessage = msg;
    _bGotMessage = true;
}

void CAIMoveActionDoneTrigger::ClearMessage(MActionsKilled *msg) {
    if (!msg || _crcFireTeam == msg->_pAIActor->_Label)
        _bGotMessage = false;
}

bool CAIMoveActionDoneTrigger::Update(float fDelta) {
    if (!_bGotMessage)
        return false;
    const bool sameFormation = _FormationType == _RecvMessage.FormationType;
    if (_bFormationOnly && _FormationType != CAIFormationManager::NONE && sameFormation)
        return true;
    if (_FormationType != CAIFormationManager::NONE && !sameFormation)
        return false;
    if (_DistThreshHold != -1.0f) {
        const float dz = _Target.z - _RecvMessage.Target.z, dx = _Target.x - _RecvMessage.Target.x;
        if (!(dz * dz + dx * dx <= _DistThreshHold * _DistThreshHold))
            return false;
    }
    return _DotThreshHold == -1.0f || _RecvMessage.FinalDir.Dot(_FinalDir) >= _DotThreshHold;
}

void CAIMoveActionDoneTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bGotMessage);
        if (_bGotMessage) {
            pStream->WriteVector3(_RecvMessage.Target);
            pStream->WriteI8(_RecvMessage.FormationType);
            pStream->WriteVector3(_RecvMessage.FinalDir);
        }
        pStream->WriteCRC(_crcFireTeam);
        pStream->WriteVector3(_Target);
        pStream->WriteI8(_FormationType);
        pStream->WriteVector3(_FinalDir);
        pStream->WriteF32(_DotThreshHold);
        pStream->WriteF32(_DistThreshHold);
        pStream->WriteBit(_bFormationOnly);
    } else if (pass == LSP_LOAD) {
        _bGotMessage = pStream->ReadBit();
        if (_bGotMessage) {
            _RecvMessage.Target = pStream->ReadVector3();
            _RecvMessage.FormationType = pStream->ReadI8();
            _RecvMessage.FinalDir = pStream->ReadVector3();
        }
        _crcFireTeam = pStream->ReadCRC();
        _Target = pStream->ReadVector3();
        _FormationType = static_cast<CAIFormationManager::TFormationType>(pStream->ReadI8());
        _FinalDir = pStream->ReadVector3();
        _DotThreshHold = pStream->ReadF32();
        _DistThreshHold = pStream->ReadF32();
        _bFormationOnly = pStream->ReadBit();
    }
}

CAIMoveActionDoneTrigger::CAIMoveActionDoneTrigger()
    : CMsgExpression(true), _bGotMessage(), _RecvMessage(), _FormationType(), _FinalDir(0.0f, 0.0f, 1.0f),
      _DotThreshHold(),
          _DistThreshHold(),
      _bFormationOnly() {}

CExpression *CAIMoveActionDoneTrigger::CreateInstance(CBitStream *pStream) {
    return new CAIMoveActionDoneTrigger();
}

CRC CAIMoveActionDoneTrigger::GetTypeID() const {
    return _crcTrigger;
}

void CAIMoveActionDoneTrigger::Reset() {
    ClearMessage(nullptr);
}

const char *CAIMoveActionDoneTrigger::GetDebugName() const {
    return "CAIMoveActionDoneTrigger";
}

}  // namespace fswth
