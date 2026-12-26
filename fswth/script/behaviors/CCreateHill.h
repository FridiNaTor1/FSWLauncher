#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/gameplayobjects/CKOH_Hill.h"

namespace fswth {

class CCreateHill : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateHill();
    virtual bool Setup() override;

    CKOH_HillData _data;
};

}  // namespace fswth
