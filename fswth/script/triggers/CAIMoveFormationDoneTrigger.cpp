#include "fswth/script/triggers/CAIMoveFormationDoneTrigger.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CAIMoveFormationDoneTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CAIMoveFormationDoneTrigger::CreateInstance, "CAIMoveFormationDoneTrigger");

CTrigger CAIMoveFormationDoneTrigger::CreateTrigger(CRC FireTeam, ZeroVector3 &pos, float DistThreshHold) {
    return CTrigger(new CAIMoveFormationDoneTrigger(FireTeam, pos, DistThreshHold));
}

CAIMoveFormationDoneTrigger::CAIMoveFormationDoneTrigger(CRC FireTeam, ZeroVector3 &pos,
        float DistThreshHold) : CAIMoveFormationDoneTrigger() {
    _crcFireTeam = FireTeam;
    _Target = pos;
    _DistThreshHold = DistThreshHold;
    _idTL = CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_TEAMLEADER, _crcFireTeam);
    _idAR = CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_AUTORIFLEMAN, _crcFireTeam);
    _idG = CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_GRENADIER, _crcFireTeam);
    _idR = CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_RIFLEMAN, _crcFireTeam);

    ZeroVector3 circlePositions[5];
    int count = 4;
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(_crcFireTeam, false);
    CAIManager::Get()._LiveFormation.Extract(pTeam->FindHandle(), _Target, circlePositions, count);
    _vRExpectedPos = circlePositions[0];
    _vGExpectedPos = circlePositions[1];
    _vARExpectedPos = circlePositions[2];
    _vTLExpectedPos = circlePositions[3];
}

void CAIMoveFormationDoneTrigger::Clear() {
    _bGotMessage = false;
    _crcFireTeam = CRC();
    _Target = ZeroVector3(0.0f, 0.0f, 0.0f);
    _DistThreshHold = 0.0f;
    ClearMessage(nullptr);
}

void CAIMoveFormationDoneTrigger::HandleMessage(MAIMoveActionDone &msg) {
    if (_crcFireTeam.GetCRC() &&
            _crcFireTeam != CAIManager::Get()._teamHandleManager.FindAITeam(msg._hAITeam)->_Label)
        return;
    _RecvMessage = msg;
    _bGotMessage = true;
}

void CAIMoveFormationDoneTrigger::ClearMessage(MActionsKilled *msg) {
    if (!msg || _crcFireTeam == msg->_pAIActor->_Label)
        _bGotMessage = false;
}

bool CAIMoveFormationDoneTrigger::Update(float fDelta) {
    // Compares the squared distance with the distance itself, as the original does
    return DistanceSq2D(CHumanScript::GetPosition(_idTL), _vTLExpectedPos) <= _DistThreshHold &&
           DistanceSq2D(CHumanScript::GetPosition(_idAR), _vARExpectedPos) <= _DistThreshHold &&
           DistanceSq2D(CHumanScript::GetPosition(_idG), _vGExpectedPos) <= _DistThreshHold &&
           DistanceSq2D(CHumanScript::GetPosition(_idR), _vRExpectedPos) <= _DistThreshHold;
}

void CAIMoveFormationDoneTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    EntityID *ids[] = {&_idTL, &_idAR, &_idR, &_idG};
    ZeroVector3 *positions[] = {&_vTLExpectedPos, &_vARExpectedPos, &_vRExpectedPos, &_vGExpectedPos};
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bGotMessage);
        pStream->WriteCRC(_crcFireTeam);
        pStream->WriteVector3(_Target);
        pStream->WriteF32(_DistThreshHold);
        for (const EntityID *pID : ids) {
            const CEntityScript *pScript = CEntityScript::FindEntityScriptByID(*pID);
            pStream->WriteCRC(pScript ? pScript->id : CRC());
        }
        for (const ZeroVector3 *pPos : positions)
            pStream->WriteVector3(*pPos);
    } else if (pass == LSP_LOAD) {
        _bGotMessage = pStream->ReadBit();
        _crcFireTeam = pStream->ReadCRC();
        _Target = pStream->ReadVector3();
        _DistThreshHold = pStream->ReadF32();
        for (EntityID *pID : ids)
            *pID = CEntityScript::FindEntityIDByCRC(pStream->ReadCRC());
        for (ZeroVector3 *pPos : positions)
            *pPos = pStream->ReadVector3();
    }
}

CAIMoveFormationDoneTrigger::CAIMoveFormationDoneTrigger()
    : CMsgExpression(true), _bGotMessage(), _RecvMessage(), _DistThreshHold() {}

CExpression *CAIMoveFormationDoneTrigger::CreateInstance(CBitStream *pStream) {
    return new CAIMoveFormationDoneTrigger();
}

CRC CAIMoveFormationDoneTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CAIMoveFormationDoneTrigger::GetDebugName() const {
    return "CAIMoveFormationDoneTrigger";
}

}  // namespace fswth
