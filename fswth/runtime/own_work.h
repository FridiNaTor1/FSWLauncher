#pragma once
// The work a machine does for its own player alone: his interface, the formation at his cursor, his camera, his picture, his
// sound. In a session every machine does another one, and with other pictures, so nothing of it may stay in what the game reads
// afterwards. The original has one player and one step a picture: there the interface's questions go into the same caches as the
// men's, and an answer from a cache isn't always the one that would be found anew. While a Scope is there the caches are other
// ones, and what is kept at the first question is only read.
namespace fswth::own_work {

extern int g_nScopes;

inline bool IsActive() {
    return g_nScopes > 0;
}

class Scope {
public:
    explicit Scope(const char *what);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    const char *_what;
};

// For tests: the game's state is taken before and after, and what has changed is told on stderr
extern bool g_bCheck;
int CountChanges();

}  // namespace fswth::own_work
