#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TAirstrikeState : int {
    STATE_OFF, STATE_ENTER, STATE_STOP, STATE_LOOP, STATE_TURN_TO_EXIT, STATE_EXIT,
};

class CAirstrikeInventory {
public:
    CRC cFaction;
    int numAirstrikes;
};

class CAirstrikeChopper {
public:
    static CAirstrikeChopper &Get();
    CAirstrikeChopper(const CAirstrikeChopper &) = default;
    CAirstrikeChopper();
    bool Setup();
    void Cleanup();
    void EnableCloodge(bool bEnable);
    bool IsCloodged();
    bool Update(float dt);
    bool InLevel();
    bool StartAirstrike(ZeroVector3, CCore *);
    void AddAirstrikes(CRC, int, bool);
    int GetNumAirstrikes(CRC);
    bool IsAirstriking();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void AttachHelicopter();
    void RotateBlades(float dt);
    void AttachSound(CSoundSource *pSource, ZeroObject *pObj);
    void Fire(float dt);
    void GetTargetList();
    void FireFakeBullet(float dt, ZeroVector3);
    void UpdateFireLoop(float dt);
    bool CheckFriendlyFire();
    CAirstrikeChopper &operator=(const CAirstrikeChopper &) = default;

    ZeroList<CAirstrikeInventory> AirstrikeInventories;
    TAirstrikeState _State;
    ZeroVector3 _vStrikeTarget;
    CCore *_pStrikeLeader;
    CParticleHelicopterWind *_pWind;
    CSoundController *_pChopperController;
    CSoundController *_pGunController;
    CSoundController *_pTargetController;
    CParticleEffect *_pFire;
    int _numTranslates;
    int _reqTranslates;
    int _numLoops;
    int _reqLoops;
    float _fTimeTillExplosion;
    float _fBulletTime;
    float _fBladeRot;
    float _fCurFireTime;
    bool _bWasFiring;
    ZeroVector3 _vCurrTarget;
    ZeroList<CProp *> _KillProps;
    ZeroList<CCore *> _KillTargets;
    int _totalKillProps;
    int _totalKillTargets;
    bool _bCinematicAbort;
    CAnimProp *_pAnimProp;
    CProp *_pHelicopter;
    CAnimProp *_pDragon;
    ZeroObject *_pGun;
    ZeroObject *_pBlade1;
    ZeroObject *_pBlade2;
    ZeroVector3 _vBlade1Pos;
    ZeroVector3 _vBlade2Pos;
    ZeroVector3 _vOrigin;
    CSoundSource *_pTargetSource;
    CSoundSource *_pChopperSource;
    bool _bSetup;
    bool _bUseDragon;
    CRC _cLoops[1];
    CRC _cTranslateAnim;
    CRC _cExitAnim;
    CRC _cMuzzleEffect;
    CRC _cTargetSound;
    CRC _cChopperSound;
    CRC _cGunSound;
    float _fTotalFireTime;
    const float _fBulletRate;
};

}  // namespace fswth
