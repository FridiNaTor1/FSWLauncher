#pragma once
#include "fswth/fwd.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetPar : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CSetPar();
    virtual bool Setup() override;

    CScoreManager::CParData _parData;
};

}  // namespace fswth
