#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"

namespace fswth {

class CAISoldierMapActionSetup : public CAIActionSetup {
public:
    CAISoldierMapActionSetup(const CAISoldierMapActionSetup &) = default;
    CAISoldierMapActionSetup(CAISoldier &SoldierAI);
    CAISoldierMapActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierMapActionSetup &operator=(const CAISoldierMapActionSetup &) = default;

    CAISoldierMapAction *_pType{};
    union {
        struct {
            unsigned int _bPlaceholder : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierMapAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierMapActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool PostureChangeImminent();
    virtual CAISoldierMapAction *GetSoldierMapPtr() override;

    CAISoldierMapActionSetup _Data{};
    union {
        struct {
            unsigned int _bTurning : 1;
            unsigned int _bRequestedPosture : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
