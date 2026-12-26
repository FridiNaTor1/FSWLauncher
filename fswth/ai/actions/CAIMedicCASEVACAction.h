#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIMedicCASEVACActionSetup : public CAIActionSetup {
public:
    CAIMedicCASEVACActionSetup(const CAIMedicCASEVACActionSetup &) = default;
    CAIMedicCASEVACActionSetup(CAISoldier *, int);
    CAIMedicCASEVACActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIMedicCASEVACActionSetup &operator=(const CAIMedicCASEVACActionSetup &) = default;

    CAIMedicCASEVACAction *_pType{};
    int _CASEVACID{};
};

class CAIMedicCASEVACAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVINGTOBODY, STATE_CHECKINGBODY, STATE_MOVINGBODY, STATE_TREATING, STATE_MOVINGBACK,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIMedicCASEVACActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    static CCore *FindNearestDowned(const ZeroVector3 &vPos, float fRadius, int CASEVACID);
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void GetNextPatient(CCASEVAC *pCASEVAC, CAISoldier *pMedic);
    void MoveBack(CCASEVAC *pCASEVAC, CAISoldier *pMedic);
    bool FindAidPosition(CAISoldier *pPatient, ZeroVector3 &outA, ZeroVector3 &outDir);

    CAIMedicCASEVACActionSetup _Data{};
    bool _bCASEVACRef{};
    CCore *_pPatient{};
    CCore *_pReplacement{};
    CAIMedicCASEVACAction::TState _State{};
    ZeroVector3 _DestPos{};
    ZeroVector3 _DestDir{};
    ZeroVector3 _StartPos{};
    CEventAnimSetPtr _pEventAnimSet{};
    ZeroList<ZeroVector3> _Path{};
    bool _bPlayFeelBetterNow{};
    float _Time{};
    float _Duration{};
    static CRC _TypeName;
};

}  // namespace fswth
