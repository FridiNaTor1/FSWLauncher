#include "fswth/script/behaviors/CCreateMultiTrigger.h"

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/network/player_view.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateMultiTrigger> g_CCreateMultiTrigger("[CCreateMultiTriggerDescriptor]");
[[maybe_unused]] static CRC crcOnDetectStateTrue = RegisterScriptAction<CCreateMultiTrigger>(&CCreateMultiTrigger::OnDetectStateTrue, CRC("CCreateMultiTrigger::OnDetectStateTrue"));
[[maybe_unused]] static CRC crcOnDetectStateFalse = RegisterScriptAction<CCreateMultiTrigger>(&CCreateMultiTrigger::OnDetectStateFalse, CRC("CCreateMultiTrigger::OnDetectStateFalse"));

CCreateMultiTrigger::CCreateMultiTrigger() {
    _cManualTriggerName = CRC();
    _cHUDState = CRC();
    _fFalseStart = 0.0f;
    _fFalseMin = 0.0f;
    _fTrueMin = 0.0f;
    _fTrueStart = 0.0f;
    // Unset in the original
    _bNextState = false;
}

bool CCreateMultiTrigger::Setup() {
    return true;
}

void CCreateMultiTrigger::OnActivate(bool bActivated) {
    _tAlways = CManualTrigger::CreateTrigger(true, true, CRC());
    _bActivated = bActivated;
    if (!bActivated)
        return;
    Setup();
    CreateScriptAction(this, crcOnDetectStateTrue, CCondition(_tAlways), 0.0f);
    CreateScriptAction(this, crcOnDetectStateFalse, CCondition(_tAlways), 0.0f);
}

void CCreateMultiTrigger::SetManualTrigger(bool bValue) {
    CManualTrigger::SetManualTrigger(_cManualTriggerName, bValue, CRC());
}

bool CCreateMultiTrigger::OnDetectStateTrue() {
    const float fTime = ZeroTime::GetSimTime()._fCurrentTime;
    if (!DetectHUDState(true)) {
        _fTrueStart = fTime;
        return true;
    }
    if (!(fTime - _fTrueStart > _fTrueMin))
        return true;
    SetManualTrigger(true);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateFalse, CCondition(_tAlways), 0.0f);
    return false;
}

bool CCreateMultiTrigger::OnDetectStateFalse() {
    const float fTime = ZeroTime::GetSimTime()._fCurrentTime;
    if (!DetectHUDState(false)) {
        _fFalseStart = fTime;
        return true;
    }
    if (!(fTime - _fFalseStart > _fFalseMin))
        return true;
    SetManualTrigger(false);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateTrue, CCondition(_tAlways), 0.0f);
    return false;
}

bool CCreateMultiTrigger::DetectHUDState(bool bCheckFor) {
    const player_view::State state = player_view::StateFromName(_cHUDState);
    if (state != player_view::State::Other)
        return player_view::Any([&](const player_view::View &view) { return view.state == state; }) == bCheckFor;
    static const CRC s_Radials[] = {CRC("TeamPickCover"), CRC("TeamPickMove"), CRC("TeamPickMoveFireTeams"),
            CRC("PickTeam"), CRC("TeamPickTargeting"), CRC("VehiclePickTargeting"), CRC("GrenadePickTypeThrow")};
    for (const CRC &cRadial : s_Radials) {
        // With the menu closed the original compares with whatever a register held.
        if (cRadial == _cHUDState)
            return player_view::Any([&](const player_view::View &view) {
                return view.Has(player_view::RADIAL) && view.cRadial == cRadial;
            }) == bCheckFor;
    }
    if (_cHUDState == CRC("buddyteam")) {
        const auto isBuddyTeam = [](const player_view::View &view) {
            CAITeam *pTeam = view.GetNonRootTeam();
            return pTeam && pTeam != pTeam->GetRoot();
        };
        if (player_view::Any(isBuddyTeam))
            return bCheckFor;
        return !bCheckFor && player_view::Any([](const player_view::View &view) { return view.GetNonRootTeam() != nullptr; });
    }
    static const struct {
        CRC cName;
        player_view::Flag flag;
    } s_Flags[] = {{CRC("precisionlock"), player_view::PRECISION_LOCK}, {CRC("objectivetext"), player_view::OBJECTIVE_TEXT},
            {CRC("zoom"), player_view::ZOOM}};
    for (const auto &entry : s_Flags)
        if (entry.cName == _cHUDState)
            return player_view::Any([&](const player_view::View &view) { return view.Has(entry.flag); }) == bCheckFor;
    return false;
}

bool CCreateMultiTrigger::DetectButtonDown() {
    return false;
}

bool CCreateMultiTrigger::DetectGroupSelected() {
    return false;
}

void CCreateMultiTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("HUDState", sToken))
        _cHUDState = GetCRC(buf);
    else if (!str::CompareNoCase("TrueDelay", sToken))
        _fTrueMin = GetFloat(buf);
    else if (!str::CompareNoCase("FalseDelay", sToken))
        _fFalseMin = GetFloat(buf);
}

CScriptAction *CCreateMultiTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateMultiTrigger::GetDebugName() const {
    return "CCreateMultiTrigger";
}

}  // namespace fswth
