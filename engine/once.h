#pragma once
// For a static object in a function that is asked for very often:
//   Manager& Get() { return fsw::Once([]() -> auto& { static Manager one; return one; }); }
// The compiler's own code looks at every call whether `one` is made already, and before anything in it is read comes a memory
// barrier, as another thread may have made it just now. On a 32-bit ARM processor that is an instruction of its own, which waits
// for all memory accesses before it; a step of Ten Hammers went that way 5,000 times. Here only the first call does (it makes the
// object, at the same moment and as guarded as ever), the others read where it is.
//
// What that leans on: the place is written when the object is complete (release). Whoever finds it there must not see less of the
// object. An acquire load says so; it is a plain load on x86 and one instruction on a 64-bit ARM. The PS Vita's Cortex-A9 has no
// such instruction, but it keeps the order of two loads by itself when the second one takes its address from the first (ARMv7's
// address dependency). So there it is a plain load as well, and the game's second core may call this like all others.
// Two things to mind: that order holds for what is read through the reference, not for what else the maker wrote elsewhere; and
// the object has to stay where it is until the program ends, so nothing that is made anew or given back.
#include <atomic>
#include <type_traits>

namespace fsw {
template <class Make>
auto& Once(Make make) {
    using Object = std::remove_reference_t<decltype(make())>;
    static constinit std::atomic<Object*> place{nullptr};  // every lambda is a type of its own, with a place of its own
#ifdef __vita__
    Object* object = place.load(std::memory_order_relaxed);
    asm("" : "+r"(object));  // the address has to come out of that load, even if the compiler should know it
#else
    Object* object = place.load(std::memory_order_acquire);
#endif
    if (!object) [[unlikely]] place.store(object = &make(), std::memory_order_release);
    return *object;
}
}  // namespace fsw
