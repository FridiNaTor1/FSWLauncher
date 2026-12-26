#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#else
#include <semaphore>
#endif

namespace fsw::vita {
// A counting semaphore. On the console the kernel's own: the thread library's condition variables wait in a loop
// of 500 us timeouts, which wakes both audio threads all the time and could miss the signal that ends the wait.
class AudioSignal {
public:
#ifdef __vita__
    explicit AudioSignal(int count) : id(sceKernelCreateSema("audio queue", 0, count, 64, nullptr)) {}
    ~AudioSignal() {
        if (id >= 0) sceKernelDeleteSema(id);
    }
    bool ready() const { return id >= 0; }
    void wait() { sceKernelWaitSema(id, 1, nullptr); }
    void post(int count = 1) { sceKernelSignalSema(id, count); }

private:
    SceUID id;
#else
    explicit AudioSignal(int count) : semaphore(count) {}
    bool ready() const { return true; }
    void wait() { semaphore.acquire(); }
    void post(int count = 1) { semaphore.release(count); }

private:
    std::counting_semaphore<64> semaphore;
#endif
    AudioSignal(const AudioSignal&) = delete;
    AudioSignal& operator=(const AudioSignal&) = delete;
};

// One mixer and one blocking output port. The port can still read the
// previous buffer until the current call returns. Reserve both slots
// and let the mixer fill the other two while the port is waiting.
class AudioQueue {
public:
    static constexpr unsigned frames = 512;
    using Grain = std::array<int16_t, frames * 2>;

    bool ready() const { return empty.ready() && filled.ready(); }

    template<class Mix>
    void produce(Mix mix) {
        for (unsigned tail = 0;; tail = (tail + 1) % buffers.size()) {
            empty.wait();
            if (closed.load()) return;
            mix(buffers[tail].data(), frames);
            filled.post();
        }
    }

    // Only the port thread calls next and close. The returned pointer
    // stays valid through the next call to the blocking output API.
    const int16_t* next() {
        filled.wait();
        if (!primed) {
            // the first block goes out with the whole reserve behind it
            for (int i = 1; i < ahead; ++i) filled.wait();
            filled.post(ahead - 1);
            primed = true;
        }
        const auto* samples = buffers[head].data();
        head = (head + 1) % buffers.size();
        empty.post();
        return samples;
    }

    void close() {
        closed.store(true);
        empty.post();
    }

private:
    static constexpr int ahead = 2;
    alignas(64) std::array<Grain, ahead + 2> buffers;
    AudioSignal empty{ahead}, filled{0};
    unsigned head = 0;
    std::atomic<bool> closed{false};
    bool primed = false;
};
}  // namespace fsw::vita
