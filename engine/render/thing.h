#pragma once
// By what the pictures between two ticks (render/pose_blend.h) know a thing again: a number that no other has had. Its
// address or its slot won't do. As soon as one has gone, the next can lie there, and would come from where that one was.
#include <cstdint>
#include <utility>

namespace fsw::render {

uint32_t newThing();  // never 0

// The number of the thing that has this as a member. A copy is another thing. What moves to another place in memory (a
// vector that grows) stays the one it was.
class Thing {
public:
    Thing() = default;
    Thing(const Thing&) {}
    Thing(Thing&& o) noexcept : m_number(std::exchange(o.m_number, newThing())) {}
    Thing& operator=(const Thing&) { return renew(), *this; }
    Thing& operator=(Thing&& o) noexcept { return std::swap(m_number, o.m_number), *this; }
    operator uint32_t() const { return m_number; }
    void renew() { m_number = newThing(); }  // from now on it is another

private:
    uint32_t m_number = newThing();
};

}  // namespace fsw::render
