#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAICivilianSorrowActionSetup : public CAIActionSetup {
public:
    CAICivilianSorrowActionSetup(const CAICivilianSorrowActionSetup &) = default;
    CAICivilianSorrowActionSetup(CAISoldier *, ZeroVector3, float);
    CAICivilianSorrowActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAICivilianSorrowActionSetup &operator=(const CAICivilianSorrowActionSetup &) = default;

    CAICivilianSorrowAction *_pType{};
    ZeroVector3 _vInterest{};
    float _fEndTime{};
};

class CAICivilianSorrowAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVINGTOINTEREST, STATE_SHOWINGSORROW, STATE_IDLING, STATE_END,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAICivilianSorrowActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void ShowSorrow();
    void Idle();

    CAICivilianSorrowActionSetup _Data{};
    CAICivilianSorrowAction::TState _State{};
    CEventAnimSetPtr _pEventAnimSet{};
    bool _bEnd{};
    float _fIdleTime{};
    static CRC _TypeName;
};

}  // namespace fswth
