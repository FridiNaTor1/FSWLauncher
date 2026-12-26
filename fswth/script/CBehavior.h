#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"

namespace fswth {

class CBehavior : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual bool Setup();
    virtual void OnActivate(bool bActivated) override;
    bool OnActivateCallback();
    virtual void OnPreActivate(bool bActivated) override;
    CBehavior();
    virtual ~CBehavior();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual CBehavior *GetBehavior() override;
    virtual bool Finished();
    bool OnDoneWaiting();
    bool OnReactivate();

    bool _bActivated;
    bool _bUseTrigger;
    float _fActivateDelay;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    bool _bEasy;
    bool _bHard;
    bool _bCheat;
    bool _bReactivate;
    float _fReactivateTime;
    bool _bDeactivate;
};

}  // namespace fswth
