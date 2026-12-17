// The friends list's pure parts: the server replies (network/friends.h) and the ported CUIFriendsManager rules
// (ui/friends_menu.h): the action buttons per state, the list icons and the merge that keeps the selection.
#include "network/friends.h"
#include "ui/friends_menu.h"

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace fsw::friends;
namespace menu = ui::friends;

static int failures = 0;
#define CHECK(x)                                                                 \
    do {                                                                         \
        if (!(x)) {                                                              \
            std::cerr << __FILE__ << ':' << __LINE__ << ": failed " #x "\n";     \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static std::vector<std::string> Ops(uint32_t flags, bool inGame = false, int players = 0) {
    std::vector<std::string> out;
    for (const auto& a : menu::ActionButtons(flags, inGame, players)) out.push_back(a.text);
    return out;
}

static void Parsing() {
    Parser p;
    CHECK(p.parse("820", {"ME", "7", "BOB", "17", "2", "-123"}));
    CHECK(p.parse("820", {"ME", "8", "bad name!", "1", "0", "0"}));  // dropped
    CHECK(p.parse("820", {"ME", "9", "EVE", "1", "9", "0"}));        // activity out of range: dropped
    CHECK(p.list.empty() && p.partial.size() == 1);
    CHECK(p.parse("821", {"ME", "End"}));
    CHECK(p.complete && p.list.size() == 1 && p.partial.empty());
    CHECK(p.list[0].id == 7 && p.list[0].name == "BOB" && p.list[0].flags == (Online | Joinable) &&
          p.list[0].activity == Activity::Room && p.list[0].mission == -123);
    CHECK(p.parse("820", {"ME", "7", "BOB", "1", "0", "4294967173"}));  // unsigned CRC form
    p.parse("821", {"ME", "End"});
    CHECK(p.list.size() == 1 && p.list[0].mission == -123);
    CHECK(p.parse("822", {"ME", "ADD", "3", "0"}) && p.replies.size() == 1 && p.replies[0].status == Status::Full);
    CHECK(p.parse("822", {"ME", "ADD", "9", "0"}) && p.replies.size() == 1);  // unknown status ignored
    CHECK(p.parse("823", {"ME", "7", "BOB", "~0123456789abcdef01234567"}) && p.tickets.size() == 1);
    CHECK(p.parse("823", {"ME", "7", "BOB", "0123456789abcdef012345678"}) && p.tickets.size() == 1);  // no ~
    CHECK(!p.parse("PRIVMSG", {"#room", "hello"}));
    for (int i = 0; i < 120; ++i) p.parse("820", {"ME", std::to_string(i + 1), "P" + std::to_string(i), "0", "0", "0"});
    p.parse("821", {"ME", "End"});
    CHECK(p.list.size() == 100);  // CUIFriendsManager holds 100 entries
}

static void Commands() {
    CHECK(AddCommand("BOB") == "FRIEND ADD BOB");
    CHECK(AddCommand("").empty() && AddCommand("A B").empty() && AddCommand("X\r\nQUIT").empty());
    CHECK(IdCommand("ACCEPT", 4) == "FRIEND ACCEPT 4" && IdCommand("INVITE", 4) == "INVITE 4");
    CHECK(IdCommand("ACCEPT", 0).empty() && IdCommand("KICK", 4).empty());
    CHECK(AnswerCommand(5, true) == "ANSWER 5 1" && AnswerCommand(5, false) == "ANSWER 5 0");
    CHECK(PresenceCommand(true, -5, false, true) == "PRESENCE 1 -5 0 1");
}

static void Buttons() {
    using V = std::vector<std::string>;
    // UpdateFriendInviteReceivedAction: accept / decline / block
    CHECK(Ops(ReceivedRequest) == V({"menu.xlive.friends.AcceptFriendRequest", "menu.xlive.friends.RejectFriendRequest",
                                     "menu.xlive.friends.BlockFriendRequest"}));
    CHECK(Ops(SentRequest) == V({"menu.xlive.friends.WithDrawFriendRequest"}));
    // a friend offline / online: remove only; joinable: join + remove
    CHECK(Ops(0) == V({"menu.xlive.friends.RemoveFriend"}));
    CHECK(Ops(Online | Joinable) == V({"menu.xlive.friends.JoinGame", "menu.xlive.friends.RemoveFriend"}));
    // a game invite from a friend in a joinable room: accept / decline instead of join
    CHECK(Ops(Online | Joinable | ReceivedInvite) ==
          V({"menu.xlive.friends.YesToInvite", "menu.xlive.friends.NoToInvite", "menu.xlive.friends.RemoveFriend"}));
    // alone in a network game: invite, or uninvite while the invite is open
    CHECK(Ops(Online, true, 1) == V({"menu.xlive.friends.invite", "menu.xlive.friends.RemoveFriend"}));
    CHECK(Ops(Online | SentInvite, true, 1) == V({"menu.xlive.friends.unInvite", "menu.xlive.friends.RemoveFriend"}));
    CHECK(Ops(Online | SentInvite | InviteRejected, true, 1) ==
          V({"menu.xlive.friends.invite", "menu.xlive.friends.RemoveFriend"}));
    // two players already: no invite
    CHECK(Ops(Online, true, 2) == V({"menu.xlive.friends.RemoveFriend"}));
}

static void Icons() {
    CHECK(menu::ListIcons(0, false).icon == 0 && menu::ListIcons(0, false).icon2 == 0);
    CHECK(menu::ListIcons(Online, false).icon == 2);
    CHECK(menu::ListIcons(Online | Voice, false).icon2 == 7);
    CHECK(menu::ListIcons(Online | Voice, true).icon2 == 8);
    CHECK(menu::ListIcons(ReceivedRequest, false).icon == 3);
    CHECK(menu::ListIcons(SentRequest, false).icon == 4);
    CHECK(menu::ListIcons(Online | ReceivedInvite | Joinable, false).icon == 5);
    CHECK(menu::ListIcons(Online | ReceivedInvite, false).icon == 2);  // an invite into a room that is gone
    CHECK(menu::ListIcons(Online | SentInvite, false).icon == 6);
    CHECK(menu::ListIcons(Online | SentInvite | InviteAccepted, false).icon == 2);
}

static Entry Make(int id, uint32_t flags) {
    Entry e;
    e.id = id;
    e.name = "P" + std::to_string(id);
    e.flags = flags;
    return e;
}

static void Merging() {
    std::vector<Entry> entries;
    int selected = 0;
    CHECK(!menu::Merge(entries, selected, {}));
    CHECK(menu::Merge(entries, selected, {Make(1, Online), Make(2, Online)}) && selected == 0);
    selected = 1;
    // the selected friend moves: the selection follows it; flags unchanged
    CHECK(!menu::Merge(entries, selected, {Make(3, 0), Make(1, Online), Make(2, Online)}) && selected == 2);
    // its flags change: reported (UpdateFriendsActions)
    CHECK(menu::Merge(entries, selected, {Make(3, 0), Make(1, Online), Make(2, Online | Joinable)}) && selected == 2);
    // it is gone: the first entry
    menu::Merge(entries, selected, {Make(3, 0), Make(1, Online)});
    CHECK(selected == 0);
}

static void SignedOut() {
    // Without a backend (LAN, ad hoc, signed out) nothing is pending and no player is a friend.
    menu::SetBackend(nullptr);
    CHECK(!menu::PendingMessage() && !menu::FriendInvite() && !menu::TakeNewMessage());
    CHECK(menu::StateOf("BOB") == 0 && menu::IdOf("BOB") == 0 && menu::RecentIcon("BOB") == 0);
}

int main() {
    Parsing();
    Commands();
    Buttons();
    Icons();
    Merging();
    SignedOut();
    if (failures) {
        std::cerr << failures << " friends check(s) failed\n";
        return 1;
    }
    std::cout << "friends: all checks passed\n";
    return 0;
}
