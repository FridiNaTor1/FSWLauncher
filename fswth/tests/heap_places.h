#pragma once
#include <cstddef>

// Where something lies in memory is different on every machine, and nothing of the game may depend on it: not on two things
// having had the same place one after the other, and not on which of two lies first. These are the two extremes for everything
// that comes from "new"; a session or a recording has to go the same way with both.
namespace heap_places {

enum Places {
    ANY,    // as the system gives them
    LAST,   // the place that became free last
    NEVER,  // no place twice, and each one below the one before
};

bool Set(Places places);  // false: not on this system

// The next "new" of so many bytes or more gets none
bool Refuse(size_t least);  // false: not on this system
bool HasRefused();

}  // namespace heap_places
