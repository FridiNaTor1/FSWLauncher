#pragma once
#include "fswth/fwd.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

class CVehicleCore : public CCore {
public:
    CVehicleCore(const CVehicleCore &) = default;
    CVehicleCore();
    virtual ~CVehicleCore();
    void InitializeData(WLDVehicle *pWLDVehicle);
    virtual void ClearData() override;
    virtual void UpdateData() override;
    virtual CAIActor *CreateEntity() override;
    virtual void DestroyEntity() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual unsigned short GetSide() override;
    virtual void SetSide(unsigned short side) override;
    CVehicleCore &operator=(const CVehicleCore &) = default;
};

}  // namespace fswth
