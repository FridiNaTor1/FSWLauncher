#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CAITeamReloadActionSetup : public CAIActionSetup {
public:
    CAITeamReloadActionSetup(const CAITeamReloadActionSetup &) = default;
    CAITeamReloadActionSetup(CAITeam &);
    CAITeamReloadActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamReloadActionSetup &operator=(const CAITeamReloadActionSetup &) = default;

    CAITeamReloadAction *_pType{};
};

class CAITeamReloadAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamReloadActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAITeamReloadActionSetup _Data{};
    float _SyncTimeLeft{};
    ZeroList<CCore *> _SoldiersLeft{};
    union {
        struct {
            unsigned int _bPlaceholder : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
