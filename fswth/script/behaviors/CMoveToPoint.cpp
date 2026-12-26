#include "fswth/script/behaviors/CMoveToPoint.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CMoveToPoint> g_CMoveToPoint("[CMoveToPointDescriptor]");
[[maybe_unused]] static CRC crcOnMove = RegisterScriptAction<CMoveToPoint>(&CMoveToPoint::OnMove,
        CRC("CMoveToPoint::OnMove"));
[[maybe_unused]] static CRC crcOnAnimate = RegisterScriptAction<CMoveToPoint>(&CMoveToPoint::OnAnimate,
        CRC("CMoveToPoint::OnAnimate"));
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CMoveToPoint>(&CMoveToPoint::OnChange,
        CRC("CMoveToPoint::OnChange"));
[[maybe_unused]] static CRC crcOnDeactivate = RegisterScriptAction<CMoveToPoint>(&CMoveToPoint::OnDeactivate,
        CRC("CMoveToPoint::OnDeactivate"));
[[maybe_unused]] static CRC crcOnPrefixAnimation = RegisterScriptAction<CMoveToPoint>(&CMoveToPoint::OnPrefixAnimation, CRC("CMoveToPoint::OnPrefixAnimation"));

CMoveToPoint::CMoveToPoint() {
    _NewScript = ScriptID();
    _cPointName = CRC();
    _cNewScript = CRC();
    std::strcpy(_sAnimation, "none");
    _pPoint = nullptr;
    _bStayActiveOnDestination = false;
    std::strcpy(_sPrefixAnimation, "none");
}

bool CMoveToPoint::Setup() {
    _pPoint = CScriptManager::Get().GetLocator(_cPointName);
    if (!_pPoint)
        return false;
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cNewScript))
        _NewScript = pScript->_ID;
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CMoveToPoint::OnActivate(bool bActivated) {
    CNPCBehavior::OnActivate(bActivated);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    const bool bPrefix = std::strcmp(_sPrefixAnimation, "none") != 0;
    CreateScriptAction(this, bPrefix ? crcOnPrefixAnimation : crcOnMove, !tBusy, 0.0f);
}

bool CMoveToPoint::OnMove() {
    if (_pPoint)
        _pCore->GetHumanScript()->MoveAndPath(_pPoint, -1.0f, MOVE_RUN, IDLE_STD, false);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, crcOnAnimate, !tBusy, 0.0f);
    return false;
}

bool CMoveToPoint::OnPrefixAnimation() {
    if (str::CompareNoCase(_sPrefixAnimation, "none"))
        _pCore->GetHumanScript()->PlayAnimation(_sPrefixAnimation, IDLE_NONE, nullptr, true);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, crcOnMove, !tBusy, 0.0f);
    return false;
}

bool CMoveToPoint::OnAnimate() {
    if (str::CompareNoCase(_sAnimation, "none"))
        _pCore->GetHumanScript()->PlayAnimation(_sAnimation, IDLE_NONE, nullptr, true);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, _bStayActiveOnDestination ? crcOnChange : crcOnDeactivate, !tBusy, 0.0f);
    return false;
}

bool CMoveToPoint::OnDeactivate() {
    return false;
}

bool CMoveToPoint::OnChange() {
    ChangeBehavior(_NewScript);
    return false;
}

void CMoveToPoint::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("PointName", sToken))
        _cPointName = GetCRC(buf);
    else if (!str::CompareNoCase("StayActiveOnDestination", sToken))
        _bStayActiveOnDestination = GetInt(buf) == 1;
    if (!str::CompareNoCase("PrefixAnimation", sToken))
        std::snprintf(_sPrefixAnimation, sizeof(_sPrefixAnimation), "%s", GetString(buf));
    if (!str::CompareNoCase("Animation", sToken))
        std::snprintf(_sAnimation, sizeof(_sAnimation), "%s", GetString(buf));
    if (!str::CompareNoCase("Script", sToken))
        _cNewScript = GetCRC(buf);
}

CScriptAction *CMoveToPoint::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
