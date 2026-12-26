#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"

#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

#include <string>

namespace fswth {

// No picture
static const CRC crcNoImage("none");

// "picture.tga": the checksum of the name without its ending. The sticks have a picture of their own in French and Italian.
static CRC ImageName(const char *file) {
    const std::string name = file ? file : "";
    const size_t start = name.find_first_not_of('.');
    CRC image = start == std::string::npos ? CRC() : CRC(name.substr(start, name.find('.', start) - start).c_str());
    if (image == CRC("HUD_LeftStick") || image == CRC("HUD_LeftStick_press") || image == CRC("HUD_RightStick")) {
        if (LocationCurrLanguage() == LANGUAGE_FRENCH)
            image.Append("_F");
        else if (LocationCurrLanguage() == LANGUAGE_ITALIAN)
            image.Append("_I");
    }
    return !image.NotEmpty() || image == CRC("<None>") ? crcNoImage : image;
}

[[maybe_unused]] static CBehaviorFactoryT<CActivatePopup> g_CActivatePopup("[CActivatePopupDescriptor]");
CActivatePopup *CActivatePopup::pCurrent;
[[maybe_unused]] static CRC crcOnDeactivate = RegisterScriptAction<CActivatePopup>(&CActivatePopup::OnDeactivate,
        CRC("CActivatePopup::OnDeactivate"));
[[maybe_unused]] static CRC crcOnEnd = RegisterScriptAction<CActivatePopup>(&CActivatePopup::OnEnd,
        CRC("CActivatePopup::OnEnd"));
[[maybe_unused]] static CRC crcOnDelay = RegisterScriptAction<CActivatePopup>(&CActivatePopup::OnDelay,
        CRC("CActivatePopup::OnDelay"));
[[maybe_unused]] static CRC crcOnReallyActivate = RegisterScriptAction<CActivatePopup>(&CActivatePopup::OnReallyActivate, CRC("CActivatePopup::OnReallyActivate"));
[[maybe_unused]] static CRC crcOnBackToStart = RegisterScriptAction<CActivatePopup>(&CActivatePopup::OnBackToStart,
        CRC("CActivatePopup::OnBackToStart"));

CActivatePopup::CActivatePopup() {
    _bDeactivate = true;
    _bUseEndTimer = false;
    _fEndTime = 0.0f;
    _cImage = crcNoImage;
    _cImage2 = crcNoImage;
    _cImage3 = crcNoImage;
    _bAlwaysDisplay = false;
    // Unset in the original
    _fDelay = 0.0f;
}

void CActivatePopup::OnActivate(bool Activated) {
    if (Activated) {
        CreateScriptAction(this, crcOnDelay, SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr), _fDelay);
        return;
    }
    if (pCurrent == this)
        pCurrent = nullptr;
    KillScriptAction(this, crcOnDeactivate, true);
}

bool CActivatePopup::OnDelay() {
    CTrigger tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnReallyActivate, tCondition, 0.0f);
    CreateScriptAction(this, crcOnBackToStart, !tCondition, 0.0f);
    return false;
}

bool CActivatePopup::OnBackToStart() {
    CreateScriptAction(this, crcOnDelay, SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr), _fDelay);
    return false;
}

bool CActivatePopup::OnReallyActivate() {
    pCurrent = this;
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnEnd, CScriptManager::Get().CreateTrigger(_cEndTrigger), 0.0f);
    if (_bUseEndTimer && _fEndTime > 0.0f)
        CreateScriptAction(this, crcOnDeactivate, CTimerTrigger::CreateTrigger(_fEndTime, false, true, false), 0.0f);
    Finished();
    return false;
}

bool CActivatePopup::OnEnd() {
    if (pCurrent == this)
        pCurrent = nullptr;
    KillAllScriptActions(this);
    return false;
}

bool CActivatePopup::OnDeactivate() {
    if (pCurrent == this)
        pCurrent = nullptr;
    return false;
}

bool CActivatePopup::Show() {
    const bool bVisible = CCinematicManager::Get()._KillCam->_DeadGuys.GetCount() < 1 &&
            !CCinematicManager::Get()._bCineractiveMode && !CScriptManager::Get()._bGameOver;
    if (CRulesManager::Get()._Difficulty == DIFFICULTY_IRON) {
        const CCampaign &campaign =
                CCampaignManager::_pCampaignManager->GetCampaign(CSettings::_pSettings->_currentCampaign);
        if (!(campaign.GetLevel(CSettings::_pSettings->_currentLevel).flags & 1))
            return false;
    }
    return !CReplayManager::Get()._pPlaybackData && pCurrent && (pCurrent->_bAlwaysDisplay || bVisible) &&
            !CNetState::Get().IsMultiplayer();
}

void CActivatePopup::ClearAllPopups(bool bRespectAlwaysDisplay) {
    if (!bRespectAlwaysDisplay || (pCurrent && !pCurrent->_bAlwaysDisplay))
        pCurrent = nullptr;
}

int CActivatePopup::GetImageCount() {
    if (!pCurrent || pCurrent->_cImage == crcNoImage)
        return 0;
    if (pCurrent->_cImage2 == crcNoImage)
        return 1;
    return pCurrent->_cImage3 == crcNoImage ? 2 : 3;
}

CRC CActivatePopup::GetImage(int image) {
    if (pCurrent) {
        switch (image) {
        case 0: return pCurrent->_cImage;
        case 1: return pCurrent->_cImage2;
        case 2: return pCurrent->_cImage3;
        }
    }
    return crcNoImage;
}

const wchar *CActivatePopup::GetText() {
    return pCurrent ? LocationGetString(pCurrent->_cText) : nullptr;
}

void CActivatePopup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(pCurrent == this);
    } else if (pass == LSP_LOAD) {
        if (pStream->ReadBit())
            pCurrent = this;
    }
}

void CActivatePopup::ParseLine(const char *token, char *buf) {
    CBehavior::ParseLine(token, buf);
    if (!str::CompareNoCase("textCRC", token))
        _cText = GetCRC(buf);
    else if (!str::CompareNoCase("imageCRC", token))
        _cImage = ImageName(GetString(buf));
    else if (!str::CompareNoCase("image2CRC", token))
        _cImage2 = ImageName(GetString(buf));
    else if (!str::CompareNoCase("image3CRC", token))
        _cImage3 = ImageName(GetString(buf));
    else if (!str::CompareNoCase("delay", token))
        _fDelay = GetFloat(buf);
    else if (!str::CompareNoCase("EndTrigger", token))
        _cEndTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("UseEndTimer", token))
        _bUseEndTimer = GetInt(buf) == 1;
    else if (!str::CompareNoCase("EndTime", token))
        _fEndTime = GetFloat(buf);
    else if (!str::CompareNoCase("AlwaysDisplay", token))
        _bAlwaysDisplay = GetInt(buf) == 1;
}

CScriptAction *CActivatePopup::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivatePopup::GetDebugName() const {
    return "CActivatePopup";
}

}  // namespace fswth
