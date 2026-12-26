#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CAddModule_Capture : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CAddModule_Capture();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    int _iStartObjects;
    int _iWinObjects;
    ZeroList<CRC> _flagStandsList;
    CRC _cScorePath;
    CRC _cPickupCin;
    CRC _cTrigPickup;
    CRC _cTrigDrop;
    CRC _cTrigCap;
    CRC _cCarriedMsg;
    CRC _cCollectedMsg;
    CRC _cCapturedMsg;
    CRC _cDroppedMsg;
    CRC _cCaptureCountMsg;
    CRC _cScoreObjectiveMsg;
    CRC _cDroppedObjectiveMsg;
    bool _bCaptureOnCollection;
    bool _bDespawnOnCapture;
    bool _bNoDrop;
    bool _bShowScoreObjective;
    bool _bShowDroppedObjective;
};

}  // namespace fswth
