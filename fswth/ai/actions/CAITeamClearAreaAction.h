#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamClearAreaActionSetup : public CAIActionSetup {
public:
    CAITeamClearAreaActionSetup(const CAITeamClearAreaActionSetup &) = default;
    CAITeamClearAreaActionSetup(CAITeam &, const ZeroVector3 &, const ZeroMatrix &, ZeroVector3 *);
    CAITeamClearAreaActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamClearAreaActionSetup &operator=(const CAITeamClearAreaActionSetup &) = default;

    CAITeamClearAreaAction *_pType{};
    ZeroMatrix _Matrix{};
    ZeroVector3 _Extents{};
    ZeroVector3 _PreferredDir{};
    bool _bUsePreferredDir{};
};

class CAITeamClearAreaAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamClearAreaActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual CAIAction *GetClearActionPtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAITeamClearAreaActionSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
