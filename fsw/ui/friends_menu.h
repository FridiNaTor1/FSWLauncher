#pragma once
// CUIFriendsManager (0x1d89d8..0x1dc14c, CUIFriendsManagerHelper 0x48fe20..) on the WarriorSpy friends list:
// FriendsListMenu (the list, the selected friend's state) and FriendsActionMenu (the friend's name and up to five
// action buttons), the confirmations, game invites and joining a friend's game. XUID -> the account id.
// Port additions: the friends list in the WarriorSpy lobby, Add Friend by name (X on the list), presence text,
// the message indicator's pending requests / invites (CHUDLiveMessageIndicator), and a "sign in" message where
// there is no WarriorSpy account (LAN, ad hoc, offline).
#include "network/friends.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ui::friends {
using fsw::friends::Entry;

// The service behind the menus (ui/online_menu.cpp: the signed-in WarriorSpy session).
class Backend {
public:
    enum class Availability { SignedOut, Guest, Ready };
    virtual ~Backend() = default;
    virtual Availability availability() const = 0;
    virtual std::vector<Entry> list() const = 0;
    // Another number whenever the list may have changed; 0: unknown, look every time.
    virtual unsigned revision() const { return 0; }
    virtual void command(std::string line) = 0;
    virtual std::vector<fsw::friends::Reply> takeReplies() = 0;
    virtual std::vector<fsw::friends::Ticket> takeTickets() = 0;
    // The account keyboard (GSUserMenu) for a player's name; `done` gets it (empty: cancelled).
    virtual void askName(std::function<void(std::string)> done) = 0;
    // CUIGameManager +0x731 (a network game: a staging room or a running co-op mission) and
    // CNetFacade::GetPlayerCount.
    virtual bool inNetworkGame() const = 0;
    virtual int playerCount() const = 0;
    // Joins `host`'s room (token: an accepted invite's, else empty) from the lobby.
    virtual void join(const std::string& host, const std::string& token) = 0;
    virtual bool muted(const std::string& name) const = 0;
};
// The active backend (null: no WarriorSpy session). Owned by the caller.
void SetBackend(Backend* backend);
Backend* GetBackend();

// UpdateFriendsActionsButtons 0x1d9c88 and the Update*Action helpers: the action buttons Button1.. in order.
enum class Op { Accept, Reject, Block, Withdraw, Invite, UnInvite, AcceptInvite, DeclineInvite, Join, Remove };
struct Action {
    const char* text;  // the button's Text key
    Op op;
};
std::vector<Action> ActionButtons(uint32_t flags, bool inNetworkGame, int playerCount);
// UpdateFriendsList 0x1d8f50: a row's SetIcon / SetIcon2 (indices into the icon table at 0x4fdf90:
// 2 FriendOnline, 3 FriendInviteReceived_listbox, 4 FriendInviteSent_listbox, 5 GameInviteReceived,
// 6 GameInviteSent, 7 VoiceOn_listbox, 8 VoiceOff_listbox).
struct Icons {
    int icon = 0, icon2 = 0;
};
Icons ListIcons(uint32_t flags, bool muted);
// GetStateText 0x1db1c8 with `where` for the title name the PAL build no longer fills in (the port: the friend's
// mission, or the lobby).
std::u16string StateText(uint32_t flags, std::u16string_view where);
// The place a friend's entry names (empty: nowhere in particular).
std::u16string Where(const Entry& entry);
// Update 0x1d8ca0's merge: the new list, keeping the selection on the same friend (else the first). Returns
// whether the selected friend's flags changed.
bool Merge(std::vector<Entry>& entries, int& selected, std::vector<Entry> fresh);

// The menu functions.
void GetFriendsList();    // CUILiveManager::GetFriendsList 0x1df730 (FRIENDS_LIST)
void Update();            // CUIFriendsManager::Update, from CUILiveManager::Update each menu frame
void Cleanup();           // CUIGameManager::Initialise -> Cleanup
// Recent Players (CUIRecentPlayersManager): the friend state of a player by name, 0 when not on the list.
uint32_t StateOf(const std::string& name);
int IdOf(const std::string& name);
// CUIRecentPlayersManager::SetupInviteButtons 0x1e9b10: RecentPlayersActionMenu's friend buttons for `name`
// (Add as Friend; Withdraw; Accept / Reject / Block; Remove), wired to MuteButton above them. All stay hidden
// without a signed-in account. Update() refreshes them when the player's state changes.
void SetupInviteButtons(const std::string& name);
// CUIRecentPlayersManager::Update 0x1e8b30: a recent player's list icon from the friend state.
int RecentIcon(const std::string& name);

// CHUDLiveMessageIndicator::Update 0x201e38 inputs: a new request / invite arrived (DoIHaveAMessage), a friend
// request waiting for an answer (DoIHaveAPendingMessage), a game invite into a joinable room (HasFriendInvite).
void Watch();  // the new-message check (also outside the menus)
bool TakeNewMessage();
// Port: who the new message is from and what it is ("RAMIREZ invites you to a game."), and where to answer it, for
// the line beside the indicator (empty: nothing).
std::u16string NewMessageText();
std::u16string NewMessageHint();
bool PendingMessage();
bool FriendInvite();
}
