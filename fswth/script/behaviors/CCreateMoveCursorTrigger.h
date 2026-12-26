#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCreateMoveCursorTrigger : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateMoveCursorTrigger();
    virtual ~CCreateMoveCursorTrigger();
    bool OnDetectStateTrue();
    bool OnDetectStateFalse();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    void SetManualTrigger(bool bValue);
    bool DetectCursorState();
    bool DetectButtonDown();
    bool DetectGroupSelected();
    TCursorType GetStateFromCRC(CRC);

    CRC _cManualTriggerName;
    CRC _cBoxTrigger;
    CTrigger _tAlways;
    CBoxTrigger *_pBox;
    TCursorType _state;
};

}  // namespace fswth
