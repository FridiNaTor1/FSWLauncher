#include "fswth/ui/menueffects/CBackGroundUI.h"

#include <algorithm>

#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/controls/CUIImage.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUILineControl.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/ui/menueffects/CBackGroundAnim.h"
#include "fswth/ui/menueffects/CLegendsUI.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const float speed = 0.003f;  // pixels a millisecond
static const float signinSpeed = 0.03f;
static const float scrollFactor = 0.001f;
float g_start = 80.0f;
float g_end = 300.0f;
float g_timer = 15000.0f;
unsigned char g_LiveStatusAlpha = 100;
float g_minX = -200.0f;
ZeroVector3 g_LiveStatusPos = ZeroVector3(0.0f, 300.0f, 0.0f);
local_players::PerShell<BackGround> g_BackGround;
wchar g_szLoggedIn[260];
CMenuAnimation g_backgroundAnim;
TSignInStatus signinStatus = eSignInNone;
bool g_bShowSilentLoginFailedMsg;
bool g_bLiveStatusVisible;
CRC g_BLACK_TEXTURE("SHL_BLACK");
CRC g_TextCRC[8];
float g_BlackHeight1 = 80.0f;
float g_BlackHeight2 = 180.0f;
CRC g_FriendRequestMsgIcon_CRC("SHL_FriendRequestMsg");
CRC g_GameInviteMsgIcon_CRC("SHL_GameInviteMsg");
CRC g_FriendMsgIcon_CRC("SHL_FriendMsg");
CRC g_PlayerTalking_CRC("SHL_PlayerTalking");
CRC g_Empty("UI.BKGD.Empty");
CRC g_SilentLoginFailed("UI.BKGD.SignInFailed");
CRC g_SignIn("UI.BKGD.SignInSuccessful");
CRC g_NotSignedIn("UI.BKGD.NotSignedIn");
CRC g_NotSignedInNoPwd("UI.BKGD.NotSignedInPwd");
CRC g_LoggedInCRC("LoggedIn");
CRC g_SilentLoginCRC("SilentLogin");
CRC g_NotLoggedInCRC("NotLoggedIn");
CRC g_AccountsUnreachableCRC("AccountsUnreachable");
float g_SilentLoginTimer = 15000.0f;
CUIDataRegistryObj g_RegistryFriendMsgVisible("FriendMsgVisible", reinterpret_cast<void *>(FriendMsgVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendRequestVisible("FriendRequestVisible",
        reinterpret_cast<void *>(FriendRequestVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryGameInviteVisible("GameInviteVisible", reinterpret_cast<void *>(GameInviteVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySilentVisible("SilentVisible", reinterpret_cast<void *>(SilentVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryNotLoggedInVisible("NotLoggedInVisible", reinterpret_cast<void *>(NotLoggedInVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLoggedInVisible("LoggedInVisible", reinterpret_cast<void *>(LoggedInVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerTalkingVisible("PlayerTalkingVisible",
        reinterpret_cast<void *>(PlayerTalkingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryAccountsUnreachableVisible("AccountsUnreachableVisible",
        reinterpret_cast<void *>(AccountsUnreachableVisible), eRegVisibleFunction);

// In a mission, or on the way into one: black bars close over the picture instead of the shell's background.
static bool IsBlackImageUsed() {
    const enetstate state = CNetState::Get().GetState();
    return (!CSettings::Get()._bIsInShell && !g_pShellHandler.IsShellRunning()) || state == NETSTATE_SHELLLOAD ||
            state == NETSTATE_SHELLLOADFADEOUT;
}

static CUILineControl *CreateLine(float y) {
    auto *pLine = new CUILineControl;
    pLine->_vStartPoint = ZeroVector3(0.0f, y, 0.0f);
    pLine->_vEndPoint = ZeroVector3(640.0f, y, 0.0f);
    ZeroColor color(0xff, 0xff, 0xff, 0xff);
    pLine->SetColor(color);
    return pLine;
}

static CUIImageControl *CreateBlackImage(float y, unsigned char vertJustification) {
    auto *pImage = new CUIImageControl;
    ZeroVector3 position(0.0f, y, 0.0f);
    pImage->SetPosition(position);
    pImage->_horizJustification = 1;
    pImage->_vertJustification = vertJustification;
    pImage->_bUseDimensions = true;
    pImage->SetWidth(640.0f);
    pImage->SetHeight(0.0f);
    pImage->SetAlpha(0x80);
    return pImage;
}

static CUIVariableTextControl *CreateStatusText(CRC data, const char *visible) {
    auto *pText = new CUIVariableTextControl;
    pText->SetPosition(g_LiveStatusPos);
    pText->_horizJustification = 1;
    pText->_vertJustification = 1;
    pText->_fontCRC = CRC("BookAntiguaBold12");
    pText->SetAlpha(g_LiveStatusAlpha);
    pText->_datatype = eUnicodeString;
    pText->_dataKeyCRC = data;
    pText->SetDataFromCRC();
    pText->_visibleFlag = 1;
    pText->SetVisibleCRC(CRC(visible));
    pText->_bKeepFloat = true;
    return pText;
}

static CUIImageControl *CreateIcon(float x, CRC texture, const char *visible) {
    auto *pIcon = new CUIImageControl;
    ZeroVector3 position(x, 40.0f, 0.0f);
    pIcon->SetPosition(position);
    pIcon->_horizJustification = 0;
    pIcon->_vertJustification = 0;
    pIcon->SetTexture(texture);
    pIcon->_visibleFlag = 1;
    pIcon->SetVisibleCRC(CRC(visible));
    return pIcon;
}

static void CloseBlackImages() {
    if (g_BackGround->BlackImage1)
        g_BackGround->BlackImage1->SetHeight(0.0f);
    if (g_BackGround->BlackImage2)
        g_BackGround->BlackImage2->SetHeight(0.0f);
}

// The menus' 640 x 480 stretched over the picture.
static ZeroMatrix GetScreenMatrix() {
    ZeroMatrix matrix = GetIdentityMatrix();
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float y = static_cast<float>(pVideo->_Height) / g_BackGround->BackGroundMenu->GetHeight();
    const float x = static_cast<float>(pVideo->_Width) / g_BackGround->BackGroundMenu->GetWidth();
    matrix.front___ = ZeroVector4(matrix.front___.x * x, matrix.front___.y * x, matrix.front___.z * x, matrix.front___.w);
    matrix.up___ = ZeroVector4(matrix.up___.x * y, matrix.up___.y * y, matrix.up___.z * y, matrix.up___.w);
    return matrix;
}

static bool IsTickerShown(enetstate state) {
    return state == NETSTATE_BRIEFING || state == NETSTATE_SETTINGS || state == NETSTATE_FACTIONSELECTION ||
            state == NETSTATE_SLOTSELECTION || state == NETSTATE_PLAYERS || state == NETSTATE_PRIORITYSELECTION ||
            state == NETSTATE_GAMELOBBY;
}

// How much a window narrower than 4:3 shows above and below the menus, in their pixels
static float GetMargin() {
    return g_BackGround->BackGroundMenu->GetHeight() * (XBVideo::GetVideo()->GetTall() - 1.0f) * 0.5f;
}

static void GrowBlackImage(CUIImageControl *pImage, float full, float step) {
    if (pImage->GetHeight() < full)
        pImage->SetHeight(std::clamp(full * step + pImage->GetHeight(), 0.0f, full));
}

// Moves a text to the left; once it is out of the picture it comes in again on the right.
static void Scroll(CUIControl *pControl, float left, float step) {
    const float side = 320.0f * (XBVideo::GetVideo()->GetWide() - 1.0f);  // what a window wider than 4:3 shows beside the menus
    ZeroVector3 position(pControl->_mat.posit___);
    position.x = position.x <= left - side ? static_cast<float>(ZeroVideo::GetVideo()->_Width) + side : position.x - step;
    pControl->SetPosition(position);
}

// The briefing's speech and its subtitles
static void PlaySoundKeys(float time1, float time2) {
    const CCampaign *pCampaign = CCampaignManager::Get()._lastCampaign;
    if (!pCampaign)
        return;
    const CSoundKey *keys;
    int count;
    g_backgroundAnim.GetSoundKeys(time1, time2, keys, count);
    CSoundEngine &sound = CSoundEngine::Get();
    for (int i = 0; i < count; i++) {
        const VOLine *line = pCampaign->_Data->FindVOLine(keys[i]._Sound);
        if (!line)
            continue;
        CRC cue = keys[i]._BankSound, clean = cue;
        clean.Append(".c");
        if (LocationCurrLanguage() == LANGUAGE_ENGLISH && !g_UIAudioSettings._audioOptions._bProfanity &&
                sound.CheckCueExistance(clean))
            cue = clean;
        if (CSoundController *pController = sound.PlayControlled(cue)) {
            if (*line->text)
                g_BriefingSubtitleManager.AddSubtitle(CRC(), line, pController->_fSoundLength, nullptr);
            pController->Release();
        }
    }
}

// The shell's moving pictures between the two lines, the last one first
static void RenderAnimation(ZeroCamera *pCam, const ZeroMatrix &matrix) {
    if (static_cast<float>(g_backgroundAnim.GetDurationInMs()) * 0.001f < g_backgroundAnim._Time)
        g_backgroundAnim._Time = 0.0f;
    CUIImageControl image;
    const float height = g_end - g_start;
    ZeroVector3 position(320.0f, height * 0.5f + g_start, 0.0f);
    image.SetPosition(position);
    image._horizJustification = 0;
    image._vertJustification = 0;
    image._bUseDimensions = true;
    image._width = 640.0f;
    image._height = height;
    for (int i = g_backgroundAnim._Header->_ItemCount - 1; i >= 0; i--) {
        const CImageItem &item = g_backgroundAnim._Items[i];
        float u1, v1, u2, v2, alpha;
        item.GetData(g_backgroundAnim._Time, u1, v1, u2, v2, alpha);
        const float crop = (u2 - u1) * 0.1111111f * 0.5f;
        u2 -= crop;
        u1 += crop;
        if (alpha == 0.0f)
            continue;
        image.SetTexture(item._Name);
        image.SetTileType(item._bTileU ? (item._bTileV ? eUV : eOnlyU) : item._bTileV ? eOnlyV : eNoTile);
        image._color.a = static_cast<unsigned char>(static_cast<int>(alpha * 255.0f));
        image.SetUV(u1, v1, u2, v2);
        image._image._color = image._color;
        image.UpdateHeirarchy(0, matrix, 0.0f, true);
        image.RenderHeirarchy(pCam, false);
    }
}

void CBackGroundUI::SetLiveStatusVisible(bool flag) {
    g_bLiveStatusVisible = flag;
}

void CBackGroundUI::Init() {
    if (g_pShellHandler.IsShellRunning())
        CCampaignManager::Get().InitLevelAnimations(nullptr, -1, false);
    CreateBackgroundMenu();
    g_BackGround->bActive = false;
    CLegendsUI::Init();
}

void CBackGroundUI::CreateBackgroundMenu() {
    g_BackGround->BackGroundMenu = new CUIMenu;
    g_BackGround->Line1 = CreateLine(g_start - 1.0f);
    g_BackGround->Line2 = CreateLine(g_end + 1.0f);
    if (g_pShellHandler.IsShellRunning()) {
        static const float places[8][2] = {{400.0f, 0.0f}, {25.0f, 30.0f}, {450.0f, 50.0f}, {400.0f, 310.0f}, {25.0f, 325.0f},
                {60.0f, 370.0f}, {320.0f, 350.0f}, {480.0f, 390.0f}};
        for (int i = 0; i < 8; i++) {
            char name[20];
            std::snprintf(name, sizeof name, "UI.BKGD.Text%d", i + 1);
            g_TextCRC[i] = CRC(name);
            CUIStaticTextControl *pText = g_BackGround->Text[i] = new CUIStaticTextControl;
            pText->_textKeyCRC = g_TextCRC[i];
            ZeroVector3 position(places[i][0], places[i][1], 0.0f);
            pText->SetPosition(position);
            pText->_horizJustification = 1;
            pText->_vertJustification = 1;
            pText->_fontCRC = CRC("BookAntiguaBold12");
            pText->SetAlpha(0x28);
            pText->_bKeepFloat = true;
            g_BackGround->BackGroundMenu->AddChild(pText);
        }
    }
    g_BackGround->BackGroundMenu->AddChild(g_BackGround->Line1);
    g_BackGround->BackGroundMenu->AddChild(g_BackGround->Line2);
    g_BackGround->BackGroundMenu->SetWidth(640.0f);
    g_BackGround->BackGroundMenu->SetHeight(480.0f);
    if (IsBlackImageUsed()) {
        g_BackGround->BlackImage1 = CreateBlackImage(0.0f, 1);
        g_BackGround->BlackImage2 = CreateBlackImage(480.0f, 2);
        g_BackGround->BlackImage1->SetTexture(g_BLACK_TEXTURE);
        g_BackGround->BlackImage2->SetTexture(g_BLACK_TEXTURE);
    }
    AddSignInStatus();
    SetUpLiveIcons();
    g_SHLPlayerTicker.SetPos(320.0f);
    g_SHLPlayerTicker.SetColor(ZeroColor(0xff, 0xff, 0xff, 0x8c));
    g_SHLPlayerTicker.SetSpace(40.0f);
    g_SHLPlayerTicker.SetSpeed(30.0f);
    g_SHLPlayerTicker.SetFont(CUIFont::GetFont(CRC("CONSOLE")));
}

void CBackGroundUI::SetShowSilentLoginFailedMsg(bool flag) {
    g_bShowSilentLoginFailedMsg = flag;
    if (!flag)
        return;
    signinStatus = eSilentLoginFailed;
    CRC text = g_SilentLoginFailed;
    if (CLiveManager::Get().GetLiveLogon()._bSilentLogonPasscodeRequired) {
        signinStatus = eSilentLoginFailedNoPWD;
        text = g_NotSignedInNoPwd;
    }
    CUIDataRegistry::Get().UIRegisterUnicodeString(g_SilentLoginCRC, LocationGetString(text));
}

void CBackGroundUI::SetGamerTag(const char *name) {
    const wchar *format = LocationGetString(g_SignIn);
    if (!format)
        return;
    wchar tag[kNameSize];
    str::Copy(tag, name, kNameSize);
    const wchar *strings[1] = {tag};
    LocationFormatStringArray(g_szLoggedIn, 260, format, strings, 1);
    CUIFont *pFont = CUIFont::GetFont(CRC("BookAntiguaBold12"));
    g_minX = pFont ? 0.0f - static_cast<float>(pFont->GetWidth(g_szLoggedIn, true, -1)) : 0.0f;
    signinStatus = eSignedIn;
}

void CBackGroundUI::AddSignInStatus() {
    g_BackGround->LiveStatus = new CUIControl;
    std::fill(std::begin(g_szLoggedIn), std::end(g_szLoggedIn), wchar(0));
    g_BackGround->LoggedIn = CreateStatusText(g_LoggedInCRC, "LoggedInVisible");
    g_BackGround->LiveStatus->AddChild(g_BackGround->LoggedIn);
    g_BackGround->NotLoggedIn = CreateStatusText(g_NotLoggedInCRC, "NotLoggedInVisible");
    g_BackGround->LiveStatus->AddChild(g_BackGround->NotLoggedIn);
    g_BackGround->SilentLogin = CreateStatusText(g_SilentLoginCRC, "SilentVisible");
    g_BackGround->LiveStatus->AddChild(g_BackGround->SilentLogin);
    g_BackGround->AccountsUnreachable = CreateStatusText(g_AccountsUnreachableCRC, "AccountsUnreachableVisible");
    g_BackGround->LiveStatus->AddChild(g_BackGround->AccountsUnreachable);
    g_BackGround->BackGroundMenu->AddChild(g_BackGround->LiveStatus);
    RegisterStrings();
}

void CBackGroundUI::RegisterStrings() {
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    registry.UIRegisterUnicodeString(g_LoggedInCRC, g_szLoggedIn);
    registry.UIRegisterUnicodeString(g_NotLoggedInCRC, LocationGetString(g_NotSignedIn));
    registry.UIRegisterUnicodeString(g_SilentLoginCRC, LocationGetString(g_SilentLoginFailed));
    registry.UIRegisterUnicodeString(g_AccountsUnreachableCRC, LocationGetString("ui.port.account.unreachable"));
    if (CNetService::Get().IsLoggedIn())
        SetGamerTag(CLiveManager::Get().GetLiveLogon().GetLoggedInUser().szGamertag);
    if (signinStatus == eSilentLoginFailed || signinStatus == eSilentLoginFailedNoPWD)
        SetShowSilentLoginFailedMsg(true);
}

void CBackGroundUI::SetUpLiveIcons() {
    g_BackGround->LiveBackGroundMenu = new CUIMenu;
    g_BackGround->FriendRequestMsgIcon = CreateIcon(100.0f, g_FriendRequestMsgIcon_CRC, "FriendRequestVisible");
    g_BackGround->LiveBackGroundMenu->AddChild(g_BackGround->FriendRequestMsgIcon);
    g_BackGround->GameInviteMsgIcon = CreateIcon(120.0f, g_GameInviteMsgIcon_CRC, "GameInviteVisible");
    g_BackGround->LiveBackGroundMenu->AddChild(g_BackGround->GameInviteMsgIcon);
    g_BackGround->PlayerTalkingIcon = CreateIcon(140.0f, g_PlayerTalking_CRC, "PlayerTalkingVisible");
    g_BackGround->LiveBackGroundMenu->AddChild(g_BackGround->PlayerTalkingIcon);
    g_BackGround->FriendMsgIcon = CreateIcon(160.0f, g_FriendMsgIcon_CRC, "FriendMsgVisible");
    g_BackGround->LiveBackGroundMenu->AddChild(g_BackGround->FriendMsgIcon);
}

void CBackGroundUI::PositionLiveIcons(bool shell) {
    auto place = [](CUIImageControl *pIcon, float x, float y) {
        ZeroVector3 position(x, y, 0.0f);
        pIcon->SetPosition(position);
    };
    if (shell) {
        place(g_BackGround->FriendRequestMsgIcon, 100.0f, 50.0f);
        place(g_BackGround->GameInviteMsgIcon, 120.0f, 50.0f);
        place(g_BackGround->PlayerTalkingIcon, 140.0f, 50.0f);
        place(g_BackGround->FriendMsgIcon, 160.0f, 50.0f);
    } else {
        place(g_BackGround->FriendRequestMsgIcon, 568.0f, 310.0f);
        place(g_BackGround->GameInviteMsgIcon, 568.0f, 290.0f);
        place(g_BackGround->PlayerTalkingIcon, 568.0f, 270.0f);
        place(g_BackGround->PlayerTalkingIcon, 568.0f, 250.0f);  // the original's slip: meant for g_BackGround->FriendMsgIcon
    }
}

void CBackGroundUI::SetBackGroundActive(bool flag, bool bReInit) {
    g_BackGround->bActive = flag;
    if (bReInit)
        CloseBlackImages();
}

void CBackGroundUI::Cleanup() {
    delete g_BackGround->BackGroundMenu;
    g_BackGround->BackGroundMenu = nullptr;
    delete g_BackGround->LiveBackGroundMenu;
    g_BackGround->LiveBackGroundMenu = nullptr;
    delete g_BackGround->BlackImage1;
    g_BackGround->BlackImage1 = nullptr;
    delete g_BackGround->BlackImage2;
    g_BackGround->BlackImage2 = nullptr;
    CLegendsUI::Cleanup();
}

void CBackGroundUI::Update(unsigned int dt) {
    const ZeroMatrix matrix = GetScreenMatrix();
    g_BackGround->LiveBackGroundMenu->UpdateHeirarchy(dt, matrix, 0.0f, true);
    if (!g_BackGround->bActive)
        return;
    const float ms = static_cast<float>(dt);
    if (IsBlackImageUsed()) {
        const float margin = GetMargin();
        ZeroVector3 top(0.0f, 0.0f - margin, 0.0f), bottom(0.0f, 480.0f + margin, 0.0f);
        g_BackGround->BlackImage1->SetPosition(top);
        g_BackGround->BlackImage2->SetPosition(bottom);
        GrowBlackImage(g_BackGround->BlackImage1, g_BlackHeight1 + margin, ms * scrollFactor);
        GrowBlackImage(g_BackGround->BlackImage2, g_BlackHeight2 + margin, ms * scrollFactor);
    }
    if (g_pShellHandler.IsShellRunning())
        for (CUIStaticTextControl *pText : g_BackGround->Text)
            Scroll(pText, -pText->GetWidth(), ms * speed);
    // The original's lines are gone at its own end; the port's is longer
    Scroll(g_BackGround->LiveStatus, live_service::AreAccountsReachable() ? g_minX : -g_BackGround->AccountsUnreachable->GetWidth(),
            ms * signinSpeed);
    if (IsBlackImageUsed()) {
        g_BackGround->BlackImage1->UpdateHeirarchy(dt, matrix, 0.0f, true);
        g_BackGround->BlackImage2->UpdateHeirarchy(dt, matrix, 0.0f, true);
    }
    g_BackGround->BackGroundMenu->UpdateHeirarchy(dt, matrix, 0.0f, true);
    CLegendsUI::UpdateHeirarchy(dt, matrix, 0.0f, true);
    if (local_players::CurrentShell())
        return;
    const float seconds = ms * 0.001f, last = g_backgroundAnim._Time;
    g_backgroundAnim._Time += seconds;
    PlaySoundKeys(last, g_backgroundAnim._Time);
    g_BriefingSubtitleManager.Update(seconds);
    if (IsTickerShown(CNetState::Get().GetState()))
        g_SHLPlayerTicker.Update(seconds);
}

bool CBackGroundUI::Render(ZeroCamera *pCam) {
    const enetstate state = CNetState::Get().GetState();
    if (g_pShellHandler.IsShellRunning() || state == NETSTATE_SHELLLOAD)
        ZeroVideo::GetVideo()->BlitFill(ZeroColor(0u));
    g_BackGround->LiveBackGroundMenu->RenderHeirarchy(pCam, false);
    if (!g_BackGround->bActive)
        return true;
    if (!g_pShellHandler.IsShellRunning()) {
        g_BackGround->BlackImage1->RenderHeirarchy(pCam, false);
        g_BackGround->BlackImage2->RenderHeirarchy(pCam, false);
        if (g_BackGround->BlackImage1->GetHeight() < g_BlackHeight1 || g_BackGround->BlackImage2->GetHeight() < g_BlackHeight2)
            return false;
        g_BackGround->BackGroundMenu->RenderHeirarchy(pCam, false);
    } else {
        g_BackGround->BackGroundMenu->RenderHeirarchy(pCam, false);
        RenderAnimation(pCam, GetScreenMatrix());
    }
    g_Legends->LegendControl->RenderHeirarchy(pCam, false);
    if (state != NETSTATE_LEVELLOADING)
        g_BriefingSubtitleManager.Submit();
    if (IsTickerShown(state))
        g_SHLPlayerTicker.Submit(pCam);
    return true;
}

bool FriendRequestVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get()._bHasFriendRequest;
}

bool GameInviteVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get()._bHasNewGameInvite;
}

// The original's account line runs through the text of pages that reach down to it
static bool IsLineTaken() {
    if (AsOriginal())
        return false;
    switch (CNetState::Get()._Flow->_State) {
    case NETSTATE_REPORTING:
    case NETSTATE_OBJECTIVES:
    case NETSTATE_CONTROLLEROPTIONS:
    case NETSTATE_CONTROLLERSELECT:
    case NETSTATE_CONTROLLERSETUP:
    case NETSTATE_KEYMAPPINGBASIC: return true;
    default: return false;
    }
}

// In the place of the three below: a sign-in would not last now, and no account in the list says nothing
bool AccountsUnreachableVisible(unsigned int dt, CUIControl *pControl) {
    return !IsLineTaken() && !live_service::AreAccountsReachable();
}

bool LoggedInVisible(unsigned int dt, CUIControl *pControl) {
    return !IsLineTaken() && live_service::AreAccountsReachable() && CNetService::Get().IsLoggedIn();
}

bool NotLoggedInVisible(unsigned int dt, CUIControl *pControl) {
    return !IsLineTaken() && live_service::AreAccountsReachable() && g_bLiveStatusVisible && !g_bShowSilentLoginFailedMsg
            && !CNetService::Get().IsLoggedIn();
}

bool SilentVisible(unsigned int dt, CUIControl *pControl) {
    return !IsLineTaken() && live_service::AreAccountsReachable() && g_bShowSilentLoginFailedMsg;
}

bool PlayerTalkingVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get()._bAnyPlayerTalking;
}

bool FriendMsgVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

}  // namespace fswth
