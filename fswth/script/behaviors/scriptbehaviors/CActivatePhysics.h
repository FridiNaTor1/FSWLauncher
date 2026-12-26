#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivatePhysics : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivatePhysics();
    virtual void OnActivate(bool Activated) override;
    virtual bool Setup();
    bool OnPhysics();
    bool ActivatePhysicsObject(CRC);
    virtual void ParseLine(const char *token, char *buf) override;

    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CRC _crcPropName;
    float _fForce;
};

}  // namespace fswth
