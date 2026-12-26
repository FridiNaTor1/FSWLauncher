#pragma once
// The ordinary ping (ICMP echo) as far as each system lets a program without special rights send one.
#include "network/socket.h"

#include <memory>
#include <vector>

namespace fsw::icmp {
class Echo {
public:
    virtual ~Echo() = default;
    // One ping to each address, a little apart. The round trips in ms, rounded up; 0: no answer within `limit`.
    virtual std::vector<int> round(const std::vector<sockaddr_in>& addresses, std::chrono::milliseconds limit) = 0;
};
// Null where the system refuses.
std::unique_ptr<Echo> open();
}
