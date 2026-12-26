#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCinematicSpace : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCinematicSpace();
    virtual void OnActivate(bool Activated) override;
    bool OnUpdate();
    bool OnEndSpace();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CRC _cCinematicBox;
    CRC _cKillTrigger;
    CRC _cEndTrigger;
    ZeroList<CCore *> _CoreList;
    CTrigger _tBox;
};

}  // namespace fswth
