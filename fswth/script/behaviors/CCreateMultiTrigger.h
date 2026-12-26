#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCreateMultiTrigger : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateMultiTrigger();
    bool OnDetectStateTrue();
    bool OnDetectStateFalse();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    void SetManualTrigger(bool bValue);
    bool DetectHUDState(bool bCheckFor);
    bool DetectButtonDown();
    bool DetectGroupSelected();

    CRC _cManualTriggerName;
    CRC _cHUDState;
    bool _bNextState;
    CTrigger _tAlways;
    float _fTrueStart;
    float _fFalseStart;
    float _fTrueMin;
    float _fFalseMin;
};

}  // namespace fswth
