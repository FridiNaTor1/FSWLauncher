#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CFlagObject : public CPhysicalObject {
public:
    typedef ZeroList<CGenericObjective *> CGenericObjectiveList;

    virtual ~CFlagObject();
    virtual void Deactivate() override;
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CRC GetDescriptionKey() override;
    virtual CRC GetInventoryDescKey() override;
    void SetDroppedObjectiveMsg(CRC);
    void SetDroppedTrigger(CRC);
    void SetPickedUpTrigger(CRC);
    void SetCaptureTrigger(CRC);
    void SetMPMessages(CRC, CRC, CRC, CRC);
    void DeactivateOnDrop(bool);
    void CaptureOnPickup(bool);
    void SetOwner(CRC);
    bool IsDropped();
    bool IsCaptured();
    void SetCaptured();
    CCore *GetCarrier();
    int GetCarrierDeaths();
    virtual void SetCarrier(CCore *pCarrier);
    virtual void SetParentContainer(CContainerObject *pParent);
    virtual void SetDropped() override;
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    virtual void RemoveObjectiveMarkers();
    void AddObjectiveMarker(const ZeroVector3 &vPosition, CRC);
    CFlagObject(const CFlagObject &) = default;
    CFlagObject(int iID);
    CFlagObject();
    CFlagObject &operator=(const CFlagObject &) = default;

    ZeroList<CGenericObjective *> _objectiveList;
    CRC _cPickup;
    CRC _cDropped;
    CRC _cCaptured;
    CRC _cOwner;
    CRC _cDroppedObjMsg;
    CRC _cCapturedMsg;
    CRC _cCollectedMsg;
    CRC _cDroppedMsg;
    CRC _cInventoryDescKey;
    int _iCarrierDeaths;
    bool _bDeactivateOnDrop;
    bool _bCaptureOnPickup;
    bool _bCaptured;
    bool _bShowDroppedObj;
    static CRC ANY_FACTION;
    static CRC NO_FACTION;
};

}  // namespace fswth
