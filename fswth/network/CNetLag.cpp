#include "fswth/network/CNetLag.h"

#include "fswth/network/CNetTimeStamp.h"

namespace fswth {

uint32_t CNetLag::_Lag = 2;
bool CNetLag::_bLagInitial = true;

CNetLag::CNetLag() {
    Reset();
}

void CNetLag::Reset() {
    _gotTime._netTime = 0;
    _oGotTime._netTime = 0;
    _oOnTime._netTime = 0;
    _Lag = 2;
    _bLagInitial = true;
}

CNetTimeStamp CNetLag::GetCmdTime() const {
    return CNetTimeStamp(CNetTimeStamp::GetTickCount()._netTime + 2);
}

CNetTimeStamp CNetLag::GetGotTime() const {
    return _gotTime;
}

CNetTimeStamp CNetLag::GetOOnTime() const {
    return _oOnTime;
}

CNetTimeStamp CNetLag::GetOGotTime() const {
    return _oGotTime;
}

bool CNetLag::ShouldWait() const {
    return CNetTimeStamp::GetTickCount() >= _gotTime;
}

bool CNetLag::ShouldResend() const {
    return true;
}

void CNetLag::UpdateGotTime(const CNetTimeStamp &gotTime) {
    if (_gotTime >= gotTime)
        return;
    if (gotTime.IsConsecutive(_gotTime)) {
        _gotTime = gotTime;
        _Lag = 2;
        return;
    }
    _Lag = 1;
}

void CNetLag::UpdateOGotTime(const CNetTimeStamp &oGotTime) {
    _oGotTime._netTime = oGotTime._netTime;
    _oOnTime._netTime = oGotTime._netTime;
}

uint32_t CNetLag::GetLagTime() {
    return _Lag;
}

void CNetLag::Update(const CNetCommandSet &set) {}

}  // namespace fswth
