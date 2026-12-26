#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateExplosiveTarget : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateExplosiveTarget();
    virtual ~CCreateExplosiveTarget();
    virtual void OnActivate(bool bActivated) override;
    virtual void PostParse() override;

    CExplosiveTarget *_pTarget;
    CRC _cPosLocator;
    CRC _cViewArea;
    CRC _cCursorArea;
    CRC _cPlantCinematic;
    CRC _cOwner;
    CRC _cTargetActiveTrig;
    CRC _cTargetDestroyedTrig;
    CRC _cDetonateMsg;
    CRC _cPlantedMsg;
    int _iDetonationsReq;
    float _fTimer;
    bool _bUseReportMenu;
    bool _bUseTimer;
    bool _bCanDisarm;
    bool _bRunToPos;
    bool _bDepleteInventory;
};

}  // namespace fswth
