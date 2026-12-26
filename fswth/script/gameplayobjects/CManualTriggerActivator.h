#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"

namespace fswth {

class CManualTriggerActivator : public CBaseObject {
public:
    virtual ~CManualTriggerActivator();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CRC GetDescriptionKey() override;
    virtual void ClearData() override;
    virtual void Activate() override;
    virtual void Deactivate() override;
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    void SetData(CRC, CRC, CRC);
    CManualTriggerActivator(const CManualTriggerActivator &) = default;
    CManualTriggerActivator(int iID);
    CManualTriggerActivator();
    CManualTriggerActivator &operator=(const CManualTriggerActivator &) = default;

    CRC _cManualTrigger;
    CRC _cDescriptionKey;
    CBoxTrigger *_pTriggerArea;
};

}  // namespace fswth
