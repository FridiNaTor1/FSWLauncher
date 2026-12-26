#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

class CHumanPair {
public:
    CHumanPair(CCore *, CCore *);
    CHumanPair();

    CCore *_pDeadGuy;
    CCore *_pAttacker;
};

class CKillCam : public CEventCinematic {
public:
    CKillCam(const CKillCam &) = default;
    CKillCam();
    virtual ~CKillCam();
    virtual void Play() override;
    virtual void Update(float dt) override;
    virtual void Kill() override;
    bool IsPlaying();
    bool IsPlayingOrAboutToPlay();
    void Disable(bool);
    void EnableOpfor(bool);
    void AddPair(CCore *pDeadGuy, CCore *pAttacker);
    void AttachCamera();
    bool IsOpforKillCamEnabled();
    virtual bool UsesCamera() override;
    CCore *GetDeadGuy();
    CCore *GetKiller();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void Cleanup();
    float GetVelocity();
    float GetVelocity(CCore *pHuman);
    void LateAddPair();
    CKillCam &operator=(const CKillCam &) = default;

    ZeroMatrix _LastCoreView;
    ZeroList<CHumanPair *> _DeadGuys;
    ZeroList<CHumanPair *> _pPairsToAdd;
    CHumanPair *_pBestPairRightNow;
    float _fTimeLeft;
    float _fLateAddTimer;
    float _fPreviousTimeScale;
    bool _bDisabled;
    bool _bOpforKillcam;
};

}  // namespace fswth
