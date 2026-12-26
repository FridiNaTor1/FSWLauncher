#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateCursor : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateCursor();
    virtual ~CActivateCursor();
    virtual void OnActivate(bool Activated) override;
    bool OnHide();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcType;
    CRC _crcAreaBoxTrigger;
    CBoxTrigger *_pAreaBoxTrigger;
    CRC _crcHideTrigger;
    CTrigger _tHideTrigger;
    CRC _crcCinematic;
    bool _bCommonCinematic;
    bool _bCursorActive;
    CRC _cManualTrigger;
    CManualTriggerActivator *_pActivator;
    CRC _cTextCRC;
};

}  // namespace fswth
