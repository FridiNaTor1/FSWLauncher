#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamShuffleActionSetup : public CAIActionSetup {
public:
    CAITeamShuffleActionSetup(const CAITeamShuffleActionSetup &) = default;
    CAITeamShuffleActionSetup(CAISoldier *pSoldier, ZeroVector3 &FinalTarget, ZeroVector3 &FinalDir,
            ZeroVector3 &TeamTravelDir, TMovePosture Posture, TIdlePosture StopPosture, bool bAnchor,
            CAIActionHandle, CAICellEdge *, CAICellEdge *, bool);
    CAITeamShuffleActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamShuffleActionSetup &operator=(const CAITeamShuffleActionSetup &) = default;

    CAITeamShuffleAction *_pType{};
    CAIActionHandle _PullerShuffleAction{};
    ZeroVector3 _FinalTarget{};
    ZeroVector3 _FinalDir{};
    ZeroVector3 _MoveDir{};
    ZeroVector3 _TeamTravelDir{};
    TIdlePosture _StopPosture{};
    CAICellEdge *_pStartEdge{};
    CAICellEdge *_pDestEdge{};
    union {
        struct {
            unsigned int _bAnchor : 1;
            unsigned int _bAttemptPorcupine : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamShuffleAction : public CAIAction {
public:
    enum TState : int {
        WAITINGFORPULLER, WAITINGFOROUTMOVERS, RUNNING, MOVINGIN,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamShuffleActionSetup *pSetup);
    virtual bool Process(float dt) override;
    bool IsInsideTrack();
    bool IsSlow();
    void Ender();
    void RegisterTracks(ZeroList<CAIActionHandle> *, ZeroList<CAIActionHandle> *);
    ZeroVector3 &GetTarget();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool NeedForceSlow();
    bool InsideTrackClear();
    bool OutsidersClear();
    bool NeedForward();
    bool IsWaitingOutside();
    void Setup_Movement();

    CAITeamShuffleActionSetup _Data{};
    CAITeamShuffleAction::TState _State{};
    ZeroList<CAIActionHandle> *_pInsideTrackList{};
    ZeroList<CAIActionHandle> *_pOutsideTrackList{};
    ZeroVector3 _MoveDir{};
    ZeroVector3 _InitialTravelDir{};
    CAIActionHandle _ForwardMoveWallHugAction{};
    union {
        struct {
            unsigned int _bForwardMove : 1;
            unsigned int _bSlow : 1;
            unsigned int _bMoveInStarted : 1;
            unsigned int _bPullerMoved : 1;
            unsigned int _bEnder : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
