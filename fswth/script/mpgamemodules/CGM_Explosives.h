#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/mpgamemodules/CMPGameModule.h"

namespace fswth {

class CGM_ExplosivesSetup {
public:
    int _iTargetsAtStart;
    int _iTargetsToWin;
    CRC _cTargetObjectiveMsg;
    CRC _cHasExplosivesMsg;
    CRC _cNeedsExplosivesMsg;
    CRC _cExplosiveSetMsg;
    CRC _cTotalDestroyedMsg;
    CRC _cTrainedGroup;
    CRC _cEquippedGroup;
    CRC _cWinningFaction;
    bool _bInfiniteExplosives;
    bool _bExplosivesAtCaches;
    bool _bAllowDisarming;
    bool _bShowTotalDestroyed;
    bool _bSetVictoryTrigger;
    bool _bTargetsAsPrimaries;
    bool _bTargetsAsSecondaries;
};

class CGM_Explosives : public CMPGameModule {
public:
    CGM_Explosives(const CGM_Explosives &) = default;
    CGM_Explosives();
    CGM_Explosives(CMultiplayerGameManager *pManager);
    virtual ~CGM_Explosives();
    virtual void Reset() override;
    virtual void Update(float fElapsedTime) override;
    virtual void Render(ZeroCamera *pCamera) override;
    void SetData(const CGM_ExplosivesSetup &setup);
    void AddTarget(CRC);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void UpdateWinCondition(float fElapsedTime);
    CExplosiveTarget *GetRandomInactiveTarget();
    CGM_Explosives &operator=(const CGM_Explosives &) = default;

    CGM_ExplosivesSetup _data;
    ZeroList<CExplosiveTarget *> _targetList;
    bool _bGameOver;
};

}  // namespace fswth
