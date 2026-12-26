#include "fswth/hud/hud_misc/HUDTeamData.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

static const float TUNE_EN_ROUTE_TIMEOUT = 3.0f;

void HUDTeamData::Setup(CAITeam *pAITeam) {
    _teamHandle = CAIManager::Get()._teamHandleManager.FindAITeamHandle(pAITeam);
    _GPS.Setup();
}

void HUDTeamData::Update(float dt) {
    if (GetTeam())
        UpdateFlags(dt);
}

void HUDTeamData::UpdateFlags(float dt) {
    CAITeam *pTeam = GetTeam();
    SetFlag(HUD_TEAM_FLAG_BUSY, pTeam->IsBusyAtomic(true) || pTeam->IsBusyDeep());
    // an order shows as "en route" until the men have moved and stopped, or for three seconds if they never move
    const bool bMoving = pTeam->_MoveActionDepth != 0;
    if (IsFlag(HUD_TEAM_FLAG_PREV_AI_EN_ROUTE) && !bMoving)
        ClearFlag(HUD_TEAM_FLAG_EN_ROUTE);
    if (!bMoving && IsFlag(HUD_TEAM_FLAG_EN_ROUTE)) {
        _EnRouteTimer += dt;
        if (_EnRouteTimer >= TUNE_EN_ROUTE_TIMEOUT)
            ClearFlag(HUD_TEAM_FLAG_EN_ROUTE);
    }
    SetFlag(HUD_TEAM_FLAG_PREV_AI_EN_ROUTE, bMoving);
}

void HUDTeamData::Cleanup() {
    _GPS.Cleanup();
    Clear();
}

void HUDTeamData::ProcessPingEvent(HUDPingMarkerEvent Event, ZeroVector3) {
    if (Event == HUD_PING_MARKER_EVENT_CREATE)
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_SETPING);
    else if (Event == HUD_PING_MARKER_EVENT_ACCEPT)
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_ACCEPTPING);
    else if (Event == HUD_PING_MARKER_EVENT_REJECT)
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_REJECTPING);
}

void HUDTeamData::Clear() {
    _ListNode.Unlink();
    _ListNode.SetObject(this);
    _EnRouteTimer = 0.0f;
    _teamHandle.Clear();
    _HUDTeamFlags = 0;
    _FallbackPosition = ZeroVector3(0.0f, 0.0f, 0.0f);
    _FallbackAvailable = false;
    for (bool &bRole : _bStartingRoles)
        bRole = false;
}

void HUDTeamData::SetFlag(HUDTeamFlag flag, bool bSet) {
    _HUDTeamFlags = bSet ? _HUDTeamFlags | flag : _HUDTeamFlags & ~flag;  // inlined
}

void HUDTeamData::ClearFlag(HUDTeamFlag flag) {
    _HUDTeamFlags &= ~flag;  // inlined
}

bool HUDTeamData::IsFlag(HUDTeamFlag flag) const {
    return (_HUDTeamFlags & flag) != 0;  // inlined
}

CAITeam *HUDTeamData::GetTeam() const {
    return _teamHandle.GetAITeam();  // inlined
}

HUDTeamData::HUDTeamData() {
    Clear();
}

bool HUDTeamData::IsInterruptible() const {
    return !GetTeam()->IsBusyAtomic(true) && !IsFlag(HUD_TEAM_FLAG_INCAPACITATED);
}

bool HUDTeamData::IsIdle() const {
    return IsInterruptible() && !GetTeam()->IsMovingDeep();
}

}  // namespace fswth
