#pragma once
#include "fswth/fwd.h"
#include "fswth/script/shadowobjects/CShadowSoldier.h"

namespace fswth {

class CShadowDrone : public CShadowSoldier {
public:
    virtual ~CShadowDrone();
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ClearData() override;
    CShadowDrone(const CShadowDrone &) = default;
    CShadowDrone(int iID);
    CShadowDrone();
    CShadowDrone &operator=(const CShadowDrone &) = default;
};

}  // namespace fswth
