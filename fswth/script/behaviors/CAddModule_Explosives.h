#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/mpgamemodules/CGM_Explosives.h"

namespace fswth {

class CAddModule_Explosives : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CAddModule_Explosives();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    ZeroList<CRC> _targetList;
    CGM_ExplosivesSetup _setupData;
};

}  // namespace fswth
