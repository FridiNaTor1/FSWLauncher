#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"

namespace fswth {

struct MReportActivate {
    int _index;
    CRC _cTargetSoldier;
};

struct MReportVisible {
    int _index;
    CRC _cRoot;
};

class CScriptManager {
public:
    enum TUIActionID : int {
        BUTTON_NONE, DPAD_UP, DPAD_DOWN, DPAD_LEFT, DPAD_RIGHT, BUTTON_FIRESECTOR, BUTTON_MOVEORDER, BUTTON_ACTION,
        BUTTON_SWITCH, BUTTON_CANCEL, BUTTON_TARGET, BUTTON_BOUND, BUTTON_SUPPRESS, BUTTON_THIRDASSET,
        BUTTON_GRENADECURSOR, BUTTON_TAKECOVER, BUTTON_LEFTSTICK, BUTTON_RIGHTSTICK, BUTTON_GRENADE_FRAG_TOSS,
        BUTTON_GRENADE_SMOKE_TOSS, BUTTON_GRENADE_TSMOKE_TOSS, BUTTON_M4203FIRE, BUTTON_GRENADE_FRAG_CANCEL,
        BUTTON_AIRSTRIKE, BUTTON_GPS, BUTTON_REPORT, BUTTON_BACK, ANALOG_MOVEMENT, ANALOG_TARGETING, ANALOG_CAMERA,
        TRIGGER_PRIMARY, TRIGGER_SECONDARY, BUTTON_FAIL, NUM_ACTIONS,
    };

    static CScriptManager &Get();
    ZeroID GetID() const;
    void AttachScript(CScript *pScript);
    void DetachScript(CScript *pScript);
    void AttachHandler(CScript *pScript);
    void DetachHandler(CScript *pScript);
    static void CreateNewScript(CRC, bool);
    void Setup();
    void Cleanup();
    void Activate();
    bool IsGameOver();
    void SetGameOver();
    bool IsGameSuccess();
    void SetGameSuccess();
    void AttachTriggerParser(CTriggerParser *pDesc);
    void AddLocator(const ZeroMatrix &matrix, CRC, CRC);
    void AddPath(CPath *pPath);
    CLocator *GetLocator(unsigned int);
    CLocator *GetLocator(CRC);
    CTriggerParser *GetScriptTrigger(unsigned int);
    CTriggerParser *GetScriptTrigger(CRC);
    CPath *GetPath(unsigned int);
    CPath *GetPath(CRC);
    CCore **GetHumanTargetList(unsigned int *lpdwCount);
    CCore **GetVehicleTargetList(unsigned int *lpdwCount);
    CTrigger CreateTrigger(CRC);
    void SetIHateWaiting(int);
    bool IHateWaiting();
    bool IHateWaitingPeek();
    void Update(float dt);
    void Render(ZeroCamera *pCamera);
    ScriptID GetScriptIDForActor(const CAIActor *pActor);
    CScript *GetScriptInstance(const char *, CAIActor *, ScriptID);
    ScriptID DeleteScript(CScript *pScript);
    CScript *GetScript(CRC);
    CExpression *GetLastExpression() const;
    void SetLastExpression(CExpression *);
    CScriptAction *GetLastAction() const;
    void SetLastAction(CScriptAction *);
    uint32_t HashState();
    CRC AttachCreator(CExpression *(*)(CBitStream *), CRC);
    CExpression *(*GetCreator(CRC))(CBitStream *);
    void AttachCallback(CScriptCallback *, CRC);
    CScriptCallback *GetCallback(CRC);
    void AttachExpression(CExpression *p);
    void DetachExpression(CExpression *p);
    void AttachTriggerExpression(CExpression *p);
    void DetachTriggerExpression(CExpression *p);
    void AttachMsgExpression(CMsgExpression *);
    void DetachMsgExpression(CMsgExpression *p);
    void AttachAction(CScriptAction *);
    // In CScriptAction.h
    template <typename C>
    CScriptAction *FindAction(C *pThis, CScriptCallback *pCallback, bool bDeleted);
    template <typename C>
    CScriptAction *FindNextAction(CScriptAction *pAction, C *pThis);
    void RelinkActions(CExpression *pOld, CExpression *pNew);
    void FlushActions();
    void WakeAction(const CScriptAction &action);    // something about it but its condition has changed
    void ForgetResult(const CScriptAction &action);  // something in its condition has changed
    // For the tests: each condition that is known is worked out all the same and compared
    static inline bool s_bCheckConditions = false;
    static void Checked(bool bWrong) { s_nKnownConditions++, s_nWrongConditions += bWrong; }
    // The pass over all triggers, in which nobody moves, comes or goes: a number of its own for each, 0 outside
    static uint32_t GetPass() { return s_nPass; }
    // Whether a step has something to do at this trigger may have changed
    void NoteVisit(const CExpression &Exp);
    // One that nobody but its parser holds and that nobody waits for may be there now
    void LookForUnused() { _bLookForUnused = true; }
    static bool ReportConditions();
    void RemoveExpression_Pending(CExpression *lpExpression);
    ZeroList<CCore *> &GetDeadPeopleList();
    ZeroMsgHandlerResult HandleMsg(MCinematic &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MSetManualTrigger &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAISoldierInjured &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MPickedUpMessage &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAICASEVAC &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAIGrenadeThrown &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAIFireSectorSet &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAIMoveActionDone &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MCinematicComplete &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAISoldierRevived &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAISoldierDied &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MActionsKilled &Msg, const ZeroMsgInfo &Info);
    void ActivateReport(MReportActivate &Msg);
    void ActivateReportVisible(MReportVisible &Msg);
    bool GetMovementIsValid(ZeroVector3 &, ZeroVector3 &, int);
    bool GetDigitalIsLocked(int id, int hudEvent);
    bool GetAnalogIsLocked(int id, bool bStickPressed);
    int GetDigitalIndex(int buttonID, int hudEvent);
    int GetAnalogIndex(int id);
    void LockInput(CScriptManager::TUIActionID id, bool bLock);
    void LockAll(bool bLock);
    bool IsLocked(CScriptManager::TUIActionID id);
    CScriptManager::TUIActionID GetLastButtonPressed();
    void ResetLastButtonPressed();
    CScriptManager::TUIActionID GetLastAnalogPressed();
    void ResetLastAnalogPressed();
    void SetCheatFlag(bool);
    bool GetCheatFlag();
    void SetupPlatformSpecificTriggers();
    CScriptManager::TUIActionID GetLastButtonAttempted();
    void ResetLastButtonAttempted();
    bool MovementLockedFirst();
    void SetMovementLockedFirst(bool);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    bool NoExpressions();
    void SetNoExpressions(bool);
    void Update_PendingRemove();
    void ReleaseAllExpressions();
    void DeleteAllScripts();
    void TypeLoad(CBitStream *pStream);
    void TypeSave(CBitStream *pStream);
    void Load(CBitStream *pStream);
    void Save(CBitStream *pStream);
    CScriptManager();
    ~CScriptManager();

    bool _bWonGame;
    ZeroMsgHandler<CScriptManager,MActionsKilled> _MAIActionsKilled;
    ZeroMsgHandler<CScriptManager,MAISoldierDied> _MSoldierDie;
    ZeroMsgHandler<CScriptManager,MAISoldierRevived> _MSoldierRevived;
    ZeroMsgHandler<CScriptManager,MCinematicComplete> _MCinemeaticComplete;
    ZeroMsgHandler<CScriptManager,MAIMoveActionDone> _MAIMoveActionDone;
    ZeroMsgHandler<CScriptManager,MAIFireSectorSet> _MAIFireSectorSet;
    ZeroMsgHandler<CScriptManager,MAIGrenadeThrown> _MAIGrenadeThrown;
    ZeroMsgHandler<CScriptManager,MAICASEVAC> _MAICASEVAC;
    ZeroMsgHandler<CScriptManager,MPickedUpMessage> _MPickedUpMessage;
    ZeroMsgHandler<CScriptManager,MAISoldierInjured> _MAISoldierInjured;
    ZeroMsgHandler<CScriptManager,MSetManualTrigger> _MSetManualTrigger;
    ZeroMsgHandler<CScriptManager,MCinematic> _MCinematic;
    ZeroVector3 _GrenadeDestination;
    bool _bUILock[33];
    bool _bLockAbilityEnabled;
    bool _bMovementLockedFirst;
    CScriptManager::TUIActionID _CatchButton;
    CScriptManager::TUIActionID _CatchButtonAttempt;
    CScriptManager::TUIActionID _CatchAnalog;
    int _IHateWaiting;
    bool _bGameOver;
    bool _bGameSuccess;
    ZeroID _ID;
    ZeroList<CCore *> _DeadPeople;
    ZeroList<CScript *> _Scripts;
    ZeroMsgGroup _MsgGroup;
    ZeroList<CLocator *> _LocatorList;
    ZeroList<CPath *> _PathList;
    ZeroList<CTriggerParser *> _ScriptTriggerList;
    ZeroDynArray<CExpression *,128> _kExpressionsArray;
    ZeroDynArray<CExpression *,128> _kExpressions_PendingRemove;
    ZeroDynArray<CExpression *,128> _kTriggerExpressionsArray;
    ZeroList<CMsgExpression *> _kMsgExpressions;
    ZeroList<CScriptAction *> _kActions;
    ZeroTree<CScriptCallback *,CRC> _kCallbacks;
    ZeroTree<CExpression * (*)(CBitStream *),CRC> _kExpressionCreators;
    ZeroList<CTriggerParser *> _kTriggerParsers;
    bool _bDoRender;
    bool _bDoRenderPaths;
    bool _bDoRenderWaypoints;
    bool _bDoRenderScriptAI;
    bool _bDoRenderBehaviorData;
    bool _bCheatFlag;
    CExpression *_pLastExpression;
    CScriptAction *_pLastAction;
    ZeroList<CCore *> _kHumanList;
    ZeroList<CCore *> _kVehicleList;
    CCore *_lplpHumans[128];
    unsigned int _dwHumanCount;
    CCore *_lplpVehicles[128];
    unsigned int _dwVehicleCount;
    CMultiplayerGameManager *_pMPGameManager;
    bool _bNoExpressions;
    static ZeroList<CTriggerParser *> _TriggerWatchList;

private:
    // The actions again in a row, each with what its condition came to. Projects has 750 of them with 30 triggers each, and in a
    // step one or two triggers change that stand in two or three actions: only those are looked at, and the ones whose condition
    // holds
    struct ActionRow {
        CScriptAction *pAction;
        ZeroList<CScriptAction *>::Node *pNode;  // none: it is over
        enum TResult : uint8_t { OFF, NO, YES } eResult = OFF;
        bool bKnown = false;  // nothing in the condition has changed since then
        bool bRests = false;  // nothing happens with it as long as that is so, and nobody wakes it
    };
    void ProcessActions(float dt);
    void ListActions();
    ActionRow::TResult GetResult(ActionRow &row);

    void PlaceTriggers();
    int GetNextVisit(int nPlace) const;
    void RemoveUnused();

    std::vector<ActionRow> _ActionRows;
    bool _bRowsKnown = false;  // false: _kActions is another list
    std::vector<CTriggerParser *> _Parsers;  // _ScriptTriggerList in a row
    bool _bLookForUnused = true;             // false: none of them would be taken away
    std::vector<uint32_t> _Visits;  // the places in _kTriggerExpressionsArray that a step goes to, a bit for each
    bool _bPlacesKnown = false;     // false: it is another list
    static inline uint32_t s_nKnownConditions = 0, s_nWrongConditions = 0;
    static inline uint32_t s_nPass = 0, s_nPasses = 0;
};

}  // namespace fswth
