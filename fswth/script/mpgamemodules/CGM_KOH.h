#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/mpgamemodules/CMPGameModule.h"

namespace fswth {

class CGM_KOHSetup {
public:
    enum TKOHWinCondition : int {
        WC_ONEHILL, WC_ALLHILLS, WC_MOSTHILLS,
    };

    CGM_KOHSetup(const CGM_KOHSetup &) = default;
    CGM_KOHSetup();
    CGM_KOHSetup &operator=(const CGM_KOHSetup &) = default;

    CGM_KOHSetup::TKOHWinCondition _winCondition;
    float _fWinTime;
    float _cMsgTime;
    CRC _cCompletedTrigger;
    CRC _cMsgKey;
    CRC _cMsgHighlight;
    CRC _cMsgTrigger;
    bool _bResetTimerOnFail;
    bool _bSetVictoryTrigger;
    bool _bPauseGameplayTimers;
};

class CGM_KOH : public CMPGameModule {
public:
    class CFactionVictoryData {
    public:
        CFactionVictoryData(const CGM_KOH::CFactionVictoryData &) = default;
        CFactionVictoryData();
        CFactionVictoryData &operator=(const CFactionVictoryData &) = default;

        CRC _cFaction;
        float _fControlTime;
        int _iHillsControlled;
    };
    typedef ZeroList<CGM_KOH::CFactionVictoryData> CVictoryDataList;

    CGM_KOH(const CGM_KOH &) = default;
    CGM_KOH(CMultiplayerGameManager *pManager);
    CGM_KOH();
    virtual ~CGM_KOH();
    virtual void Reset() override;
    virtual void Update(float fElapsedTime) override;
    virtual void Render(ZeroCamera *pCamera) override;
    void SetData(const CGM_KOHSetup &setup);
    void UpdateWinCondition(float fElapsedTime);
    void ResetVictoryHillsControlled();
    void ResetVictoryTimers();
    CGM_KOH::CFactionVictoryData *GetFactionVictoryData(CRC);
    CGM_KOH &operator=(const CGM_KOH &) = default;

    CGM_KOHSetup _data;
    ZeroList<CGM_KOH::CFactionVictoryData> _victoryData;
    bool _bGameOver;
};

}  // namespace fswth
