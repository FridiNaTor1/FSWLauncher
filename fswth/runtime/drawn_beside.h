#pragma once
// The second core may still record a picture while the next step runs (XBTwoLists, MissionHandler::FinishPicture). It reads the things
// of the scene where they are. So whoever changes one of them in a step says it first, and then that core is through with them.
#include <utility>

namespace fswth::drawn_beside {

extern bool g_bOn;  // written by the game's thread alone
void SettleNow();

inline void Settle() {
    if (g_bOn)
        SettleNow();
}

// While it is there only what nobody draws is changed
class Undrawn {
public:
    Undrawn() : _bWas(std::exchange(g_bOn, false)) {}
    ~Undrawn() { g_bOn = _bWas; }
    Undrawn(const Undrawn &) = delete;
    Undrawn &operator=(const Undrawn &) = delete;

private:
    const bool _bWas;
};

}  // namespace fswth::drawn_beside
