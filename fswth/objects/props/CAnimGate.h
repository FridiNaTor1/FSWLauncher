#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/objects/props/CAnimProp.h"

namespace fswth {

enum GateState : int {
    eGATE_CLOSED, eGATE_CLOSING, eGATE_OPEN, eGATE_OPENING, eGATE_WANTTOCLOSE,
};

class CAnimGate : public CAnimProp {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CAnimGate(CAnimGate &) = default;
    CAnimGate();
    virtual ~CAnimGate();
    virtual void InitInstance(const WLDAnimProp *pDesc) override;
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool SetGateState(GateState state);
    virtual GateState GetGateState();
    void TouchedGate(CCore *pCore);
    void CrossedGate(CCore *);
    void OpenGate();
    void CloseGate();
    bool WaitingToClose();
    bool HasCrossed(CCore *);
    void StartAudioLoop(CRC);
    bool IsAudioLooping();
    void EndAudioLoop();
    bool ClearToClose();
    bool CheckVehiclesAgainstOurCell();
    CAnimGate &operator=(const CAnimGate &) = default;

    GateState _GateState;
    ZeroList<CCore *> _PeopleTouched;
    ZeroList<CCore *> _PeopleCrossed;
    CSoundController *_pSoundController;
    static const ZeroRttiInfo rtti;
};

extern unsigned int g_AnimGateCount;

}  // namespace fswth
