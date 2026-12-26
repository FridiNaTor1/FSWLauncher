#include "intro/guest.h"

#include "platform/vk_display.h"
#include "platform/vk_gpu.h"
#include "platform/vk_internal.h"
#include "platform/xr_menu.h"
#include "render/stereo.h"

namespace fsw::intro {
namespace vi = vk::internal;

// A headset's screen is 62 degrees wide, too near for the bad signal: 40 for the film (tools/intro/flashes.py --degrees 40)
constexpr float kHeadsetWidth = 2 * xr::menuDistance * 0.36397f / xr::menuWidth;

struct Guest::State {
    std::function<double()> time;
    vi::Hooks host, own;                      // the renderer's that stands aside, and those of render/gpu.h
    std::unique_ptr<Show> show;
    static State* now;                        // the display has room for one renderer
};
Guest::State* Guest::State::now = nullptr;

Guest::Guest(const Reel& reel, std::function<double()> time, const Quality& quality) {
    if (State::now || !vi::context()) return;
    const vi::Hooks host = vi::hooks();
    if (!vkgpu::init()) {
        vi::setHooks(host);
        return;
    }
    state_ = std::make_unique<State>();
    state_->time = std::move(time), state_->host = host, state_->own = vi::hooks();
    state_->show = std::make_unique<Show>(gpu::Get(), reel, quality);
    State::now = state_.get();
    vi::Hooks hooks;
    hooks.prepare = [](VkCommandBuffer cmd) {
        const vi::Context& c = *vi::context();
        gpu::Rect part;
        // A headset's theatre shows what lies in the middle, 4:3
        if (stereo::enabled) vk::displayRect(c.targetW, c.targetH, &part.x, &part.y, &part.w, &part.h);
        State::now->show->Record(State::now->time(), c.targetW, c.targetH, part);
        State::now->own.prepare(cmd);
    };
    hooks.draw = state_->own.draw;
    hooks.release = [](bool deviceGoing) {
        if (State::now->host.release) State::now->host.release(deviceGoing);
        State::now->own.release(deviceGoing);
    };
    vi::setHooks(hooks);
    xr::menuShown = kHeadsetWidth;
}

Guest::~Guest() {
    if (!state_) return;
    xr::menuShown = 1;
    State::now = nullptr;
    state_->show.reset();
    vi::setHooks(state_->own);
    vkgpu::shutdown();
    gpu::Get().Reset();
    vi::setHooks(state_->host);
}

bool Guest::IsReady() const { return state_ && state_->show->IsReady(); }

}  // namespace fsw::intro
