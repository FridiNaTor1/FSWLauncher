#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehaviorVehicle.h"

namespace fswth {

class CActivateGroupAIVehicle : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CActivateGroupAIVehicle(CActivateGroupAIVehicle &) = default;
    CActivateGroupAIVehicle();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    CActivateGroupAIVehicle &operator=(const CActivateGroupAIVehicle &) = default;

    bool _bActivated;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
};

}  // namespace fswth
