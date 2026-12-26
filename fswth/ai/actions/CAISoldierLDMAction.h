#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TAIActionQueueType : int {
    AQT_MOVE0, AQT_MOVE1, AQT_FIRE0, AQT_FIRE1, AQT_MISC0, AQT_MISC1, AQT_COUNT, AQT_ANY = 95, AQT_ANYMISC,
    AQT_ANYMOVE, AQT_ANYFIRE, AQT_DEFAULT, AQT_FIRSTMOVE = 0, AQT_LASTMOVE, AQT_FIRSTFIRE, AQT_LASTFIRE,
    AQT_FIRSTMISC, AQT_LASTMISC,
};

class CAISoldierLDMActionSetup : public CAIActionSetup {
public:
    CAISoldierLDMActionSetup(const CAISoldierLDMActionSetup &) = default;
    CAISoldierLDMActionSetup(CAISoldier *, ZeroVector3, float, bool, ZeroList<ZeroVector3> *);
    CAISoldierLDMActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierLDMActionSetup &operator=(const CAISoldierLDMActionSetup &) = default;

    CAISoldierLDMAction *_pType{};
    ZeroVector3 _vDestination{};
    float _fMaxGuts{};
    bool _bAllowEngagement{};
    bool _bHavePointList{};
    ZeroList<ZeroVector3> _PointList{};
};

class CAISoldierLDMAction : public CAIAction {
public:
    enum TState : int {
        STATE_BEGINMOVE, STATE_ENGAGE, STATE_MOVING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierLDMActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierLDMActionSetup _Data{};
    CAISoldierLDMAction::TState _State{};
    ZeroList<ZeroVector3> _Path{};
    ZeroList<ZeroVector3> _Facings{};
    int _iCurrentDestNode{};
    CAIActionHandle _hAction{};
    static CRC _TypeName;
};

}  // namespace fswth
