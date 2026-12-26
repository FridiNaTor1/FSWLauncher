#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"

namespace fswth {

class CFlagStand : public CContainerObject {
public:
    enum TFlagCaptureMode : int {
        PROXIMITY, MOVEMENT_CURSOR,
    };

    virtual ~CFlagStand();
    virtual CRC GetDescriptionKey() override;
    virtual void ClearData() override;
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Activate() override;
    void SetViewArea(CRC);
    void SetPickupArea(CRC);
    void SetPickupCinematic(CRC);
    void SetOwner(CRC);
    void SetActiveTrig(CRC);
    void SetFlagAvailableTrig(CRC);
    void SetRegenDelay(float);
    void SetRegenOnDrop(bool);
    void SetRegenOnCollect(bool);
    void SetRegenOnCap(bool);
    void SetFlagData(CRC, CRC, bool, bool, CRC, bool, CRC, CRC, CRC, CRC, CRC);
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    void GenerateFlag();
    CFlagStand(const CFlagStand &) = default;
    CFlagStand(int iID);
    CFlagStand();
    void GetFlag(CCore *pCarrier);
    void UpdateProximity(float fElapsedTime);
    void UpdateMovementCursor(float fElapsedTime);
    bool FactionAllowed(CRC);
    void RequestRegen();
    CFlagStand &operator=(const CFlagStand &) = default;

    CRC _cOwner;
    CRC _cPickupCinematic;
    CRC _cPickupArea;
    CRC _cViewArea;
    CBoxTrigger *_pPickupArea;
    CBoxTrigger *_pViewArea;
    CCore *_pCarrier;
    int _iCinematicID;
    CFlagStand::TFlagCaptureMode _captureMode;
    CRC _cStandActiveTrig;
    CRC _cObjectAvailableTrig;
    CFlagObject *_pLastFlag;
    float _fRegenDelay;
    float _fRegenCounter;
    CRC _cTrigDrop;
    CRC _cTrigPickup;
    CRC _cTrigCap;
    CRC _cDroppedObjectiveMsg;
    CRC _cCollectedMsg;
    CRC _cCapturedMsg;
    CRC _cDroppedMsg;
    CRC _cCarriedMsg;
    bool _bNoDrop;
    bool _bCaptureOnCollection;
    bool _bShowDroppedObjective;
    bool _bRegenOnDrop;
    bool _bRegenOnCap;
    bool _bRegenOnCollect;
    bool _bCursorSetup;
    bool _bRegenRequested;
};

}  // namespace fswth
