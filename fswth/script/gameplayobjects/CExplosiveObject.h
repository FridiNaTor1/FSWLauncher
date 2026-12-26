#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CExplosiveObject : public CPhysicalObject {
public:
    virtual ~CExplosiveObject();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Deactivate() override;
    virtual void Update(float fElapsedTime) override;
    virtual CRC GetDescriptionKey() override;
    virtual CRC GetInventoryDescKey() override;
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    virtual void SetDropped() override;
    virtual void SetParentContainer(CContainerObject *pNewParent);
    void Detonate(CCore *pCore);
    void Disarm();
    void Arm(float fTimer, CCore *pCore);
    void Arm(CRC, CCore *);
    void Arm(CCore *pCore);
    void SetDefusable(bool);
    bool GetDefusable();
    bool IsArmed();
    CExplosiveObject(const CExplosiveObject &) = default;
    CExplosiveObject(int iID);
    CExplosiveObject();
    CExplosiveObject &operator=(const CExplosiveObject &) = default;

    CCore *_pOwner;
    float _fTimer;
    float _fDebugBeepTimer;
    CRC _cReportName;
    CRC _cRemoteDetonationTrigger;
    bool _bTimerActive;
    bool _bArmed;
    bool _bDefusable;
    static CRC ANY_FACTION;
    static CRC NO_FACTION;
};

}  // namespace fswth
