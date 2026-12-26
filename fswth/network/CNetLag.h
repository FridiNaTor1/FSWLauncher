#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetTimeStamp.h"

namespace fswth {

class CNetLag {
public:
    CNetLag();
    void Reset();
    void Update(const CNetCommandSet &set);
    CNetTimeStamp GetCmdTime() const;
    CNetTimeStamp GetGotTime() const;
    CNetTimeStamp GetOOnTime() const;
    CNetTimeStamp GetOGotTime() const;
    bool ShouldWait() const;
    bool ShouldResend() const;
    static uint32_t GetLagTime();
    void UpdateGotTime(const CNetTimeStamp &gotTime);
    void UpdateOGotTime(const CNetTimeStamp &oGotTime);

    CNetTimeStamp _gotTime;
    CNetTimeStamp _oGotTime;
    CNetTimeStamp _oOnTime;
    static uint32_t _Lag;
    static bool _bLagInitial;
};

}  // namespace fswth
