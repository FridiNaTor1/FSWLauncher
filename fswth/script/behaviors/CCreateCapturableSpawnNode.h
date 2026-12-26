#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateCapturableSpawnNode : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void PostParse() override;
    CCreateCapturableSpawnNode();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    CRC _cGroupName;
    CRC _cInitialOwner;
    CRC _cCaptureArea;
    CRC _cSpawnNode;
    CRC _cScoreZoneObjectiveMsg;
    CRC _cProp;
    CRC _cNodeCapturedTrig;
    CRC _cNodeDestroyedTrig;
    int _iAttritionAmount;
    float _fAttritionDelay;
    int _iChangeOnCap;
    int _iChangeOnLoss;
    int _iInitialReserves;
    bool _bRecruitCenter;
    bool _bCapturable;
    bool _bCASEVAC;
    bool _bDespawn;
    bool _bDestructible;
    bool _bScoreZone;
    bool _bShowScoreZoneObjective;
    bool _bDespawnOnScore;
    bool _bAlwaysOnMap;
};

}  // namespace fswth
