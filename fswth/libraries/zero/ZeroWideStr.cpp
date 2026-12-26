#include "fswth/libraries/zero/ZeroWideStr.h"

#include <algorithm>

namespace fswth {

ZeroWideStr &ZeroWideStr::Set(const wchar *pOther) {
    if (pOther != _buf)
        str::Copy(&_buf[0], pOther, _bufSize);
    return *this;
}

ZeroWideStr &ZeroWideStr::Set(const char *pOther) {
    str::Copy(&_buf[0], pOther, _bufSize);
    return *this;
}

ZeroWideStr &ZeroWideStr::Printf(const wchar *pFormat, ...) {
    va_list args;
    va_start(args, pFormat);
    str::Format(&_buf[0], _bufSize, pFormat, args);
    va_end(args);
    return *this;
}

ZeroWideStr &ZeroWideStr::ToLower() {
    for (wchar *p = _buf; *p; p++)
        *p = str::Lower(*p);
    return *this;
}

ZeroWideStr &ZeroWideStr::ToUpper() {
    for (wchar *p = _buf; *p; p++)
        *p = str::Upper(*p);
    return *this;
}

ZeroWideStr &ZeroWideStr::Append(const wchar *pOther) {
    str::Append(&_buf[0], pOther, _bufSize);
    return *this;
}

ZeroWideStr &ZeroWideStr::Append(wchar c) {
    const wchar text[2] = {c, 0};
    return Append(text);
}

ZeroWideStr &ZeroWideStr::Reverse() {
    wchar *p = _buf;
    std::reverse(p, p + GetLength());
    return *this;
}

}  // namespace fswth
