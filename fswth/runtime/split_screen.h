#pragma once
// Two to four players on one display: where each one's window is, and drawing into it. A window is a picture of its own
// with its own camera, so what the game draws for the whole screen (shadows, fog, blur, HUD, texts) works in it
// unchanged. With one player there are no windows and nothing here does anything.
#include <vector>

#include "fswth/fwd.h"
#include "fswth/runtime/local_players.h"

namespace fswth::split_screen {

struct Window {
    int x = 0, y = 0, width = 0, height = 0;
    bool operator==(const Window &) const = default;
};
enum class Pair { AUTOMATIC, SIDE_BY_SIDE, ABOVE };  // two windows; automatic: by the display's shape
struct Options {
    Pair pair = Pair::AUTOMATIC;
    bool row = false;    // three or four beside each other instead of in quarters: only on displays of 32:9 and wider
    bool wide = true;    // three players: the first one gets the free quarter too
};
bool CanBeRow(int width, int height);
// `count` windows of a display, and what stays free of it as one more (three players in quarters)
std::vector<Window> Divide(int count, int width, int height, const Options &options);

// How many play at this machine in the next mission, each one's controller port: from the page where they join
void SetPlayers(const std::vector<int> &ports);
// The mission begins: their windows, HUDs and controllers. Leave: the windows are gone, back to one player
void Begin();
void Leave();

void SetOptions(const Options &options);
const Options &GetOptions();

// The current player's turn with everything that belongs to it: the camera, and their window as the picture that is
// drawn to and whose size counts. Nests; the end of the last one gives the whole display back.
class Turn {
public:
    explicit Turn(int player);
    ~Turn();
    Turn(const Turn &) = delete;
    Turn &operator=(const Turn &) = delete;

private:
    local_players::Scope _scope;
    int _window;  // the one before
};

inline bool IsActive() { return local_players::Count() > 1; }
// Cinematics and the end of the game have the whole display, seen by the first player's camera
bool IsWhole();

template <typename F>
void ForEachWindow(F &&visit) {
    for (int player = 0; player < local_players::Count(); player++) {
        Turn turn(player);
        visit();
    }
}

// Only the windows that are drawn: the first one alone while it has the whole display
template <typename F>
void ForEachShown(F &&visit) {
    const int count = IsWhole() ? 1 : local_players::Count();
    for (int player = 0; player < count; player++) {
        Turn turn(player);
        visit();
    }
}

// For what is one for all in the game but asks where the camera is: the player whose camera is nearest
int GetNearest(const ZeroVector3 &position);
// True if it is for one of the players, each asked in their turn
template <typename F>
bool Any(F &&test) {
    bool found = false;
    local_players::ForEach([&] { found = found || test(); });
    return found;
}

// The current player's camera was put somewhere else (display's pictures between the steps)
void Cut();
// The windows' pictures onto the display, before what is drawn over all of them
void Compose();
Window GetWindow(int player);  // the whole display with one player
// The free quarter; empty: there is none
Window GetFree();
// What `draw` draws, into the free quarter. After Compose.
void DrawFree(void (*draw)());

}  // namespace fswth::split_screen
