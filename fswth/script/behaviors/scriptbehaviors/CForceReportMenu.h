#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CForceReportMenu : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CForceReportMenu();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bOpen;
    CRC _cGroup;
};

}  // namespace fswth
