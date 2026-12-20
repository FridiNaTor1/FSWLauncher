#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace fsw::vita {
// One mixer and one blocking output port. The port can still read the
// previous buffer until the current call returns. Reserve both slots
// and let the mixer fill the other two while the port is waiting.
class AudioQueue {
public:
    static constexpr unsigned frames = 512;
    using Grain = std::array<int16_t, frames * 2>;

    template<class Mix>
    void produce(Mix mix) {
        unsigned tail = 0;
        std::unique_lock lock(mutex);
        for (;;) {
            ready.wait(lock, [&] { return closed || count < ahead; });
            if (closed) return;
            lock.unlock();
            mix(buffers[tail].data(), frames);
            lock.lock();
            tail = (tail + 1) % buffers.size();
            ++count;
            ready.notify_one();
        }
    }

    // Only the port thread calls next and close. The returned pointer
    // stays valid through the next call to the blocking output API.
    const int16_t* next() {
        std::unique_lock lock(mutex);
        ready.wait(lock, [&] { return count >= (primed ? 1u : ahead); });
        primed = true;
        const auto* samples = buffers[head].data();
        head = (head + 1) % buffers.size();
        --count;
        ready.notify_one();
        return samples;
    }

    void close() {
        std::lock_guard lock(mutex);
        closed = true;
        ready.notify_one();
    }

private:
    static constexpr unsigned ahead = 2;
    alignas(64) std::array<Grain, ahead + 2> buffers;
    std::mutex mutex;
    std::condition_variable ready;
    unsigned count = 0, head = 0;
    bool closed = false, primed = false;
};
}  // namespace fsw::vita
