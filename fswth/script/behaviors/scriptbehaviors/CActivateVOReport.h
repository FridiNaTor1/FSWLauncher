#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateVOReport : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateVOReport();
    virtual void OnActivate(bool Activated) override;
    bool OnSetVOReport();
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bUseTriggerList;
    CTrigger _tActivateTrigger;
    CRC _reportCRC;
    CRC _reminderCRC;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
};

extern CRC crcOnSetVOReport;

}  // namespace fswth
