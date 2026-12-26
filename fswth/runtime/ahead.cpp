#include "fswth/runtime/ahead.h"

#include <thread>

#include "engine/once.h"

namespace fswth {

Ahead &Ahead::Get() {
    return fsw::Once([]() -> auto & {
        static Ahead ahead;
        return ahead;
    });
}

void Ahead::Open(Row row, Work work, void *data, uint32_t nPieces) {
    Pieces &pieces = _rows[row];
    if (pieces.open.load(std::memory_order_relaxed))
        CloseAll();
    if (pieces.room < nPieces) {
        pieces.room = nPieces + nPieces / 2;
        pieces.states = std::make_unique<std::atomic<uint8_t>[]>(pieces.room);
    }
    for (uint32_t i = 0; i < nPieces; i++)
        pieces.states[i].store(FREE, std::memory_order_relaxed);
    pieces.work = work;
    pieces.data = data;
    pieces.count = nPieces;
    pieces.next = 0;
    _bUsed = true;
    pieces.open.store(true);
    // Still at another row it finds this one by itself. Without the time for it, or just about to leave, it may find it as well: the
    // row stays open, and only the state of a piece says whose it is
    if (!_bRunning.exchange(true) && !_beside.Offer([](void *self) { static_cast<Ahead *>(self)->Run(); }, this))
        _bRunning.store(false);
}

bool Ahead::Take(Row row, uint32_t piece) {
    Pieces &pieces = _rows[row];
    if (!pieces.open.load(std::memory_order_relaxed) || piece >= pieces.count)
        return false;
    uint8_t state = FREE;
    if (pieces.states[piece].compare_exchange_strong(state, TAKEN, std::memory_order_acquire))
        return false;
    // A piece is short: on the console the other core is through before this one could have found something else
    for (unsigned n = 1; state == BEGUN; n++) {
#ifndef __vita__
        if (n % 1024 == 0)
            std::this_thread::yield();
#endif
        state = pieces.states[piece].load(std::memory_order_acquire);
    }
    return state == READY;
}

// One piece of the most urgent row that has any left
bool Ahead::DoNext() {
    for (Pieces &row : _rows) {
        if (!row.open.load(std::memory_order_acquire))
            continue;
        while (row.next < row.count) {
            const uint32_t piece = row.next++;
            uint8_t state = FREE;
            if (!row.states[piece].compare_exchange_strong(state, BEGUN, std::memory_order_relaxed))
                continue;
            row.work(row.data, piece);
            row.states[piece].store(READY, std::memory_order_release);
            return true;
        }
    }
    return false;
}

void Ahead::Run() {
    while (!_bClosing.load(std::memory_order_relaxed)) {
        if (DoNext())
            continue;
        // A row may have been opened since: whoever sets the mark again goes on
        _bRunning.store(false);
        bool left = false;
        for (Pieces &row : _rows)
            left |= row.open.load() && row.next < row.count;
        if (!left || _bRunning.exchange(true))
            return;
    }
}

void Ahead::CloseAll() {
    _bClosing.store(true, std::memory_order_relaxed);
    _beside.TakeBack();
    _bClosing.store(false, std::memory_order_relaxed);
    _bRunning.store(false, std::memory_order_relaxed);
    for (Pieces &row : _rows)
        row.open.store(false, std::memory_order_relaxed);
    _bUsed = false;
}

}  // namespace fswth
