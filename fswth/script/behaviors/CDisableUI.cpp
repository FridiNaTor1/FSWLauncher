#include "fswth/script/behaviors/CDisableUI.h"

#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDisableUI> g_CDisableUI("[CDisableUIDescriptor]");
int CDisableUI::_HUDStates;
[[maybe_unused]] static CRC crcOnDetectStateTrue = RegisterScriptAction<CDisableUI>(&CDisableUI::OnDetectStateTrue,
        CRC("CDisableUI::OnDetectStateTrue"));
[[maybe_unused]] static CRC crcOnDetectStateFalse = RegisterScriptAction<CDisableUI>(&CDisableUI::OnDetectStateFalse, CRC("CDisableUI::OnDetectStateFalse"));

// _HUDStates: two bits (tap, hold) for each radial menu and the radar, one for the others
enum { HUDSTATE_BLACKWHITE = 1 << 18, HUDSTATE_PRECISION = 1 << 19, HUDSTATE_RADAR = 1 << 20, HUDSTATE_DPAD = 1 << 22 };
struct LockedRadial {
    CRC _Name;
    int _Bit;
};
static const LockedRadial s_Radials[] = {
        {CRC("TeamNoMove"), 1 << 0},         {CRC("TeamPickCover"), 1 << 2},      {CRC("TeamPickMove"), 1 << 4},
        {CRC("TeamPickMoveFireTeams"), 1 << 6}, {CRC("TeamPickMoveOpFor"), 1 << 8}, {CRC("TeamPickFireOrder"), 1 << 10},
        {CRC("TeamPickTargeting"), 1 << 12}, {CRC("PickTeam"), 1 << 14},          {CRC("GrenadePickTypeThrow"), 1 << 16},
};
static const CRC s_BlackWhiteRadials[] = {CRC("TeamPickMove"), CRC("TeamPickMoveFireteams")};
static const CRC crcBlackWhite("Black/White");

CDisableUI::CDisableUI() {
    // Unset in the original
    _bTap = false;
    _bHold = false;
    _bDisable = false;
    _bUpdate = false;
}

bool CDisableUI::Setup() {
    return true;
}

void CDisableUI::Cleanup() {
    _HUDStates = 0;
}

void CDisableUI::LoadSaveUI(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_TYPE_SAVE)
        pStream->WriteI32(static_cast<uint32_t>(_HUDStates));
    else if (pass == LSP_TYPE_LOAD)
        _HUDStates = static_cast<int>(pStream->ReadI32());
    else if (pass == LSP_LOAD)
        ReloadUI();
}

void CDisableUI::OnActivate(bool bActivated) {
    _tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    _bActivated = bActivated;
    if (!bActivated)
        return;
    Setup();
    CreateScriptAction(this, crcOnDetectStateTrue, _tCondition, 0.0f);
    if (_bUpdate)
        CreateScriptAction(this, crcOnDetectStateFalse, !_tCondition, 0.0f);
}

bool CDisableUI::OnDetectStateTrue() {
    DisableControls(_bDisable);
    KillAllScriptActions(this);
    if (_bUpdate)
        CreateScriptAction(this, crcOnDetectStateFalse, !_tCondition, 0.0f);
    return false;
}

bool CDisableUI::OnDetectStateFalse() {
    DisableControls(!_bDisable);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateTrue, _tCondition, 0.0f);
    return false;
}

void CDisableUI::ReloadUI() {
    local_players::ForEach(ReloadPlayerUI);
}

void CDisableUI::ReloadPlayerUI() {
    HUDRadialPrototypeManager &radials = HUDRadialPrototypeManager::Get();
    for (const LockedRadial &r : s_Radials)
        if (RadialPrototype *pRadial = radials.GetPrototype(r._Name)) {
            pRadial->SetDefaultLocked(_HUDStates & r._Bit);
            pRadial->SetOpenLocked(_HUDStates & r._Bit << 1);
        }
    for (const CRC radial : s_BlackWhiteRadials)
        if (RadialPrototype *pRadial = radials.GetPrototype(radial))
            pRadial->SetAltLocked(_HUDStates & HUDSTATE_BLACKWHITE);
    g_HUDStateMachine->_HUDStatePrecision._bStateLocked = _HUDStates & HUDSTATE_PRECISION;
    g_HUDRadar->_bDefaultLocked = _HUDStates & HUDSTATE_RADAR;
    g_HUDRadar->_bOpenLocked = _HUDStates & HUDSTATE_RADAR << 1;
    CHUDDPad::Get()._bSelectLocked = _HUDStates & HUDSTATE_DPAD;
}

int CDisableUI::GetStateBit() {
    if (_cUI == crcBlackWhite)
        return HUDSTATE_BLACKWHITE;
    if (_cUI == CRC("PrecisionFire"))
        return HUDSTATE_PRECISION;
    if (_cUI == CRC("DPad"))
        return HUDSTATE_DPAD;
    int bit = _cUI == CRC("Radar") ? HUDSTATE_RADAR : 0;
    for (const LockedRadial &r : s_Radials)
        if (_cUI == r._Name)
            bit = r._Bit;
    return (_bTap ? bit : 0) | (_bHold ? bit << 1 : 0);
}

void CDisableUI::StoreState(bool bState) {
    if (bState)
        _HUDStates |= GetStateBit();
    else
        _HUDStates &= ~GetStateBit();
}

void CDisableUI::DisableControls(bool bDisable) {
    local_players::ForEach([&] { DisablePlayerControls(bDisable); });
}

void CDisableUI::DisablePlayerControls(bool bDisable) {
    if (_cUI == CRC("DPad")) {
        CHUDDPad::Get()._bSelectLocked = bDisable;
    } else if (_cUI == CRC("Radar")) {
        if (_bTap)
            g_HUDRadar->_bDefaultLocked = bDisable;
        if (_bHold)
            g_HUDRadar->_bOpenLocked = bDisable;
    } else if (_cUI == CRC("PrecisionFire") || _cUI == crcBlackWhite) {
        if (_cUI == crcBlackWhite)
            for (const CRC radial : s_BlackWhiteRadials)
                if (RadialPrototype *pRadial = HUDRadialPrototypeManager::Get().GetPrototype(radial))
                    pRadial->SetAltLocked(bDisable);
        g_HUDStateMachine->_HUDStatePrecision._bStateLocked = bDisable;
    } else {
        for (const LockedRadial &r : s_Radials)
            if (_cUI == r._Name) {
                RadialPrototype *pRadial = HUDRadialPrototypeManager::Get().GetPrototype(_cUI);
                if (!pRadial)  // the PC's levels do not have these
                    continue;
                if (_bTap)
                    pRadial->SetDefaultLocked(bDisable);
                if (_bHold)
                    pRadial->SetOpenLocked(bDisable);
            }
    }
    StoreState(bDisable);
}

void CDisableUI::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("UI", sToken))
        _cUI = GetCRC(buf);
    else if (!str::CompareNoCase("Update", sToken))
        _bUpdate = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Disable", sToken))
        _bDisable = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Tap", sToken))
        _bTap = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Hold", sToken))
        _bHold = GetInt(buf) == 1;
}

CScriptAction *CDisableUI::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CDisableUI::GetDebugName() const {
    return "CDisableUI";
}

}  // namespace fswth
