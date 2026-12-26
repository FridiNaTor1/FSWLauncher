#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CChangeReserves : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CChangeReserves();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    CRC _cFaction;
    bool _bSet;
    int _iValue;
    int _iAttritionAmount;
    float _fAttritionDelay;
};

}  // namespace fswth
