#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCreateStatusTrigger : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCreateStatusTrigger();
    virtual void OnActivate(bool active) override;
    bool OnUpdate();
    void SetFalse();
    void SetTrue();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bCarrying;
    bool _bIncapacitated;
    bool _bWillReplace;
    CRC _crcTriggerName;
    CRC _crcSoldier;
    CRC _crcWatch;
    CCore *_pLastUnitCore;
    int _LastState;
    CTrigger _tManualTrigger;
};

extern CRC crcOnUpdate;

}  // namespace fswth
