#include "fswth/script/behaviors/scriptbehaviors/CLoseToAttacker.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CLoseToAttacker> g_CLoseToAttacker("[CLoseToAttackerDescriptor]");
[[maybe_unused]] static CRC crcOnAddAttacker = RegisterScriptAction<CLoseToAttacker>(&CLoseToAttacker::OnAddAttacker, CRC("CLoseToAttacker::OnAddAttacker"));
[[maybe_unused]] static CRC crcOnRemoveAttacker = RegisterScriptAction<CLoseToAttacker>(&CLoseToAttacker::OnRemoveAttacker, CRC("CLoseToAttacker::OnRemoveAttacker"));

CLoseToAttacker::CLoseToAttacker() {
    _attacker._bUseCinematic = false;
    _attacker._cCinematic = CRC();
    _attacker._cText = CRC();
    _attacker._fDelay = 0.0f;
}

void CLoseToAttacker::OnActivate(bool) {
    if (IsWildcard(_attacker._cName))
        if (const CCore *pCore = FindWildcard(_attacker._cName))
            _attacker._cName = pCore->_cCoreName;
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnAddAttacker, _tActivate, 0.0f);
}

bool CLoseToAttacker::OnAddAttacker() {
    CDefaultScript::Get().AddAttacker(_attacker);
    CreateScriptAction(this, crcOnRemoveAttacker, !_tActivate, _attacker._fDelay);
    return false;
}

bool CLoseToAttacker::OnRemoveAttacker() {
    CDefaultScript::Get().RemoveAttacker(_attacker._cName);
    return false;
}

void CLoseToAttacker::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("Attacker", sToken))
        _attacker._cName = GetCRC(buf);
    else if (!str::CompareNoCase("UseCinematic", sToken))
        _attacker._bUseCinematic = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Cinematic", sToken))
        _attacker._cCinematic = GetCRC(buf);
    else if (!str::CompareNoCase("Text", sToken))
        _attacker._cText = GetCRC(buf);
    else if (!str::CompareNoCase("delay", sToken))
        _attacker._fDelay = GetFloat(buf);
}

CScriptAction *CLoseToAttacker::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
