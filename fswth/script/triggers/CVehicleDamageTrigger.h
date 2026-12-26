#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehicleDamageTrigger : public CTriggerExpression {
public:
    CVehicleDamageTrigger(const CVehicleDamageTrigger &) = default;
    CVehicleDamageTrigger(CCore *pCore, int lArtilleryDamage, int lGrenadeDamage, int lBulletDamage);
    CVehicleDamageTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, int lArtilleryDamage, int lGrenadeDamage, int lBulletDamage);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CVehicleDamageTrigger &operator=(const CVehicleDamageTrigger &) = default;

    CCore *_pCore;
    int _lArtilleryDamage;
    int _lGrenadeDamage;
    int _lBulletDamage;
    static const CRC _crcTrigger;
};

}  // namespace fswth
