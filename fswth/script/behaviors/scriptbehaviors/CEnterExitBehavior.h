#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/main/Messages.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CEnterExitBehavior : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CEnterExitBehavior();
    virtual ~CEnterExitBehavior();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnStart();
    ZeroMsgHandlerResult HandleMsg(MActionSetupFailed &Msg, const ZeroMsgInfo &Info);
    static void Cleanup();
    virtual void OnActivate(bool bActivated) override;
    void MoveAndPlayCinematic();
    static int GetCID();

    ZeroMsgHandler<CEnterExitBehavior,MActionSetupFailed> _EnterExitSetupFailedHandler;
    CTrigger _tActivate;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CRC _cUnitName;
    CRC _cRide;
    char _sLocator[128];
    bool _bWalk;
    bool _bCursorBox;
    CRC _cCursorBox;
    CBoxTrigger *_pCursorBox;
    bool _bGunner;
    bool _bEnterInstant;
    CRC _cFinishedTrigger;
    int _CID;
    static int _MaxCID;
};

}  // namespace fswth
