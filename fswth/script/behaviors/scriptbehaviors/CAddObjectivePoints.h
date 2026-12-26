#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CAddObjectivePoints : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CAddObjectivePoints();
    virtual void OnActivate(bool bActivated) override;
    virtual void OnPreActivate(bool bActivated) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _cName;
    CRC _cFaction;
    int _points;
    bool _bUseTriggerList;
    CTrigger _tActivateTrigger;
    bool _bObjectiveAdded;
    bool _bObjectiveSet;
};

}  // namespace fswth
