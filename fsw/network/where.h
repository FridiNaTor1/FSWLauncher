#pragma once
// Where the server's services are. A released game knows one name and fixed ports (warriorspy.h); operation 10 of the
// account channel says if a service has moved to another computer or port since (WarriorSpy, docs/PROTOCOL.md "Where
// the services are"). No answer means: where it always was.
#include "network/warriorspy.h"
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::warriorspy {
struct Place {
    std::string host;
    unsigned short port = 0;
    std::string key;  // the account channel's key there (64 hex digits); empty: the keys the game knows
};
using Places = std::map<Service, Place>;

// Whether the server `host` may send players to `other`: to itself and to names under its own, nowhere else.
bool mayMoveTo(std::string_view host, std::string_view other);
// The answer's fields, "SERVICE HOST PORT [more]". What this game doesn't know or may not follow is left out.
Places parsePlaces(std::string_view host, const std::vector<std::string>& fields);

// Asks `host` (`server`: its address) once per run, before the first use of its other services; after a failure again
// some minutes later. Never throws.
void askPlaces(const std::string& server, std::string_view host, std::string_view game);
// The place of a service as far as it is known by now; without one, `host` and the usual port. No network.
Place knownPlace(Service service, std::string_view host);

struct Endpoint {
    std::string address;
    unsigned short port = 0;
};
// The same, resolved. `server`: the address of `host`; a name that isn't found counts as no answer.
Endpoint endpoint(Service service, std::string_view host, const std::string& server);
}
