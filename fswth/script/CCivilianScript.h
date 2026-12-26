#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCivilianScript : public CGroupMemberScript {
public:
    enum TState : int {
        STATE_NONE, STATE_DEACTIVATED, STATE_BEHAVIOR, STATE_IDLE, STATE_IDLE_BEHAVIOR, STATE_IDLE_HIDE,
        STATE_IDLE_DESPAWN, STATE_IDLE_CONVERSATION, STATE_IDLE_CELL, STATE_DOWN, STATE_MOVE, STATE_ANIM,
        STATE_SELF_PRESERVATION, STATE_VEHICLE_AVOIDANCE, STATE_IMPEDING, STATE_SORROW, STATE_FOLLOW,
        STATE_MEDIC_TAKEAWAY, STATE_MEDIC_TAKEAWAY_M923, STATE_COUNT,
    };
    enum TEmotionState : int {
        ESTATE_HOSTILE, ESTATE_UNFRIENDLY, ESTATE_NEUTRAL, ESTATE_FRIENDLY, ESTATE_ENAMORED,
    };
    class State;
    class StateData;
    class State {
    public:
        virtual CRC GetStateID() = 0;
        virtual float GetStatePriority() = 0;
        virtual bool StateRestorable() = 0;
        virtual bool StateHasCustomThreatMask() = 0;
        virtual int GetStateCustomThreatMask() = 0;
        virtual void StateAttach(CCore *) = 0;
        virtual void StateDetach(CCore *) = 0;
        virtual void StateRelease() = 0;
    };
    class StateData {
    public:
        CCivilianScript::TState _State;
        ZeroVector3 _vDestination;
        ZeroVector3 _vDirection;
        CRC _crcAnim;
        // The second member lies over _pCivBehavior, with pointers of any size.
        union {
            struct {
                TMovePosture _MovePosture;
                alignas(void *) TIdlePosture _IdlePosture;
            } Move;
            struct {
                TIdlePosture _IdlePosture;
            } Anim;
            struct {
                float _fEndTime;
            } Sorrow;
            struct {
                CCore *_pTarget;
                bool _bHold;
                bool _bHumanShield;
            } Follow;
            struct {
                bool _bThreat;
            } SelfPreservation;
            struct {
                CVehicle *_pVehicle;
                const ZeroMatrix *_areaMatrix;
            } VehicleAvoidance;
            struct {
                CCore *_pFocus;
                CCivBehavior *_pCivBehavior;
            };
        } u;
    };

    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCivilianScript();
    virtual CCivilianScript *GetCivilianScript() override;
    virtual void SetEmotionState(CCivilianScript::TEmotionState estate);
    void SetEmotive(bool bEmotive);
    void SetSelfPreservation(bool bSelfPreservation);
    CCivilianScript::TState GetState();
    bool IsEmotive();
    bool IsSelfPreserving();
    bool IsControllable(CCivBehavior *pBehavior);
    bool IsCivIdle();
    bool IsCivBehavior();
    bool SetCivBehavior(CCivBehavior *pBehavior);
    void RemoveCivBehavior(CCivBehavior *pBehavior);
    CCivBehavior *GetCivBehavior();
    virtual void VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents,
            const ZeroMatrix &areaMatrix) override;
    void SetSorrow(const ZeroVector3 &vLocation, float fEndTime);
    virtual void SetFollow(CCore *pTarget, bool bHumanShield, CRC) override;
    virtual void SetHold(ZeroVector3 *pTarget, CCore *pLeader) override;
    virtual bool IsInPosse() override;
    void SetIdleConversation(CCore *pCore);
    void IdleDespawn();
    virtual void EnterStateNone(const CCivilianScript::StateData &Data);
    virtual void EnterStateDeactivated(const CCivilianScript::StateData &Data);
    virtual void EnterStateBehavior(const CCivilianScript::StateData &Data);
    virtual void EnterStateIdle(const CCivilianScript::StateData &Data);
    virtual void EnterStateIdleBehavior(const CCivilianScript::StateData &Data);
    virtual void EnterStateIdleHide(const CCivilianScript::StateData &Data);
    virtual void EnterStateIdleDespawn(const CCivilianScript::StateData &Data);
    virtual void EnterStateIdleConversation(const CCivilianScript::StateData &Data);
    virtual void EnterStateIdleCell(const CCivilianScript::StateData &Data);
    virtual void EnterStateDown(const CCivilianScript::StateData &Data);
    virtual void EnterStateMove(const CCivilianScript::StateData &Data);
    virtual void EnterStateAnim(const CCivilianScript::StateData &Data);
    virtual void EnterStateImpeding(const CCivilianScript::StateData &Data);
    virtual void EnterStateFollow(const CCivilianScript::StateData &Data);
    virtual void EnterStateSorrow(const CCivilianScript::StateData &Data);
    virtual void EnterStateSelfPreservation(const CCivilianScript::StateData &Data);
    virtual void EnterStateVehicleAvoidance(const CCivilianScript::StateData &Data);
    virtual void EnterState(const CCivilianScript::StateData &Data);
    virtual void ExitCurrentState();
    void PushCurrentState();
    void SetNextState(const CCivilianScript::StateData &state);
    void EnterNextState();
    virtual void OnPreActivate(bool bActivated) override;
    virtual void OnActivate(bool Activated) override;
    virtual bool OnIdle();
    virtual bool OnDown();
    virtual bool OnMove();
    virtual bool OnMoveDone();
    virtual bool OnFace();
    virtual bool OnAnim();
    virtual bool OnNextState();
    virtual bool OnIdleBehavior();
    virtual bool OnDespawn();
    virtual bool OnHiding();
    virtual bool OnCalmDown();
    virtual bool OnConverse();
    virtual bool OnSpeak();
    virtual bool OnStartCell();
    virtual bool OnStartCell2();
    virtual bool OnIdleCell();
    virtual bool OnIdleCell2();
    virtual bool OnShootingStarted();
    virtual bool OnGrenade();
    virtual bool OnSeeSoldiers();
    virtual bool OnNearDowned();
    void UpdateThreatTracker();
    void SetEmotiveTriggers();
    void ClearEmotiveTriggers();
    void SetSelfPreservationTriggers();
    void ClearSelfPreservationTriggers();
    bool FindMoveFromLOF(const ZeroVector3 &vThreatPos, const ZeroVector3 &vThreatDir, ZeroVector3 &vFinalPos,
            ZeroVector3 &vFinalDir);
    void LoadSaveState(CBitStream *pStream, TLoadSavePass pass, CCivilianScript::StateData &Data);
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Setup() override;
    virtual void PauseAI() override;
    virtual void UnpauseAI() override;
    virtual void BeginSpawn(CLocator *pSpawnLocator, CLocator *pDestLocator);
    virtual bool Spawn() override;

    CAIActionHandle _ActionH;
    bool _bPaused;
    CCivilianScript::StateData _StateData;
    CCivilianScript::StateData _NextStateData;
    CEventAnimSetPtr _pEventAnimSet;
    bool _bUseAnimSet;
    CCivilianScript::TState _PrevState;
    CCivilianScript::TEmotionState _EState;
    CCore *_pFocus;
    bool _bEmotive;
    bool _bEmotiveTriggers;
    bool _bSelfPreservation;
    bool _bSelfPreservationTriggers;
    CTrigger _tDown;
    CTrigger _tFlanked;
    CTrigger _tBulletSound;
    CTrigger _tGrenadeTrigger;
    CTrigger _tBusy;
    CTrigger _tUSShooting;
    CTrigger _tProximityTrigger;
    static const int _LoadSaveType;
    static CRC crcOnIdle;
    static CRC crcOnDown;
    static CRC crcOnMove;
    static CRC crcOnMoveDone;
    static CRC crcOnFace;
    static CRC crcOnAnim;
    static CRC crcOnNextState;
    static CRC crcOnIdleBehavior;
    static CRC crcOnDespawn;
    static CRC crcOnHiding;
    static CRC crcOnCalmDown;
    static CRC crcOnConverse;
    static CRC crcOnSpeak;
    static CRC crcOnStartCell;
    static CRC crcOnStartCell2;
    static CRC crcOnIdleCell;
    static CRC crcOnIdleCell2;
    static CRC crcOnShootingStarted;
    static CRC crcOnGrenade;
    static CRC crcOnSeeSoldiers;
    static CRC crcOnNearDowned;
};

}  // namespace fswth
