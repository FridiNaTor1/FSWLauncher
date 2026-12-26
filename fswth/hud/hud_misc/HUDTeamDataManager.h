#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"

namespace fswth {

class HUDTeamDataManager {
public:
    HUDTeamDataManager(const HUDTeamDataManager &) = default;
    HUDTeamDataManager();
    ~HUDTeamDataManager() = default;
    void Cleanup();
    void Update(float dt);
    void RegisterTeam(CAITeam *pAITeam);
    void UnregisterTeam(CAITeam *pAITeam);
    HUDTeamDataManager &operator=(const HUDTeamDataManager &) = default;

    HUDCircularListNode<HUDTeamData> _TeamDataList;
};

extern HUDTeamDataManager g_HUDTeamDataManager;

}  // namespace fswth
