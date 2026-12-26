#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"

namespace fswth {

class CGameplayTimerData {
public:
    CGameplayTimerData(const CGameplayTimerData &) = default;
    CGameplayTimerData();
    void ClearData();
    CGameplayTimerData &operator=(const CGameplayTimerData &) = default;

    float _fRemainingTime;
    CRC _cEndTrigger;
    float _fMsg1Time;
    float _fMsg2Time;
    CRC _cMsg1Key;
    CRC _cMsg2Key;
    CRC _cMsg1Cinema;
    CRC _cMsg2Cinema;
    CRC _cMsg1Trigger;
    CRC _cMsg2Trigger;
    bool _bMsg1Highlight;
    bool _bMsg2Highlight;
    bool _bMsg1Activated;
    bool _bMsg2Activated;
};

class CGameplayTimer : public CBaseObject {
public:
    virtual ~CGameplayTimer();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Update(float fElapsedTime) override;
    virtual void ClearData() override;
    void SetData(const CGameplayTimerData &);
    CGameplayTimer(const CGameplayTimer &) = default;
    CGameplayTimer(int iID);
    CGameplayTimer();
    void UpdateTimerDisplay();
    CGameplayTimer &operator=(const CGameplayTimer &) = default;

    CGameplayTimerData _data;
};

}  // namespace fswth
