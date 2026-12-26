#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetLevelGlobals : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CSetLevelGlobals();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void PostParse() override;

    CRC _crcAlphaGroup;
    CRC _crcBravoGroup;
    CRC _crcSinglePlayerGroup;
    CRC _crcSinglePlayerFaction;
};

}  // namespace fswth
