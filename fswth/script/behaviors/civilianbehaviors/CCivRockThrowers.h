#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivRockThrowers : public CCivBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCivRockThrowers();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    virtual void AttachCivilian(CCore *pCore) override;
    virtual void DetachCivilian(CCore *pCore) override;
    virtual bool HasCustomThreatMask() override;
    bool OnSee();
    bool OnThrow();
    bool OnRelease();
    bool OnIdle();

    CRC _cTargetsGroup;
    CEventAnimSetPtr _EventAnimSet;
    int _EventAnimSetRef;
};

}  // namespace fswth
