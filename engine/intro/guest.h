#pragma once
// The start-up film in a program that draws with another renderer than render/gpu.h's (the first game: platform/vk_gs): for as
// long as it runs, the display's pictures come from the film. The game's own frame loop goes on around it.
#include <functional>
#include <memory>

#include "intro/reel.h"

namespace fsw::intro {

class Guest {
public:
    // `time`: the film's, asked for when a picture is made
    Guest(const Reel& reel, std::function<double()> time, const Quality& quality = {});
    ~Guest();
    Guest(const Guest&) = delete;
    Guest& operator=(const Guest&) = delete;
    bool IsReady() const;                     // else nothing has changed

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace fsw::intro
