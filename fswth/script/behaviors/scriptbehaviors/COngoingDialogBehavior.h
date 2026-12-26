#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class COngoingDialogBehavior : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    COngoingDialogBehavior();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void OnActivate(bool bActivated) override;
    bool OnKill();
    bool OnEnd();
    virtual void ParseLine(const char *token, char *buf) override;

    ZeroList<CRC> _DialogList;
    CRC _cFireTeam;
    CRC _cEndTrigger;
    CRC _cKillTrigger;
    float _fMinStateTime;
    float _fMinDelay;
    int _dialogID;
};

}  // namespace fswth
