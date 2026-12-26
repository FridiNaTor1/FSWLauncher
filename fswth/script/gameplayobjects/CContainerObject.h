#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CContainerObject : public CPhysicalObject {
public:
    virtual ~CContainerObject();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CCore *GetParentCore();
    CPhysicalObject *GetObject(CBaseObject::TObjectType objectType);
    CPhysicalObject *GetFirstObject();
    bool IsObjectInInventory(CPhysicalObject *pObject);
    int GetObjectCount(CBaseObject::TObjectType objectType);
    int GetObjectCount();
    void AddObject(CPhysicalObject *pObject);
    bool RemoveObject(CPhysicalObject *pObject);
    CContainerObject(const CContainerObject &) = default;
    CContainerObject(int iID);
    CContainerObject();
    CContainerObject &operator=(const CContainerObject &) = default;

    ZeroList<CPhysicalObject *> _inventory;
};

}  // namespace fswth
