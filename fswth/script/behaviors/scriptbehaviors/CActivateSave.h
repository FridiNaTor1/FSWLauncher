#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateSave : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateSave();
    virtual void OnActivate(bool Activated) override;
    bool OnRegister();
    bool OnUnregister();
    virtual bool OnSavePoint();
    virtual bool OnExitSavePoint();
    virtual bool OnRequestedSave();
    virtual bool OnLoadedSavePoint();
    bool RegisterSavePoint(CRC, bool, CRC);
    bool EnableSavePoint(CRC, bool);
    bool ProximityTest(CBoxTrigger *pBox);
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcSaveTrigger;
    CRC _crcUnregisterTrigger;
    CTrigger _tSaveTrigger;
    CTrigger _tRegisterTrigger;
    CTrigger _tUnregisterTrigger;
    CRC _crcName;
    CAISoldier *_pSavingSoldier;
};

}  // namespace fswth
