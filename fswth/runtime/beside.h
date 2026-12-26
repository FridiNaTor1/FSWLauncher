#pragma once
// Work that goes on beside the step, begun and awaited by the game's thread. On the PS Vita it has the second core: that one
// records the picture before while a step begins and then has nothing to do (the sound has the third). What the step may
// read or change meanwhile is up to whoever starts it.
#include <atomic>
#include <cstdint>

#include "render/workers.h"

namespace fswth {

class Beside {
public:
    void Start(void (*work)(void *), void *data = nullptr) {
        Wait();
        _work = work, _data = data, _nNumbers = GetNumbers();
        _state.store(OPEN, std::memory_order_relaxed);
        if (_bAlone) {
            Run();
            return;
        }
        _worker.start([](void *self) { static_cast<Beside *>(self)->Run(); }, this, 1, fsw::render::WorkerRole::Poses);
        _bAlone = !_worker.outstanding();
    }
    void Wait() {
        if (_worker.outstanding())
            _worker.wait();
    }

    // The last work is done
    bool IsThrough() { return _bAlone || _worker.poll(); }

    // For work that the game's thread shares: the core may have something else to do and come to it late, or not at all.
    // False: it still has to look at the last one, which was taken back, or there is no thread
    bool Offer(void (*work)(void *), void *data) {
        if (_bAlone || !_worker.poll())
            return false;
        Start(work, data);
        return true;
    }
    // Nothing of the work is left to begin: waits only if it was begun there. True: nobody has begun it, and nobody will
    bool TakeBack() {
        int open = OPEN;
        if (_state.compare_exchange_strong(open, TAKEN, std::memory_order_acq_rel))
            return true;
        Wait();
        return false;
    }

private:
    // How a thread rounds, and whether the smallest numbers become 0: the result must not hang on who works it out. On a
    // 32 bit ARM each thread begins with what the system gives it, elsewhere with that of its maker
    static uint32_t GetNumbers() {
        uint32_t mode = 0;
#ifdef __arm__
        __asm__ volatile("vmrs %0, fpscr" : "=r"(mode));
#endif
        return mode & 0x03c00000;
    }
    void Run() {
        int open = OPEN;
        if (!_state.compare_exchange_strong(open, BEGUN, std::memory_order_acq_rel))
            return;
#ifdef __arm__
        uint32_t mode;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(mode));
        if ((mode & 0x03c00000) != _nNumbers) {
            mode = (mode & ~uint32_t{0x03c00000}) | _nNumbers;
            __asm__ volatile("vmsr fpscr, %0" : : "r"(mode));
        }
#endif
        _work(_data);
    }

    enum { OPEN, BEGUN, TAKEN };

    fsw::render::Worker _worker;
    bool _bAlone = false;  // there was no thread to be had: it did the first work here, and nobody asks again
    void (*_work)(void *) = nullptr;
    void *_data = nullptr;
    uint32_t _nNumbers = 0;
    std::atomic<int> _state = OPEN;
};

}  // namespace fswth
