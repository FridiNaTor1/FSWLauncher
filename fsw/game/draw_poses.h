#pragma once
// What only a picture shows of the animated objects (CAnimObject::EvaluateDrawing), worked out on another core while the
// tick steps the fallen bodies and the particles, neither of which reads or changes it. Only the objects of the last
// picture: drawing works out the others.
#include <atomic>
#include <vector>

#include "game/objects.h"
#include "render/workers.h"

namespace fsw::game {

class DrawPoses {
public:
    static inline bool ahead = false;  // the Vita's fsw.ini [vita] poses_ahead

    // After the objects' update
    void Start(const std::vector<CAnimObject*>& animated) {
        if (!ahead || render::threadCount() < 3 || render::ReserveHelpers::active()) return;
        items.clear();
        for (auto* a : animated)
            if (std::exchange(a->inPicture, false)) items.push_back(a);
        if (items.empty()) return;
        next.store(0, std::memory_order_relaxed);
        running = true;
        worker.start([](void* p) { static_cast<DrawPoses*>(p)->Work(); }, this, 2, render::WorkerRole::Poses);
    }
    // Before anything that can hit a man or take an object away: does the rest itself and waits for the last one
    void Finish() {
        if (!std::exchange(running, false)) return;
        Work();
        worker.wait();
    }

private:
    void Work() {
        for (size_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < items.size();) items[i]->EvaluateDrawing();
    }
    std::vector<CAnimObject*> items;
    std::atomic<size_t> next{};
    bool running = false;
    render::Worker worker;
};

}  // namespace fsw::game
