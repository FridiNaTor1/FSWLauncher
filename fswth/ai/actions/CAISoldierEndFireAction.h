#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"

namespace fswth {

class CAISoldierEndFireActionSetup : public CAIActionSetup {
public:
    CAISoldierEndFireActionSetup(const CAISoldierEndFireActionSetup &) = default;
    CAISoldierEndFireActionSetup(CAISoldier *);
    CAISoldierEndFireActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierEndFireActionSetup &operator=(const CAISoldierEndFireActionSetup &) = default;

    CAISoldierEndFireAction *_pType{};
    union {
        struct {
            unsigned int _bPlaceholder : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierEndFireAction : public CAIAction {
public:
    enum TState : int {
        WAITFORIDLE, RECOVERING, IDLING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierEndFireActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual CAISoldierEndFireAction *GetSoldierEndFirePtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierEndFireActionSetup _Data{};
    CAISoldierEndFireAction::TState _State{};
    union {
        struct {
            unsigned int _bPlaceholder : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
