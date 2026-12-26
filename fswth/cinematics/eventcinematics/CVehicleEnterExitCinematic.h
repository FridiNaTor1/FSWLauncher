#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CVehicleEnterExitCinematic : public CEventCinematic {
public:
    CVehicleEnterExitCinematic(const CVehicleEnterExitCinematic &) = default;
    CVehicleEnterExitCinematic();
    virtual ~CVehicleEnterExitCinematic();
    static ZeroList<CCinematic *> *CreateAndPlay(CRC, CRC, bool, TMovePosture, CRC, bool, bool);
    static CVehicleEnterExitCinematic *CreateAndPlay(CAISoldier *pSoldier, CRC, CRC, TMovePosture, CRC, CRC, bool);
    virtual void Update(float dt) override;
    virtual bool UsesCamera() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void Setup(CRC);
    static void GetNodes(CRC, bool, CRC *, bool);
    CVehicleEnterExitCinematic &operator=(const CVehicleEnterExitCinematic &) = default;

    bool _bEnter;
    CRC _cFinishTrigger;
    CAIActionHandle _Handle;
};

}  // namespace fswth
