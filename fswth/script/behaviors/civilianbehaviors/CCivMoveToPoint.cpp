#include "fswth/script/behaviors/civilianbehaviors/CCivMoveToPoint.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCivMoveToPoint> g_CCivMoveToPoint("[CCivPathDescriptor]");
[[maybe_unused]] static CRC crcOnMove = RegisterScriptAction<CCivMoveToPoint>(&CCivMoveToPoint::OnMove,
        CRC("CCivMoveToPoint::OnMove"));
[[maybe_unused]] static CRC crcOnAnimate = RegisterScriptAction<CCivMoveToPoint>(&CCivMoveToPoint::OnAnimate,
        CRC("CCivMoveToPoint::OnAnimate"));
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CCivMoveToPoint>(&CCivMoveToPoint::OnChange,
        CRC("CCivMoveToPoint::OnChange"));
[[maybe_unused]] static CRC crcOnDeactivate = RegisterScriptAction<CCivMoveToPoint>(&CCivMoveToPoint::OnDeactivate,
        CRC("CCivMoveToPoint::OnDeactivate"));
[[maybe_unused]] static CRC crcOnPrefixAnimation = RegisterScriptAction<CCivMoveToPoint>(&CCivMoveToPoint::OnPrefixAnimation, CRC("CCivMoveToPoint::OnPrefixAnimation"));

CCivMoveToPoint::CCivMoveToPoint() {
    _MovePosture = MOVE_WLK;
    strcpy(_sAnimation, "none");
    _pPoint = nullptr;
    _pPath = nullptr;
    _bStayActiveOnDestination = false;
    strcpy(_sPrefixAnimation, "none");
    _State = STATE_NONE;
}

bool CCivMoveToPoint::Setup() {
    CCivBehavior::Setup();
    _pPoint = CScriptManager::Get().GetLocator(_cPointName);
    if (!_pPoint) {
        _pPath = CScriptManager::Get().GetPath(_cPointName);
        if (!_pPath)
            return false;
    }
    if (CScript *pScript = CScriptManager::Get().GetScript(_cNewScript))
        _NewScript = pScript->GetMe();
    return true;
}

void CCivMoveToPoint::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    Start();
    CCivilianCore *pCore = GetEntity(0);
    if (pCore && pCore->_coreState == CCore::CSTATE_INACTIVE && pCore->_iNumberOfDeaths < 1)
        CSpawnManager::Get().SpawnCore(pCore);
}

bool CCivMoveToPoint::OnPrefixAnimation() {
    CTrigger tLast(CScriptManager::Get()._pLastExpression);
    if (str::CompareNoCase(_sPrefixAnimation, "none"))
        GetHumanScript(0)->PlayAnimation(_sPrefixAnimation, IDLE_NONE, nullptr, true);
    CreateScriptAction(this, crcOnMove, tLast, 0.0f);
    _State = STATE_PREMOVE;
    return false;
}

bool CCivMoveToPoint::OnMove() {
    if (_pPoint)
        GetHumanScript(0)->MoveAndPath(_pPoint, -1.0f, _MovePosture, IDLE_STD, false);
    else if (_pPath)
        GetHumanScript(0)->MoveAndPath(_pPath, -1.0f, _MovePosture, IDLE_STD, false, 0);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(GetEntity(0), true);
    CreateScriptAction(this, crcOnAnimate, !tBusy, 0.0f);
    _State = STATE_MOVE;
    return false;
}

bool CCivMoveToPoint::OnAnimate() {
    CTrigger tLast(CScriptManager::Get()._pLastExpression);
    if (str::CompareNoCase(_sAnimation, "none"))
        GetHumanScript(0)->PlayAnimation(_sAnimation, IDLE_NONE, nullptr, true);
    CreateScriptAction(this, _bStayActiveOnDestination ? crcOnChange : crcOnDeactivate, tLast, 0.0f);
    _State = STATE_POSTMOVE;
    return false;
}

bool CCivMoveToPoint::OnDeactivate() {
    CHumanScript *pScript = GetHumanScript(0);
    if (pScript && !pScript->_pActor->IsOut())
        CSpawnManager::Get().DespawnCore(pScript->GetCore());
    if (_cSetTrigger != CRC() && _cSetTrigger != CRC("<None>"))
        CManualTrigger::SetManualTrigger(_cSetTrigger, true, CRC());
    _State = STATE_NONE;
    return false;
}

bool CCivMoveToPoint::OnChange() {
    CCivilianScript *pScript = GetCivilianScript(0);
    if (pScript && pScript->_StateData.u._pCivBehavior == this)
        CCivBehavior::Finished(_NewScript);
    if (_cSetTrigger != CRC() && _cSetTrigger != CRC("<None>"))
        CManualTrigger::SetManualTrigger(_cSetTrigger, true, CRC());
    _State = STATE_NONE;
    return false;
}

void CCivMoveToPoint::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteI8(static_cast<unsigned char>(_State));
    else if (pass == LSP_LOAD)
        _State = static_cast<State>(pStream->ReadI8());
}

void CCivMoveToPoint::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("PointName", sToken)) {
        _cPointName = CRC(GetString(buf));
    } else if (!str::CompareNoCase("Speed", sToken)) {
        const char *s = GetString(buf);
        if (!str::CompareNoCase("Run", s))
            _MovePosture = MOVE_RUN;
        else
            _MovePosture = str::CompareNoCase("Cover", s) ? MOVE_WLK : CIV_MOVE_COVER;
    } else if (!str::CompareNoCase("StayActiveOnDestination", sToken)) {
        _bStayActiveOnDestination = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("PrefixAnimation", sToken)) {
        snprintf(_sPrefixAnimation, sizeof(_sPrefixAnimation), "%s", GetString(buf));
    } else if (!str::CompareNoCase("Animation", sToken)) {
        snprintf(_sAnimation, sizeof(_sAnimation), "%s", GetString(buf));
    } else if (!str::CompareNoCase("Script", sToken)) {
        _cNewScript = GetCRC(buf);
    } else if (!str::CompareNoCase("SetTrigger", sToken)) {
        _cSetTrigger = GetCRC(buf);
    }
}

void CCivMoveToPoint::AttachCivilian(CCore *pCore) {
    CHumanScript *pScript = GetHumanScript(0);
    switch (_State) {
    case STATE_NONE: {
        CTrigger tBusy = CBusyTrigger::CreateTrigger(pScript->GetCore(), true);
        CreateScriptAction(this, std::strcmp(_sPrefixAnimation, "none") ? crcOnPrefixAnimation : crcOnMove,
                !tBusy, 0.0f);
        _State = STATE_INIT;
        break;
    }
    case STATE_INIT:
    case STATE_PREMOVE:
    case STATE_MOVE:
        OnMove();
        break;
    case STATE_POSTMOVE: {
        CTrigger tBusy = CBusyTrigger::CreateTrigger(pScript->GetCore(), true);
        CreateScriptAction(this, _bStayActiveOnDestination ? crcOnChange : crcOnDeactivate, !tBusy, 0.0f);
        break;
    }
    default:
        break;
    }
}

void CCivMoveToPoint::DetachCivilian(CCore *pCore) {
    KillAllScriptActions(this);
}

CScriptAction *CCivMoveToPoint::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
