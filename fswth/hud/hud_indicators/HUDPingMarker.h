#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDPanel.h"

namespace fswth {

enum HUDPingMarkerState : int {
    HUD_PING_MARKER_STATE_INACTIVE, HUD_PING_MARKER_STATE_ACTIVE, HUD_PING_MARKER_STATE_FADE_OUT,
};

class HUDPingMarker {
public:
    HUDPingMarker(const HUDPingMarker &) = default;
    HUDPingMarker();
    ~HUDPingMarker() = default;
    void Setup();
    void Cleanup();
    void Update(float dt);
    void Reset();
    HUDPingMarker &operator=(const HUDPingMarker &) = default;

    HUDPingMarkerState _State;
    float _Alpha;
    float _LifeTimer;
    HUDPanel _Panel;
};

}  // namespace fswth
