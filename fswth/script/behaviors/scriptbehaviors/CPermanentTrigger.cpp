#include "fswth/script/behaviors/scriptbehaviors/CPermanentTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CPermanentTrigger> g_CPermanentTrigger("[CPermanentTriggerDescriptor]");
CRC crcOnTrigger = RegisterScriptAction<CPermanentTrigger>(&CPermanentTrigger::OnTrigger,
        CRC("CPermanentTrigger::OnTrigger"));
CRC crcOnUnTrigger = RegisterScriptAction<CPermanentTrigger>(&CPermanentTrigger::OnUnTrigger,
        CRC("CPermanentTrigger::OnUnTrigger"));
CRC crcOnSetTrigger = RegisterScriptAction<CPermanentTrigger>(&CPermanentTrigger::OnSetTrigger,
        CRC("CPermanentTrigger::OnSetTrigger"));

CPermanentTrigger::CPermanentTrigger() {
    _bUseTriggerList = false;
    _crcTriggerName = CRC();
    _bSet = false;
    _bUpdate = false;
    _bEasy = false;
    _bHard = false;
    _bCheat = false;
    _bToggle = false;
    _fTimeDelay = 0.0f;
}

void CPermanentTrigger::OnActivate(bool active) {
    KillAllScriptActions(this);
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return;
    if (_bUseTriggerList)
        _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    else
        _tActivate = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnTrigger, _tActivate, 0.0f);
    if (_bUpdate)
        CreateScriptAction(this, crcOnUnTrigger, !_tActivate, 0.0f);
}

bool CPermanentTrigger::OnTrigger() {
    KillAllScriptActions(this);
    if (_fTimeDelay > 0.0f)
        CreateScriptAction(this, crcOnSetTrigger, _tActivate, _fTimeDelay);
    else
        OnSetTrigger();
    return false;
}

bool CPermanentTrigger::OnSetTrigger() {
    KillAllScriptActions(this);
    if (_bToggle) {
        CManualTrigger::GetManualTrigger(_crcTriggerName, _bSet);
        _bSet = !_bSet;
    }
    CManualTrigger::SetManualTrigger(_crcTriggerName, _bSet, CRC());
    if (_bUpdate)
        CreateScriptAction(this, crcOnUnTrigger, !_tActivate, 0.0f);
    return false;
}

bool CPermanentTrigger::OnUnTrigger() {
    KillAllScriptActions(this);
    if (!_bToggle)
        CManualTrigger::SetManualTrigger(_crcTriggerName, !_bSet, CRC());
    CreateScriptAction(this, crcOnTrigger, _tActivate, 0.0f);
    return false;
}

void CPermanentTrigger::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("UseTriggerList", sToken))
        _bUseTriggerList = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("ManualTrigger", sToken))
        _crcTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("Set", sToken))
        _bSet = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Update", sToken))
        _bUpdate = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Easy", sToken))
        _bEasy = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Hard", sToken))
        _bHard = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Cheat", sToken))
        _bCheat = GetInt(buf) != 0;
    else if (!str::CompareNoCase("TimeDelay", sToken))
        _fTimeDelay = GetFloat(buf);
    else if (!str::CompareNoCase("Toggle", sToken))
        _bToggle = GetInt(buf) != 0;
}

CScriptAction *CPermanentTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
