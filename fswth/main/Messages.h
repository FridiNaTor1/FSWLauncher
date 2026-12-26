#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum BuddyTeam : int {
    BUDDY_TEAM_NONE = -1, BUDDY_TEAM_0, BUDDY_TEAM_1,
};

struct MCinematicComplete {
    CRC _Name;
};

struct MGetEntity {
    MGetEntity();

    CEntityScript *pObject;
};

struct MAIMoveActionDone {
    CAITeamHandle _hAITeam;
    ZeroVector3 Target;
    int FormationType;
    ZeroVector3 FinalDir;
};

struct MFireOrderSoldierInfo {
    CCore *_pCore;
    ZeroVector3 _Origin;
    ZeroVector3 _Direction;
    float _CosineOfArc;
};

struct MFireOrder {
    enum TFireType : int {
        POINT_FIRE_MFTYP, SUPPRESS_FIRE_MFTYP, NO_FIRE_MFTYP,
    };
    enum SectorsUsage : int {
        SECTORS_USAGE_DOWNRANGE, SECTORS_USAGE_DOWNRANGE_TWO, SECTORS_USAGE_DOWNRANGE_ONE,
        SECTORS_USAGE_FIRE_SECTOR_ALL, SECTORS_USAGE_FIRE_SECTOR_TWO, SECTORS_USAGE_FIRE_SECTOR_ONE,
        SECTORS_USAGE_PICK_UP, SECTORS_USAGE_ALL,
    };

    MFireOrder::TFireType _Type;
    MFireOrder::SectorsUsage _SectorsUsage;
    CAITeamHandle _TeamHandle;
    CCore *_pCore;
    CCore *_pIndividualCore;
    MFireOrderSoldierInfo _SoldierInfo[5];
    BuddyTeam _BuddyTeam;
    bool _bTeamSplit;
};

struct MBulletDetected {
    ZeroVector3 _pos;
    CAIActor *_pShooter;
    CAIActor *_pShotAt;
    TBulletType _bulletType;
    float _vfrWeight;
};

struct MPickedUpMessage {
    CCore *_pCore;
};

struct MActionSetupFailed {
    CRC _Team;
    BuddyTeam _BuddyTeam;
    bool _bNoGoZone;
    CRC _crcCinematic;
    bool _bCommonCinematic;
    int _CID;
};

struct MGetScript {
    MGetScript();

    CScript *pObject;
};

struct MCinematic {
    int _uniqueID;
};

struct MFakeFire {
    CCore *_pCore;
    ZeroVector3 _Dir;
};

struct MTeamVOOrder {
    CAITeamHandle _TeamHandle;
    unsigned int _VOMacroEventType;
};

struct MTakeCoverOrder {
    CRC _Team;
    BuddyTeam _BuddyTeam;
};

struct MTeamResurrect {
    CRC _team;
};

struct MAIGrenadeThrown {
    CCore *_pCore;
    ZeroVector3 InitialV;
    CProjectile::TYPE grenadeType;
};

struct MCancelOrder {
    CRC _Team;
    BuddyTeam _BuddyTeam;
    CCore *_pIndividualCore;
};

struct MSoldierSelected {
    CCore *_pCore;
};

struct MSoldierGPSOrder {
    CCore *_pCore;
    bool _bBegin;
};

struct MCharacterBulletHit {
    CCore *_pShooterCore;
    TDamageState _DmgState;
    TBodyPart _BodyPart;
    DAMAGE_SCORE_TYPE _CauseOfDeath;
};

struct MSoldierPrecisionFire {
    enum Type : int {
        ENTER, REORIENT, FIRE, CANCEL,
    };

    CCore *_pCore;
    MSoldierPrecisionFire::Type _Type;
    ZeroVector3 _Origin;
    ZeroVector3 _Direction;
    float _CosineOfCurrentArc;
    float _Accuracy;
};

struct MTeamRespawn {
    CRC _team;
    ZeroVector3 _pos;
    ZeroVector3 _dir;
};

struct MActionsKilled {
    CAIActor *_pAIActor;
};

struct MAISoldierDied {
    CCore *_pSoldier;
    unsigned short Side;
};

struct MPosseOrder {
    bool _bHold;
    CCore *_pRecruiter;
    bool _bUsePos;
    ZeroVector3 _pos;
};

struct MSoldierViewed {
    CCore *_pCore;
};

struct MTurnInPlaceOrder {
    CRC _Team;
    ZeroVector3 _NewDir;
};

struct MTeamReportOrder {
    CAITeam *_pAITeam;
};

struct MFallbackOrder {
    CRC _Team;
    ZeroVector3 _FallbackDir;
};

struct MAISoldierInjured {
    CCore *_pCore;
    int Side;
};

struct MSoldierFireOrder {
    enum TOrderType : int {
        SOLDIER_REORIENT, SOLDIER_FIRE_M4203,
    };

    MSoldierFireOrder();
    ~MSoldierFireOrder() = default;

    CCore *_pCore;
    MSoldierFireOrder::TOrderType _OrderType;
    ZeroVector3 _ReorientFacing;
    CTargetBoxInfo _FireTargetBox;
};

struct MFireIndirect {
    ZeroVector3 _TargetPos;
    CRC _Team;
};

struct MTeamSplitRegroup {
    CRC _team;
    bool _bSplit;
};

struct MSetManualTrigger {
    CRC _cTrigger;
    CRC _cCoreName;
    bool _bValue;
};

struct MTeamReload {
    CRC _team;
};

struct MInteractOrder {
    CCore *_pCore;
};

struct MAILowAmmo {
    CCore *_pCore;
};

struct MFiredUpon {
    CAIActor *pActor;
};

struct MAISoldierRevived {
    CCore *_pCore;
    unsigned short Side;
};

struct MAICASEVAC {
    CAITeamHandle _hAITeam;
    CCore *_pDeadOrInjured;
};

struct MAIFireSectorSet {
    CAITeamHandle _hAITeam;
    CTargetBoxInfo Frustum;
};

struct MAINoAmmo {
    CCore *_pCore;
};

}  // namespace fswth
