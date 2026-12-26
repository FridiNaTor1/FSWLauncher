#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CNPCBehavior.h"

namespace fswth {

class CNPCPickup : public CNPCBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual bool Setup() override;
    virtual bool OnPickup();
    virtual bool OnDrop();
    virtual bool OnMoveToDrop();
    virtual bool OnFinished();
    virtual void OnActivate(bool bActivated) override;
    CNPCPickup(CNPCPickup &) = default;
    CNPCPickup();
    virtual void ParseLine(const char *sToken, char *buf) override;
    CNPCPickup &operator=(const CNPCPickup &) = default;

    bool _bPickup;
    CRC _cTargetName;
    bool _bDrop;
    CRC _cLocation;
    CRC _cNewScript;
};

}  // namespace fswth
