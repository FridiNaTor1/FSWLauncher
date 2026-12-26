#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CSetupScript.h"

namespace fswth {

class CActivateAnimProp : public CSetupScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateAnimProp();
    virtual void OnActivate(bool bActivated) override;
    bool OnActivateProp();
    bool OnPropDone();
    virtual bool Setup() override;
    virtual void ParseLine(const char *token, char *buf) override;

    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CRC _crcDoneTrigger;
    CRC _crcProp;
    CAnimProp *_pProp;
    bool _bLoop;
    bool _bSpecifyAnim;
    CRC _cAnim;
    bool _bHiddenFromStart;
};

}  // namespace fswth
