#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CAutoSave : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CAutoSave();
    virtual void OnActivate(bool Activated) override;
    virtual void OnPreActivate(bool bActivated) override;
    bool OnActivateCallback();
    virtual void ParseLine(const char *token, char *buf) override;
    bool ReadyToSave();
};

}  // namespace fswth
