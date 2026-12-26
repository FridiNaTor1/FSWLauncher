#include "fswth/network/ad_hoc.h"

#include <atomic>
#include <memory>
#include <stdexcept>
#include <thread>

#include "fswth/network/wire.h"
#include "network/adhoc_radio.h"
#include "network/sign_in.h"

namespace fswth::ad_hoc {

static std::shared_ptr<fsw::adhoc::Radio> g_pRadio;
static std::atomic<State> g_State{State::OFF};
static std::jthread g_Thread;

bool IsAvailable() {
    return fsw::adhoc::Available();
}

void Connect() {
    Disconnect();
    g_pRadio = fsw::adhoc::SystemRadio();
    g_State = g_pRadio ? State::CONNECTING : State::FAILED;
    if (!g_pRadio)
        return;
    // Its radio has one network at a time: WarriorSpy can't be reached until it is given back.
    fsw::warriorspy::SignIn::get().hold(true);
    // The answer takes as long as the player does, and the pictures under the system's page go on meanwhile.
    g_Thread = std::jthread([pRadio = g_pRadio] {
        try {
            pRadio->open();
            wire::SetRadio(pRadio);
            g_State = State::ON;
        } catch (const std::runtime_error &) {
            g_State = State::FAILED;  // the log says why
        }
    });
}

State GetState() {
    return g_State;
}

// No menu leaves while the system's page is there, so the thread is through.
void Disconnect() {
    if (g_State == State::OFF)
        return;
    g_Thread = {};
    wire::SetRadio(nullptr);
    if (g_pRadio)
        g_pRadio->close();
    g_pRadio.reset();
    g_State = State::OFF;
    fsw::warriorspy::SignIn::get().hold(false);
}

}  // namespace fswth::ad_hoc
