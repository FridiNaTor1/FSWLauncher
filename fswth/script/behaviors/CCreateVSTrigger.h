#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateVSTrigger : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateVSTrigger();
    bool CoreInKillers(CCore *pCore);
    bool CoreInTargets(CCore *pCore);
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    bool Update();

    float _fLastTimestamp;
    CRC _cManualTrigger;
    CRC _cKillers;
    bool _bKillersIsGroup;
    CRC _cTargets;
    bool _bTargetsIsGroup;
    int _iUpdateCounter;
    int _iTargetValue;
    int _iCurrentValue;
    static CRC _cOnUpdate;
};

}  // namespace fswth
