#include "fswth/libraries/zero/ZeroStr.h"

#include <algorithm>
#include <string>

namespace fswth {

ZeroStr &ZeroStr::Set(const wchar *pOther) {
    str::Copy(&_buf[0], pOther, _bufSize);
    return *this;
}

ZeroStr &ZeroStr::Set(const char *pOther) {
    if (pOther != _buf)
        str::Copy(&_buf[0], pOther, _bufSize);
    return *this;
}

ZeroStr &ZeroStr::SetN(const char *pOther, int length) {
    length = std::min<int>(length, _bufSize - 1);
    if (pOther != _buf)
        str::Copy(&_buf[0], pOther, length + 1);
    else
        _buf[length] = 0;
    return *this;
}

// length counts the end mark here
ZeroStr &ZeroStr::SetN(const wchar *pOther, int length) {
    str::Copy(&_buf[0], pOther, std::min<int>(length, _bufSize));
    return *this;
}

ZeroStr &ZeroStr::Printf(const char *pFormat, ...) {
    va_list args;
    va_start(args, pFormat);
    str::Format(&_buf[0], _bufSize, pFormat, args);
    va_end(args);
    return *this;
}

ZeroStr &ZeroStr::ToLower() {
    for (char *p = _buf; *p; p++)
        *p = str::Lower(*p);
    return *this;
}

ZeroStr &ZeroStr::ToUpper() {
    for (char *p = _buf; *p; p++)
        *p = str::Upper(*p);
    return *this;
}

ZeroStr &ZeroStr::Append(const char *pOther) {
    str::Append(&_buf[0], pOther, _bufSize);
    return *this;
}

ZeroStr &ZeroStr::Append(char c) {
    const char text[2] = {c, 0};
    return Append(text);
}

ZeroStr &ZeroStr::Reverse() {
    char *p = _buf;
    std::reverse(p, p + GetLength());
    return *this;
}

int ZeroStr::CountToken(unsigned char kToken) const {
    const char *p = _buf;
    return static_cast<int>(std::count(p, p + GetLength(), static_cast<char>(kToken)));
}

void ZeroStr::Trim(char cTrim) {
    const std::string all = GetString();
    const size_t first = all.find_first_not_of(cTrim), last = all.find_last_not_of(cTrim);
    Set(first == std::string::npos ? "" : all.substr(first, last - first + 1).c_str());
}

bool ZeroStr::StripSuffix(char cDelimiter, bool bForceStrip) {
    const char *p = std::strrchr(_buf, cDelimiter);
    if (!p && !bForceStrip)
        return false;
    _buf[p ? p - _buf : 0] = 0;
    return true;
}

bool ZeroStr::GetToken(ZeroStr &outToken, unsigned char kTokenDelim) const {
    const std::string all = GetString();
    const size_t end = all.find(static_cast<char>(kTokenDelim));
    outToken.Set(all.substr(0, end).c_str());
    return end != std::string::npos;
}

bool ZeroStr::GetNextToken(ZeroStr &outToken, unsigned char kTokenDelim, const ZeroStr &kPrefix) const {
    const std::string all = GetString();
    const char *prefix = kPrefix._buf;
    size_t same = 0;
    while (same < all.size() && all[same] == prefix[same])
        same++;
    const size_t end = all.find(static_cast<char>(kTokenDelim), same);
    outToken.Set(all.substr(0, end).c_str());
    return end != std::string::npos;
}

bool ZeroStr::GetAfterToken(ZeroStr &outToken, unsigned char kTokenDelim) const {
    const std::string all = GetString();
    const size_t at = all.find(static_cast<char>(kTokenDelim));
    if (at == std::string::npos)
        return false;
    outToken.Set(all.c_str() + at + 1);
    return true;
}

}  // namespace fswth
