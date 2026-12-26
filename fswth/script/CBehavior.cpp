#include "fswth/script/CBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/trace.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CRC crcOnActivateCallback = RegisterScriptAction<CBehavior>(&CBehavior::OnActivateCallback,
        CRC("CBehavior::OnActivateCallback"));
[[maybe_unused]] static CRC crcOnDoneWaiting = RegisterScriptAction<CBehavior>(&CBehavior::OnDoneWaiting,
        CRC("CBehavior::OnDoneWaiting"));
[[maybe_unused]] static CRC crcOnReactivate = RegisterScriptAction<CBehavior>(&CBehavior::OnReactivate,
        CRC("CBehavior::OnReactivate"));

CBehavior::CBehavior()
    : _bActivated(false), _bUseTrigger(false), _fActivateDelay(0.0f), _bEasy(true), _bHard(true), _bCheat(false),
      _bReactivate(false), _fReactivateTime(0.0f), _bDeactivate(false) {}

CBehavior::~CBehavior() {

}

bool CBehavior::Setup() {
    return true;
}

bool CBehavior::OnActivateCallback() {
    trace::Call("CBehavior::OnActivateCallback", "this->id", id);
    OnActivate(true);
    return false;
}

void CBehavior::OnPreActivate(bool bActivated) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return;
    if (!bActivated)
        return;
    const CTrigger tCondition = _bUseTrigger ? SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr)
                                             : CManualTrigger::GetTrueTrigger();
    CreateScriptAction(this, crcOnActivateCallback, tCondition, _fActivateDelay);
}

void CBehavior::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
}

void CBehavior::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bActivated);
    } else if (pass == LSP_LOAD) {
        _bActivated = pStream->ReadBit();
        if (_bActivated)
            Setup();
    }
}

bool CBehavior::Finished() {
    if (!_bReactivate || !_bUseTrigger || !_lTriggerList.GetCount())
        return true;
    if (_fReactivateTime == 0.0f) {
        OnDoneWaiting();
        return true;
    }
    CTrigger tCondition = CTimerTrigger::CreateTrigger(_fReactivateTime, false, true, false);
    CreateScriptAction(this, crcOnDoneWaiting, !tCondition, 0.0f);
    return true;
}

bool CBehavior::OnDoneWaiting() {
    CTrigger tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnReactivate, !tCondition, 0.0f);
    return false;
}

bool CBehavior::OnReactivate() {
    if (_bDeactivate)
        OnActivate(false);
    const CTrigger tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnActivateCallback, tCondition, _fActivateDelay);
    return false;
}

void CBehavior::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("UseTrigger", sToken))
        _bUseTrigger = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken) || !str::CompareNoCase("TriggerList", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("ActivateDelay", sToken))
        _fActivateDelay = GetFloat(buf);
    else if (!str::CompareNoCase("Easy", sToken))
        _bEasy = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Hard", sToken))
        _bHard = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Cheat", sToken))
        _bCheat = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Reactivate", sToken))
        _bReactivate = GetInt(buf) != 0;
    else if (!str::CompareNoCase("ReactivateTime", sToken))
        _fReactivateTime = GetFloat(buf);
}

CScriptAction *CBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CBehavior *CBehavior::GetBehavior() {
    return this;
}

const char *CBehavior::GetDebugName() const {
    return "CBehavior";
}

}  // namespace fswth
