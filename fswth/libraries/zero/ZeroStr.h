#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroUtils.h"
#include "fswth/runtime/strings.h"

namespace fswth {

class ZeroStr {
public:
    // only as the base of ZeroStrT, which has the characters
    ZeroStr(const ZeroStr &) = delete;
    ZeroStr &operator=(const ZeroStr &) = delete;
    ZeroStr &Set(const char *pOther);
    ZeroStr &Set(const wchar *pOther);
    ZeroStr &SetN(const wchar *pOther, int length);
    ZeroStr &SetN(const char *pOther, int length);
    ZeroStr &Printf(const char *pFormat, ...);
    ZeroStr &ToLower();
    ZeroStr &ToUpper();
    ZeroStr &Append(char c);
    ZeroStr &Append(const char *pOther);
    ZeroStr &Reverse();
    const char *GetString() const { return _buf; }
    int GetLength() const { return str::Len(&_buf[0]); }
    bool Compare(const char *pOther) const { return !str::Compare(&_buf[0], pOther); }
    bool CompareCaseInsensitive(const char *pOther) const { return !str::CompareNoCase(&_buf[0], pOther); }
    bool CompareWildcard(const char *pWildcard) const { return str::Wildcard(&_buf[0], pWildcard, false); }
    bool CompareWildcardCaseInsensitive(const char *pWildcard) const { return str::Wildcard(&_buf[0], pWildcard, true); }
    bool Contains(const char *pOther) const { return str::Find(&_buf[0], pOther); }
    bool ContainsCaseInsensitive(const char *pOther) const { return stristr(_buf, pOther); }
    bool BeginsWith(const char *pOther) const { return !str::Compare(&_buf[0], pOther, str::Len(pOther)); }
    bool BeginsWithCaseInsensitive(const char *pOther) const { return !str::CompareNoCase(&_buf[0], pOther, str::Len(pOther)); }
    bool EndsWith(const char *pOther) const {
        const int from = GetLength() - str::Len(pOther);
        return from >= 0 && !str::Compare(&_buf[0] + from, pOther);
    }
    bool EndsWithCaseInsensitive(const char *pOther) const {
        const int from = GetLength() - str::Len(pOther);
        return from >= 0 && !str::CompareNoCase(&_buf[0] + from, pOther);
    }
    // The part up to the first kTokenDelim; false: there is none, outToken holds everything
    bool GetToken(ZeroStr &outToken, unsigned char kTokenDelim) const;
    // The same behind the characters shared with kPrefix
    bool GetNextToken(ZeroStr &outToken, unsigned char kTokenDelim, const ZeroStr &kPrefix) const;
    // What follows the first kTokenDelim
    bool GetAfterToken(ZeroStr &outToken, unsigned char kTokenDelim) const;
    int CountToken(unsigned char kToken) const;
    void Trim(char cTrim);
    // Cuts at the last cDelimiter; without one the string becomes empty if bForceStrip
    bool StripSuffix(char cDelimiter, bool bForceStrip);
    ZeroStr *NullIfEmpty() { return _buf[0] ? this : nullptr; }
    bool operator!=(const ZeroStr &o) const { return !Compare(o._buf); }
    bool operator!=(const char *pOther) const { return !Compare(pOther); }
    bool operator==(const ZeroStr &o) const { return Compare(o._buf); }
    bool operator==(const char *pOther) const { return Compare(pOther); }
    bool operator<(const ZeroStr &o) const { return *this < o._buf; }
    bool operator<(const char *pOther) const { return str::Compare(&_buf[0], pOther) < 0; }
    bool operator<=(const ZeroStr &o) const { return *this <= o._buf; }
    bool operator<=(const char *pOther) const { return str::Compare(&_buf[0], pOther) <= 0; }
    bool operator>(const ZeroStr &o) const { return *this > o._buf; }
    bool operator>(const char *pOther) const { return str::Compare(&_buf[0], pOther) > 0; }
    bool operator>=(const ZeroStr &o) const { return *this >= o._buf; }
    bool operator>=(const char *pOther) const { return str::Compare(&_buf[0], pOther) >= 0; }
    operator const char *() const { return _buf; }
    operator char *() { return _buf; }
    ZeroStr &operator+=(const char *pOther) { return Append(pOther); }

    unsigned short _bufSize;
    FirstCharacters<char, 2> _buf;  // goes on in the derived class

protected:
    ZeroStr() {}
};

template <int N>
class ZeroStrT : public ZeroStr {
public:
    ZeroStrT() {
        _bufSize = N;
        _buf[0] = 0;
    }
    ZeroStrT(const char *pOther) : ZeroStrT() { Set(pOther); }
    ZeroStrT(const wchar *pOther) : ZeroStrT() { Set(pOther); }
    ZeroStrT(const ZeroStrT &other) : ZeroStrT() { Set(other.GetString()); }
    ZeroStrT &operator=(const ZeroStrT &other) {
        Set(other.GetString());
        return *this;
    }
    ZeroStrT &operator=(const char *pOther) {
        Set(pOther);
        return *this;
    }

    char m_additionalBuf[N - 2];
};

}  // namespace fswth
