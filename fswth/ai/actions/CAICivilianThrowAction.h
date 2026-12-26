#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAICivilianThrowActionSetup : public CAIActionSetup {
public:
    CAICivilianThrowActionSetup(const CAICivilianThrowActionSetup &) = default;
    CAICivilianThrowActionSetup(CAISoldier *, CAISoldier *);
    CAICivilianThrowActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAICivilianThrowActionSetup &operator=(const CAICivilianThrowActionSetup &) = default;

    CAICivilianThrowAction *_pType{};
    CCore *_pTarget{};
};

class CAICivilianThrowAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_FACING, STATE_THROWING, STATE_FINISHED,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAICivilianThrowActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAICivilianThrowActionSetup _Data{};
    CAICivilianThrowAction::TState _State{};
    ZeroVector3 _vThrowAt{};
    CEventAnimSetPtr _EventAnimSet{};
    float _fReleaseTimer{};
    CProjectile *_pProjectile{};
    static CRC _TypeName;
};

}  // namespace fswth
