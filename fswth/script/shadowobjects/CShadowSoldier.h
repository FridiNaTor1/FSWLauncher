#pragma once
#include "fswth/fwd.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CShadowSoldier : public CPhysicalObject {
public:
    virtual ~CShadowSoldier();
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ClearData() override;
    void SetParentCore(CCore *);
    CCore *GetParentCore();
    float GetActionPoints();
    float GetMaxActionPoints();
    CShadowSoldier(const CShadowSoldier &) = default;
    CShadowSoldier(int iID);
    CShadowSoldier();
    CShadowSoldier &operator=(const CShadowSoldier &) = default;

    CCore *_pParentCore;
    float _fHealth;
    float _fMaxActionPoints;
    float _fActionPoints;
    float _fMovementCost;
    float _fRegenRate;
};

}  // namespace fswth
