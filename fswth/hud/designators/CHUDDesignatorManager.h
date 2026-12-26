#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/designators/CHUDDesignator.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"

namespace fswth {

class CHUDDesignatorManager {
public:
    enum : int {
        US_TEAMS_COUNT = 4, US_ROLES_COUNT = 4, US_SOLDIER_DESIGNATOR_COUNT = 16, XTRA_COUNT = 8,
        TOTAL_DESIGNATOR_COUNT = 28,
    };

    static CHUDDesignatorManager &Get();
    void Setup();
    void Cleanup();
    void Update(float dt);
    void Submit(ZeroCamera *pCam);
    void SetSoldierMode(bool);
    void NotifyZoom(bool);
    void DynamicCreateDesignator(CAISoldier *pAISoldier);
    void SetupThirdAssetDesignator(CAITeam *pAITeam);
    void ClearThirdAssetDesignator();
    void IncomingFire(CRC);
    void DefensiveSuppression(CRC);
    void AddSoldier(CCore *pCore);
    void AddVehicle(CCore *pCore);
    void AddTeam(CAITeam *pTeam);
    CHUDDesignatorManager(const CHUDDesignatorManager &) = default;
    CHUDDesignatorManager();
    ~CHUDDesignatorManager();
    CHUDDesignator *CreateDesignator();
    void Clear();
    CHUDDesignatorManager &operator=(const CHUDDesignatorManager &) = default;

    int _LeftSideListCount;
    int _RightSideListCount;
    CHUDDesignator _Designator[28];
    HUDStandardIcon _DesignatorIcon[28];
    int _DesignatorCount;
    bool _bSoldierMode;
    bool _bZoom;
    CHUDDesignator *_pThirdAssetDesignator;
};

}  // namespace fswth
