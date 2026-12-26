#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

class XBWaterEnvironment {
public:
    static XBWaterEnvironment &Get();
    ~XBWaterEnvironment();
    void update();
    void init();
    void commit();
    XBWaterEnvironment(const XBWaterEnvironment &) = default;
    XBWaterEnvironment();
    XBWaterEnvironment &operator=(const XBWaterEnvironment &) = default;

    ZeroVector4 _sFreq;
    ZeroVector4 _tFreq;
    ZeroVector4 _help;
    ZeroVector4 _sin;
    ZeroVector4 _cos;
    ZeroVector4 _waveSpeed;
    ZeroVector4 _waveHeight;
    ZeroVector4 _clip;
};

extern ZeroStateGroup *g__lpDefaultWaterStates;

}  // namespace fswth
