#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CActivateCasevac : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateCasevac();
    virtual bool Setup() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void OnActivate(bool Activate) override;
    bool OnUnregister();
    bool OnMedicIdleKneel();
    bool HideAmmoProp(bool bHide);
    virtual void ParseLine(const char *token, char *buf) override;

    CCASEVAC _CASEVAC;
    CRC _crcUnregisterTrigger;
    CRC _crcLocation;
    CRC _crcMedic;
    CRC _crcCasualtyDest;
    CRC _crcSpawnLoc;
    CRC _crcAmmoSource;
    bool _bHeals;
    bool _bGivesAmmo;
    bool _bAmmoHidden;
};

}  // namespace fswth
