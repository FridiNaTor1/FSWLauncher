#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CAISoldierEquipStationaryActionSetup : public CAIActionSetup {
public:
    CAISoldierEquipStationaryActionSetup(const CAISoldierEquipStationaryActionSetup &) = default;
    CAISoldierEquipStationaryActionSetup(CAISoldier &kSoldier, CRC, bool);
    CAISoldierEquipStationaryActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierEquipStationaryActionSetup &operator=(const CAISoldierEquipStationaryActionSetup &) = default;

    CAISoldierEquipStationaryAction *_pType{};
    CRC _WeaponID{};
    bool _bPath{};
};

class CAISoldierEquipStationaryAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierEquipStationaryActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierEquipStationaryActionSetup _Data{};
    CProp *_pWeapon{};
    static CRC _TypeName;
};

}  // namespace fswth
