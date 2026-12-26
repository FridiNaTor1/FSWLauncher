#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"

namespace fswth {

class CAICoverBonusZone {
public:
    CAICoverBonusZone();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();

    ZeroVector3 _Center;
    float _Radius;
    bool _bActive;
};

class CAIRulesHelper {
public:
    enum TState : int {
        STATE_NORMAL, STATE_ENGAGED, STATE_SUPPRESSED, STATE_COUNT,
    };

    void Update(float dt);
    void Setup(CAIActor *pParent);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();
    void BeginFrame();
    void EndFrame();
    void RecordAttack(bool bSuppression, float kFirepower, float dt, bool bSetUnderFire);
    void RecordFireOrder();
    void RecordEngagement(float fFirepower, float dt);
    void RecordBullet();
    void BufferFireAction(const MFireOrder &kFireOrder);
    void FlushFireBuffer();
    void AttackShield(float kAttackerCER, CAIActor *pAttacker, bool bForce);
    void SetBonusZone(const ZeroVector3 &kCenter, float kRadius);
    void CancelBonusZone();
    float CalcDistanceShieldModifier(const ZeroVector3 &vPosition);
    void BalanceShields();
    void AddShield(float kShield, CAIActor *pAttacker, bool bForce);
    float GetShield();
    float SetShield(float);
    CAIRulesHelper &GetRoot(bool bAllowBuddyTeams);
    bool IsSuppressed(bool bConsiderPotShots);
    bool IsEngaged();
    bool IsUnderFire();
    bool IsEngaging();
    bool CanAcceptFireOrders(bool bAllowSuppressed, bool bAllowCorners, ZeroVector3 *pDir, ZeroVector3 *pOrigin);
    bool IsDeathNeeded();
    void ResetDeathNeeded();
    bool IsWoundNeeded();
    void ResetWoundNeeded();
    void ResetShield();
    CAIActor *GetParent();
    float GetAverageShieldChange();
    void SetBreaching(bool);
    bool IsBreaching();
    void SetForceDeath(bool);
    bool NeedPotShot();
    bool IsShieldActive();
    int GetInFireSectorCount();
    void SetShieldBonus(float);

    CAIActor *_pParent;
    CAIRulesHelper::TState _State;
    float _StateTime;
    float _UnderFireTime;
    float _EngageTime;
    float _Shield;
    float _ShieldDelta;
    float _ShieldBonus;
    TCoverage _LastKnownCoverage;
    float _PotShotTime;
    MFireOrder _FireBuffer;
    CAICoverBonusZone _BonusZone;
    int _InTeamSectorCount;
    float _fCurrentShieldDelta;
    float _fAverageShieldDelta;
    float _fShieldDeltaTimePeriod;
    float _fShieldLossCounter;
    float _fShieldWoundMultiplier;
    float _fShieldWoundTimer;
    union {
        struct {
            unsigned int _bUnderFire : 1;
            unsigned int _bEngaging : 1;
            unsigned int _bHaveFireBuffer : 1;
            unsigned int _bShieldActive : 1;
            unsigned int _bDeathNeeded : 1;
            unsigned int _bForceDeath : 1;
            unsigned int _bWoundNeeded : 1;
            unsigned int _bPotShot : 1;
            unsigned int _bBreaching : 1;
        };
        unsigned int _Flags;
    };
};

}  // namespace fswth
