#pragma once
// How good the connection to a game of the online list will be, before the player joins (WarriorSpy, docs/PROTOCOL.md
// "How good a connection will be"). The server says how far away each host is, this side measures its own way to the
// server, and the two bound the way between the players from both sides. Both games show it, each with its own words.
#include <array>
#include <string>
#include <string_view>

namespace fsw::coop { struct Game; }

namespace fsw::warriorspy {
// The longest round trip of each word in ms, the best first; what is beyond the last one has the last word. These are Ten
// Hammers' (Great, Good, Fair, Poor), for the online lists, the LAN lists and the rooms of both games. The first game's
// own were 25, 50 and 75 (Best, Good, Medium, Poor; UpdateOptiMatch 0x1dcd30), which hardly any way over the internet keeps.
using Limits = std::array<int, 3>;
inline constexpr Limits connectionLimits{80, 200, 300};
constexpr int placeOf(int ms, const Limits& limits = connectionLimits) {
    int place = 0;
    for (int limit : limits) place += ms > limit;
    return place;
}

struct Quality {
    enum class Kind {
        Unknown,  // nothing is known, or no more than that it may be the last word
        Sure,     // whichever way the connection takes
        AtLeast,  // this word or a better one
        Likely,   // if the two connect directly
    };
    Kind kind = Kind::Unknown;
    int place = 0;  // in the limits; for Unknown without a meaning
    bool operator==(const Quality&) const = default;
};
// How the lists of both games show it; to show it in another way, change this alone. `word` is the one of the place,
// `unknown` the one for a game nobody has measured.
std::u16string marked(Quality::Kind kind, std::u16string_view word, std::u16string_view unknown = u"?");

// Round trips in ms, 0: not known
struct Way {
    int player = 0;  // this side and the server
    int host = 0;    // the host and the server
    int router = 0;  // this side and the host's router (pingRouters)
};
// Hosts that look for packets only now and then seem farther away than they are, by this much.
inline constexpr int slowAnswer = 20;
Quality judge(const Way& way, const Limits& limits = connectionLimits);

// An ordinary ping of the router of every host whose game is on the screen says more, if it answers. But the router
// sees this player's address by it, also when the player never joins: fsw.ini / fswth.ini [warriorspy] ping_routers=0
// turns it off. Where a system refuses such pings, or a router stays silent, the two ways to the server are all there is.
inline bool pingRouters = true;

// For a game in a list, each time its line is drawn: only games that are seen are measured, and a word comes when it is known.
// pingMs: measured, or the players are in the same house (coop::Game).
Quality qualityOf(const std::string& address, int pingMs, int hostPing);
Quality qualityOf(const coop::Game& game);
// The list was asked for: this side's own way to the server at `address` is measured, unless it is known for some minutes.
void measureOwnWay(const std::string& address, unsigned short at, std::string_view title);
int ownWay();
// How the last connection to another player came about. Over the relay, the ping of a router says nothing.
void connectedOver(bool relay);
}
