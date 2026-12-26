#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroUtils.h"
#include "fswth/runtime/strings.h"

namespace fswth {

class ZeroWideStr {
public:
    // only as the base of ZeroWideStrT, which has the characters
    ZeroWideStr(const ZeroWideStr &) = delete;
    ZeroWideStr &operator=(const ZeroWideStr &) = delete;
    ZeroWideStr &Set(const char *pOther);
    ZeroWideStr &Set(const wchar *pOther);
    ZeroWideStr &Printf(const wchar *pFormat, ...);
    ZeroWideStr &ToLower();
    ZeroWideStr &ToUpper();
    ZeroWideStr &Append(wchar c);
    ZeroWideStr &Append(const wchar *pOther);
    ZeroWideStr &Reverse();
    const wchar *GetString() const { return _buf; }
    int GetLength() const { return str::Len(&_buf[0]); }
    bool Compare(const wchar *pOther) const { return !str::Compare(&_buf[0], pOther); }
    bool CompareCaseInsensitive(const wchar *pOther) const { return !str::CompareNoCase(&_buf[0], pOther); }
    bool CompareWildcard(const wchar *pWildcard) const { return str::Wildcard(&_buf[0], pWildcard, false); }
    bool CompareWildcardCaseInsensitive(const wchar *pWildcard) const { return str::Wildcard(&_buf[0], pWildcard, true); }
    bool Contains(const wchar *pOther) const { return str::Find(&_buf[0], pOther); }
    bool ContainsCaseInsensitive(const wchar *pOther) const { return wcsistr(_buf, pOther); }
    bool BeginsWith(const wchar *pOther) const { return !str::Compare(&_buf[0], pOther, str::Len(pOther)); }
    bool BeginsWithCaseInsensitive(const wchar *pOther) const { return !str::CompareNoCase(&_buf[0], pOther, str::Len(pOther)); }
    bool EndsWith(const wchar *pOther) const {
        const int from = GetLength() - str::Len(pOther);
        return from >= 0 && !str::Compare(&_buf[0] + from, pOther);
    }
    bool EndsWithCaseInsensitive(const wchar *pOther) const {
        const int from = GetLength() - str::Len(pOther);
        return from >= 0 && !str::CompareNoCase(&_buf[0] + from, pOther);
    }
    bool operator!=(const ZeroWideStr &o) const { return !Compare(o._buf); }
    bool operator!=(const wchar *pOther) const { return !Compare(pOther); }
    bool operator==(const ZeroWideStr &o) const { return Compare(o._buf); }
    bool operator==(const wchar *pOther) const { return Compare(pOther); }
    bool operator<(const ZeroWideStr &o) const { return *this < o._buf; }
    bool operator<(const wchar *pOther) const { return str::Compare(&_buf[0], pOther) < 0; }
    bool operator<=(const ZeroWideStr &o) const { return *this <= o._buf; }
    bool operator<=(const wchar *pOther) const { return str::Compare(&_buf[0], pOther) <= 0; }
    bool operator>(const ZeroWideStr &o) const { return *this > o._buf; }
    bool operator>(const wchar *pOther) const { return str::Compare(&_buf[0], pOther) > 0; }
    bool operator>=(const ZeroWideStr &o) const { return *this >= o._buf; }
    bool operator>=(const wchar *pOther) const { return str::Compare(&_buf[0], pOther) >= 0; }
    operator const wchar *() const { return _buf; }
    operator wchar *() { return _buf; }
    ZeroWideStr &operator+=(const wchar *pOther) { return Append(pOther); }

    unsigned short _bufSize;
    FirstCharacters<wchar, 1> _buf;  // goes on in the derived class

protected:
    ZeroWideStr() {}
};

template <int N>
class ZeroWideStrT : public ZeroWideStr {
public:
    ZeroWideStrT() {
        _bufSize = N;
        _buf[0] = 0;
    }
    ZeroWideStrT(const char *pOther) : ZeroWideStrT() { Set(pOther); }
    ZeroWideStrT(const wchar *pOther) : ZeroWideStrT() { Set(pOther); }
    ZeroWideStrT(const ZeroWideStrT &other) : ZeroWideStrT() { Set(other.GetString()); }
    ZeroWideStrT &operator=(const ZeroWideStrT &other) {
        Set(other.GetString());
        return *this;
    }
    ZeroWideStrT &operator=(const wchar *pOther) {
        Set(pOther);
        return *this;
    }

    wchar m_additionalBuf[N - 1];
};

}  // namespace fswth
