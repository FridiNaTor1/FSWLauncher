#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CExplosiveTarget : public CPhysicalObject {
public:
    virtual ~CExplosiveTarget();
    virtual CRC GetDescriptionKey() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Update(float fElapsedTime) override;
    virtual void ClearData() override;
    virtual bool CanUseObject(CCore *pUser) override;
    virtual void UseObject(CCore *pUser) override;
    virtual void Activate() override;
    virtual void Deactivate() override;
    void Detonation(const ZeroVector3 &vPosition, CCore *pOwner);
    void SetCursorArea(CRC);
    void SetViewArea(CRC);
    void SetData(int iDetonationsRequired, bool bUseCountdown, float fCountdownTimer, CRC, CRC, CRC, CRC, bool, CRC,
            CRC, bool, CRC, CRC, CRC, bool);
    bool IsDestroyed();
    void Reset();
    void PlantBomb(CCore *pPlanter);
    float DistanceToNearestBomb();
    CExplosiveTarget(const CExplosiveTarget &) = default;
    CExplosiveTarget(int iID);
    CExplosiveTarget();
    CExplosiveTarget &operator=(const CExplosiveTarget &) = default;

    CBoxTrigger *_pCursorArea;
    CBoxTrigger *_pViewArea;
    CCore *_pBombPlanter;
    CRC _cOwnerFaction;
    CRC _cPlantingCinematic;
    CRC _cDetonateMsg;
    CRC _cPlantedMsg;
    CRC _cDetonateCinematic;
    CRC _cTargetActiveTrigger;
    CRC _cTargetDestroyedTrigger;
    CRC _cCursorArea;
    CRC _cViewArea;
    int _iDetonationsRequired;
    int _iDetonationsReceived;
    int _iCinematicID;
    float _fCountdownTimer;
    bool _bUseCountdown;
    bool _bExplosivesUsed;
    bool _bCanDisarm;
    bool _bRunToPos;
};

}  // namespace fswth
