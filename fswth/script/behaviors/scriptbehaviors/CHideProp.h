#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CHideProp : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CHideProp();
    virtual void OnActivate(bool Activated) override;
    void HideProp(bool bHide);
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bHide;
    CRC _cProp;
};

}  // namespace fswth
