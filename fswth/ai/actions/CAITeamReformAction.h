#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamReformActionSetup : public CAIActionSetup {
public:
    CAITeamReformActionSetup(const CAITeamReformActionSetup &) = default;
    CAITeamReformActionSetup(CAITeam *, CAIFormation &, ZeroVector3 &, ZeroVector3 &, CAIFormation &, CAICellEdge *,
            ZeroVector3 &, TMovePosture, bool);
    CAITeamReformActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamReformActionSetup &operator=(const CAITeamReformActionSetup &) = default;

    CAITeamReformAction *_pType{};
    CAIFormation _Formation{};
    CAIFormation _FinalFormation{};
    ZeroVector3 _Target{};
    ZeroVector3 _FinalTarget{};
    CAICellEdge *_pDestEdge{};
    ZeroVector3 _TeamDir{};
    TMovePosture _Posture{};
    union {
        struct {
            unsigned int _bAttemptPorcupine : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamReformAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamReformActionSetup *pSetup);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void SortSoldiers();
    bool IsEnder(CAITeamShuffleAction *pOurAction);

    CAITeamReformActionSetup _Data{};
    ZeroVector3 _TravelDir{};
    CAISoldier *_Order[5]{};
    ZeroList<CAIActionHandle> _InsideTrack{};
    ZeroList<CAIActionHandle> _OutsideTrack{};
    static CRC _TypeName;
};

}  // namespace fswth
