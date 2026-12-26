#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAIOration {
public:
    CAIOration(const char *pszAudioName, TTriggerAnim eGesticulation, CAITeamHandle, const ZeroVector3 &, float,
            bool, bool, bool, ZeroVector3 *);
    CAIOration();
    bool operator>(const CAIOration &) const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();

    char _szAudioName[64];
    TTriggerAnim _eGesticulation;
    CAITeamHandle _HoldTeam;
    ZeroVector3 _kPointAt;
    float _fPriority;
    ZeroVector3 _LookAt;
    union {
        struct {
            unsigned int _bPoint : 1;
            unsigned int _bEyesOn : 1;
            unsigned int _bSynchronous : 1;
            unsigned int _bThroughRadio : 1;
            unsigned int _bBuildCue : 1;
            unsigned int _bLookAt : 1;
        };
        unsigned int _Flags;
    };
};

class CAIOrator {
public:
    enum TVOState : int {
        TVO_IDLE, TVO_ACTIVE, TVO_COMBAT,
    };

    ~CAIOrator();
    void Update(float dt);
    void Setup(CAISoldier *pParent);
    void Flush(float comparePriority);
    void AddOration(const char *pAudioName, bool bCompleteCue, const ZeroVector3 &point, bool bEyesOn,
            CAITeamHandle, float, bool, bool);
    void AddOration(const char *pAudioName, bool bCompleteCue, TTriggerAnim Gesticulation, CAITeamHandle, float,
            bool, bool, ZeroVector3 *);
    bool Busy(float comparePriority);
    bool HandsignalInQueue();
    void Render(ZeroCamera *pCamera);
    void Die();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();
    static void BuildCueName(CAISoldier *pAISoldier, const char *pszKey, char *pszCue);
    static bool HasNative(CRC line, CRC cue);
    void SetVOState(CAIOrator::TVOState);
    float GetVOStateTime() const;
    CAIOrator::TVOState GetVOState() const;
    void Moved();
    void Attacked();
    bool CanTalk();
    bool IsThroughRadio();

    CSoundController *_pController;
    CAISoldier *_pParent;
    ZeroList<CAIOration> _OratList;
    float _TimeLeft;
    int _Delay;
    CRC _LastCue;
    bool _bLastNative;
    float _CurPriority;
    float _TimeInVOState;
    CAIOrator::TVOState _VOState;
    union {
        struct {
            unsigned int _bSynchronous : 1;
        };
        unsigned int _Flags;
    };
};

}  // namespace fswth
