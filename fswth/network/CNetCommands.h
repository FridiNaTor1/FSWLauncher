#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum GRENADE_TYPE : int {
    GRENADE_NONE, GRENADE_SMOKE, GRENADE_FRAG, GRENADE_M203,
};
enum TUISideOffset : int {
    LEFT_SIDE_OFFSET = -1, NO_SIDE_OFFSET, RIGHT_SIDE_OFFSET,
};
enum GRENADE_OFFSET : int {
    GRENADE_OFFSET_NONE, GRENADE_OFFSET_RIGHT, GRENADE_OFFSET_LEFT,
};

struct CTargetBoxInfo {
    CTargetBoxInfo();

    ZeroVector3 _ReferencePoint;
    ZeroVector3 _Center;
    ZeroVector3 _SoldierPos;
    float _CosOfAngle;
};

struct CNudgeInfo {
    CRC _Team;
    int _Role;
};

// The commands travel byte by byte. The original packs them and keeps some members in bit fields; plain
// members give the same layout with every compiler.
struct CNetCommandPing {
    CNetCommandPing();

    const unsigned char _type;
    unsigned int _team;
    int32_t _pingEvent;
    ZeroVector3 _pos;
};

struct CNetCommandSoldierPrecisionFire {
    CNetCommandSoldierPrecisionFire();

    const unsigned char _type;
    ZeroVector3 _Origin;
    ZeroVector3 _Direction;
    unsigned int _soldier;
    uint32_t _precisionType;
    float _CosineOfCurrentArc;
    float _Accuracy;
};

struct CNetCommandTeamRespawn {
    CNetCommandTeamRespawn(const CNetCommandTeamRespawn &) = default;
    CNetCommandTeamRespawn();
    CNetCommandTeamRespawn &operator=(const CNetCommandTeamRespawn &) = default;

    const unsigned char _type;
    CRC _team;
    ZeroVector3 _pos;
    ZeroVector3 _dir;
};

struct CNetCommandFirePointSoldierInfo {
    unsigned int _Soldier;
    ZeroVector3 _Origin;
    ZeroVector3 _Direction;
    float _CosineOfArc;
};

struct CNetCommandFirePoint {
    CNetCommandFirePoint(const CNetCommandFirePoint &) = default;
    CNetCommandFirePoint();
    CNetCommandFirePoint &operator=(const CNetCommandFirePoint &) = default;

    const unsigned char _type;
    int32_t _buddyTeam;
    int32_t _sectorsUsage;
    unsigned int _team;
    unsigned int _PriorityTarget;
    CRC _individualCRC;
    int32_t _fireType;
    bool _bTeamSplit;
    CNetCommandFirePointSoldierInfo _SoldierInfo[5];
};

struct CNetCommandCancel {
    CNetCommandCancel(const CNetCommandCancel &) = default;
    CNetCommandCancel();
    CNetCommandCancel &operator=(const CNetCommandCancel &) = default;

    const unsigned char _type;
    CRC _team;
    int32_t _buddyTeam;
    unsigned int _individual;
};

struct CNetCommandSendReportVisibleCommand {
    CNetCommandSendReportVisibleCommand(const CNetCommandSendReportVisibleCommand &) = default;
    CNetCommandSendReportVisibleCommand();
    CNetCommandSendReportVisibleCommand &operator=(const CNetCommandSendReportVisibleCommand &) = default;

    const unsigned char _type;
    int32_t _index;
    CRC _cRoot;
};

struct CNetCommandSoldierGPSOrderEnd {
    CNetCommandSoldierGPSOrderEnd();

    const unsigned char _type;
    unsigned int _soldierSelected;
};

struct CNetCommandFakeFire {
    CNetCommandFakeFire();

    const unsigned char _type;
    unsigned int _soldier;
    ZeroVector3 _Dir;
};

struct CNetCommandVehicleMove {
    CNetCommandVehicleMove(const CNetCommandVehicleMove &) = default;
    CNetCommandVehicleMove();
    CNetCommandVehicleMove &operator=(const CNetCommandVehicleMove &) = default;

    const unsigned char _type;
    CRC _vehicleCoreCRC;
    ZeroVector3 _destination;
};

struct CNetCommandGrenade {
    CNetCommandGrenade(const CNetCommandGrenade &) = default;
    CNetCommandGrenade();
    CNetCommandGrenade &operator=(const CNetCommandGrenade &) = default;

    const unsigned char _type;
    CNudgeInfo _nudgeInfo;
    float _originX;
    float _originY;
    float _originZ;
    float _directionX;
    float _directionY;
    float _directionZ;
    float _targetX;
    float _targetY;
    float _targetZ;
    GRENADE_OFFSET _offset;
    GRENADE_TYPE _grenadeType;
    bool _hightoss;
};

struct CNetCommandFallBack {
    CNetCommandFallBack(const CNetCommandFallBack &) = default;
    CNetCommandFallBack();
    CNetCommandFallBack &operator=(const CNetCommandFallBack &) = default;

    const unsigned char _type;
    CRC _team;
    float _directionX;
    float _directionY;
    float _directionZ;
};

struct CNetCommandPosseOrder {
    CNetCommandPosseOrder();

    const unsigned char _type;
    unsigned int _soldier;
    bool _bHold;
    bool _bUsePos;
    ZeroVector3 _pos;
};

struct CNetCommandSetManualTrigger {
    CNetCommandSetManualTrigger(const CNetCommandSetManualTrigger &) = default;
    CNetCommandSetManualTrigger();
    CNetCommandSetManualTrigger &operator=(const CNetCommandSetManualTrigger &) = default;

    const unsigned char _type;
    CRC _cTrigger;
    CRC _cCoreName;
    bool _bValue;
};

struct CNetCommandUIDenyVO {
    CNetCommandUIDenyVO();

    const unsigned char _type;
    unsigned int _team;
    uint32_t _voEvent;
};

struct CNetCommandUseObject {
    CNetCommandUseObject(const CNetCommandUseObject &) = default;
    CNetCommandUseObject();
    CNetCommandUseObject &operator=(const CNetCommandUseObject &) = default;

    const unsigned char _type;
    float _targetX;
    float _targetY;
    float _targetZ;
    int32_t _useObjectID;
    CRC _cTargetSoldier;
};

struct CNetCommandSoldierReorient {
    CNetCommandSoldierReorient();

    const unsigned char _type;
    unsigned int _soldierSelected;
    ZeroVector3 _direction;
};

struct MCommandOrder {
    enum TOrderType : int {
        MOVE_ORDER_CMDORD, HOT_MOVE_ORDER_CMDORD, SPECIAL_ORDER_CMDORD, SPECIAL_ACTION_CMDORD,
        GROUP_MOVE_TO_AREA_CMDORD,
    };

    MCommandOrder(const MCommandOrder &__that);
    MCommandOrder();
    ~MCommandOrder() = default;
    MCommandOrder &operator=(const MCommandOrder &) = default;

    MCommandOrder::TOrderType _OrderType;
    CRC _Team;
    BuddyTeam _BuddyTeam;
    ZeroVector3 _BuddyFacing;
    CCore *_pIndividualCore;
    ZeroVector3 _Target;
    CCore *_pDeadOrInjuredCore;
    bool _bUseFormationDir;
    ZeroVector3 _FormationDir;
    bool _bCASEVAC;
    int _UseObjectID;
};

struct CNetCommandVehicleFire {
    CNetCommandVehicleFire(const CNetCommandVehicleFire &) = default;
    CNetCommandVehicleFire();
    CNetCommandVehicleFire &operator=(const CNetCommandVehicleFire &) = default;

    const unsigned char _type;
    CRC _vehicleCoreCRC;
    ZeroVector3 _Origin;
    ZeroVector3 _Direction;
    float _CosineOfArc;
    bool _bCannon;
    bool _bSmoke;
};

struct CNetCommandViewed {
    CNetCommandViewed();

    const unsigned char _type;
    unsigned int _soldier;
};

struct CNetCommandPlayerDisconnected {
    CNetCommandPlayerDisconnected();

    const unsigned char _type;
    uint32_t _iUniqueID[8];
    uint32_t _NumPlayers;
};

struct CNetCommandTakeCover {
    CNetCommandTakeCover(const CNetCommandTakeCover &) = default;
    CNetCommandTakeCover();
    CNetCommandTakeCover &operator=(const CNetCommandTakeCover &) = default;

    const unsigned char _type;
    CRC _team;
    int32_t _buddyTeam;
};

struct CNetCommandTeamReport {
    CNetCommandTeamReport();

    const unsigned char _type;
    unsigned int _team;
};

struct MGrenadeOrder {
    CNudgeInfo _NudgeInfo;
    ZeroVector3 _Origin;
    ZeroVector3 _Direction;
    ZeroVector3 _Target;
    bool _HighToss;
    TUISideOffset _SideOffset;
    GRENADE_TYPE _GrenadeType;
};

struct CNetCommandSoldierGPSOrderBegin {
    CNetCommandSoldierGPSOrderBegin();

    const unsigned char _type;
    unsigned int _soldierSelected;
};

struct CNetCommandTeamReload {
    CNetCommandTeamReload(const CNetCommandTeamReload &) = default;
    CNetCommandTeamReload();
    CNetCommandTeamReload &operator=(const CNetCommandTeamReload &) = default;

    const unsigned char _type;
    CRC _team;
};

struct CNetCommandSpawn {
    CNetCommandSpawn(const CNetCommandSpawn &) = default;
    CNetCommandSpawn();
    CNetCommandSpawn &operator=(const CNetCommandSpawn &) = default;

    const unsigned char _type;
    CRC _spawnEncounterCRC;
    CRC _soldierCoreCRC;
    CRC _spawnNodeCRC;
    int32_t _pathNodeIndex;
};

struct CNetCommandSetGroupAI {
    CNetCommandSetGroupAI(const CNetCommandSetGroupAI &) = default;
    CNetCommandSetGroupAI();
    CNetCommandSetGroupAI &operator=(const CNetCommandSetGroupAI &) = default;

    const unsigned char _type;
    CRC _soldier;
    CRC _soldier2;
    int32_t _controlState;
    int32_t _controlState2;
};

struct CNetCommandVehicleCancel {
    CNetCommandVehicleCancel(const CNetCommandVehicleCancel &) = default;
    CNetCommandVehicleCancel();
    CNetCommandVehicleCancel &operator=(const CNetCommandVehicleCancel &) = default;

    const unsigned char _type;
    CRC _vehicleCoreCRC;
};

struct CNetCommandTeamResurrect {
    CNetCommandTeamResurrect(const CNetCommandTeamResurrect &) = default;
    CNetCommandTeamResurrect();
    CNetCommandTeamResurrect &operator=(const CNetCommandTeamResurrect &) = default;

    const unsigned char _type;
    CRC _team;
};

struct CNetCommandSoldierFireM4203 {
    CNetCommandSoldierFireM4203();

    const unsigned char _type;
    unsigned int _soldierSelected;
    CTargetBoxInfo _hugeBoxStructure;
};

struct CNetCommandSendReportCommand {
    CNetCommandSendReportCommand(const CNetCommandSendReportCommand &) = default;
    CNetCommandSendReportCommand();
    CNetCommandSendReportCommand &operator=(const CNetCommandSendReportCommand &) = default;

    const unsigned char _type;
    int32_t _index;
    CRC _cTargetSoldier;
};

struct CNetCommandSendCinematic {
    CNetCommandSendCinematic();

    const unsigned char _type;
    int _uniqueID;
};

struct CNetCommandInteract {
    CNetCommandInteract();

    const unsigned char _type;
    unsigned int _soldier;
};

struct CNetCommandTeamReorient {
    CNetCommandTeamReorient(const CNetCommandTeamReorient &) = default;
    CNetCommandTeamReorient();
    CNetCommandTeamReorient &operator=(const CNetCommandTeamReorient &) = default;

    const unsigned char _type;
    CRC _team;
    float _directionX;
    float _directionY;
    float _directionZ;
};

struct CNetCommandMPSetup {
    CNetCommandMPSetup();

    const unsigned char _type;
    int32_t _MPCommand;
};

struct CNetCommandTeamSplitRegroup {
    CNetCommandTeamSplitRegroup(const CNetCommandTeamSplitRegroup &) = default;
    CNetCommandTeamSplitRegroup();
    CNetCommandTeamSplitRegroup &operator=(const CNetCommandTeamSplitRegroup &) = default;

    const unsigned char _type;
    CRC _team;
    bool _bSplit;
};

struct CNetCommandSelected {
    CNetCommandSelected();

    const unsigned char _type;
    unsigned int _soldier;
};

class CNetCommands {
public:
    static CNetCommands &Get();
    static uint32_t GetSize(const unsigned char NetCommand);
    void SendMoveFast(CRC, int, int, const ZeroVector3 &, CAISoldier *, const ZeroVector3 &, bool,
            const ZeroVector3 &, bool, CAISoldier *, uint32_t);
    void SendFirePoint(const MFireOrder &Order);
    void SendFireSuppress(CRC, const CTargetBoxInfo &, bool);
    void SendTakeCover(CRC, int);
    void SendCancel(CRC, int, CAISoldier *);
    void SendPing(const CAITeam *pTeam, int PingEvent, ZeroVector3);
    void SendGrenade(const CNudgeInfo &nudgeInfo, const ZeroVector3 &origin, bool bHighToss,
            const ZeroVector3 &direction, const ZeroVector3 &target, TUISideOffset sideOffset,
            GRENADE_TYPE grenadeType);
    void SendTeamReorient(CRC, const ZeroVector3 &);
    void SendFallBack(CRC, const ZeroVector3 &);
    void SendInteract(const CAISoldier *const pSoldier);
    void SendViewed(const CAISoldier *const pSoldier);
    void SendPlayerView(const CNetCommandPlayerView &view);
    void SendSelected(const CAISoldier *const pSoldier);
    void SendTeamReport(const CAITeam *const pTeam);
    void SendUIDenyVO(const CAITeam *const pTeam, uint32_t voEvent);
    void SendSoldierReorient(const CAISoldier *const pSoldier, const ZeroVector3 &direction);
    void SendSoldierFireSuppressEnd(const CAISoldier *const );
    void SendSoldierFireM4203(const CAISoldier *const pGrenadier, const CTargetBoxInfo &frustum);
    void SendSoldierGPSOrderBegin(const CAISoldier *const pSoldier);
    void SendSoldierGPSOrderEnd(const CAISoldier *const pSoldier);
    void SendTeamResurrect(CRC);
    void SendSetManualTrigger(CRC, bool, CRC);
    void SendReportCommand(int index, CRC);
    void SendReportVisibleCommand(int index, CRC);
    void SendCinematic(int uniqueID);
    void SendTeamRespawn(CRC, const ZeroVector3 &, const ZeroVector3 &);
    void SendTeamSplitRegroup(CRC, bool);
    void SendTeamReload(CRC);
    void SendSoldierPrecisionFire(uint32_t Type, const CAISoldier *const pSoldier, const ZeroVector3 &Origin,
            const ZeroVector3 &Direction, float CosineOfCurrentArc, float Accuracy);
    void SendMPSetup(int32_t iCommand);
    void SendSetGroupAI(const CCore *const pSoldier, int iControlType, const CCore *const pSoldier2,
            int iControlType2);
    void SendSpawn(CRC, CRC, CRC, int);
    void SendVehicleMove(CRC, const ZeroVector3 &);
    void SendVehicleFire(CRC, const ZeroVector3 &, const ZeroVector3 &, float, EVehicleWeapons);
    void SendVehicleCancel(CRC);
    void SendPosseOrder(const CCore *pCore, bool bHold, ZeroVector3 *pPos);
    void SendFakeFire(const CCore *pCore, ZeroVector3 *pDir);
    void SendPlayerDisconnected(const uint32_t *pUniqueID, const uint32_t NumPlayers);
    void SendUseObject(CCore *pTargetCore, const ZeroVector3 &vPosition, int32_t iObjectID);
    void ProcessCommands(CNetCommandSet &set);
    CNetCommands(const CNetCommands &) = default;
    CNetCommands();
    unsigned int GetNetIDFromSoldier(const CAISoldier *const pSoldier) const;
    CAISoldier *GetSoldierFromNetID(const unsigned int &netID) const;
    unsigned int GetNetIDFromTeam(const CAITeam *const pTeam) const;
    CAITeam *GetTeamFromNetID(const unsigned int &netID) const;
    void ProcessMoveFast(const CNetCommandMoveFast &moveFast);
    void ProcessFirePoint(const CNetCommandFirePoint &firePoint);
    void ProcessFireSuppress(const CNetCommandFireSuppress &fireSuppress);
    void ProcessTakeCover(const CNetCommandTakeCover &takeCover);
    void ProcessCancel(const CNetCommandCancel &cancel);
    void ProcessPing(const CNetCommandPing &command);
    void ProcessGrenade(const CNetCommandGrenade &grenade);
    void ProcessTeamReorient(const CNetCommandTeamReorient &reorient);
    void ProcessFallBack(const CNetCommandFallBack &fallBack);
    void ProcessInteract(const CNetCommandInteract &interact);
    void ProcessViewed(const CNetCommandViewed &viewed);
    void ProcessSelected(const CNetCommandSelected &selected);
    void ProcessTeamReport(const CNetCommandTeamReport &teamReport);
    void ProcessUIDenyVO(const CNetCommandUIDenyVO &denyVO);
    void ProcessSoldierReorient(const CNetCommandSoldierReorient &soldierReorient);
    void ProcessSoldierFireM4203(const CNetCommandSoldierFireM4203 &soldierFireM4203);
    void ProcessSoldierGPSOrderBegin(const CNetCommandSoldierGPSOrderBegin &soldierGPSOrderBegin);
    void ProcessSoldierGPSOrderEnd(const CNetCommandSoldierGPSOrderEnd &soldierGPSOrderEnd);
    void ProcessTeamResurrect(const CNetCommandTeamResurrect &teamResurrect);
    void ProcessSetManualTrigger(const CNetCommandSetManualTrigger &setManualTrigger);
    void ProcessSendReportCommand(const CNetCommandSendReportCommand &reportCommand);
    void ProcessSendReportVisibleCommand(const CNetCommandSendReportVisibleCommand &reportVisibleCommand);
    void ProcessSendCinematic(const CNetCommandSendCinematic &sendCinematic);
    void ProcessTeamRespawn(const CNetCommandTeamRespawn &teamRespawn);
    void ProcessTeamSplitRegroup(const CNetCommandTeamSplitRegroup &teamSplit);
    void ProcessTeamReload(const CNetCommandTeamReload &teamReload);
    void ProcessSoldierPrecisionFire(const CNetCommandSoldierPrecisionFire &soldierPrecisionFire);
    void ProcessSetGroupAI(const CNetCommandSetGroupAI &setGroupAI);
    void ProcessMPSetup(const CNetCommandMPSetup &mpCommand);
    void ProcessSpawn(const CNetCommandSpawn &spawn);
    void ProcessVehicleMove(const CNetCommandVehicleMove &move);
    void ProcessVehicleFire(const CNetCommandVehicleFire &fire);
    void ProcessVehicleCancel(const CNetCommandVehicleCancel &cancel);
    void ProcessPosseOrder(const CNetCommandPosseOrder &posseOrder);
    void ProcessFakeFire(const CNetCommandFakeFire &fakeFire);
    void ProcessPlayerDisconnected(const CNetCommandPlayerDisconnected &disconnect);
    void ProcessUseObject(const CNetCommandUseObject &useObject);
    CNetCommands &operator=(const CNetCommands &) = default;
};

struct CNetCommandMoveFast {
    CNetCommandMoveFast(const CNetCommandMoveFast &) = default;
    CNetCommandMoveFast();
    CNetCommandMoveFast &operator=(const CNetCommandMoveFast &) = default;

    const unsigned char _type;
    ZeroVector3 _buddyFacing;
    ZeroVector3 _formationDir;
    float _targetX;
    float _targetY;
    float _targetZ;
    CRC _team;
    int32_t _moveOrderType;
    int32_t _buddyTeam;
    int32_t _useObjectID;
    bool _useFormationDir;
    bool _bCASEVAC;
    unsigned int _individual;
    unsigned int _bodyToSecure;
};

struct CNetCommandFireSuppress {
    CNetCommandFireSuppress(const CNetCommandFireSuppress &) = default;
    CNetCommandFireSuppress();
    CNetCommandFireSuppress &operator=(const CNetCommandFireSuppress &) = default;

    const unsigned char _type;
    CRC _team;
    CTargetBoxInfo _hugeBoxStructure;
    bool _bHourglass;
};

}  // namespace fswth
