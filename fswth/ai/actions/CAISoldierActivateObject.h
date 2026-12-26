#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierActivateObjectSetup : public CAIActionSetup {
public:
    CAISoldierActivateObjectSetup(const CAISoldierActivateObjectSetup &) = default;
    CAISoldierActivateObjectSetup(CAISoldier *pSoldier, ZeroVector3, CBaseObject *);
    CAISoldierActivateObjectSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierActivateObjectSetup &operator=(const CAISoldierActivateObjectSetup &) = default;

    CAISoldierActivateObject *_pType{};
    ZeroVector3 _vDestination{};
    CBaseObject *_pObject{};
};

class CAISoldierActivateObject : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierActivateObjectSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierActivateObjectSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
