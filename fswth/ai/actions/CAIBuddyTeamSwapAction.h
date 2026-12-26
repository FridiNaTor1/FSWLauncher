#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAIBuddyTeamSwapActionSetup : public CAIActionSetup {
public:
    CAIBuddyTeamSwapActionSetup(const CAIBuddyTeamSwapActionSetup &) = default;
    CAIBuddyTeamSwapActionSetup(CAITeam *pTeam, CAITeamHandle, int, CAIManager::ActionData *);
    CAIBuddyTeamSwapActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIBuddyTeamSwapActionSetup &operator=(const CAIBuddyTeamSwapActionSetup &) = default;

    CAIBuddyTeamSwapAction *_pType{};
    CAITeamHandle _TeamHandle2{};
    int _BuddyTeam2{};
    CAIManager::ActionData _ActionData{};
};

class CAIBuddyTeamSwapAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIBuddyTeamSwapActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAIBuddyTeamSwapActionSetup _Data{};
    union {
        struct {
            unsigned int _bFiller : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
