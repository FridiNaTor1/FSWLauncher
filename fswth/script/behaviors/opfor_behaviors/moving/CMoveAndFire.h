#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScript.h"
#include "fswth/script/behaviors/COpforBehavior.h"

namespace fswth {

class CMoveAndFire : public COpforBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMoveAndFire(CMoveAndFire &) = default;
    CMoveAndFire();
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnSeeThreat();
    bool OnMoving();
    bool OnFire();
    bool OnFinished();
    bool OnArrived();
    bool OnChange();
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    TMovePosture EnumRunType(const char *sRunType);
    CMoveAndFire &operator=(const CMoveAndFire &) = default;

    CLocator *_pLocator;
    CRC _LocatorName;
    CRC _cReactionScript;
    CRC _cFinishedScript;
    ScriptID _FinishedScriptID;
    ScriptID _ReactionScriptID;
    bool _bReaction;
    TMovePosture _runType;
    CRC _sSideShootPosture;
    bool _bSideShoot;
    float _fRunDist;
};

}  // namespace fswth
