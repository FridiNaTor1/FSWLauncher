#pragma once
// The words of a line, as the C library's strtok gives them: separators in a row count as one, and an empty field is
// not a word. The text is cut in place.
#include <cstring>

namespace fswth {

class Tokens {
public:
    explicit Tokens(char *text) : _pNext(text) {}
    // nullptr: no words are left
    char *Next(const char *separators) {
        _pNext += std::strspn(_pNext, separators);
        if (!*_pNext)
            return nullptr;
        char *const word = _pNext;
        _pNext += std::strcspn(_pNext, separators);
        if (*_pNext)
            *_pNext++ = '\0';
        return word;
    }

private:
    char *_pNext;
};

}  // namespace fswth
