#pragma once
#include "fswth/fwd.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivStatic : public CCivBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCivStatic();
    void SetCivilian();
    void RestoreCivilian();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void OnActivate(bool bActivated) override;
    virtual void AttachCivilian(CCore *pCore) override;
    virtual void DetachCivilian(CCore *pCore) override;

    TIdlePosture _Posture;
};

}  // namespace fswth
