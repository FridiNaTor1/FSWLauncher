#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"

namespace fswth {

class CAISoldierDropActionSetup : public CAIActionSetup {
public:
    CAISoldierDropActionSetup(const CAISoldierDropActionSetup &) = default;
    CAISoldierDropActionSetup(CAISoldier *);
    CAISoldierDropActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierDropActionSetup &operator=(const CAISoldierDropActionSetup &) = default;

    CAISoldierDropAction *_pType{};
};

class CAISoldierDropAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_DROPPINGBODY,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierDropActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierDropActionSetup _Data{};
    CCore *_pCarried{};
    CAISoldierDropAction::TState _State{};
    static CRC _TypeName;
};

}  // namespace fswth
