#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CNPCBehavior.h"
#include "fswth/script/CScript.h"

namespace fswth {

class CMoveToPoint : public CNPCBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual bool Setup() override;
    virtual bool OnMove();
    virtual bool OnAnimate();
    virtual bool OnChange();
    virtual void OnActivate(bool bActivated) override;
    virtual bool OnDeactivate();
    virtual bool OnPrefixAnimation();
    CMoveToPoint(CMoveToPoint &) = default;
    CMoveToPoint();
    virtual void ParseLine(const char *sToken, char *buf) override;
    CMoveToPoint &operator=(const CMoveToPoint &) = default;

    CLocator *_pPoint;
    ScriptID _NewScript;
    CRC _cPointName;
    CRC _cNewScript;
    char _sAnimation[80];
    bool _bStayActiveOnDestination;
    char _sPrefixAnimation[80];
};

}  // namespace fswth
