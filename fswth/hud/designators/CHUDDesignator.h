#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/designators/CHUDDesignatorAnim.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum TScreenEdge : int {
    TOP_EDGE_SE, RIGHT_EDGE_SE, BOTTOM_EDGE_SE, LEFT_EDGE_SE, WITHIN_BOUNDARIES_SE, NUM_SE,
};

class CHUDDesignator {
public:
    enum TFlags : int {
        NO_FLAGS, ACTIVE, DESIGNATOR_WITHIN_BOUNDARIES,
    };
    enum TType : int {
        TYPE_INDIVIDUAL, TYPE_TEAM, TYPE_VEHICLE,
    };

    CHUDDesignator(const CHUDDesignator &) = default;
    CHUDDesignator();
    ~CHUDDesignator();
    void SetFlag(CHUDDesignator::TFlags, bool);
    void ClearFlag(CHUDDesignator::TFlags);
    bool IsFlag(CHUDDesignator::TFlags);
    void SetType(CHUDDesignator::TType);
    CHUDDesignator::TType GetType();
    void SetAISoldier(CAISoldier *);
    void SetAIVehicle(CAIVehicle *);
    CAISoldier *GetAISoldier();
    CAIVehicle *GetAIVehicle();
    void SetAITeam(CAITeam *pAITeam);
    CAITeam *GetAITeam();
    const CHUDDesignatorAnim &GetAnim() const;
    CHUDDesignatorAnim &GetAnim();
    void PerFrameUpdate(ZeroCamera *pCam, CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bSoldierMode, bool bZoom);
    void UpdateDeltaT(float);
    void Cleanup();
    bool UpdateStatus(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode);
    void UpdateText(ZeroCamera *pCam, CAIActor *pAIActor, bool bSoldierMode);
    void UpdatePos(ZeroCamera *pCam);
    void UpdateStatusIndividual(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode);
    void UpdateStatusTeam(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode);
    void UpdateStatusVehicle(CAITeam *pCurrAITeam, CAIActor *pAIActor, bool bZoom, bool bSoldierMode);
    CHUDDesignator &operator=(const CHUDDesignator &) = default;

    CHUDDesignatorAnim _Anim;
    CHUDDesignator::TType _Type;
    unsigned int _Flags;
    CCore *_pCore;
    CAITeamHandle _hAITeam;
};

}  // namespace fswth
