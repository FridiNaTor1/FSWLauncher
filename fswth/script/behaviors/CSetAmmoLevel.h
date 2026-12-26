#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetAmmoLevel : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CSetAmmoLevel();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    void SetAmmo(CCore *pCore);

    CRC _cGroup;
    float _fPrimaryValue;
    float _fSecondaryValue;
    float _fFragValue;
    float _fSmokeValue;
    bool _bMultiply;
    bool _bChangePrimary;
    bool _bChangeSecondary;
    bool _bChangeFrag;
    bool _bChangeSmoke;
};

}  // namespace fswth
