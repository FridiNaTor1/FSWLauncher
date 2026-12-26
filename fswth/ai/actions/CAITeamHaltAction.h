#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"

namespace fswth {

class CAITeamHaltActionSetup : public CAIActionSetup {
public:
    CAITeamHaltActionSetup(const CAITeamHaltActionSetup &) = default;
    CAITeamHaltActionSetup(CAITeam &);
    CAITeamHaltActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamHaltActionSetup &operator=(const CAITeamHaltActionSetup &) = default;

    CAITeamHaltAction *_pType{};
};

class CAITeamHaltAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamHaltActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual CAITeamHaltAction *GetHaltActionPtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAITeamHaltActionSetup _Data{};
    float _SyncTimeLeft{};
    union {
        struct {
            unsigned int _bHandSignalDone : 1;
            unsigned int _bHalted : 1;
            unsigned int _bRegrouped : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
