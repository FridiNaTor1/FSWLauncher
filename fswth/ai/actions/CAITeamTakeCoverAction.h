#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamTakeCoverActionSetup : public CAIActionSetup {
public:
    CAITeamTakeCoverActionSetup(const CAITeamTakeCoverActionSetup &) = default;
    CAITeamTakeCoverActionSetup(CAITeam *pTeam, bool bProneOnly, ZeroVector3 *pSearchArea, bool bFallback);
    CAITeamTakeCoverActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamTakeCoverActionSetup &operator=(const CAITeamTakeCoverActionSetup &) = default;

    CAITeamTakeCoverAction *_pType{};
    ZeroVector3 _SearchArea{};
    union {
        struct {
            unsigned int _bProneOnly : 1;
            unsigned int _bFallback : 1;
            unsigned int _bUseSearchArea : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamTakeCoverAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamTakeCoverActionSetup *pSetup);
    virtual bool End(TActionEndReason reason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAITeamTakeCoverActionSetup _Data{};
    CAIFormation _FailureFormation{};
    static CRC _TypeName;
};

}  // namespace fswth
