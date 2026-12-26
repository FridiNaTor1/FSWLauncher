#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateStrikeCursor : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateStrikeCursor();
    virtual ~CActivateStrikeCursor();
    virtual void OnActivate(bool Activated) override;
    bool OnActivateCursor();
    bool OnCursorHit();
    virtual void ParseLine(const char *token, char *buf) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CBoxTrigger *_pTargetBox;
    CRC _crcManualTrigger;
    CRC _crcTargetZone;
    bool _bUseTriggerList;
    CTrigger _tTargetZone;
    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
};

}  // namespace fswth
