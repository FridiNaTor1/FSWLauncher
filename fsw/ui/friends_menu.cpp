#include "ui/friends_menu.h"
#include "dev_switch.h"
#include "ui/ui_menu.h"
#include "ui/ui_core.h"
#include "ui/shell.h"
#include "interface/crc.h"
#include "main/level.h"
#include "main/location.h"
#include "mmi/system.h"
#include "main/menu_text.h"
#include "main/settings.h"
#include "network/session.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <set>
#include <utility>

namespace ui::friends {
using namespace fsw::friends;

namespace {
Backend* gBackend = nullptr;

uint32_t Crc(const char* s) { return CalcStrCRC(s); }
CUIControl* Ctl(const char* name) { return MenuManager()->FindControl(Crc(name)); }
void SetInt(CUIControl* c, const char* prop, int v) {
    if (c) c->SetProperty(Crc(prop), v);
}
std::u16string Wide(std::string_view s) { return {s.begin(), s.end()}; }
std::u16string Text(const char* key) {
    const auto crc = Crc(key);
    return LocationStringExists(crc) ? std::u16string(LocationGetString(crc)) : std::u16string();
}
bool CurrentIs(const char* menu) { return MenuManager()->GetCurrentMenuCRC() == Crc(menu); }

// CUIErrorHandler::SetError: the table at 0x1d75e0 names one message per code.
void Error(const char* key) { UIMessageBox(0, Crc(key), 1); }

// UIMessageBoxOverrideBodyText: the box's body with %1 (and %2) filled in.
void OverrideBody(const char* key, const std::u16string& a, const std::u16string& b = {}) {
    char16_t text[400] = {};
    const char16_t* args[] = {a.c_str(), b.c_str()};
    if (!LocationStringExists(Crc(key)) ||
        !LocationFormatStringArray(text, 400, LocationGetString(Crc(key)), args, b.empty() ? 1 : 2))
        return;
    // UIMessageBoxOverrideBodyText 0x1e7060. A box opened with a zero
    // body key hides the label until the formatted text is installed.
    auto* box = MenuManager()->GetCurrMenu();
    auto* line = box ? box->FindControl(Crc("TheText")) : nullptr;
    if (!line) return;
    SetInt(line, "Text", 0);
    line->SetPropertyW(Crc("Text"), text);
    SetInt(line, "Hidden", 0);
    if (std::char_traits<char16_t>::length(text) > 120) {
        line->SetProperty(Crc("YPos"), .3f);
        if (auto* header = box->FindControl(Crc("TheHeader"))) header->SetProperty(Crc("YPos"), .25f);
    }
}

// CUIFriendsManager: entries +8 (0x38 bytes: XUID, name, state), +0 the selection, +4 the count, +0x15e8 /
// +0x15e9 the menus were / are open. CUILiveManager +4: how the list was opened (1 friends list, 2 select partner).
struct Manager {
    std::vector<Entry> entries;
    int selected = 0;
    bool active = false, wasActive = false;
    int mode = 0;
    // The indicator's inputs: requests / invites already seen, a new one since the last check.
    std::set<int> seen;
    bool newMessage = false, known = false;
    int newId = 0;             // who the newest message is from
    bool newInvite = false;    // and whether it is an invite to a game
    std::u16string newName;
    unsigned revision = 0;     // the list these were read from (Backend::revision)
    bool pending = false, invite = false;
};
Manager m;

const Entry* Selected() {
    return m.selected >= 0 && size_t(m.selected) < m.entries.size() ? &m.entries[size_t(m.selected)] : nullptr;
}
std::u16string SelectedName() {
    const auto* e = Selected();
    return e ? Wide(e->name) : std::u16string();
}
// GetFriend 0x1d8be0: the current entry of a friend by XUID.
std::optional<Entry> Fresh(int id) {
    if (!gBackend) return std::nullopt;
    for (auto& e : gBackend->list())
        if (e.id == id) return e;
    return std::nullopt;
}
bool InShell() { return CSettings::Get()->inShell && !fsw::coop::Active(); }  // CSettings +0x1019

void Send(const std::string& line) {
    if (gBackend && !line.empty()) gBackend->command(line);
}

void FriendActions(bool zoom);
void UpdateFriendsActionsButtons();
void AwaitTicket(int id, const std::string& host);

// Port: X on the list asks for a name with the account keyboard (GSUserMenu) and sends a friend request.
void AddByName() {
    if (!gBackend) return;
    gBackend->askName([](std::string name) {
        if (name.empty()) return;
        const auto line = AddCommand(name);
        if (line.empty()) return Error("Menu.Error.FailedAddasFriend");
        Send(line);
    });
}

// UpdateFriendsActions 0x1d9578: the selected friend changed while its action menu is open.
void UpdateFriendsActions() {
    MenuManager()->GoBackAMenu(false);
    FriendActions(false);
}

void UpdateFriendsList() {  // 0x1d8f50
    if (!m.active || !CurrentIs("FriendsListMenu")) return;
    auto* list = dynamic_cast<CUIListBoxControl*>(Ctl("FriendsList"));
    if (list) {
        m.selected = list->selected;
        SetInt(list, "DeleteItems", 0);
        for (const auto& e : m.entries) {
            list->SetProperty(Crc("AppendItem"), e.name.c_str());
            const auto icons = ListIcons(e.flags, gBackend && gBackend->muted(e.name));
            SetInt(list, "SetIcon", icons.icon);
            SetInt(list, "SetIcon2", icons.icon2);
        }
        SetInt(list, "CurrentSelectedItem", m.selected);
        if (m.mode != 0) {
            SetInt(list, "AActive", 1);
            list->cbA.fn = [list] {  // CUIFriendsManagerHelper::FriendActions 0x48fe20
                m.selected = list->selected;
                FriendActions(true);
            };
        }
        // Port: X adds a friend by name (the original had no search on this console).
        SetInt(list, "XActive", 1);
        list->cbX.fn = AddByName;
    }
    std::u16string state;
    if (const auto* e = Selected()) state = StateText(e->flags, Where(*e));
    else state = Text("menu.XBoxLive.Friends.General.NoFriends");
    if (auto* line = Ctl("FriendState")) {
        line->SetProperty(Crc("Text"), 0);
        line->SetPropertyW(Crc("Text"), state.c_str());
    }
}

void DisableAllButtons() {  // 0x1d97f8
    for (const char* id : {"Button1", "Button2", "Button3", "Button4", "Button5"})
        if (auto* b = Ctl(id)) {
            SetInt(b, "Hidden", 1);
            SetInt(b, "Enabled", 0);
            SetInt(b, "AActive", 0);
        }
}

// The confirmations (menu.globals.confirmation header, 0x4c: Yes / No, No focused) with the name as %1.
void Confirm(const char* key, std::function<void()> yes, std::function<void()> no = {}) {
    UIMessageBox(Crc("menu.globals.confirmation"), Crc(key), 0x4c, std::move(yes), std::move(no));
    OverrideBody(key, SelectedName());
}

// After an action: Update(); [GoBackAMenu x2;] GetFriendsList().
void Refresh(int back) {
    Update();
    for (int i = 0; i < back; ++i) MenuManager()->GoBackAMenu(true);
    GetFriendsList();
}

// JoinFriendsGame 0x1da0f0 / AcceptGameInvite 0x1dac20: "join %1?" (in a mission: all progress is lost).
void ConfirmJoin(std::function<void()> yes) {
    const char* key = InShell() ? "menu.warnings.xlive.inshellAcceptInviteConfirmation"
                                : "menu.warnings.xlive.ingameAcceptInviteConfirmation";
    UIMessageBox(0, 0, 0x4c, std::move(yes));
    OverrideBody(key, SelectedName());
}

// The rest of ConfirmedJoinFriendsGame / ConfirmedAcceptGameInvite: CNetManager::EndInternetGame in a mission
// (the port: the mission ends as Retreat does; the lobby joins on its return), CLiveManager::JoinFriendsGame,
// the friends menus close (GoBackAMenu x3) and "Joining..." (the lobby's busy line).
void JoinRoom(const std::string& host, const std::string& token) {
    if (!gBackend) return;
    gBackend->join(host, token);
    MMI::BootLog("Friends: joining %s's game%s", host.c_str(), token.empty() ? "" : " (invite)");
    if (!InShell()) {
        ExitOnlineMission();
        return;
    }
    for (int i = 0; i < 3 && (CurrentIs("FriendsActionMenu") || CurrentIs("FriendsListMenu") ||
                              CurrentIs("MessageBoxMenu"));
         ++i)
        MenuManager()->GoBackAMenu(true);
}

void Act(Op op) {
    const auto* e = Selected();
    if (!e) return;
    const int id = e->id;
    const std::string name = e->name;
    switch (op) {
    case Op::Accept:  // AcceptFriendRequest 0x1da5b0
        Send(IdCommand("ACCEPT", id));
        Refresh(0);
        break;
    case Op::Reject:  // RejectFriendRequest 0x1da628 -> ConfirmReject 0x1da728
        Confirm("menu.xlive.friends.rejectconfirm", [id] {
            Send(IdCommand("REJECT", id));
            Refresh(0);
        });
        break;
    case Op::Block:  // PermanentRejectFriendRequest 0x1da7a0 -> ConfirmPermanentReject 0x1da8a0
        Confirm("menu.xlive.friends.blockconfirm", [id] {
            Send(IdCommand("BLOCK", id));
            Refresh(2);
        }, [] {});  // CancelPermanentReject 0x1da968
        break;
    case Op::Withdraw:  // WithdrawFriendRequestConfirmation 0x1da970 -> WithdrawFriendRequest 0x1daa70
    case Op::Remove:
        Confirm("menu.xlive.friends.friendDeleteConfirm", [id] {
            Send(IdCommand("REMOVE", id));
            Refresh(0);
        });
        break;
    case Op::Invite:  // InviteToGame 0x1daaf0
        Send(IdCommand("INVITE", id));
        Refresh(2);
        break;
    case Op::UnInvite:  // UnInviteToGame 0x1dab88
        Send(IdCommand("UNINVITE", id));
        Refresh(2);
        break;
    case Op::AcceptInvite:  // AcceptGameInvite 0x1dac20 -> ConfirmedAcceptGameInvite 0x1dadc8
        ConfirmJoin([id, name] {
            const auto now = Fresh(id);
            // CNetFacade::HasInviteFromFriend
            if (!now || !(now->flags & ReceivedInvite)) {
                UIMessageBox(Crc("menu.warnings.xlive.friendsgamenotfound"), 0, 1);
                return;
            }
            Send(AnswerCommand(id, true));  // the token arrives as 823; the join waits for it (Poll)
            AwaitTicket(id, name);
        });
        break;
    case Op::DeclineInvite:  // RejectGameInvite 0x1db0d8 -> ConfirmedRejectGameInvite 0x1db138
        UIMessageBox(0, Crc("menu.xlive.friends.gameRejectConfirm"), 0x4c, [id] {
            Send(AnswerCommand(id, false));
            Refresh(2);
        });
        break;
    case Op::Join:  // JoinFriendsGame 0x1da0f0 -> ConfirmedJoinFriendsGame 0x1da298
        ConfirmJoin([id, name] {
            const auto now = Fresh(id);
            if (!now || !(now->flags & Joinable)) {
                UIMessageBox(0, Crc("menu.warnings.xlive.friendsGameNotFound"), 1);
                return;
            }
            JoinRoom(name, {});
        });
        break;
    }
}

void UpdateFriendsActionsButtons() {  // 0x1d9c88
    DisableAllButtons();
    const auto* e = Selected();
    if (!e) return;
    const auto actions =
        ActionButtons(e->flags, gBackend && gBackend->inNetworkGame(), gBackend ? gBackend->playerCount() : 0);
    static const char* const ids[] = {"Button1", "Button2", "Button3", "Button4", "Button5"};
    for (size_t i = 0; i < actions.size() && i < 5; ++i) {
        auto* b = Ctl(ids[i]);
        if (!b) continue;
        SetInt(b, "Text", int(Crc(actions[i].text)));
        b->cbA.fn = [op = actions[i].op] { Act(op); };
        SetInt(b, "Hidden", 0);
        SetInt(b, "Enabled", 1);
        SetInt(b, "AActive", 1);
    }
    MenuManager()->SetFocus(Crc("Button1"));
}

void FriendActions(bool zoom) {  // 0x1d9688
    if (m.entries.empty() || m.selected < 0 || size_t(m.selected) >= m.entries.size()) return;
    MenuManager()->LaunchMenu(Crc("FriendsActionMenu"), 0, 0, zoom);
    if (auto* tag = Ctl("TagButton")) {
        tag->SetProperty(Crc("Text"), 0);
        tag->SetPropertyW(Crc("Text"), SelectedName().c_str());
    }
    UpdateFriendsActionsButtons();
}

// The accepted invite waiting for its token (823).
struct Awaiting {
    int id = 0;
    std::string host;
    std::chrono::steady_clock::time_point since;
};
std::optional<Awaiting> awaiting;

void Poll() {
    if (!gBackend) {
        awaiting.reset();
        return;
    }
    for (const auto& r : gBackend->takeReplies()) {
        if (r.status == Status::Ok) continue;
        MMI::BootLog("Friends: %s refused (%d)", r.op.c_str(), int(r.status));
        if (r.op == "FRIENDS") Error("Menu.Error.GuestNoFriends");
        else if (r.op == "ADD") Error(r.status == Status::Full ? "Menu.Error.Live.ListFull" : "Menu.Error.FailedAddasFriend");
        else if (r.op == "ACCEPT") Error("Menu.Error.FailedAcceptFriendRequest");
        else if (r.op == "REJECT") Error("Menu.Error.FailedRejectFriendRequest");
        else if (r.op == "BLOCK") Error("Menu.Error.FailedBlockFriend");
        else if (r.op == "REMOVE") Error("Menu.Error.FailedWithdrawFriendRequest");
        else if (r.op == "ANSWER") {
            awaiting.reset();
            UIMessageBox(0, Crc("menu.warnings.xlive.friendsGameNotFound"), 1);
        }
        // (InviteToGame / UnInviteToGame failures show nothing)
    }
    for (auto& t : gBackend->takeTickets())
        if (awaiting && t.id == awaiting->id) {
            awaiting.reset();
            JoinRoom(t.host, t.token);
        }
    // No answer within 12 s: the invite is gone.
    if (awaiting && std::chrono::steady_clock::now() - awaiting->since > std::chrono::seconds(12)) {
        awaiting.reset();
        UIMessageBox(0, Crc("menu.warnings.xlive.friendsGameNotFound"), 1);
    }
    Watch();
}
}  // namespace

// New requests and invites light the message indicator (DoIHaveAMessage).
void Watch() {
    if (!gBackend || gBackend->availability() != Backend::Availability::Ready) {
        m.seen.clear();
        m.known = m.pending = m.invite = false;
        m.revision = 0;
        return;
    }
    const unsigned revision = gBackend->revision();
    if (revision && m.known && revision == m.revision) return;
    m.revision = revision;
    m.pending = m.invite = false;
    std::set<int> waiting;
    for (const auto& e : gBackend->list()) {
        m.pending |= (e.flags & ReceivedRequest) != 0;  // (a game invite has its own icon: FriendInvite)
        m.invite |= (e.flags & ReceivedInvite) && (e.flags & Joinable);
        if (!(e.flags & (ReceivedRequest | ReceivedInvite))) continue;
        const bool invite = (e.flags & ReceivedInvite) != 0;
        const int key = e.id * 2 + invite;
        waiting.insert(key);
        if (!m.known || m.seen.contains(key)) continue;
        m.newMessage = true;
        m.newId = e.id;
        m.newInvite = invite;
        m.newName = Wide(e.name);
    }
    m.seen = std::move(waiting);
    m.known = true;
}

std::u16string NewMessageText() {
    if (!m.newId || !m.seen.contains(m.newId * 2 + m.newInvite)) return {};  // answered or taken back since
    const auto text = Text(m.newInvite ? "menu.port.friends.NewInvite" : "menu.port.friends.NewRequest");
    char16_t out[200] = {};
    const char16_t* args[] = {m.newName.c_str()};
    if (text.empty() || !LocationFormatStringArray(out, 200, text.c_str(), args, 1)) return {};
    return out;
}

std::u16string NewMessageHint() {
    if (CSettings::Get()->inShell) return Text("menu.port.friends.WhereMenu");
    return MenuManager()->IsActive() ? std::u16string() : Text("menu.port.friends.WherePause");
}

namespace {
void AwaitTicket(int id, const std::string& host) { awaiting = Awaiting{id, host, std::chrono::steady_clock::now()}; }

// The Recent Players action menu's player (CUIRecentPlayersManager +4) and the state its buttons show.
struct Recent {
    std::string name;
    int id = 0;
    uint32_t flags = 0;
};
Recent recent;

// RecentPlayersActionMenu's confirmations name the player as %1.
void ConfirmRecent(const char* key, std::function<void()> yes) {
    UIMessageBox(Crc("menu.globals.confirmation"), Crc(key), 0x4c, std::move(yes));
    OverrideBody(key, Wide(recent.name));
}
}  // namespace

void SetBackend(Backend* backend) { gBackend = backend; }
Backend* GetBackend() { return gBackend; }

std::vector<Action> ActionButtons(uint32_t f, bool inNetworkGame, int playerCount) {
    if (f & ReceivedRequest)  // UpdateFriendInviteReceivedAction 0x1db370
        return {{"menu.xlive.friends.AcceptFriendRequest", Op::Accept},
                {"menu.xlive.friends.RejectFriendRequest", Op::Reject},
                {"menu.xlive.friends.BlockFriendRequest", Op::Block}};
    if (f & SentRequest)  // UpdateFriendInviteSentAction 0x1db7b8
        return {{"menu.xlive.friends.WithDrawFriendRequest", Op::Withdraw}};
    std::vector<Action> out;
    if (inNetworkGame && playerCount < 2) {  // UpdateGameSendSentAction 0x1db978
        if ((f & SentInvite) && !(f & InviteAccepted) && !(f & InviteRejected))
            out.push_back({"menu.xlive.friends.unInvite", Op::UnInvite});  // UpdateGameInviteSentAction 0x1db9e8
        else
            out.push_back({"menu.xlive.friends.invite", Op::Invite});  // UpdateGameInviteSend 0x1dbb60
    }
    if ((f & ReceivedInvite) && (f & Joinable)) {  // UpdateGameInviteReceivedAction 0x1dbd10
        out.push_back({"menu.xlive.friends.YesToInvite", Op::AcceptInvite});
        out.push_back({"menu.xlive.friends.NoToInvite", Op::DeclineInvite});
    } else if (f & Joinable) {  // UpdateGameJoinAction 0x1dbff0
        out.push_back({"menu.xlive.friends.JoinGame", Op::Join});
    }
    out.push_back({"menu.xlive.friends.RemoveFriend", Op::Remove});
    return out;
}

Icons ListIcons(uint32_t f, bool muted) {
    Icons out;
    if (f & Online) {
        out.icon = 2;
        if (f & Voice) out.icon2 = 7;
    }
    if (f & ReceivedRequest) {
        out.icon = 3;
    } else {
        if (f & SentRequest) out.icon = 4;
        if ((f & ReceivedInvite) && (f & Joinable)) out.icon = 5;
        else if ((f & SentInvite) && !(f & InviteAccepted) && !(f & InviteRejected)) out.icon = 6;
    }
    if (muted) out.icon2 = 8;  // CLiveMuteList::IsMuted
    return out;
}

std::u16string StateText(uint32_t f, std::u16string_view where) {
    const char* key = "menu.xboxlive.friends.offline";
    bool in = true;
    if (f & Joinable) key = "menu.xboxlive.friends.joinable";
    else if (f & Playing) key = "menu.xboxlive.friends.playing", in = false;
    else if (f & Online) key = "menu.xboxlive.friends.online";
    else if (f & SentRequest) key = "menu.xboxlive.friends.sentrequest";
    else if (f & ReceivedRequest) key = "menu.xboxlive.friends.receivedrequest";
    std::u16string out = Text(key);
    // "<state> in <title>" / "<state> <title>" (playing). The PAL build drops the title (the buffer stays empty);
    // the port names the friend's mission or the lobby, and leaves the words out when there is no place.
    if ((f & Online) && !where.empty()) {
        out += u' ';
        if (in) out += Text("menu.xboxlive.friends.in") + u' ';
        out += where;
    }
    return out;
}

std::u16string Where(const Entry& e) {
    if (!(e.flags & Online)) return {};
    if (e.activity == Activity::Room || e.activity == Activity::Mission) {
        const auto* data = CUIMissionDataManager::Get();
        const auto index = data->GetMissionIndex(uint32_t(e.mission));
        if (index < data->Count()) {
            const auto& level = data->At(index);
            std::u16string name(level.name, std::find(level.name, level.name + 0x10, u'\0'));
            if (!name.empty()) return name;
        }
    }
    if (e.activity == Activity::Lobby) return u"WarriorSpy";
    return {};
}

bool Merge(std::vector<Entry>& entries, int& selected, std::vector<Entry> fresh) {
    int prevId = 0;
    uint32_t prevFlags = 0;
    if (!entries.empty() && selected >= 0 && size_t(selected) < entries.size()) {
        prevId = entries[size_t(selected)].id;
        prevFlags = entries[size_t(selected)].flags;
    }
    if (fresh.size() > 100) fresh.resize(100);
    entries = std::move(fresh);
    selected = -1;
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].id == prevId) selected = int(i);
    if (selected == -1) selected = 0;
    const uint32_t now = size_t(selected) < entries.size() ? entries[size_t(selected)].flags : 0;
    return now != prevFlags;
}

void GetFriendsList() {  // 0x1d8a78 (through CUILiveManager::GetFriendsList 0x1df730)
    m.mode = 1;
    if (!gBackend || gBackend->availability() == Backend::Availability::SignedOut) {
        // Port: LAN, ad hoc and offline have no WarriorSpy account.
        UIMessageBox(0, Crc("menu.port.friends.SignIn"), 1);
        return;
    }
    if (gBackend->availability() == Backend::Availability::Guest) {
        Error("Menu.Error.GuestNoFriends");  // CLiveManager::IsGuest -> SetError(0x10)
        return;
    }
    // The original shows NoFriends instead of an empty list; the port opens it (the state line says the list is
    // empty) so X can add a friend by name.
    if (!MenuManager()->LaunchMenu(Crc("FriendsListMenu"), 0, 0, 1)) {
        Error("Menu.Error.FailedUpdateFriends");  // SetError(0x12)
        m.active = false;
        return;
    }
    m.active = true;
    Update();
    if (auto* menu = MenuManager()->GetCurrMenu()) {
        menu->legendText[2] = CalcStrID("menu.XBoxLive.RecentPlayers.RecentPlayersActionMenu.AddAsFriend");
        menu->legendOn |= 4;
    }
}

namespace {
// dev (screenshots of the friends screens without a server): FSW_DEV_FRIENDS_SAMPLE=list | actions[:N] | signin opens
// the friends list over the profiles / main menu with five sample friends (an invite, a request received, a request sent,
// online with voice, offline), then the action menu of friend N.
struct SampleBackend final : Backend {
    std::vector<Entry> entries;
    SampleBackend() {
        auto add = [&](int id, const char* name, uint32_t flags, Activity activity) {
            Entry e;
            e.id = id;
            e.name = name;
            e.flags = flags;
            e.activity = activity;
            entries.push_back(e);
        };
        add(1, "RAMIREZ", Online | Joinable | ReceivedInvite, Activity::Room);
        add(2, "BRAVO6", ReceivedRequest, Activity::Menus);
        add(3, "HAMMER", SentRequest, Activity::Menus);
        add(4, "TAYLOR", Online | Voice, Activity::Lobby);
        add(5, "SILVA", 0, Activity::Menus);
    }
    Availability availability() const override { return Availability::Ready; }
    std::vector<Entry> list() const override { return entries; }
    void command(std::string) override {}
    std::vector<Reply> takeReplies() override { return {}; }
    std::vector<Ticket> takeTickets() override { return {}; }
    void askName(std::function<void(std::string)>) override {}
    bool inNetworkGame() const override { return false; }
    int playerCount() const override { return 0; }
    void join(const std::string&, const std::string&) override {}
    bool muted(const std::string&) const override { return false; }
};
void DevSample() {
    static const char* mode = fsw::DevSwitch("FSW_DEV_FRIENDS_SAMPLE");
    static int frames = 0;
    if (!mode || frames < 0 || !(CurrentIs("LoadProfileMenu") || CurrentIs("MainMenu")) || ++frames < 30) return;
    frames = -1;
    static SampleBackend sample;
    if (std::strcmp(mode, "signin") == 0) {
        gBackend = nullptr;
        GetFriendsList();
        return;
    }
    gBackend = &sample;
    GetFriendsList();
    if (std::strncmp(mode, "actions", 7) == 0) {
        m.selected = mode[7] == ':' ? std::atoi(mode + 8) : 0;
        if (auto* list = dynamic_cast<CUIListBoxControl*>(Ctl("FriendsList"))) list->selected = m.selected;
        FriendActions(true);
    }
}
}  // namespace

void Update() {  // 0x1d8ca0
    DevSample();
    Poll();
    m.active = CurrentIs("FriendsListMenu") || CurrentIs("FriendsActionMenu");
    bool changed = false;
    if (m.active) {
        m.wasActive = true;
        changed = Merge(m.entries, m.selected, gBackend ? gBackend->list() : std::vector<Entry>{});
        if (CurrentIs("FriendsListMenu")) UpdateFriendsList();
    }
    if (changed && m.active && CurrentIs("FriendsActionMenu")) UpdateFriendsActions();
    if (!m.active && m.wasActive) m.wasActive = false;
    // CUIRecentPlayersManager::Update: the action menu follows the player's friend state.
    if (CurrentIs("RecentPlayersActionMenu") && !recent.name.empty() &&
        (StateOf(recent.name) != recent.flags || IdOf(recent.name) != recent.id)) {
        const auto focus = MenuManager()->GetCurrMenu() ? MenuManager()->GetCurrMenu()->Focus() : nullptr;
        SetupInviteButtons(recent.name);
        if (focus && focus->hidden) MenuManager()->SetFocus(Crc("MuteButton"));
    }
}

void Cleanup() {
    m.entries.clear();
    m.selected = 0;
}

uint32_t StateOf(const std::string& name) {
    if (!gBackend) return 0;
    for (const auto& e : gBackend->list())
        if (e.name == name) return e.flags;
    return 0;
}
int IdOf(const std::string& name) {
    if (!gBackend) return 0;
    for (const auto& e : gBackend->list())
        if (e.name == name) return e.id;
    return 0;
}
void SetupInviteButtons(const std::string& name) {
    recent = {name, IdOf(name), StateOf(name)};
    struct Button {
        const char* id;
        std::function<void()> fn;
    };
    const Button buttons[] = {
        // AddAsFriend 0x1eb308
        {"AddFriendButton", [] { Send(AddCommand(recent.name)); }},
        // RemoveFriend 0x1eb4b8 -> ConfirmedRemoveFriend 0x1eb5b8 (WithdrawFriendRequest 0x1eb680 is the same)
        {"RemoveFriendButton", [] { ConfirmRecent("menu.xlive.friends.friendDeleteConfirm", [id = recent.id] {
             Send(IdCommand("REMOVE", id)); }); }},
        {"WithDrawButton", [] { ConfirmRecent("menu.xlive.friends.friendDeleteConfirm", [id = recent.id] {
             Send(IdCommand("REMOVE", id)); }); }},
        // AcceptFriendRequest 0x1eb6a8
        {"AcceptFriendButton", [] { Send(IdCommand("ACCEPT", recent.id)); }},
        // RejectFriendRequest 0x1eb748 -> 0x1eb848, BlockFriendRequest 0x1eb910 -> 0x1eba10
        {"RejectFriendButton", [] { ConfirmRecent("menu.xlive.friends.rejectconfirm", [id = recent.id] {
             Send(IdCommand("REJECT", id)); }); }},
        {"BlockFriendButton", [] { ConfirmRecent("menu.xlive.friends.blockconfirm", [id = recent.id] {
             Send(IdCommand("BLOCK", id)); }); }},
    };
    for (const auto& b : buttons)
        if (auto* c = Ctl(b.id)) {
            SetInt(c, "Hidden", 1);
            SetInt(c, "Enabled", 0);
            SetInt(c, "AActive", 0);
            c->cbA.fn = b.fn;
        }
    std::vector<const char*> shown;
    if (gBackend && gBackend->availability() == Backend::Availability::Ready && !name.empty()) {
        const uint32_t f = recent.flags;
        if (!recent.id) shown = {"AddFriendButton"};  // CUIFriendsManager::IsFriend
        if (recent.id && (f & SentRequest)) shown = {"WithDrawButton"};
        if (recent.id && (f & ReceivedRequest)) shown = {"AcceptFriendButton", "RejectFriendButton", "BlockFriendButton"};
        if (recent.id && !(f & (SentRequest | ReceivedRequest))) shown = {"RemoveFriendButton"};
    }
    // The navigation runs MuteButton -> the shown buttons -> back (the port hides PlayerFeedbackButton: no
    // feedback service).
    auto* mute = Ctl("MuteButton");
    const char* prev = mute ? "MuteButton" : nullptr;
    for (const char* id : shown) {
        auto* c = Ctl(id);
        if (!c) continue;
        SetInt(c, "Hidden", 0);
        SetInt(c, "Enabled", 1);
        SetInt(c, "AActive", 1);
        if (prev) {
            SetInt(c, "UpControl", int(Crc(prev)));
            SetInt(Ctl(prev), "DownControl", int(Crc(id)));
        }
        prev = id;
    }
    if (mute && prev && std::string_view(prev) != "MuteButton") {
        SetInt(Ctl(prev), "DownControl", int(Crc("MuteButton")));
        SetInt(mute, "UpControl", int(Crc(prev)));
    } else if (mute) {
        SetInt(mute, "UpControl", 0);
        SetInt(mute, "DownControl", 0);
    }
}

int RecentIcon(const std::string& name) {
    const auto f = StateOf(name);
    return f ? ListIcons(f, false).icon : 0;
}

bool TakeNewMessage() { return std::exchange(m.newMessage, false); }
bool PendingMessage() {
    Watch();
    return m.pending;
}
bool FriendInvite() {
    Watch();
    return m.invite;
}
}
