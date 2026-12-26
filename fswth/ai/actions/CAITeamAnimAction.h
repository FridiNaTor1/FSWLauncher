#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"

namespace fswth {

class CAITeamAnimActionSetup : public CAIActionSetup {
public:
    CAITeamAnimActionSetup(const CAITeamAnimActionSetup &) = default;
    CAITeamAnimActionSetup(CAITeam *, TTriggerAnim);
    CAITeamAnimActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamAnimActionSetup &operator=(const CAITeamAnimActionSetup &) = default;

    CAITeamAnimAction *_pType{};
    TTriggerAnim _Animation{};
};

class CAITeamAnimAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamAnimActionSetup *pSetup);
    virtual bool Begin() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAITeamAnimActionSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
