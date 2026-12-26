#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateSlot : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateSlot();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void PostParse() override;

    ZeroList<CRC> _spawnEncounterList;
    bool _bRequired;
};

}  // namespace fswth
