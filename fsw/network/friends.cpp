#include "network/friends.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace fsw::friends {
namespace {
bool Name(const std::string& s) {
    return !s.empty() && s.size() <= 30 &&
           s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789[]`_^{|}-") == s.npos;
}
template <class T> bool Number(const std::string& s, T& out) {
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && p == s.data() + s.size();
}
}  // namespace

std::string ListCommand() { return "FRIENDS"; }
std::string AddCommand(const std::string& name) { return Name(name) ? "FRIEND ADD " + name : std::string(); }
std::string IdCommand(const char* op, int id) {
    if (id <= 0) return {};
    const std::string o = op;
    if (o == "INVITE" || o == "UNINVITE") return o + " " + std::to_string(id);
    if (o == "ACCEPT" || o == "REJECT" || o == "BLOCK" || o == "REMOVE") return "FRIEND " + o + " " + std::to_string(id);
    return {};
}
std::string AnswerCommand(int id, bool accept) {
    return id > 0 ? "ANSWER " + std::to_string(id) + (accept ? " 1" : " 0") : std::string();
}
std::string PresenceCommand(bool mission, int32_t crc, bool voice, bool visible) {
    return "PRESENCE " + std::string(mission ? "1 " : "0 ") + std::to_string(crc) + (voice ? " 1" : " 0") +
           (visible ? " 1" : " 0");
}

bool Parser::parse(const std::string& command, const std::vector<std::string>& args) {
    if (command == "820" && args.size() == 6) {
        Entry e;
        uint32_t flags = 0, crc = 0;
        int activity = 0;
        int64_t signedCrc = 0;
        if (!Number(args[1], e.id) || e.id <= 0 || !Name(args[2]) || !Number(args[3], flags) ||
            !Number(args[4], activity) || activity < 0 || activity > 3)
            return true;
        if (Number(args[5], crc)) e.mission = int32_t(crc);
        else if (Number(args[5], signedCrc)) e.mission = int32_t(signedCrc);
        e.name = args[2];
        e.flags = flags;
        e.activity = Activity(activity);
        // The menus hold 100 entries (CUIFriendsManager's table).
        if (partial.size() < 100) partial.push_back(std::move(e));
        return true;
    }
    if (command == "821") {
        list = std::exchange(partial, {});
        complete = true;
        ++lists;
        return true;
    }
    if (command == "822" && args.size() == 4) {
        Reply r;
        int status = 0;
        if (Number(args[2], status) && status >= 0 && status <= 4 && Number(args[3], r.id)) {
            r.op = args[1];
            r.status = Status(status);
            replies.push_back(std::move(r));
        }
        return true;
    }
    if (command == "823" && args.size() == 4) {
        Ticket t;
        if (Number(args[1], t.id) && Name(args[2]) && args[3].size() == 25 && args[3][0] == '~') {
            t.host = args[2];
            t.token = args[3];
            tickets.push_back(std::move(t));
        }
        return true;
    }
    return false;
}
}
