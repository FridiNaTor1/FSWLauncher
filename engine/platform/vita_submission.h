#pragma once
#include "render/display_list.h"
#include "render/workers.h"
#include "platform/vita_overlap.h"
#include <atomic>
#include <cstdint>
#include <utility>

namespace fsw::vita {
// Up to three lists in flight: one recording, one building and one
// queued. The producer can post a new world without joining the builder;
// the builder takes a queued view as soon as it has handed its current
// one to the recorder. Only the builder starts recordings, and the
// producer touches the recorder only while the builder is idle.
// Frame needs build(), prepare(), record(), `ok`, `list` and `std::atomic<bool> finished`.
template<class Frame>
class WorldPipeline {
    render::Worker recorder;
    // Producer: the posted frames not yet completed, oldest first.
    Frame* order[3]{};
    unsigned count = 0;
    // The hand-off: running = the builder runs and nothing is queued,
    // closed = the builder is idle or leaving, else the queued frame.
    static constexpr uintptr_t running = 0, closed = 1;
    std::atomic<uintptr_t> slot{closed};
    Frame* current = nullptr;    // the first frame of a fresh builder start
    Frame* recording = nullptr;  // builder: the frame handed to the recorder
    bool recordOk = true;        // the last recording's result (read after recorder.wait())
    static inline thread_local render::Worker* fence;

    void buildOne(Frame& frame) {
#ifdef __vita__
        worldStage.store(WorldStage::Opaque, std::memory_order_release);
#endif
        // Prelighting can still read spans owned by a packed mesh.
        // Join before any store change, even on a cache miss in build(),
        // except adding a mesh buffer (render::MeshesForCreate): the
        // recorder never reads the store, and a first-sight batch would
        // otherwise wait out the whole previous recording mid-build.
        // Preserve the caller's hook if Worker had to run inline.
        fence = &recorder;
        auto saved = std::exchange(render::acquireStores, +[] {
            // Only the first access can block. No other recorder
            // starts until this builder has finished preparation.
            render::acquireStores = nullptr;
            if (!fence->outstanding()) return;
#ifdef __vita__
            perf::Span::Timer timer(perf::builderStore);
#endif
            fence->wait();
        });
        render::createMeshesUnfenced = true;
        frame.build();
        render::createMeshesUnfenced = false;
        recorder.wait();
        render::acquireStores = nullptr;
        bool started = false;
        if (recordOk) {
            frame.prepare();
            if (frame.ok) {
                recording = &frame;
                started = true;
                recorder.start([](void* p) {
                    auto& pipe = *static_cast<WorldPipeline*>(p);
                    auto& job = *pipe.recording;
                    // While CPU 2 records, new short parallel jobs would
                    // make their caller wait behind the whole recording.
                    // Leave a claim already held by a helper untouched.
                    const bool claimed = !render::secondHelper.test_and_set(std::memory_order_acquire);
                    job.record();
                    if (claimed) render::secondHelper.clear(std::memory_order_release);
                    pipe.recordOk = job.ok;
                    job.finished.store(true, std::memory_order_release);
                }, this, 2, render::WorkerRole::Commands);
            } else {
                recordOk = false;
            }
        } else {
            // After a failed recording nothing more is drawn.
            frame.ok = false;
            frame.list.clear();
        }
        render::acquireStores = saved;
        fence = nullptr;
        if (!started) frame.finished.store(true, std::memory_order_release);
    }

    static void build(void* data) {
        auto& pipe = *static_cast<WorldPipeline*>(data);
        Frame* frame = pipe.current;
        for (;;) {
            pipe.buildOne(*frame);
            // Take a queued view, or close the hand-off.
            uintptr_t s = pipe.slot.load(std::memory_order_acquire);
            while (s == running)
                if (pipe.slot.compare_exchange_weak(s, closed, std::memory_order_acq_rel, std::memory_order_acquire))
                    return;
            pipe.slot.store(running, std::memory_order_release);
            frame = reinterpret_cast<Frame*>(s);
        }
    }

public:
    bool active() const { return count != 0; }
    // A posted view still waits for the builder.
    bool queued() const { return slot.load(std::memory_order_acquire) > closed; }
    unsigned inFlight() const { return count; }

    // A slot no posted frame occupies (a third frame lets a view queue).
    Frame& available(Frame& a, Frame& b, Frame* c = nullptr) const {
        auto used = [&](const Frame* f) {
            for (unsigned i = 0; i < count; ++i)
                if (order[i] == f) return true;
            return false;
        };
        if (!used(&a)) return a;
        if (!used(&b) || !c) return b;
        return *c;
    }

    // Queue the frame behind the running build, or start the builder.
    // The producer collects first, so that a slot is free.
    void start(Frame& frame) {
        auto& builder = render::helpers()[0];
        frame.finished.store(false, std::memory_order_relaxed);
        if (builder.outstanding()) {
            uintptr_t expected = running;
            if (count < 3 && slot.compare_exchange_strong(expected, reinterpret_cast<uintptr_t>(&frame),
                                                          std::memory_order_acq_rel, std::memory_order_acquire)) {
                order[count++] = &frame;
                return;
            }
            // Closed (or a view already queued): let the builder finish.
            builder.wait();
        }
        if (!count) recordOk = true;
        slot.store(running, std::memory_order_relaxed);
        current = &frame;
        order[count++] = &frame;
        builder.start(build, this);
    }

    // Completes finished frames in order. wait: join the builder (all
    // posted frames built); without keepRecorder also the last recording.
    template<class Complete>
    void collect(bool wait, Complete complete, bool keepRecorder = false) {
        if (!count) return;
        auto& builder = render::helpers()[0];
        if (wait) builder.wait();
        else builder.poll();
        for (;;) {
            while (count && order[0]->finished.load(std::memory_order_acquire)) {
                Frame& done = *order[0];
                for (unsigned i = 1; i < count; ++i) order[i - 1] = order[i];
                --count;
                complete(done);
                if (!done.ok) {
                    // The frames behind a failure are dropped (the builder clears them).
                    builder.wait();
                    recorder.wait();
                    count = 0;
                    return;
                }
            }
            if (!wait || keepRecorder || !count || builder.outstanding()) return;
            recorder.wait();
        }
    }
};
}
