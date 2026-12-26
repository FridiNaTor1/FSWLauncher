#include "fswth/script/triggers/CSoldierDamageTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CSoldierDamageTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CSoldierDamageTrigger::CreateInstance, "CSoldierDamageTrigger");

CTrigger CSoldierDamageTrigger::CreateTrigger(unsigned int fireTeam) {
    return CTrigger(new CSoldierDamageTrigger(fireTeam));
}

CSoldierDamageTrigger::CSoldierDamageTrigger(unsigned int fireTeam)
    : CMsgExpression(true), _bGotMessage(), _RecvMessage(), _fireTeam(fireTeam) {}

void CSoldierDamageTrigger::Clear() {
    _bGotMessage = false;
    _fireTeam = 0;
    ClearMessage(nullptr);
}

void CSoldierDamageTrigger::ClearMessage(MActionsKilled *msg) {
    _bGotMessage = false;
}

void CSoldierDamageTrigger::HandleMessage(MAISoldierInjured &msg) {
    if (_fireTeam != static_cast<unsigned int>(msg.Side))
        return;
    _RecvMessage = msg;
    _bGotMessage = true;
}

bool CSoldierDamageTrigger::Update(float fDelta) {
    return _bGotMessage;
}

void CSoldierDamageTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bGotMessage);
        pStream->WriteI32(_fireTeam);
    } else if (pass == LSP_LOAD) {
        _bGotMessage = pStream->ReadBit();
        _fireTeam = pStream->ReadI32();
    }
}

CSoldierDamageTrigger::CSoldierDamageTrigger() : CMsgExpression(true), _bGotMessage(), _RecvMessage(), _fireTeam() {}

CExpression *CSoldierDamageTrigger::CreateInstance(CBitStream *pStream) {
    return new CSoldierDamageTrigger();
}

CRC CSoldierDamageTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CSoldierDamageTrigger::GetDebugName() const {
    return "CSoldierDamageTrigger";
}

}  // namespace fswth
