#include "fswth/libraries/zero/ZeroUtils.h"

namespace fswth {

template <typename C>
static C ToUpper(C c) {
    return c >= 'a' && c <= 'z' ? static_cast<C>(c - 32) : c;
}

// Where substring starts in string, upper and lower case being the same
template <typename C>
static const C *FindNoCase(const C *string, const C *substring) {
    if (!substring)
        return string;
    if (!string)
        return nullptr;
    for (; *string; string++) {
        const C *a = string, *b = substring;
        while (*b && ToUpper(*a) == ToUpper(*b))
            a++, b++;
        if (!*b)
            return string;
    }
    return nullptr;
}

const char *stristr(const char *string, const char *substring) {
    return FindNoCase(string, substring);
}

const wchar *wcsistr(const wchar *string, const wchar *substring) {
    return FindNoCase(string, substring);
}

}  // namespace fswth
