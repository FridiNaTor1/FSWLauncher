#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

namespace CBackGroundUI {

void SetLiveStatusVisible(bool flag);
void Init();
void CreateBackgroundMenu();
void SetShowSilentLoginFailedMsg(bool flag);
void SetGamerTag(const char *name);
void AddSignInStatus();
void RegisterStrings();
void SetUpLiveIcons();
void PositionLiveIcons(bool shell);
void SetBackGroundActive(bool flag, bool bReInit);
void Cleanup();
void Update(unsigned int dt);
bool Render(ZeroCamera *pCam);

}  // namespace CBackGroundUI

enum TSignInStatus : int {
    eSignInNone, eSilentLoginFailed, eSignedIn, eNotSignedIn, eSilentLoginFailedNoPWD,
};

bool FriendRequestVisible(unsigned int dt, CUIControl *pControl);
bool GameInviteVisible(unsigned int dt, CUIControl *pControl);
bool LoggedInVisible(unsigned int dt, CUIControl *pControl);
bool NotLoggedInVisible(unsigned int dt, CUIControl *pControl);
bool SilentVisible(unsigned int dt, CUIControl *pControl);
bool AccountsUnreachableVisible(unsigned int dt, CUIControl *pControl);
bool PlayerTalkingVisible(unsigned int dt, CUIControl *pControl);
bool FriendMsgVisible(unsigned int dt, CUIControl *pControl);

extern float g_start;
extern float g_end;
extern float g_timer;
extern unsigned char g_LiveStatusAlpha;
extern float g_minX;
extern ZeroVector3 g_LiveStatusPos;
// Of a shell
struct BackGround {
    CUIVariableTextControl *NotLoggedIn;
    CUIVariableTextControl *SilentLogin;
    CUIVariableTextControl *LoggedIn;
    CUIVariableTextControl *AccountsUnreachable;
    CUIControl *LiveStatus;
    CUIImageControl *PlayerTalkingIcon;
    CUIImageControl *FriendMsgIcon;
    CUIImageControl *GameInviteMsgIcon;
    CUIImageControl *FriendRequestMsgIcon;
    CUIImageControl *BlackImage2;
    CUIImageControl *BlackImage1;
    CUIStaticTextControl *Text[8];
    CUILineControl *Line2;
    CUILineControl *Line1;
    CUIMenu *LiveBackGroundMenu;
    CUIMenu *BackGroundMenu;
    bool bActive;
};
extern local_players::PerShell<BackGround> g_BackGround;
extern wchar g_szLoggedIn[260];
extern CMenuAnimation g_backgroundAnim;
extern TSignInStatus signinStatus;
extern bool g_bShowSilentLoginFailedMsg;
extern bool g_bLiveStatusVisible;
extern CRC g_BLACK_TEXTURE;
extern CRC g_TextCRC[8];
extern float g_BlackHeight1;
extern float g_BlackHeight2;
extern CRC g_FriendRequestMsgIcon_CRC;
extern CRC g_GameInviteMsgIcon_CRC;
extern CRC g_FriendMsgIcon_CRC;
extern CRC g_PlayerTalking_CRC;
extern CRC g_Empty;
extern CRC g_SilentLoginFailed;
extern CRC g_SignIn;
extern CRC g_NotSignedIn;
extern CRC g_NotSignedInNoPwd;
extern CRC g_LoggedInCRC;
extern CRC g_SilentLoginCRC;
extern CRC g_NotLoggedInCRC;
extern CRC g_AccountsUnreachableCRC;
extern float g_SilentLoginTimer;
extern CUIDataRegistryObj g_RegistryFriendMsgVisible;
extern CUIDataRegistryObj g_RegistryFriendRequestVisible;
extern CUIDataRegistryObj g_RegistryGameInviteVisible;
extern CUIDataRegistryObj g_RegistrySilentVisible;
extern CUIDataRegistryObj g_RegistryNotLoggedInVisible;
extern CUIDataRegistryObj g_RegistryLoggedInVisible;
extern CUIDataRegistryObj g_RegistryPlayerTalkingVisible;
extern CUIDataRegistryObj g_RegistryAccountsUnreachableVisible;

}  // namespace fswth
