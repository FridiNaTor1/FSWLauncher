#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehaviorVehicle.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehPlaybackStream : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehPlaybackStream(CVehPlaybackStream &) = default;
    CVehPlaybackStream();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnLoadMedic();
    bool OnMove();
    bool OnUnLoadMedic();
    bool OnMoveMedic();
    bool OnFinish();
    virtual bool OnDown() override;
    void Move();
    CVehPlaybackStream &operator=(const CVehPlaybackStream &) = default;

    char _sStream[128];
    CTrigger _tStreamActive;
    bool _bChange;
    CRC _cNewScript;
    CRC _cManualTrigger;
    bool _bEngineSound;
    bool _bInvincible;
    int _casevacID;
};

}  // namespace fswth
