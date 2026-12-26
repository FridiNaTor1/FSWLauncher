#include "fswth/ui/menusystem/DiscordMenu.h"

#include <memory>
#include <string>

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/runtime/prompts.h"
#include "fswth/ui/menusystem/PageDrawing.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "platform/discord_link.h"
#ifdef __vita__
#include "th_discord_qr_vita.h"
#define CARD th_discord_qr_vita
#else
#include "th_discord_qr.h"
#define CARD th_discord_qr
#endif

namespace fswth::discord_menu {
namespace {

constexpr float CARD_X = 190.0f, CARD_Y = 247.0f, CARD_HEIGHT = 322.0f, LIST_X = 465.0f, LIST_Y = 175.0f;

bool g_bShown, g_bFailed;
std::unique_ptr<ZeroTexGroup> g_pCard;

void RenderCard(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    if (g_bShown && !g_pCard) {
        g_pCard = std::make_unique<ZeroTexGroup>();
        prompts::ReadPicture(*g_pCard, CARD, sizeof CARD);
    }
    const ZeroSurface *const pSurface = g_pCard ? g_pCard->_pTextures[0] : nullptr;
    if (!pSurface)
        return;
    const float width = CARD_HEIGHT * static_cast<float>(pSurface->GetWidth()) / static_cast<float>(pSurface->GetHeight());
    page_drawing::Fill(LIST_X - 125.0f, LIST_Y - 25.0f, 250.0f, 140.0f, page_drawing::SHADE);
    page_drawing::Picture(g_pCard.get(), CARD_X, CARD_Y, width, CARD_HEIGHT);
}

void UpdateFailed(unsigned int, CUIControl *, bool, unsigned int) {
    g_bFailed |= fsw::discord::TakeFailure();
}

const wchar *FailedText(CRC) {
    static std::u16string text;
    text = g_bFailed ? page_drawing::Get("ui.port.discord.failed") : u"";
    return text.c_str();
}

bool CanOpen(unsigned int, CUIControl *) {
    return fsw::discord::CanOpenLinks();
}

}  // namespace

void AddMenu() {
    using namespace port_menus;
    CUIMenu *const pMenu = MakePage(CRC("DiscordUI"), CRC("ui.port.discord.join"), false);
    if (!pMenu)
        return;
    auto *const pCard = new CUIControl;
    pCard->SetVisibleFlag(1);
    pCard->SetRenderCallback(RenderCard);
    pMenu->GetChild(0)->AddChild(pCard);
    CUIStaticTextControl *const pFailed = MakeText(CRC("text"));
    pFailed->SetTextCallback(FailedText);
    pFailed->SetUpdateCallback(UpdateFailed);
    pFailed->SetTextWrapFlag(true);
    pFailed->SetMaxPixelsOnALine(230);
    pFailed->SetHorizJustification(0);
    Place(pFailed, LIST_X, LIST_Y + 65.0f);
    pMenu->AddChild(pFailed);
    CUIMenuItemList *const pList = pMenu->GetMenuItemList();
    Place(pList, LIST_X, LIST_Y);
    CUIControl *const pOpen = MakeEntry(CRC("OpenLink"), CRC("ui.port.discord.open"));
    pOpen->SetVisibleCallback(CanOpen);
    pOpen->SetVisibleFlag(1);
    pList->AddChild(pOpen);
    pList->AddChild(MakeEntry(CRC("Back"), CRC("ui.port.discord.back")));
    for (int i = 0; i < pList->_ControlList.count; i++) {
        AsText(pList->GetChild(i)->GetChild(0))->SetHorizJustification(0);
        Place(pList->GetChild(i)->GetChild(0), 0.0f, 0.0f);
    }
    CUIMenuManager::Get().AddMenu(pMenu);
}

void SetShown(bool bShown) {
    if (bShown == g_bShown)
        return;
    g_bShown = bShown;
    g_bFailed = false;
    fsw::discord::TakeFailure();  // of an earlier visit
    if (CUIMenu *const pMenu = bShown ? FindMenu(CRC("DiscordUI")) : nullptr)
        pMenu->GetMenuItemList()->SetSelectedItem(fsw::discord::CanOpenLinks() ? OPEN : BACK);
    if (!bShown && g_pCard) {
        delete g_pCard->_pTextures[0];
        g_pCard.reset();
    }
}

}  // namespace fswth::discord_menu
