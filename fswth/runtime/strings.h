#pragma once
// The C string functions of the original's runtime for both character types. Case only counts for ASCII, and wchar_t
// is 16 bits wide everywhere.
#include <cstdarg>
#include "fswth/runtime/base_types.h"

namespace fswth {

// The first characters of a string that goes on in the derived class. Used as a pointer: with an array of this length the
// compiler takes every index behind it for impossible and ends loops early.
template <typename C, int N>
class FirstCharacters {
public:
    FirstCharacters() {}
    FirstCharacters(const FirstCharacters &) = delete;  // so that a "%s" gets a pointer and not this object
    FirstCharacters &operator=(const FirstCharacters &) = delete;
    operator C *() { return reinterpret_cast<C *>(this); }
    operator const C *() const { return reinterpret_cast<const C *>(this); }

private:
    C _first[N];
};

}  // namespace fswth

namespace fswth::str {

template <typename C>
int Len(const C *s) {
    int n = 0;
    while (s[n])
        n++;
    return n;
}

template <typename C>
C Lower(C c) {
    return c >= 'A' && c <= 'Z' ? static_cast<C>(c + 32) : c;
}

template <typename C>
C Upper(C c) {
    return c >= 'a' && c <= 'z' ? static_cast<C>(c - 32) : c;
}

inline unsigned int Code(char c) { return static_cast<unsigned char>(c); }
inline unsigned int Code(wchar c) { return c; }

// strcmp / strncmp
template <typename C>
int Compare(const C *a, const C *b, int count = 0x7fffffff) {
    for (; count > 0; count--, a++, b++)
        if (*a != *b || !*a)
            return Code(*a) < Code(*b) ? -1 : Code(*a) > Code(*b);
    return 0;
}

// stricmp / strnicmp
template <typename C>
int CompareNoCase(const C *a, const C *b, int count = 0x7fffffff) {
    for (; count > 0; count--, a++, b++)
        if (Lower(*a) != Lower(*b) || !*a)
            return Code(Lower(*a)) < Code(Lower(*b)) ? -1 : Code(Lower(*a)) > Code(Lower(*b));
    return 0;
}

// Copies as much as fits in size characters with the end mark; the types may differ (a letter a char cannot hold
// becomes '?')
template <typename D, typename S>
void Copy(D *to, const S *from, int size) {
    if (size <= 0)
        return;
    int i = 0;
    for (; from && from[i] && i < size - 1; i++)
        to[i] = sizeof(D) < sizeof(S) && Code(from[i]) > 255 ? D('?') : static_cast<D>(Code(from[i]));
    to[i] = 0;
}

template <typename C>
void Append(C *to, const C *from, int size) {
    const int n = Len(to);
    Copy(to + n, from, size - n);
}

template <typename C>
const C *Find(const C *s, const C *part) {
    const int n = Len(part);
    for (;; s++) {
        if (!Compare(s, part, n))
            return s;
        if (!*s)
            return nullptr;
    }
}

// * any run, ? one character
template <typename C>
bool Wildcard(const C *s, const C *card, bool noCase) {
    for (;; s++, card++) {
        if (*card == '*') {
            if (!card[1])
                return true;
            for (; *s; s++)
                if (Wildcard(s, card + 1, noCase))
                    return true;
            return false;
        }
        if (!*s || !*card)
            return !*s && !*card;
        if (*card != '?' && (noCase ? Lower(*s) != Lower(*card) : *s != *card))
            return false;
    }
}

// _vsnprintf and _vsnwprintf with an end mark in any case. %s is a string of the format's own character type, %S one
// of the other, %hs always char, %ls always wchar; l means 32 bits, I64 and ll mean 64.
int Format(char *to, int size, const char *format, va_list args);
int Format(wchar *to, int size, const wchar *format, va_list args);

}  // namespace fswth::str
