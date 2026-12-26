#include "fswth/ui/menusystem/AccountMenu.h"

#include <algorithm>
#include <iterator>

#include "network/account.h"

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/controls/CUITextEntryControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/menusystem/NewsTicker.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth::account_menu {
namespace {

using live_service::SignIn;

constexpr int kLongest = 30;  // the server's own limit
constexpr int kNewPassword = 8;  // the website's least for a new account

enum Field { NAME, PASSWORD, FIELDS };
wchar g_Fields[FIELDS][kLongest + 2];
wchar g_Text[kLongest + 2];  // while it is written
wchar g_Shown[kLongest + 2];
Field g_Field;
int g_Next;  // the entry the cursor stands on when the page comes back
bool g_bEntered, g_bSmall, g_bWaiting;
const char *g_Hint = "";
CUITextEntryControl *g_pEntry;

void Enter() {
    g_bEntered = true;
}

std::string Narrow(const wchar *text) {
    std::string line;
    for (; *text; text++)
        line += static_cast<char>(*text);
    return line;
}

const wchar *Hidden(const wchar *text, bool bLastShown) {
    static wchar line[kLongest + 2];
    const int length = str::Len(text);
    for (int i = 0; i < length; i++)
        line[i] = bLastShown && i == length - 1 ? text[i] : u'*';
    line[length] = 0;
    return line;
}

const wchar *NameText(CRC) {
    return g_Fields[NAME];
}

const wchar *PasswordText(CRC) {
    return Hidden(g_Fields[PASSWORD], false);
}

const wchar *HeadingText(CRC) {
    return LocationGetString(g_Field == PASSWORD ? "ui.port.account.passwordheading" : "ui.port.account.nameheading");
}

// What became of the sign-in
const wchar *StatusText(CRC) {
    const live_service::SignInState &signIn = live_service::GetSignIn();
    if (g_bWaiting)
        return LocationGetString("ui.port.account.signingin");
    if (*g_Hint)
        return LocationGetString(g_Hint);
    static wchar message[256];
    switch (signIn.state) {
    case SignIn::Denied:
    case SignIn::Failed:
        if (signIn.message.empty())
            return LocationGetString(signIn.state == SignIn::Denied ? "ui.port.account.denied" : "ui.nwerrors.xonline_e_logon_cannot_access_service");
        str::Copy(message, signIn.message.c_str(), 256);
        return message;
    case SignIn::NoServer: return LocationGetString("ui.nwerrors.xonline_e_logon_cannot_access_service");
    case SignIn::InUse: return LocationGetString("ui.port.account.inuse");
    case SignIn::UpdateRequired:
        str::Copy(message, news_ticker::UpdateRequired(u' ').c_str(), 256);
        return message;
    default: return live_service::AreAccountsReachable() ? u"" : LocationGetString("ui.port.account.unreachable");
    }
}

}  // namespace

void Start(const std::string &name) {
    str::Copy(g_Fields[NAME], name.c_str(), kLongest + 1);
    g_Fields[PASSWORD][0] = 0;
    g_bWaiting = false;
    g_Next = name.empty() ? NAME : PASSWORD;
    g_Hint = name.empty() ? "" : "ui.port.account.needspassword";
}

Next Choose(int entry) {
    if (g_bWaiting)
        return Next::Stay;
    if (entry < FIELDS) {
        g_Field = static_cast<Field>(entry);
        str::Copy(g_Text, g_Fields[entry], kLongest + 1);
        g_bEntered = false;
        g_Hint = "";
        // The shell's start forgets the registered texts, after the pages were made.
        CUIDataRegistry::Get().UIRegisterUnicodeString("AccountText", g_Text);
        CUIDataRegistry::Get().UIRegisterUnicodeString("AccountShown", g_Shown);
        return Next::Edit;
    }
    if (entry == FIELDS + 2) {
        g_Next = entry;
        g_Hint = "";
        return Next::Discord;
    }
    const bool bCreate = entry == FIELDS + 1;
    if (!g_Fields[NAME][0] || !g_Fields[PASSWORD][0]) {
        g_Hint = "ui.port.account.both";
    } else if (bCreate && !fsw::warriorspy::validNewName(Narrow(g_Fields[NAME]))) {
        g_Hint = "ui.port.account.namerule";
    } else if (bCreate && str::Len(g_Fields[PASSWORD]) < kNewPassword) {
        g_Hint = "ui.port.account.short";
    } else {
        g_Hint = "";
        g_bWaiting = true;
        live_service::Enter(Narrow(g_Fields[NAME]), Narrow(g_Fields[PASSWORD]), bCreate);
    }
    return Next::Stay;
}

Next Wait() {
    if (!g_bWaiting)
        return Next::Stay;
    const SignIn state = live_service::GetSignIn().state;
    if (state == SignIn::Going)
        return Next::Stay;
    g_bWaiting = false;
    if (state != SignIn::In)
        return Next::Stay;
    g_Fields[PASSWORD][0] = 0;
    return Next::Done;
}

void Leave() {
    if (g_bWaiting)
        live_service::SignOut();
    g_bWaiting = false;
    g_Fields[PASSWORD][0] = 0;
}

bool IsEntered() {
    if (!g_bEntered)
        return false;
    g_bEntered = false;
    str::Copy(g_Fields[g_Field], g_Text, kLongest + 1);
    g_Text[0] = 0;
    g_Next = g_Field + 1;
    return true;
}

void Restore() {
    g_Next = g_Field;
    g_Text[0] = 0;
}

void ChangeCase() {
    g_bSmall = !g_bSmall;
    if (g_pEntry)
        g_pEntry->SetSmallLetters(g_bSmall);
}

static CUIStaticTextControl *AsText(CUIControl *pControl) {
    return static_cast<CUIStaticTextControl *>(pControl);
}

static void Place(CUIControl *pControl, float x, float y) {
    ZeroVector3 pos(x, y, 0.0f);
    pControl->SetPosition(pos);
}

static CUIControl *Copy(CUIControl *pFrom) {
    CUIControl *pTo = CUIMenuManager::CreateControl(pFrom->GetType());
    pFrom->Duplicate(pTo);
    return pTo;
}

static void SelectionUpdate(unsigned int, CUIControl *pControl, bool, unsigned int times) {
    if (times == 0)
        static_cast<CUIMenuItemList *>(pControl)->SetSelectedItem(g_Next);
}

static void EntryUpdate(unsigned int, CUIControl *pControl, bool, unsigned int times) {
    str::Copy(g_Shown, g_Field == PASSWORD ? Hidden(g_Text, true) : g_Text, kLongest + 1);
    if (times != 0)
        return;
    g_pEntry = static_cast<CUITextEntryControl *>(pControl);
    g_pEntry->SetFirstTimeFlag(false);  // it goes on with what is there
    g_pEntry->SetSmallLetters(g_bSmall);
}

// Name, password | sign in, create, and what became of it
static void AddAccountPage(CUIMenu *pFrom, CUIControl *pLine) {
    auto *pMenu = new CUIMenu;
    pFrom->Duplicate(pMenu);
    pMenu->SetNameCRC(CRC("AccountUI"));
    CUIControl *pBack = pMenu->GetChild(0);
    AsText(pBack->GetChild(0))->SetKeyCRC(CRC("ui.port.account.heading"));
    CUIStaticTextControl *pStatus = AsText(Copy(pLine));
    pStatus->SetTextCallback(StatusText);
    pStatus->SetTextWrapFlag(true);
    pStatus->SetMaxPixelsOnALine(600);
    Place(pStatus, 320.0f, 275.0f);
    pBack->AddChild(pStatus);

    CUIMenuItemList *pList = pMenu->GetMenuItemList();
    static constexpr struct {
        const char *name, *label;
        const wchar *(*text)(CRC);
    } ITEMS[] = {{"Name", "ui.port.account.name", NameText}, {"Password", "ui.port.account.password", PasswordText},
            {"SignIn", "ui.port.account.signin", nullptr}, {"Create", "ui.port.account.create", nullptr},
            {"Discord", "ui.port.discord.join", nullptr}};
    while (pList->_ControlList.count > static_cast<int>(std::size(ITEMS)))
        port_menus::Drop(pList, pList->GetChild(pList->_ControlList.count - 1));
    CUIControl *pField = Copy(pList->GetChild(0));
    pList->RemoveAllChildren();
    for (const auto &item : ITEMS) {
        CUIControl *pItem = Copy(pField);
        pItem->SetNameCRC(CRC(item.name));
        CUIStaticTextControl *pLabel = AsText(pItem->GetChild(0));
        pLabel->SetKeyCRC(CRC(item.label));
        CUIControl *pValue = pItem->GetChild(1);
        pValue->SetUpdateCallback(nullptr);
        if (item.text) {
            port_menus::Drop(pValue, pValue->GetChild(1));  // the arrows
            port_menus::Drop(pValue, pValue->GetChild(0));
            CUIStaticTextControl *pText = AsText(pValue->GetChild(0));
            pText->SetTextCallback(item.text);
            pText->SetHorizJustification(1);
            Place(pText, 0.0f, 0.0f);
            Place(pLabel, -110.0f, 0.0f);
            Place(pValue, -100.0f, 0.0f);
        } else {
            port_menus::Drop(pItem, pValue);
            pLabel->SetHorizJustification(0);
            Place(pLabel, 0.0f, 10.0f);
        }
        pList->AddChild(pItem);
    }
    delete pField;
    pList->_itemsInColumn = pList->_ControlList.count;
    Place(pList, 320.0f, 115.0f);
    pList->SetUpdateCallback(SelectionUpdate);
    CUIMenuManager::Get().AddMenu(pMenu);
}

static void AddTextPage(CUIMenu *pFrom) {
    auto *pMenu = new CUIMenu;
    pFrom->Duplicate(pMenu);
    pMenu->SetNameCRC(CRC("AccountTextUI"));
    CUIControl *pBack = pMenu->GetChild(0);
    AsText(pBack->GetChild(0))->SetTextCallback(HeadingText);
    AsText(pBack->GetChild(2))->SetKeyCRC(CRC("ui.port.account.write"));
    static_cast<CUIVariableTextControl *>(pBack->GetChild(4))->SetDataKey(CRC("AccountShown"));
    // The original's own copying leaves out what every control has.
    auto *pOld = static_cast<CUITextEntryControl *>(pFrom->GetMenuItemList()->GetChild(0));
    auto *pEntry = static_cast<CUITextEntryControl *>(pMenu->GetMenuItemList()->GetChild(0));
    pOld->CUIControl::DuplicateMembers(pEntry);
    ZeroColor color = pOld->_color;
    pEntry->SetColor(color);
    pEntry->SetSelectedTexture(pOld->GetSelectedTexture());
    pEntry->SetNotSelectedTexture(pOld->GetNotSelectedTexture());
    pEntry->SetFont(pOld->GetFont());
    pEntry->SetDataKeyCRC(CRC("AccountText"));
    pEntry->SetDataLength(kLongest);
    pEntry->SetEnterCallback(Enter);
    pEntry->SetUpdateCallback(EntryUpdate);
    CUIMenuManager::Get().AddMenu(pMenu);
}

void AddMenus() {
    CUIMenu *pChoose = FindMenu(CRC("MPChooseAccountsUI")), *pOptions = FindMenu(CRC("MPOptionsUI"));
    CUIMenu *pProfile = FindMenu(CRC("ProfileCreationUI")), *pDisplay = FindMenu(CRC("VideoOptionsResolutionUI"));
    if (!pChoose || !pOptions || !pProfile || !pDisplay || FindMenu(CRC("AccountUI")))
        return;
    AsText(pChoose->GetMenuItemList()->GetChild(0)->GetChild(0))->SetKeyCRC(CRC("ui.port.account.other"));
    AddTextPage(pProfile);
    AddAccountPage(pDisplay, pProfile->GetChild(0)->GetChild(2));
    CUIMenuItemList *pEntries = pOptions->GetMenuItemList();
    CUIControl *pItem = Copy(pEntries->GetChild(1));
    pItem->SetNameCRC(CRC("SelectAccount"));
    AsText(pItem)->SetKeyCRC(CRC("ui.port.account.select"));
    pEntries->AddChild(pItem);
    pEntries->_itemsInColumn = std::max(pEntries->_itemsInColumn, pEntries->_ControlList.count);
}

}  // namespace fswth::account_menu
