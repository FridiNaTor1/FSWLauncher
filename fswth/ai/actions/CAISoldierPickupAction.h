#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierPickupActionSetup : public CAIActionSetup {
public:
    CAISoldierPickupActionSetup(const CAISoldierPickupActionSetup &) = default;
    CAISoldierPickupActionSetup(CAISoldier *, CCore *, bool);
    CAISoldierPickupActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierPickupActionSetup &operator=(const CAISoldierPickupActionSetup &) = default;

    CAISoldierPickupAction *_pType{};
    CCore *_pBody{};
    union {
        struct {
            unsigned int _bDrop : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierPickupAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVETOBODY, STATE_MOVINGTOBODY, STATE_CHECKANDGATHERBODY, STATE_SECURING, STATE_PICKINGUP,
        STATE_DROPBODY, STATE_DROPPINGBODY,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierPickupActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    static bool FindPickupPosition(CAISoldier *pCarrier, CAISoldier *pBody, ZeroVector3 &outA, ZeroVector3 &outDir,
            int &outDirectionIndex);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierPickupActionSetup _Data{};
    CAISoldierPickupAction::TState _State{};
    int _DirectionIndex{};
    float _SecureTime{};
    ZeroVector3 _DestPos{};
    ZeroVector3 _DestDir{};
    union {
        struct {
            unsigned int _bCinematicStarted : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
