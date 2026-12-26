#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSpawnCharacters : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void OnActivate(bool bActivated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CSpawnCharacters();

    ZeroList<CRC> _characterList;
};

}  // namespace fswth
