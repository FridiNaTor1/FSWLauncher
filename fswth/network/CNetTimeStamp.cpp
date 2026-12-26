#include "fswth/network/CNetTimeStamp.h"

#include "fswth/libraries/zero/ZeroTime.h"

namespace fswth {

const short CNetTimeStampOffset::MIN_SIGNED_SHORT = -0x8000;
const uint32_t CNetTimeStamp::NETTIMESTAMP_DEFAULT = 0xffffffff;

CNetTimeStamp CNetTimeStamp::GetTickCount() {
    return CNetTimeStamp(ZeroTime::GetSimTime()._lCurrentTime / 330);
}

bool CNetTimeStamp::IsNetworkTurn(uint32_t time) {
    return time / 33 % 10 == 0;
}

CNetTimeStamp::CNetTimeStamp() {
    _netTime = NETTIMESTAMP_DEFAULT;
}

CNetTimeStamp::CNetTimeStamp(uint32_t gameTime) {
    _netTime = gameTime;
}

uint32_t CNetTimeStamp::GetTime() const {
    return _netTime;
}

void CNetTimeStamp::AddLag(uint32_t msec) {
    _netTime += msec;
}

bool CNetTimeStamp::operator==(const CNetTimeStamp &time) const {
    return _netTime == time._netTime;
}

bool CNetTimeStamp::operator!=(const CNetTimeStamp &time) const {
    return _netTime != time._netTime;
}

bool CNetTimeStamp::operator<(const CNetTimeStamp &time) const {
    return _netTime < time._netTime;
}

bool CNetTimeStamp::operator>(const CNetTimeStamp &time) const {
    return _netTime > time._netTime;
}

bool CNetTimeStamp::operator>=(const CNetTimeStamp &time) const {
    return _netTime >= time._netTime;
}

bool CNetTimeStamp::operator<=(const CNetTimeStamp &time) const {
    return _netTime <= time._netTime;
}

uint32_t CNetTimeStamp::operator-(const CNetTimeStamp &time) const {
    return _netTime > time._netTime ? _netTime - time._netTime : time._netTime - _netTime;
}

bool CNetTimeStamp::IsConsecutive(const CNetTimeStamp &time) const {
    return *this - time == 1;
}

CNetTimeStampOffset::CNetTimeStampOffset(short s) {
    _offset = s;
}

CNetTimeStampOffset::CNetTimeStampOffset(CNetTimeStamp &time) {
    _offset = (short)(CNetTimeStamp::GetTickCount() - time);
}

CNetTimeStampOffset::CNetTimeStampOffset(const CNetTimeStamp &time, const CNetTimeStamp &relative) {
    _offset = (short)(time - relative);
}

CNetTimeStamp CNetTimeStampOffset::GetTime(const CNetTimeStamp &relative) const {
    return CNetTimeStamp(relative - CNetTimeStamp((uint32_t)(int32_t)_offset));
}

bool CNetTimeStampOffset::operator==(short s) const {
    return _offset == s;
}

bool CNetTimeStampOffset::operator!=(short s) const {
    return _offset != s;
}

}  // namespace fswth
