#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamStackActionSetup : public CAIActionSetup {
public:
    CAITeamStackActionSetup(const CAITeamStackActionSetup &) = default;
    CAITeamStackActionSetup(CAITeam &, ZeroVector3 &, CAICellEdge *, CAICellmap::TPosCode *, bool, bool,
            ZeroVector3 *, bool);
    CAITeamStackActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamStackActionSetup &operator=(const CAITeamStackActionSetup &) = default;

    CAITeamStackAction *_pType{};
    ZeroVector3 _Target{};
    ZeroVector3 _ForceFinalDir{};
    CAICellEdge *_pForceEdge{};
    CAICellmap::TPosCode _ForcePosCode{};
    union {
        struct {
            unsigned int _bHandSignal : 1;
            unsigned int _bComputeFormationOnly : 1;
            unsigned int _bUseForceDir : 1;
            unsigned int _bUseForceEdge : 1;
            unsigned int _bUseForcePosCode : 1;
            unsigned int _bAttemptPorcupine : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamStackAction : public CAIAction {
public:
    enum TState : int {
        POSTURESYNC, HANDSIGNAL, RUNNING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamStackActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual bool ClearToMove(CAISoldier *pS) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void Setup_Pull();
    void Setup_Firing();
    bool Setup_Reform(CAICellmap::TPosCode destPosCode);
    CAISoldier *FindPullerByDistance();
    float CalculateFitment();
    ZeroVector3 CalculateFormationTarget();
    bool ReformNeeded(ZeroVector3 &prevTravelDir, ZeroVector3 &finalFormationDir);
    bool CanUsePorcupineRush();

    CAITeamStackActionSetup _Data{};
    CAITeamStackAction::TState _State{};
    ZeroVector3 _FinalDir{};
    CAICellEdge *_pDestEdge{};
    CAICellmap::TPosCode _PosCode{};
    float _FitmentDist{};
    CAIFormation _TargetFormation{};
    CAITeamAvoider _TeamAvoider{};
    union {
        struct {
            unsigned int _bNeedSync : 1;
            unsigned int _bNeedReforming : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
