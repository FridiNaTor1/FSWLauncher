#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateObjectStand : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCreateObjectStand();
    virtual ~CCreateObjectStand();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void PostParse() override;

    CRC _cPosLocator;
    CRC _cViewArea;
    CRC _cPickupArea;
    CRC _cOwnerFaction;
    CRC _cPickupCinematic;
    CRC _cStandActiveTrig;
    CRC _cObjectAvailableTrig;
    float _fRegenDelay;
    bool _bRegenOnDrop;
    bool _bRegenOnCap;
    bool _bRegenOnCollect;
    CFlagStand *_pFlagStand;
};

}  // namespace fswth
