#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierPeekActionSetup : public CAIActionSetup {
public:
    CAISoldierPeekActionSetup(const CAISoldierPeekActionSetup &) = default;
    CAISoldierPeekActionSetup(CAISoldier *pSoldier, ZeroVector3 &PeekFromPos);
    CAISoldierPeekActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierPeekActionSetup &operator=(const CAISoldierPeekActionSetup &) = default;

    CAISoldierPeekAction *_pType{};
    ZeroVector3 _PeekFromPos{};
};

class CAISoldierPeekAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierPeekActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void GlanceAroundCorner();

    CAISoldierPeekActionSetup _Data{};
    CAIActionHandle _PeekAnimAction{};
    union {
        struct {
            unsigned int _bFlipped : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
