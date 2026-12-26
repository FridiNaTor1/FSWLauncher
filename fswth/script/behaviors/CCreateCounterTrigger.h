#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCreateCounterTrigger : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    void SetValue(int iNewValue);
    void ChangeValue(int iDelta);
    CCreateCounterTrigger();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    bool Update();

    CRC _cManualTrigger;
    CRC _cCounterType;
    CRC _cTicketOwner;
    int _iCounterInitialValue;
    CRC _cTimerTriggerName;
    CSlot *_pSlot;
    CFaction *_pFaction;
    CRC _cCompareType;
    int _iTargetValue;
    int _iCurrentValue;
    CTrigger _tTimerTrigger;
    static CRC _cOnUpdate;
};

}  // namespace fswth
