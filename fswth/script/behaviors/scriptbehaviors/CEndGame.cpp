#include "fswth/script/behaviors/scriptbehaviors/CEndGame.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CEndGame> g_CEndGame("[CLoseBehaviorDescriptor]");
[[maybe_unused]] static CRC crcOnSetLose = RegisterScriptAction<CEndGame>(&CEndGame::OnSetLose,
        CRC("CEndGame::OnSetLose"));
[[maybe_unused]] static CRC crcOnUnsetLose = RegisterScriptAction<CEndGame>(&CEndGame::OnUnsetLose,
        CRC("CEndGame::OnUnsetLose"));

CEndGame::CEndGame() {
    _bUseCinematicNEW = false;
    _cCinematicNEW = CRC();
    _cTextNEW = CRC();
    _bLoseImmediately = false;
    _bUseCinematicOLD = false;
    _fDelayNEW = 0.0f;
    _cCinematicOLD = CRC();
    _cTextOLD = CRC();
    _fDelayOLD = 0.0f;
}

void CEndGame::OnActivate(bool) {
    CDefaultScript::Get().GetEndGameInfo(_bUseCinematicOLD, _cCinematicOLD, _cTextOLD, _fDelayOLD);
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnSetLose, _tActivate, 0.0f);
}

bool CEndGame::OnSetLose() {
    CDefaultScript::Get().SetEndGameInfo(_bUseCinematicNEW, _cCinematicNEW, _cTextNEW, _fDelayNEW);
    if (_bLoseImmediately)
        CDefaultScript::Get().OnLose();
    CreateScriptAction(this, crcOnUnsetLose, !_tActivate, _fDelayNEW);
    return false;
}

bool CEndGame::OnUnsetLose() {
    CDefaultScript::Get().SetEndGameInfo(_bUseCinematicOLD, _cCinematicOLD, _cTextOLD, _fDelayOLD);
    return false;
}

void CEndGame::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("UseCinematic", sToken))
        _bUseCinematicNEW = GetInt(buf) != 0;
    else if (!str::CompareNoCase("PlayImmediately", sToken))
        _bLoseImmediately = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Cinematic", sToken))
        _cCinematicNEW = GetCRC(buf);
    else if (!str::CompareNoCase("Text", sToken))
        _cTextNEW = GetCRC(buf);
    else if (!str::CompareNoCase("delay", sToken))
        _fDelayNEW = GetFloat(buf);
}

CScriptAction *CEndGame::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
