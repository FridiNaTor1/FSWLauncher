#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"

namespace fswth {

class CPhysicalObject : public CBaseObject {
public:
    virtual ~CPhysicalObject();
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ClearData() override;
    virtual ZeroVector3 GetPosition();
    virtual void SetPosition(const ZeroVector3 &vPosition);
    virtual void SetDropped();
    virtual void SetPickedUp(CContainerObject *pContainer);
    virtual CRC GetInventoryDescKey();
    CContainerObject *GetParentContainer();
    void SetParentContainer(CContainerObject *pNewParent);
    CPhysicalObject(const CPhysicalObject &) = default;
    CPhysicalObject(int iID);
    CPhysicalObject();
    CPhysicalObject &operator=(const CPhysicalObject &) = default;

    ZeroVector3 _vPosition;
    CContainerObject *_pParentContainer;
};

}  // namespace fswth
