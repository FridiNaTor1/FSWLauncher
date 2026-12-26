#pragma once
// Bodies of functions that are not ported yet: they report their name once and return zero.
#include <cstddef>
#include <new>
#include <type_traits>

namespace fswth {

bool ReportUnported(const char *pName);  // unported.cpp

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
// A zero of any type, also of ones without a default constructor and of references.
template <typename T>
T Blank() {
    using V = std::remove_cv_t<std::remove_reference_t<T>>;
    if constexpr (std::is_void_v<V>) {
        return;
    } else if constexpr (std::is_reference_v<T>) {
        alignas(16) static unsigned char s_Zero[4096];  // V may be incomplete here
        return static_cast<T>(*reinterpret_cast<V *>(s_Zero));
    } else if constexpr (std::is_default_constructible_v<V>) {
        return V();
    } else {
        alignas(16) static unsigned char s_Zero[sizeof(V)];
        return *reinterpret_cast<V *>(s_Zero);
    }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

}  // namespace fswth

#define UNPORTED(name)                                                       \
    do {                                                                     \
        [[maybe_unused]] static const bool s_Once = ::fswth::ReportUnported(name); \
    } while (0)
#define UNPORTED_RETURN(name, ...) \
    do {                           \
        UNPORTED(name);            \
        return ::fswth::Blank<__VA_ARGS__>(); \
    } while (0)
