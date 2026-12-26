#pragma once
// The players at this machine: one, or two to four with split screen. Each has their own command interface, HUD,
// camera, cursors and controller. The original has one object of each of those; here there is one per local player, and
// the code that uses them works for the player whose turn it is (Current).
// The simulation must never ask who that is: the machines of a session have different local players.
#include <cstddef>
#include <cstring>
#include <new>

namespace fswth::local_players {

inline constexpr int kMax = 4;

namespace detail {
inline int g_count = 1;
inline int g_current = 0;
inline int g_shell = 0;
}  // namespace detail

inline int Count() { return detail::g_count; }
inline int Current() { return detail::g_current; }
// Whose front end it is: 0 the machine's, with one player that is theirs. With several each player also has one in the
// window, k + 1 for the k-th: reports, objectives, hints and maps while the game goes on (ui/menusystem/MissionShells.h).
// In a player's turn it is the window's, outside of one the machine's.
inline int CurrentShell() { return detail::g_shell; }

// Between missions only
inline void SetCount(int count) {
    detail::g_count = count < 1 ? 1 : count > kMax ? kMax : count;
    detail::g_current = 0;
    detail::g_shell = 0;
}

class Scope {
public:
    explicit Scope(int player) : Scope(player, detail::g_count > 1 ? player + 1 : 0) {}
    Scope(int player, int shell) : _previous(detail::g_current), _previousShell(detail::g_shell) { Set(player, shell); }
    ~Scope() { Set(_previous, _previousShell); }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    // With one player nothing is written: a second thread that draws asks whose turn it is, too (XBTwoLists)
    static void Set(int player, int shell) {
        if (detail::g_current != player)
            detail::g_current = player;
        if (detail::g_shell != shell)
            detail::g_shell = shell;
    }

    int _previous, _previousShell;
};

template <typename F>
void ForEach(F &&visit) {
    for (int player = 0; player < Count(); player++) {
        Scope scope(player);
        visit();
    }
}

// One T for each of N. The first one's is a part of this and exists from the start, as the original's; the others are
// made when they are first asked for, in their turn, and then stay.
template <typename T, int N, int (*INDEX)()>
class PerIndex {
public:
    PerIndex() = default;
    PerIndex(const PerIndex &) = delete;
    PerIndex &operator=(const PerIndex &) = delete;

    T &operator*() { return (*this)[INDEX()]; }
    T *operator->() { return &(*this)[INDEX()]; }
    T &operator[](int index) {
        if (index == 0)
            return _first;
        T *&item = _others[index - 1];
        if (!item) {
            Scope scope(INDEX == CurrentShell ? index - 1 : index);
            item = new (Allocate()) T();
        }
        return *item;
    }

private:
    // Zeroed like the memory of a global: some of the original's constructors leave members as they are
    static void *Allocate() {
        const std::size_t align = alignof(T) > alignof(std::max_align_t) ? alignof(T) : alignof(std::max_align_t);
        const std::size_t size = (sizeof(T) + align - 1) / align * align;
        void *memory = ::operator new(size, std::align_val_t(align));
        std::memset(memory, 0, size);
        return memory;
    }

    T _first;
    T *_others[N - 1] = {};
};

template <typename T>
using PerPlayer = PerIndex<T, kMax, Current>;
template <typename T>
using PerShell = PerIndex<T, kMax + 1, CurrentShell>;

}  // namespace fswth::local_players
