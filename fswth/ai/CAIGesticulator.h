#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum TTriggerAnim : int {
    TRIGGER_NONE = -1, TRIGGER_TOSS, TRIGGER_TOSS_LOW, TRIGGER_TOSS_LEFT, TRIGGER_TOSS_RIGHT, TRIGGER_POINT_N,
    TRIGGER_POINT_E, TRIGGER_POINT_W, TRIGGER_POINT_S, TRIGGER_SHOOT_M203, TRIGGER_SHOOT_RPG, TRIGGER_RELOAD,
    TRIGGER_RELOAD_OF, TRIGGER_RELOAD_SAW, TRIGGER_RELOAD_RPG, TRIGGER_RELOAD_SMAW, TRIGGER_RELOAD_M82,
    TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OF_OC, TRIGGER_RELOAD_SAW_OC, TRIGGER_RELOAD_RPG_OC, TRIGGER_RELOAD_SMAW_OC,
    TRIGGER_RELOAD_M82_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OF_OC_LOW, TRIGGER_RELOAD_SAW_OC_LOW,
    TRIGGER_RELOAD_RPG_OC_LOW, TRIGGER_RELOAD_SMAW_OC_LOW, TRIGGER_RELOAD_M82_OC_LOW, TRIGGER_RELOAD_OC_LF,
    TRIGGER_RELOAD_OF_OC_LF, TRIGGER_RELOAD_SAW_OC_LF, TRIGGER_RELOAD_RPG_OC_LF, TRIGGER_RELOAD_SMAW_OC_LF,
    TRIGGER_RELOAD_M82_OC_LF, TRIGGER_RELOAD_OC_RT, TRIGGER_RELOAD_OF_OC_RT, TRIGGER_RELOAD_SAW_OC_RT,
    TRIGGER_RELOAD_RPG_OC_RT, TRIGGER_RELOAD_SMAW_OC_RT, TRIGGER_RELOAD_M82_OC_RT, TRIGGER_LOOK_LEFT,
    TRIGGER_LOOK_RIGHT, TRIGGER_LOOK_BACK, SLD_TRIGGER_COUNT, TRIGGER_HOLD, TRIGGER_TOSS_COUNT = 4,
};

class CAIGesticulation {
public:
    CAIGesticulation(TTriggerAnim anim, CAITeamHandle);
    CAIGesticulation();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();

    TTriggerAnim _Animation;
    CAITeamHandle _HoldTeam;
};

class CAIGesticulator {
public:
    enum TState : int {
        STATE_IDLE, STATE_PREVIOUSPLAYING, STATE_WAITINGFORMYSTART, STATE_MINEPLAYING,
    };

    void Update(float dt);
    void Setup(CAISoldier *pParent);
    void AddAnimation(TTriggerAnim anim, CAITeamHandle);
    void PointToPoint(ZeroVector3 &point, CAITeamHandle);
    bool Busy(bool bCheckQueue);
    void Flush();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();

    CAISoldier *_pParent;
    ZeroList<CAIGesticulation> _GestList;
    CAIGesticulator::TState _State;
};

}  // namespace fswth
