#pragma once
#include "fswth/fwd.h"
#include "fswth/script/shadowobjects/CShadowSoldier.h"

namespace fswth {

class CShadowCommander : public CShadowSoldier {
public:
    virtual ~CShadowCommander();
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ClearData() override;
    CShadowCommander(const CShadowCommander &) = default;
    CShadowCommander(int iID);
    CShadowCommander();
    CShadowCommander &operator=(const CShadowCommander &) = default;
};

}  // namespace fswth
