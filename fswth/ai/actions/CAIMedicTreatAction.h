#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIMedicTreatActionSetup : public CAIActionSetup {
public:
    CAIMedicTreatActionSetup(const CAIMedicTreatActionSetup &) = default;
    CAIMedicTreatActionSetup(CAISoldier *Medic, CCore *Patient, const ZeroVector3 &DespawnPos,
            const ZeroVector3 &ReplacementDest);
    CAIMedicTreatActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIMedicTreatActionSetup &operator=(const CAIMedicTreatActionSetup &) = default;

    CAIMedicTreatAction *_pType{};
    CCore *_pPatient{};
    ZeroVector3 _DespawnPos{};
    ZeroVector3 _ReplacementDest{};
};

class CAIMedicTreatAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVINGTOBODY, STATE_CHECKINGBODY, STATE_MOVINGBODY, STATE_TREATING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIMedicTreatActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    static CCore *FindNearestDowned(const ZeroVector3 &, float, int);
    void ReplaceSoldier(CAISoldier *pPatient);
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool CanReachNextWaypoint();
    bool FindAidPosition(CAISoldier *pMedic, CAISoldier *pPatient, ZeroVector3 &outA, ZeroVector3 &outDir);

    CAIMedicTreatActionSetup _Data{};
    CAIMedicTreatAction::TState _State{};
    ZeroVector3 _DestPos{};
    ZeroVector3 _DestDir{};
    ZeroVector3 _StartPos{};
    CEventAnimSetPtr _pEventAnimSet{};
    ZeroList<ZeroVector3> _Path{};
    float _Time{};
    float _Duration{};
    float _StuckTime{};
    static CRC _TypeName;
};

}  // namespace fswth
