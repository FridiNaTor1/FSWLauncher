#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/mpgamemodules/CMPGameModule.h"

namespace fswth {

class CGM_Capture : public CMPGameModule {
public:
    typedef ZeroList<CFlagStand *> CFlagStandList;

    CGM_Capture(const CGM_Capture &) = default;
    CGM_Capture(CMultiplayerGameManager *pManager, int iObjectsAtStart, int iObjectsToWin,
            ZeroList<CRC> &flagStandList, CRC, CRC, CRC, CRC, CRC, bool, bool, bool, CRC, CRC, CRC, CRC, CRC, bool,
            bool, CRC, CRC);
    CGM_Capture();
    virtual ~CGM_Capture();
    virtual void Reset() override;
    virtual void Update(float fElapsedTime) override;
    virtual void Render(ZeroCamera *pCamera) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CFlagStand *GetFreeFlagStand();
    void UpdateWinCondition(float fElapsedTime);
    CGM_Capture &operator=(const CGM_Capture &) = default;

    ZeroList<CFlagStand *> _startPositions;
    CPath *_pScorePositions;
    float _fWinConditionUpdateCounter;
    int _iObjectsAtStart;
    int _iObjectsToWin;
    CRC _cPickupCinematic;
    CRC _cTrigPickup;
    CRC _cTrigDrop;
    CRC _cTrigCap;
    CRC _cCarriedMsg;
    CRC _cCollectedMsg;
    CRC _cCapturedMsg;
    CRC _cDroppedMsg;
    CRC _cCaptureCountMsg;
    bool _bIsCarriedMsg : 1;
    bool _bIsCollectedMsg : 1;
    bool _bIsCapturedMsg : 1;
    bool _bIsDroppedMsg : 1;
    bool _bIsCaptureCountMsg : 1;
    bool _bGameOver : 1;
    bool _bCaptureOnCollection : 1;
    bool _bDespawnOnCapture : 1;
    bool _bNoDrop : 1;
};

}  // namespace fswth
