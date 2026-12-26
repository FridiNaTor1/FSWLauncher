#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/gps/CHUDGPS.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum HUDPingMarkerEvent : int {
    HUD_PING_MARKER_EVENT_CREATE, HUD_PING_MARKER_EVENT_ACCEPT, HUD_PING_MARKER_EVENT_REJECT,
};

class HUDTeamData {
public:
    HUDTeamData(const HUDTeamData &) = default;
    HUDTeamData();
    ~HUDTeamData() = default;
    void Setup(CAITeam *pAITeam);
    void Update(float dt);
    void Cleanup();
    void SetFlag(HUDTeamFlag, bool);
    void ClearFlag(HUDTeamFlag);
    bool IsFlag(HUDTeamFlag) const;
    bool IsInterruptible() const;
    bool IsIdle() const;
    CAITeam *GetTeam() const;
    void ProcessPingEvent(HUDPingMarkerEvent Event, ZeroVector3);
    void UpdateFlags(float dt);
    void Clear();
    HUDTeamData &operator=(const HUDTeamData &) = default;

    HUDCircularListNode<HUDTeamData> _ListNode;
    float _EnRouteTimer;
    CHUDGPS _GPS;
    ZeroVector3 _FallbackPosition;
    bool _FallbackAvailable;
    bool _bStartingRoles[6];
    CAITeamHandle _teamHandle;
    unsigned int _HUDTeamFlags;
};

}  // namespace fswth
