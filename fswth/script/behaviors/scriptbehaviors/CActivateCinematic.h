#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/main/Messages.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateCinematic : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateCinematic();
    virtual ~CActivateCinematic();
    virtual void OnActivate(bool Activated) override;
    virtual bool Setup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool OnActivateBoxTrigger();
    bool OnDeactivateBoxTrigger();
    bool OnDelay();
    bool OnPlay();
    bool OnCinemaEnded();
    bool OnCinemaKilled();
    bool OnWaitForReactivate();
    bool OnKill();
    bool OnPause();
    bool OnLoadSaveAfter();
    bool OnCache();
    bool OnExitTrigger();
    ZeroMsgHandlerResult HandleMsg(MActionSetupFailed &Msg, const ZeroMsgInfo &Info);
    static int GetCID();
    static void Cleanup();
    int StartCinematic(CIncidentalCinematicSetup *pSetup);
    bool GetRoot();
    virtual void ParseLine(const char *token, char *buf) override;

    ZeroMsgHandler<CActivateCinematic,MActionSetupFailed> _ActionSetupFailedHandler;
    CRC _crcRootSoldier;
    CRC _crcRootTeam;
    CRC _crcCinematic;
    CRC _crcBravoCinematic;
    CRC _crcKillTrigger;
    CRC _crcPauseTrigger;
    CRC _crcTriggerGuy;
    CRC _crcEndTrigger;
    CRC _crcInterruptTrigger;
    int _uniqueID;
    CCore *_pCacheCore;
    bool _bUseTriggerList;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    bool _bCursorBox;
    CRC _crcCursorBox;
    CBoxTrigger *_pCursorBox;
    bool _bCursorBoxActive;
    CTrigger _tTimedReactivate;
    float _fTimeDelay;
    bool _bBravoCinematic;
    bool _bResetPos;
    bool _bCinematicMode;
    bool _bCommonCinematic;
    bool _bWaitForPlayerOnTeam;
    bool _bWaitForPlayerOnRoot;
    bool _bForceCameraToRoot;
    bool _bUseTriggerGuy;
    bool _bReactivate;
    bool _bTimedReactivate;
    bool _bLoadSaveAfter;
    float _fTimeToReactivate;
    bool _bIdleCinematic;
    float _fMinIdleDelay;
    float _fMaxIdleDelay;
    int _idleChooser;
    bool _bRestrictOrders;
    bool _bInterruptOnOrder;
    bool _bInterruptVO;
    bool _bPriority;
    bool _bLowPriority;
    bool _bNoThreatTrigger;
    bool _bKillOnThreat;
    bool _bAllowBoredom;
    bool _bLateKill;
    bool _bLoadInstant;
    bool _bWaitForIdle;
    float _IdleWaitTimer;
    CCore *_pRoot;
    CRC _cNetworkManualTrigger;
    int _CID;
    static int s_MaxCID;
};

}  // namespace fswth
