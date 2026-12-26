#include "ui/live_menu.h"
#include "ui/friends_menu.h"
#include "ui/ui_menu.h"
#include "ui/ui_core.h"
#include "ui/profile.h"
#include "ui/shell.h"
#include "network/session.h"
#include "network/trade.h"
#include "interface/crc.h"
#include "main/level.h"
#include "mmi/system.h"
#include "render/frame_layout.h"
#include "ui/ui_kbm.h"

#include <cmath>
#include <deque>
#include <vector>

namespace ui::live {
namespace {
uint32_t Crc(const char* s) { return CalcStrCRC(s); }
CUIControl* Ctl(const char* name) { return MenuManager()->FindControl(Crc(name)); }
void SetInt(CUIControl* c, const char* prop, int v) {
    if (c) c->SetProperty(Crc(prop), v);
}
void SetCrc(CUIControl* c, const char* prop, const char* name) { SetInt(c, prop, int(Crc(name))); }
void Message(const char* key) { UIMessageBox(0, Crc(key), 1); }
void LegendOff(const char* buttons) {
    if (CUIMenu* m = MenuManager()->GetCurrMenu()) {
        CVariant v;
        v.SetCRC(Crc(buttons));
        m->SetProperty(Crc("GlobalButtonLegendOff"), v);
    }
}

// CUILiveManager +8 sender, +0xa completed, +0xb failed, +0xc waiting
// for the accept, +0x18 the file name.
struct State {
    bool sender = false, completed = false, failed = false, waiting = false;
    std::string name;
};
State live;

fsw::coop::Trade* Net() { return fsw::coop::CurrentTrade(); }

void SessionCleanup() { live.waiting = false; }  // TradeSessionCleanup 0x1df4a0

void TradeCompleted() {
    live.completed = true;
    SessionCleanup();
    if (!live.sender) {
        // Signature::Validate and CMemcardManager::WriteUserReplay.
        auto* trade = Net();
        const auto bytes = trade ? trade->takeReceived() : std::string{};
        CLoadSaveFile file;
        const char* profile = SelectedReplayProfile();
        const bool decoded = profile && !bytes.empty() &&
                             CLoadSaveManager::DecodeUserReplay({bytes.begin(), bytes.end()}, file);
        const auto saved = decoded ? UserReplayFiles().SaveUserReplay(profile, live.name, file, true)
                                   : CLoadSaveManager::SaveResult::Failed;
        const bool ok = saved == CLoadSaveManager::SaveResult::Saved;
        MMI::BootLog("Co-op trade: received %s (%zu bytes)%s", live.name.c_str(), bytes.size(),
                     ok ? "" : ", not saved");
        if (!ok) {
            // the profile's 64 named replays are taken: NoSpace, as for a full memory card
            Message(saved == CLoadSaveManager::SaveResult::Full ? "menu.XBoxLive.Trade.NoSpace"
                                                                : "menu.XBoxLive.Trade.Fail");
            return;
        }
    } else {
        MMI::BootLog("Co-op trade: sent %s", live.name.c_str());
    }
    Message("menu.XBoxLive.Trade.Success");
}

void TradeFailed() {
    SessionCleanup();
    MMI::BootLog("Co-op trade failed");
    Message("menu.XBoxLive.Trade.Fail");
    live.failed = true;
}

void OpenProgress() {
    MenuManager()->LaunchMenu(Crc("TradeProgressMenu"), 0, 0, 1);
    LegendOff("B");
}

// TradeSenderWaitingAcceptCancel 0x1dece8
void WaitingCancel() {
    live.waiting = false;
    CancelTrade();
    if (MenuManager()->GetMenuCount() > 1) MenuManager()->GoBackAMenu(true);
}

// TradeSenderWaitingAcceptUpdate 0x1ded60
void WaitingUpdate() {
    auto* trade = Net();
    using Status = fsw::coop::Trade::Status;
    const auto status = trade ? trade->status() : Status::Idle;
    if (status == Status::Transferring || status == Status::Done) {
        if (trade->progress() > 0.0001f || status == Status::Done) {
            live.waiting = false;
            UIMessageBoxClose();
            OpenProgress();
        }
        return;
    }
    live.waiting = false;
    UIMessageBoxClose();
    SessionCleanup();
    Message("menu.XBoxLive.Trade.Unable");
    live.failed = true;
}

// TradeSessionInit 0x1df510. False sets the message to show.
bool SessionInit(int index, const char*& message) {
    live.completed = live.failed = false;
    auto* trade = Net();
    message = "menu.XBoxLive.Trade.Fail";
    if (!trade) return false;
    if (!live.sender) {
        if (!trade->offerPending()) return false;
        return fsw::coop::AcceptTrade();
    }
    message = "menu.XBoxLive.Trade.Unable";
    CLoadSaveFile file;
    const char* profile = SelectedReplayProfile();
    auto& files = UserReplayFiles();
    if (!profile || index < 0 || size_t(index) >= files.UserReplays().size() ||
        !files.OpenUserReplay(profile, index, file))
        return false;
    live.name = files.UserReplays()[size_t(index)];
    const auto bytes = file.EncodeReplay();
    if (bytes.empty() || bytes.size() > fsw::coop::Trade::maxSize) return false;
    if (!fsw::coop::Active()) {
        MenuManager()->GoBackAMenu(false);
        message = "menu.XBoxLive.Trade.MustConnect";
        return false;
    }
    if (trade->offerPending()) return false;
    MMI::BootLog("Co-op trade: offering %s (%zu bytes)", live.name.c_str(), bytes.size());
    return fsw::coop::InitiateTrade({bytes.begin(), bytes.end()}, live.name);
}

// TradeTransfer 0x1def30 (the sender's file is the list entry).
void TradeTransfer(int index) {
    const char* message = nullptr;
    if (!SessionInit(index, message)) {
        Message(message);
        return;
    }
    if (!live.sender) {
        OpenProgress();
        return;
    }
    live.waiting = true;
    UIMessageBox(0, Crc("menu.XBoxLive.Trade.WaintingAccept"), 2, {}, WaitingCancel, WaitingUpdate);
}

int IndexOf(const std::string& name) {
    const auto& names = UserReplayFiles().UserReplays();
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i] == name) return int(i);
    return -1;
}

CUIControl* AddButton(CUIMenu& menu, const CUIControl& style, const char* id, const char* function,
                      const char* text, float y) {
    auto copy = style.Clone();
    auto* button = copy.get();
    button->crc = Crc(id);
    SetCrc(button, "Function", function);
    SetCrc(button, "Text", text);
    button->SetProperty(Crc("YPos"), y);
    menu.controls.emplace_back(button->crc, std::move(copy));
    return button;
}
}  // namespace

void TradeSavedReplay(std::string savedName) {
    live.sender = true;
    if (!fsw::coop::Active()) {
        Message("menu.XBoxLive.Trade.MustConnect");
        return;
    }
    live.completed = live.failed = false;
    SessionCleanup();
    while (MenuManager()->GetMenuCount() >= 2) MenuManager()->GoBackAMenu(true);
    UserReplayFiles().UpdateUserSavedFileList(SelectedReplayProfile());
    TradeTransfer(IndexOf(savedName));
}

void Trade() {
    if (!fsw::coop::Active()) {
        Message("menu.XBoxLive.Trade.MustConnect");
        return;
    }
    live.completed = live.failed = false;
    SessionCleanup();
    if (live.sender) {
        // TradeLaunchReplayList 0x1df208
        ListReplaysFor(TradeTransfer);
        return;
    }
    auto* trade = Net();
    if (!trade || !trade->offerPending()) return;
    live.name = trade->offeredName();
    // The PAL build declines here (NoSpace / MaxReached). The port
    // accepts as TradeTransfer does on a console that can store the
    // file. A profile keeps one replay: confirm replacing it first.
    if (!SelectedReplayProfile()) {
        fsw::coop::CancelTrade();
        Message("menu.XBoxLive.Trade.NoSpace");
        return;
    }
    UserReplayFiles().UpdateUserSavedFileList(SelectedReplayProfile());
    if (!UserReplayFiles().UserReplays().empty()) {
        UIMessageBox(0, Crc("menu.warnings.replay.overwriteWarning"), 0x4c, [] { TradeTransfer(-1); });
        return;
    }
    TradeTransfer(-1);
}

void CancelTrade() {
    fsw::coop::CancelTrade();
    SessionCleanup();
}

void UpdateTradeButton() {
    auto* trade = Net();
    const bool available = trade && trade->offerPending() && !trade->sending();
    live.sender = !available;
    if (auto* button = Ctl("TradeButton"))
        SetCrc(button, "Text", available ? "menu.XBoxLive.General.MyLiveMenu.AcceptTrade"
                                         : "menu.XBoxLive.General.MyLiveMenu.Trade");
}

void LoadMyLive() {
    if (!fsw::coop::Active() || !MenuManager()->LaunchMenu(Crc("MyLiveMenu"), 0, 0, 1)) return;
    CUIMenu* menu = MenuManager()->GetCurrMenu();
    if (!menu) return;
    // The friends list (WarriorSpy accounts; LAN and ad hoc show the sign-in message). Appear offline is the
    // account menu's choice at sign-in, so its selector stays hidden.
    SetInt(Ctl("AppearOnlineButton"), "Hidden", 1);
    SetCrc(Ctl("FriendsListButton"), "UpControl", "TradeButton");
    SetCrc(Ctl("TradeButton"), "DownControl", "FriendsListButton");
    menu->backFunction = 0;  // SAVE_OPTIONS writes the hidden appearance
    UpdateTradeButton();
    MenuManager()->SetFocus(Crc("FriendsListButton"));
}

// The PAL pause menu has no entry for the online options. Add one below
// the last button in the same style.
void AddMyLiveButton() {
    CUIMenu* menu = MenuManager()->GetCurrMenu();
    // Port: a solo mission has the friends list alone, for a player who is signed in.
    const auto* service = ui::friends::GetBackend();
    const bool friends = !fsw::coop::Active() && service &&
                         service->availability() == ui::friends::Backend::Availability::Ready;
    if (!menu || (!fsw::coop::Active() && !friends) || menu->FindControl(Crc("MyLiveButton"))) return;
    CUIControl* first = menu->FindControl(Crc("ResumeButton"));
    CUIControl* second = menu->FindControl(Crc("OptionsButton"));
    CUIControl* last = menu->FindControl(Crc("RetreatButton"));
    if (!first || !second || !last) return;
    const char* below = "RetreatButton";
    if (CUIControl* exit = menu->FindControl(Crc("ExitButton")); exit && !exit->hidden) {
        last = exit;
        below = "ExitButton";
    }
    const float step = second->yPos - first->yPos;
    auto* button = AddButton(*menu, *last, "MyLiveButton", friends ? "FRIENDS_LIST" : "LOAD_MYLIVE",
                             friends ? "menu.XBoxLive.General.MyLiveMenu.FriendsList" : "menu.InGame.PauseMenu.MyLive",
                             last->yPos + step);
    SetCrc(button, "UpControl", below);
    SetCrc(button, "DownControl", "ResumeButton");
    SetCrc(last, "DownControl", "MyLiveButton");
    SetCrc(first, "UpControl", "MyLiveButton");
}

void Update() {
    ui::friends::Update();  // CUIFriendsManager::Update
    // TradeUpdate 0x1de798
    if (MenuManager()->GetCurrentMenuCRC() != Crc("TradeProgressMenu") || live.completed || live.failed) return;
    using Status = fsw::coop::Trade::Status;
    auto* trade = Net();
    const auto status = trade ? trade->status() : Status::Failed;
    float value = 0;
    if (status == Status::Transferring) value = trade->progress();
    else if (status == Status::Done) value = 1;
    if (auto* bar = Ctl("TradeProgressBar")) bar->SetValueFloat(value);
    if (status == Status::Done) {
        MenuManager()->GoBackAMenu(true);
        TradeCompleted();
    } else if (status != Status::Transferring) {
        MenuManager()->GoBackAMenu(true);
        TradeFailed();
    }
}

namespace {
// CUIRecentPlayersManager: entries +0x30 (0x38 bytes each), count +0x298,
// the selection +0 and the action menu's name +4 / mute flag +0x24.
std::deque<std::u16string> recent;
size_t selectedPlayer = 0;
char selectedName[33] = {};
int selectedMute = 0;

std::string Narrow(const std::u16string& name) {
    std::string out;
    for (const auto c : name) out.push_back(c < 0x100 ? char(c) : '?');
    return out;
}

void RegisterData() {
    static bool done = false;
    if (done) return;
    done = true;
    DataRegistry()->UIRegisterString("SelectedPlayerName", selectedName);
    DataRegistry()->UIRegisterInt("SelectedPlayerMute", &selectedMute);
}

// MuteUnMute 0x1eb278 (the selector's left / right)
void MuteUnMute() {
    if (selectedPlayer >= recent.size()) return;
    const bool muted = !fsw::coop::Muted(recent[selectedPlayer]);
    selectedMute = muted;
    fsw::coop::SetMuted(recent[selectedPlayer], muted);
    MMI::BootLog("Recent players: %s %s", selectedName, muted ? "muted" : "audible");
}

// UpdateRecentPlayersActionMenu 0x1e95f0 with SetupMuteButton 0x1e97a8.
void UpdateActionMenu() {
    if (selectedPlayer >= recent.size()) {
        MenuManager()->GoBackAMenu(true);
        return;
    }
    std::snprintf(selectedName, sizeof selectedName, "%s", Narrow(recent[selectedPlayer]).c_str());
    // SetupFeedBackButton: Xbox Live feedback, which WarriorSpy does not have.
    SetInt(Ctl("PlayerFeedBackButton"), "Hidden", 1);
    auto* mute = dynamic_cast<CUISelectorControl*>(Ctl("MuteButton"));
    if (!mute) return ui::friends::SetupInviteButtons(selectedName);
    selectedMute = fsw::coop::Muted(recent[selectedPlayer]);
    SetInt(mute, "DeleteItems", 1);
    for (const char* key : {"menu.XBoxLive.XBoxLiveLogin.OnlineOptionsMenu.Audible",
                            "menu.XBoxLive.XBoxLiveLogin.OnlineOptionsMenu.Muted"}) {
        SetCrc(mute, "AppendItem", key);
        SetInt(mute, "AddImage", 0);
        SetInt(mute, "AddString", 0);
        SetInt(mute, "AddMenu", 0);
    }
    SetInt(mute, "LeftActive", 1);
    SetInt(mute, "RightActive", 1);
    mute->cbLeft.fn = mute->cbRight.fn = MuteUnMute;
    mute->Initialise();
    SetInt(mute, "UpControl", 0);
    SetInt(mute, "DownControl", 0);
    ui::friends::SetupInviteButtons(selectedName);  // SetupInviteButtons 0x1e9b10
    MenuManager()->SetFocus(Crc("MuteButton"));
}

// RecentPlayersAction 0x1e9540 (the list's A)
void RecentPlayersAction(int index) {
    if (index < 0 || size_t(index) >= recent.size()) return;
    selectedPlayer = size_t(index);
    if (!MenuManager()->LaunchMenu(Crc("RecentPlayersActionMenu"), 0, 0, 1)) return;
    UpdateActionMenu();
}

// CHUDLiveMessageIndicator: +0x10 a new message (shown for +0x100 = 10 s), +0x70 a pending one, +0xa0 a game
// invite, +0x40 the voice icon, +0xd0 the trade offer.
struct Indicator {
    CUIIcon3D voice, trade, message, pending, invite;
    bool initialized = false;
    TradeBlink blink;
    float newTime = 0;
    bool newDone = true;                       // +0x108
    bool showPending = false, showInvite = false;  // !+0x10b, !+0x10a
};
Indicator indicator;
}  // namespace

// AddPlayer 0x1e9220 / AddToList 0x1ebe40: a known name moves to the top.
void AddRecentPlayer(const std::u16string& name) {
    if (name.empty()) return;
    std::erase(recent, name);
    recent.push_front(name);
    if (recent.size() > 11) recent.pop_back();
    selectedPlayer = 0;
}

void RecentPlayersList() {
    RegisterData();
    if (recent.empty()) {
        Message("menu.XboxLive.RecentPlayers.General.NoRecent");
        return;
    }
    if (!MenuManager()->LaunchMenu(Crc("RecentPlayersListMenu"), 0, 0, 1)) return;
    auto* list = dynamic_cast<CUIListBoxControl*>(Ctl("RecentPlayersListButton"));
    if (!list) {
        MenuManager()->GoBackAMenu(true);
        return;
    }
    // Update 0x1e8b30 fills the list, newest first.
    SetInt(list, "DeleteItems", 0);
    // 0x1e8fec: voice on uses 7, muted uses 8 and absent uses 0.
    // The local mute list overrides the partner's reported state.
    const bool active = fsw::coop::Active();
    for (const auto& name : recent) {
        const bool vr = active && name==fsw::coop::Teammate() && fsw::coop::PartnerVR();
        list->SetProperty(Crc("AppendItem"), ((vr ? "[VR] " : "") + Narrow(name)).c_str());
        int icon = 0;
        if (active && name == fsw::coop::Teammate() && fsw::coop::PartnerVoice()) icon = fsw::coop::PartnerVoice() == 1 ? 7 : 8;
        if (fsw::coop::Muted(name)) icon = 8;
        SetInt(list, "SetIcon", ui::friends::RecentIcon(Narrow(name)));
        SetInt(list, "SetIcon2", icon);
    }
    SetInt(list, "CurrentSelectedItem", int(std::min(selectedPlayer, recent.size() - 1)));
    SetInt(list, "AActive", 1);
    list->cbA.fn = [list] { RecentPlayersAction(list->selected); };
}

bool TradeBlink::Visible() const { return std::fmod(elapsed, .8f) < .4f; }

void ResetIndicator() {
    // Initialise 0x2020f8 runs for every mission. A same-level reload
    // also invalidates the surface pointers cached by CUIIcon::Load.
    indicator = Indicator{};
}

// The messages are WarriorSpy friend requests and game invites (ui/friends_menu.h; the PAL build's
// HasPendingMessages / HasNewPendingMessages 0x222918 / 0x222938 and HasFriendInvite 0x1d2c00 always return false).
// WarriorSpy room chat is separate from these account notifications.
void UpdateIndicator(float dt) {  // 0x201e38
    auto& ind = indicator;
    const auto* trade = fsw::coop::CurrentTrade();
    ind.blink.Update(dt, trade && trade->offerPending());
    ui::friends::Watch();
    if (!ind.newDone) {
        ind.newTime += dt;
        if (ind.newTime >= 10) ind.newDone = true;
    } else if (ui::friends::TakeNewMessage()) {  // DoIHaveAMessage
        ind.newDone = false;
        ind.newTime = 0;
    }
    // ShowPendingMessage 0x1d2b80: signed in, a menu open, a pending message.
    ind.showPending = ind.newDone && MenuManager()->GetCurrMenu() && ui::friends::PendingMessage();
    ind.showInvite = ind.newDone && !ind.showPending && ui::friends::FriendInvite();
}

void RenderIndicator() {
    auto& ind = indicator;
    const auto* trade = fsw::coop::CurrentTrade();
    // CUIIcon::Load uses the install's voice / message icons and shared trade art.
    if (!ind.initialized) {
        ind.initialized = true;
        for (auto* icon : {&ind.voice, &ind.trade, &ind.message, &ind.pending, &ind.invite}) {
            icon->width = ui::ConvertWidth(.05f);
            icon->height = ui::ConvertHeight(.05f);
        }
        ind.voice.Load("voice.tga");
        ind.trade.Load("TradeAvailable.tga");
        ind.trade.colour = 0xdcffffffu;
        ind.message.Load("message.tga");
        ind.pending.Load("message.tga");
        ind.invite.Load("FriendInviteReceived.tga");
    }
    // Initialise 0x2020f8: the message and invite icons at x 0.16.
    const bool showMessage = !ind.newDone;
    for (auto [icon, shown] : {std::pair{&ind.message, showMessage}, std::pair{&ind.pending, showMessage || ind.showPending},
                               std::pair{&ind.invite, ind.showInvite}}) {
        if (!shown || !icon->HasImage()) continue;
        auto pos = ui::Convert(.16f, .105f);
        icon->SetPos(pos);
        icon->Submit(false, false, false);
    }
    // Port: beside a new message's icon, who it is from and where to answer it.
    if (showMessage) {
        const auto text = ui::friends::NewMessageText(), hint = ui::friends::NewMessageHint();
        const auto font = FontSysGetFont(Crc("OCRAEXT12"));
        if (font.font && !text.empty()) {
            const float xs = ui::ConvertPixelWidth(1), ys = ui::ConvertPixelHeight(1);
            const float line = float(font.font->headerByte(5)) * ys;
            const auto at = ui::Convert(.16f + .06f, .105f);
            float y = at.y + ind.message.height * .5f - line * (hint.empty() ? .5f : 1.f);
            for (const auto* part : {&text, &hint}) {
                if (!part->empty()) DrawText(font, xs, ys, xs + xs, at.x, y, part->c_str(), part->size(), 0xffffffff);
                y += line;
            }
        }
    }
    if (!fsw::coop::Active()) return;
    if (fsw::coop::PeerTalking()) {
        // On the recent players list at gp-0x7270 / gp-0x726c (0.2, 0.39).
        const bool list = MenuManager()->GetCurrentMenuCRC() == Crc("RecentPlayersListMenu");
        auto pos = list ? ui::Convert(.2f, .39f) : ui::Convert(.1f, .105f);
        ind.voice.SetPos(pos);
        ind.voice.Submit(false, false, false);
    }
    if (trade && trade->offerPending() && trade->status() != fsw::coop::Trade::Status::Transferring && ind.blink.Visible()) {
        auto pos = ui::Convert(.1f + 2 * (.05f + .01f), .105f);
        ind.trade.SetPos(pos);
        ind.trade.Submit(false, false, false);
    }
}
}  // namespace ui::live
