#pragma once
// Pieces of the picture that the second core works out ahead of the game's thread. That one asks for each piece when its turn has
// come: is it ready, it takes it; has nobody begun it, it does it itself. Both use the same functions, so the picture doesn't hang
// on whether and when the other core finds the time. Meanwhile the game stands still: a piece reads of it and changes nothing that
// another one or the game's thread looks at.
#include <atomic>
#include <cstdint>
#include <memory>

#include "fswth/runtime/beside.h"

namespace fswth {

class Ahead {
public:
    // What there is to do, the most urgent first: the core looks after each piece whether something more urgent has come
    enum Row { TURNS, PARTS, SHEETS, ROWS };
    using Work = void (*)(void *data, uint32_t piece);

    static Ahead &Get();
    // The core does the pieces in their order, as many as it has the time for
    void Open(Row row, Work work, void *data, uint32_t nPieces);
    // True: the piece is ready. False: it is the caller's now, or the row isn't open. Asked once for each
    bool Take(Row row, uint32_t piece);
    // Before anything changes that a piece may read. Then nobody works on one, and all rows are closed
    void Close() {
        if (_bUsed)
            CloseAll();
    }

private:
    enum State : uint8_t { FREE, BEGUN, READY, TAKEN };
    struct Pieces {
        Work work = nullptr;
        void *data = nullptr;
        uint32_t count = 0, room = 0;
        uint32_t next = 0;  // the core's
        std::unique_ptr<std::atomic<uint8_t>[]> states;
        std::atomic<bool> open = false;
    };

    void CloseAll();
    void Run();
    bool DoNext();

    Pieces _rows[ROWS];
    Beside _beside;
    std::atomic<bool> _bRunning = false, _bClosing = false;
    bool _bUsed = false;
};

}  // namespace fswth
