#include "fswth/network/CNetCommands.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAIVehiclePathAction.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/network/CNetCommandSet.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetObject.h"
#include "fswth/network/CNetTimeStamp.h"
#include "fswth/network/player_view.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

template <typename T>
static void Send(const T &command) {
    CNetCommandSet set;
    set.AddCommand(reinterpret_cast<const unsigned char *>(&command), sizeof(command));
    set.SetCmdTime(CNetTimeStamp::GetTickCount());
    CNetManager::Get().Send(set);  // the player's whose turn it is
}

// The scripts' AI triggers know of an order before the AI has it. The original notes it where it is given, also with other
// consoles in the game: only there the script went on. With several players each machine notes it with the turn it comes in.
template <typename T>
static void AddLookAhead(T &command, bool bArrived = false) {
    if (CCreateAITrigger::s_bLookAhead && bArrived == player_view::Several() && (bArrived || player_view::Note(&command, sizeof(command))))
        CCreateAITrigger::AddLookAhead(&command, sizeof(command));
}

template <typename T>
static CNetCommandSet &operator>>(CNetCommandSet &set, T &command) {
    set.GetNextCommand(reinterpret_cast<unsigned char *>(&command), sizeof(command));
    return set;
}

// An order: from the command interface to the AI
template <typename M>
static void DispatchOrder(M &Msg) {
    DispatchMsg(Msg, CAIManager::Get().GetID(), CHUDCmd::Get().GetID());
}

template <typename M>
static void DispatchToHUD(M &Msg) {
    DispatchMsg(Msg, CHUDCmd::Get().GetID(), CHUDCmd::Get().GetID());
}

template <typename M>
static void DispatchToScript(M &Msg) {
    DispatchMsg(Msg, CScriptManager::Get().GetID(), CScriptManager::Get().GetID());
}

static CAISoldier *SoldierOf(const CCore *pCore) {
    return pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static ZeroVector3 Vector(float x, float y, float z) {
    return ZeroVector3(x, y, z);
}

template <typename T>
static T Next(CNetCommandSet &set) {
    T command;
    set >> command;
    return command;
}

template <typename T>
static T NextOrder(CNetCommandSet &set) {
    T command = Next<T>(set);
    AddLookAhead(command, true);
    return command;
}

CNetCommands &CNetCommands::Get() {
    static CNetCommands singleton;
    return singleton;
}

void CNetCommands::SendMoveFast(CRC teamCRC, int moveOrderType, int buddyTeam, const ZeroVector3 &buddyFacing,
        CAISoldier *pIndividual, const ZeroVector3 &target, bool useFormationDir, const ZeroVector3 &formationDir,
        bool bCASEVAC, CAISoldier *pBodyToSecure, uint32_t useObjectID) {
    CNetCommandMoveFast command;
    command._team = teamCRC;
    command._moveOrderType = moveOrderType;
    command._buddyTeam = buddyTeam;
    command._buddyFacing = buddyFacing;
    if (pIndividual)
        command._individual = GetNetIDFromSoldier(pIndividual);
    command._targetX = target.x;
    command._targetY = target.y;
    command._targetZ = target.z;
    command._useFormationDir = useFormationDir;
    command._formationDir = formationDir;
    command._bCASEVAC = bCASEVAC;
    if (pBodyToSecure)
        command._bodyToSecure = GetNetIDFromSoldier(pBodyToSecure);
    command._useObjectID = useObjectID;
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendFirePoint(const MFireOrder &Order) {
    CNetCommandFirePoint command;
    command._team = GetNetIDFromTeam(Order._TeamHandle.GetAITeam());
    command._buddyTeam = Order._BuddyTeam;
    command._sectorsUsage = Order._SectorsUsage;
    command._individualCRC = Order._pIndividualCore ? Order._pIndividualCore->_cCoreName : CRC();
    command._bTeamSplit = Order._bTeamSplit;
    command._PriorityTarget = 0;
    if (Order._pCore && Order._pCore->_pActor)
        command._PriorityTarget = Order._pCore->_pActor->GetID()._ID;
    command._fireType = Order._Type;
    for (int i = 0; i < 5; i++) {
        const MFireOrderSoldierInfo &from = Order._SoldierInfo[i];
        CNetCommandFirePointSoldierInfo &to = command._SoldierInfo[i];
        to._Soldier = 0;
        if (from._pCore && SoldierOf(from._pCore))
            to._Soldier = GetNetIDFromSoldier(SoldierOf(from._pCore));
        to._Origin = from._Origin;
        to._Direction = from._Direction;
        to._CosineOfArc = from._CosineOfArc;
    }
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendFireSuppress(CRC teamCRC, const CTargetBoxInfo &frustum, bool bHourglass) {
    CNetCommandFireSuppress command;
    command._team = teamCRC;
    command._hugeBoxStructure = frustum;
    command._bHourglass = bHourglass;
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendTakeCover(CRC teamCRC, int buddyTeam) {
    CNetCommandTakeCover command;
    command._team = teamCRC;
    command._buddyTeam = buddyTeam;
    Send(command);
}

void CNetCommands::SendCancel(CRC teamCRC, int buddyTeam, CAISoldier *pIndividual) {
    CNetCommandCancel command;
    command._team = teamCRC;
    command._buddyTeam = buddyTeam;
    if (pIndividual)
        command._individual = GetNetIDFromSoldier(pIndividual);
    Send(command);
}

void CNetCommands::SendPing(const CAITeam *pTeam, int PingEvent, ZeroVector3 Pos) {
    CNetCommandPing command;
    command._team = GetNetIDFromTeam(pTeam);
    command._pingEvent = PingEvent;
    command._pos = Pos;
    Send(command);
}

void CNetCommands::SendGrenade(const CNudgeInfo &nudgeInfo, const ZeroVector3 &origin, bool bHighToss,
        const ZeroVector3 &direction, const ZeroVector3 &target, TUISideOffset sideOffset, GRENADE_TYPE grenadeType) {
    CNetCommandGrenade command;
    command._nudgeInfo = nudgeInfo;
    command._originX = origin.x;
    command._originY = origin.y;
    command._originZ = origin.z;
    command._directionX = direction.x;
    command._directionY = direction.y;
    command._directionZ = direction.z;
    command._targetX = target.x;
    command._targetY = target.y;
    command._targetZ = target.z;
    command._hightoss = bHighToss;
    command._offset = sideOffset == LEFT_SIDE_OFFSET ? GRENADE_OFFSET_LEFT
            : sideOffset == RIGHT_SIDE_OFFSET        ? GRENADE_OFFSET_RIGHT
                                                     : GRENADE_OFFSET_NONE;
    command._grenadeType = grenadeType;
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendTeamReorient(CRC teamCRC, const ZeroVector3 &direction) {
    CNetCommandTeamReorient command;
    command._team = teamCRC;
    command._directionX = direction.x;
    command._directionY = direction.y;
    command._directionZ = direction.z;
    Send(command);
}

void CNetCommands::SendFallBack(CRC teamCRC, const ZeroVector3 &direction) {
    CNetCommandFallBack command;
    command._team = teamCRC;
    command._directionX = direction.x;
    command._directionY = direction.y;
    command._directionZ = direction.z;
    Send(command);
}

void CNetCommands::SendInteract(const CAISoldier *const pSoldier) {
    CNetCommandInteract command;
    command._soldier = GetNetIDFromSoldier(pSoldier);
    Send(command);
}

void CNetCommands::SendViewed(const CAISoldier *const pSoldier) {
    CNetCommandViewed command;
    command._soldier = GetNetIDFromSoldier(pSoldier);
    Send(command);
}

void CNetCommands::SendPlayerView(const CNetCommandPlayerView &view) {
    Send(view);
}

void CNetCommands::SendSelected(const CAISoldier *const pSoldier) {
    CNetCommandSelected command;
    command._soldier = GetNetIDFromSoldier(pSoldier);
    Send(command);
}

void CNetCommands::SendTeamReport(const CAITeam *const pTeam) {
    CNetCommandTeamReport command;
    command._team = GetNetIDFromTeam(pTeam);
    Send(command);
}

void CNetCommands::SendUIDenyVO(const CAITeam *const pTeam, uint32_t voEvent) {
    CNetCommandUIDenyVO command;
    command._team = GetNetIDFromTeam(pTeam);
    command._voEvent = voEvent;
    Send(command);
}

void CNetCommands::SendSoldierReorient(const CAISoldier *const pSoldier, const ZeroVector3 &direction) {
    CNetCommandSoldierReorient command;
    command._soldierSelected = GetNetIDFromSoldier(pSoldier);
    command._direction = direction;
    Send(command);
}

void CNetCommands::SendSoldierFireM4203(const CAISoldier *const pGrenadier, const CTargetBoxInfo &frustum) {
    CNetCommandSoldierFireM4203 command;
    command._soldierSelected = GetNetIDFromSoldier(pGrenadier);
    command._hugeBoxStructure = frustum;
    Send(command);
}

void CNetCommands::SendSoldierGPSOrderBegin(const CAISoldier *const pSoldier) {
    CNetCommandSoldierGPSOrderBegin command;
    command._soldierSelected = GetNetIDFromSoldier(pSoldier);
    Send(command);
}

void CNetCommands::SendSoldierGPSOrderEnd(const CAISoldier *const pSoldier) {
    CNetCommandSoldierGPSOrderEnd command;
    command._soldierSelected = GetNetIDFromSoldier(pSoldier);
    Send(command);
}

void CNetCommands::SendTeamResurrect(CRC teamCRC) {
    CNetCommandTeamResurrect command;
    command._team = teamCRC;
    Send(command);
}

void CNetCommands::SendTeamRespawn(CRC teamCRC, const ZeroVector3 &pos, const ZeroVector3 &dir) {
    CNetCommandTeamRespawn command;
    command._team = teamCRC;
    command._pos = pos;
    command._dir = dir;
    Send(command);
}

void CNetCommands::SendTeamSplitRegroup(CRC teamCRC, bool bSplit) {
    CNetCommandTeamSplitRegroup command;
    command._team = teamCRC;
    command._bSplit = bSplit;
    Send(command);
}

void CNetCommands::SendTeamReload(CRC teamCRC) {
    CNetCommandTeamReload command;
    command._team = teamCRC;
    Send(command);
}

void CNetCommands::SendSetManualTrigger(CRC cTrigger, bool bValue, CRC cCoreName) {
    CNetCommandSetManualTrigger command;
    command._cTrigger = cTrigger;
    command._cCoreName = cCoreName;
    command._bValue = bValue;
    Send(command);
}

void CNetCommands::SendReportCommand(int index, CRC cTargetSoldier) {
    CNetCommandSendReportCommand command;
    command._index = index;
    command._cTargetSoldier = cTargetSoldier;
    Send(command);
}

void CNetCommands::SendReportVisibleCommand(int index, CRC cRoot) {
    CNetCommandSendReportVisibleCommand command;
    command._index = index;
    command._cRoot = cRoot;
    Send(command);
}

void CNetCommands::SendCinematic(int uniqueID) {
    CNetCommandSendCinematic command;
    command._uniqueID = uniqueID;
    Send(command);
}

void CNetCommands::SendSoldierPrecisionFire(uint32_t Type, const CAISoldier *const pSoldier, const ZeroVector3 &Origin,
        const ZeroVector3 &Direction, float CosineOfCurrentArc, float Accuracy) {
    CNetCommandSoldierPrecisionFire command;
    command._soldier = GetNetIDFromSoldier(pSoldier);
    command._precisionType = Type;
    command._Origin = Origin;
    command._Direction = Direction;
    command._CosineOfCurrentArc = CosineOfCurrentArc;
    command._Accuracy = Accuracy;
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendMPSetup(int32_t iCommand) {
    CNetCommandMPSetup command;
    command._MPCommand = iCommand;
    Send(command);
}

void CNetCommands::SendSetGroupAI(const CCore *const pSoldier, int iControlType, const CCore *const pSoldier2,
        int iControlType2) {
    CNetCommandSetGroupAI command;
    if (pSoldier)
        command._soldier = pSoldier->_cCoreName;
    command._controlState = iControlType;
    if (pSoldier2)
        command._soldier2 = pSoldier2->_cCoreName;
    command._controlState2 = iControlType2;
    Send(command);
}

void CNetCommands::SendPlayerDisconnected(const uint32_t *pUniqueID, const uint32_t NumPlayers) {
    CNetCommandPlayerDisconnected command;
    for (uint32_t i = 0; i < NumPlayers && i < 8; i++)
        command._iUniqueID[i] = pUniqueID[i];
    command._NumPlayers = NumPlayers;
    Send(command);
}

void CNetCommands::SendUseObject(CCore *pTargetCore, const ZeroVector3 &vPosition, int32_t iObjectID) {
    CNetCommandUseObject command;
    if (pTargetCore)
        command._cTargetSoldier = pTargetCore->_cCoreName;
    command._targetX = vPosition.x;
    command._targetY = vPosition.y;
    command._targetZ = vPosition.z;
    command._useObjectID = iObjectID;
    Send(command);
}

void CNetCommands::SendSpawn(CRC spawnEncounterCRC, CRC soldierCoreCRC, CRC spawnNodeCRC, int pathNodeIndex) {
    CNetCommandSpawn command;
    command._spawnEncounterCRC = spawnEncounterCRC;
    command._soldierCoreCRC = soldierCoreCRC;
    command._spawnNodeCRC = spawnNodeCRC;
    command._pathNodeIndex = pathNodeIndex;
    Send(command);
}

void CNetCommands::SendVehicleMove(CRC VehicleCoreCRC, const ZeroVector3 &Destination) {
    CNetCommandVehicleMove command;
    command._vehicleCoreCRC = VehicleCoreCRC;
    command._destination = Destination;
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendVehicleFire(CRC VehicleCoreCRC, const ZeroVector3 &Origin, const ZeroVector3 &Direction,
        float CosineOfArc, EVehicleWeapons WEAPON_TYPE) {
    CNetCommandVehicleFire command;
    command._vehicleCoreCRC = VehicleCoreCRC;
    command._Origin = Origin;
    command._Direction = Direction;
    command._CosineOfArc = CosineOfArc;
    command._bCannon = WEAPON_TYPE == WEAPON_CANNON;
    command._bSmoke = WEAPON_TYPE == WEAPON_SMOKE;
    Send(command);
    AddLookAhead(command);
}

void CNetCommands::SendVehicleCancel(CRC VehicleCoreCRC) {
    CNetCommandVehicleCancel command;
    command._vehicleCoreCRC = VehicleCoreCRC;
    Send(command);
}

void CNetCommands::SendPosseOrder(const CCore *pCore, bool bHold, ZeroVector3 *pPos) {
    CNetCommandPosseOrder command;
    command._soldier = GetNetIDFromSoldier(SoldierOf(pCore));
    command._bHold = bHold;
    command._bUsePos = pPos != nullptr;
    if (pPos)
        command._pos = *pPos;
    Send(command);
}

void CNetCommands::SendFakeFire(const CCore *pCore, ZeroVector3 *pDir) {
    CNetCommandFakeFire command;
    command._soldier = GetNetIDFromSoldier(SoldierOf(pCore));
    command._Dir = *pDir;
    Send(command);
}

uint32_t CNetCommands::GetSize(const unsigned char NetCommand) {
    switch (NetCommand) {
    case 0x00: return sizeof(CNetCommandHeartbeat);
    case 0x01: return sizeof(CNetCommandMoveFast);
    case 0x02: return sizeof(CNetCommandFirePoint);
    case 0x03: return sizeof(CNetCommandFireSuppress);
    case 0x05: return sizeof(CNetCommandTakeCover);
    case 0x06: return sizeof(CNetCommandCancel);
    case 0x07: return sizeof(CNetCommandPing);
    case 0x08: return sizeof(CNetCommandGrenade);
    case 0x09: return sizeof(CNetCommandTeamReorient);
    case 0x0a: return sizeof(CNetCommandFallBack);
    case 0x0b: return sizeof(CNetCommandInteract);
    case 0x0c: return sizeof(CNetCommandViewed);
    case 0x0d: return sizeof(CNetCommandSelected);
    case 0x0e: return sizeof(CNetCommandTeamReport);
    case 0x0f: return sizeof(CNetCommandUIDenyVO);
    case 0x10: return sizeof(CNetCommandSoldierReorient);
    case 0x13: return sizeof(CNetCommandSoldierFireM4203);
    case 0x14: return sizeof(CNetCommandSoldierGPSOrderBegin);
    case 0x15: return sizeof(CNetCommandSoldierGPSOrderEnd);
    case 0x16: return sizeof(CNetCommandTeamResurrect);
    case 0x17: return sizeof(CNetCommandTeamRespawn);
    case 0x18: return sizeof(CNetCommandTeamSplitRegroup);
    case 0x19: return sizeof(CNetCommandTeamReload);  // the original's table leaves this one out
    case 0x1a: return sizeof(CNetCommandSetManualTrigger);
    case 0x1b: return sizeof(CNetCommandSendReportCommand);
    case 0x1c: return sizeof(CNetCommandSendReportVisibleCommand);
    case 0x1d: return sizeof(CNetCommandSendCinematic);
    case 0x1e: return sizeof(CNetCommandSoldierPrecisionFire);
    case 0x1f: return sizeof(CNetCommandMPSetup);
    case 0x20: return sizeof(CNetCommandSetGroupAI);
    case 0x21: return sizeof(CNetCommandSpawn);
    case 0x22: return sizeof(CNetCommandVehicleMove);
    case 0x23: return sizeof(CNetCommandVehicleFire);
    case 0x24: return sizeof(CNetCommandVehicleCancel);
    case 0x25: return sizeof(CNetCommandPosseOrder);
    case 0x26: return sizeof(CNetCommandFakeFire);
    case 0x27: return sizeof(CNetCommandPlayerDisconnected);
    case 0x28: return sizeof(CNetCommandUseObject);
    case 0x29: return sizeof(CNetCommandPlayerView);  // not in the original
    default: return 0;
    }
}

void CNetCommands::ProcessCommands(CNetCommandSet &set) {
    for (int count = set.GetNumCommands(); count; count--) {
        switch (set.GetNextCommandType()) {
        case 0x01: ProcessMoveFast(NextOrder<CNetCommandMoveFast>(set)); break;
        case 0x02: ProcessFirePoint(NextOrder<CNetCommandFirePoint>(set)); break;
        case 0x03: ProcessFireSuppress(NextOrder<CNetCommandFireSuppress>(set)); break;
        case 0x05: ProcessTakeCover(Next<CNetCommandTakeCover>(set)); break;
        case 0x06: ProcessCancel(Next<CNetCommandCancel>(set)); break;
        case 0x07: ProcessPing(Next<CNetCommandPing>(set)); break;
        case 0x08: ProcessGrenade(NextOrder<CNetCommandGrenade>(set)); break;
        case 0x09: ProcessTeamReorient(Next<CNetCommandTeamReorient>(set)); break;
        case 0x0a: ProcessFallBack(Next<CNetCommandFallBack>(set)); break;
        case 0x0b: ProcessInteract(Next<CNetCommandInteract>(set)); break;
        case 0x0c: ProcessViewed(Next<CNetCommandViewed>(set)); break;
        case 0x0d: ProcessSelected(Next<CNetCommandSelected>(set)); break;
        case 0x0e: ProcessTeamReport(Next<CNetCommandTeamReport>(set)); break;
        case 0x0f: ProcessUIDenyVO(Next<CNetCommandUIDenyVO>(set)); break;
        case 0x10: ProcessSoldierReorient(Next<CNetCommandSoldierReorient>(set)); break;
        case 0x13: ProcessSoldierFireM4203(Next<CNetCommandSoldierFireM4203>(set)); break;
        case 0x14: ProcessSoldierGPSOrderBegin(Next<CNetCommandSoldierGPSOrderBegin>(set)); break;
        case 0x15: ProcessSoldierGPSOrderEnd(Next<CNetCommandSoldierGPSOrderEnd>(set)); break;
        case 0x16: ProcessTeamResurrect(Next<CNetCommandTeamResurrect>(set)); break;
        case 0x17: ProcessTeamRespawn(Next<CNetCommandTeamRespawn>(set)); break;
        case 0x18: ProcessTeamSplitRegroup(Next<CNetCommandTeamSplitRegroup>(set)); break;
        case 0x19: ProcessTeamReload(Next<CNetCommandTeamReload>(set)); break;
        case 0x1a: ProcessSetManualTrigger(Next<CNetCommandSetManualTrigger>(set)); break;
        case 0x1b: ProcessSendReportCommand(Next<CNetCommandSendReportCommand>(set)); break;
        case 0x1c: ProcessSendReportVisibleCommand(Next<CNetCommandSendReportVisibleCommand>(set)); break;
        case 0x1d: ProcessSendCinematic(Next<CNetCommandSendCinematic>(set)); break;
        case 0x1e: ProcessSoldierPrecisionFire(NextOrder<CNetCommandSoldierPrecisionFire>(set)); break;
        case 0x1f: ProcessMPSetup(Next<CNetCommandMPSetup>(set)); break;
        case 0x20: ProcessSetGroupAI(Next<CNetCommandSetGroupAI>(set)); break;
        case 0x21: ProcessSpawn(Next<CNetCommandSpawn>(set)); break;
        case 0x22: ProcessVehicleMove(NextOrder<CNetCommandVehicleMove>(set)); break;
        case 0x23: ProcessVehicleFire(NextOrder<CNetCommandVehicleFire>(set)); break;
        case 0x24: ProcessVehicleCancel(Next<CNetCommandVehicleCancel>(set)); break;
        case 0x25: ProcessPosseOrder(Next<CNetCommandPosseOrder>(set)); break;
        case 0x26: ProcessFakeFire(Next<CNetCommandFakeFire>(set)); break;
        case 0x27: ProcessPlayerDisconnected(Next<CNetCommandPlayerDisconnected>(set)); break;
        case 0x28: ProcessUseObject(Next<CNetCommandUseObject>(set)); break;
        case 0x29: player_view::Process(Next<CNetCommandPlayerView>(set)); break;
        default: break;
        }
    }
}

unsigned int CNetCommands::GetNetIDFromSoldier(const CAISoldier *const pSoldier) const {
    return CNetObject::Get().GetID(const_cast<CAISoldier *>(pSoldier));
}

CAISoldier *CNetCommands::GetSoldierFromNetID(const unsigned int &netID) const {
    return static_cast<CAISoldier *>(CNetObject::Get().GetActor(netID));
}

unsigned int CNetCommands::GetNetIDFromTeam(const CAITeam *const pTeam) const {
    return CNetObject::Get().GetID(const_cast<CAITeam *>(pTeam));
}

CAITeam *CNetCommands::GetTeamFromNetID(const unsigned int &netID) const {
    return static_cast<CAITeam *>(CNetObject::Get().GetActor(netID));
}

void CNetCommands::ProcessMoveFast(const CNetCommandMoveFast &moveFast) {
    CAISoldier *pIndividual = moveFast._individual ? GetSoldierFromNetID(moveFast._individual) : nullptr;
    ZeroVector3 target(moveFast._targetX, moveFast._targetY, moveFast._targetZ);
    if (moveFast._moveOrderType == MCommandOrder::GROUP_MOVE_TO_AREA_CMDORD) {
        CAIManager::Get().GroupMove(pIndividual, target);
        return;
    }
    CAISoldier *pBody = moveFast._bodyToSecure ? GetSoldierFromNetID(moveFast._bodyToSecure) : nullptr;
    MCommandOrder Order;
    Order._OrderType = (MCommandOrder::TOrderType)moveFast._moveOrderType;
    Order._Team = moveFast._team;
    Order._BuddyTeam = (BuddyTeam)moveFast._buddyTeam;
    Order._BuddyFacing = moveFast._buddyFacing;
    Order._pIndividualCore = pIndividual ? pIndividual->_pCore : nullptr;
    Order._pDeadOrInjuredCore = pBody ? pBody->_pCore : nullptr;
    Order._Target = target;
    Order._bUseFormationDir = moveFast._useFormationDir;
    Order._FormationDir = moveFast._formationDir;
    Order._bCASEVAC = moveFast._bCASEVAC;
    Order._UseObjectID = moveFast._useObjectID;
    DispatchOrder(Order);
}

void CNetCommands::ProcessFirePoint(const CNetCommandFirePoint &firePoint) {
    MFireOrder Order = {};
    Order._Type = (MFireOrder::TFireType)firePoint._fireType;
    Order._SectorsUsage = (MFireOrder::SectorsUsage)firePoint._sectorsUsage;
    if (CAITeam *pTeam = GetTeamFromNetID(firePoint._team))
        Order._TeamHandle = pTeam->FindHandle();
    if (firePoint._PriorityTarget)
        if (CAIActor *pActor = CNetObject::Get().GetActor(firePoint._PriorityTarget))
            Order._pCore = pActor->_pCore;
    if (firePoint._individualCRC != CRC())
        Order._pIndividualCore = CSpawnManager::Get().GetCore(firePoint._individualCRC);
    Order._BuddyTeam = (BuddyTeam)firePoint._buddyTeam;
    Order._bTeamSplit = firePoint._bTeamSplit;
    for (int i = 0; i < 5; i++) {
        const CNetCommandFirePointSoldierInfo &from = firePoint._SoldierInfo[i];
        MFireOrderSoldierInfo &to = Order._SoldierInfo[i];
        if (from._Soldier)
            if (CAIActor *pActor = CNetObject::Get().GetActor(from._Soldier))
                to._pCore = pActor->_pCore;
        to._Origin = from._Origin;
        to._Direction = from._Direction;
        to._CosineOfArc = from._CosineOfArc;
    }
    DispatchOrder(Order);
}

void CNetCommands::ProcessTakeCover(const CNetCommandTakeCover &takeCover) {
    MTakeCoverOrder Order;
    Order._Team = takeCover._team;
    Order._BuddyTeam = (BuddyTeam)takeCover._buddyTeam;
    DispatchOrder(Order);
}

void CNetCommands::ProcessCancel(const CNetCommandCancel &cancel) {
    MCancelOrder Order;
    Order._Team = cancel._team;
    Order._BuddyTeam = (BuddyTeam)cancel._buddyTeam;
    CAISoldier *pIndividual = cancel._individual ? GetSoldierFromNetID(cancel._individual) : nullptr;
    Order._pIndividualCore = pIndividual ? pIndividual->_pCore : nullptr;
    DispatchOrder(Order);
}

void CNetCommands::ProcessPing(const CNetCommandPing &command) {
    if (CAITeam *pTeam = GetTeamFromNetID(command._team))
        HUDFacade::ProcessPingEvent((HUDPingMarkerEvent)command._pingEvent, pTeam, command._pos);
}

void CNetCommands::ProcessGrenade(const CNetCommandGrenade &grenade) {
    MGrenadeOrder Order;
    Order._NudgeInfo = grenade._nudgeInfo;
    Order._Origin = Vector(grenade._originX, grenade._originY, grenade._originZ);
    Order._Direction = Vector(grenade._directionX, grenade._directionY, grenade._directionZ);
    Order._Target = Vector(grenade._targetX, grenade._targetY, grenade._targetZ);
    Order._HighToss = grenade._hightoss;
    Order._SideOffset = grenade._offset == GRENADE_OFFSET_RIGHT ? RIGHT_SIDE_OFFSET
            : grenade._offset == GRENADE_OFFSET_LEFT            ? LEFT_SIDE_OFFSET
                                                                : NO_SIDE_OFFSET;
    Order._GrenadeType = grenade._grenadeType;
    DispatchOrder(Order);
}

void CNetCommands::ProcessTeamReorient(const CNetCommandTeamReorient &reorient) {
    MTurnInPlaceOrder Order;
    Order._Team = reorient._team;
    Order._NewDir = Vector(reorient._directionX, reorient._directionY, reorient._directionZ);
    DispatchOrder(Order);
}

void CNetCommands::ProcessFallBack(const CNetCommandFallBack &fallBack) {
    MFallbackOrder Order;
    Order._Team = fallBack._team;
    Order._FallbackDir = Vector(fallBack._directionX, fallBack._directionY, fallBack._directionZ);
    DispatchOrder(Order);
}

void CNetCommands::ProcessInteract(const CNetCommandInteract &interact) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(interact._soldier)) {
        MInteractOrder Order = {pSoldier->_pCore};
        DispatchToHUD(Order);
    }
}

void CNetCommands::ProcessViewed(const CNetCommandViewed &viewed) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(viewed._soldier)) {
        MSoldierViewed Msg = {pSoldier->_pCore};
        DispatchToHUD(Msg);
    }
}

void CNetCommands::ProcessSelected(const CNetCommandSelected &selected) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(selected._soldier)) {
        MSoldierSelected Msg = {pSoldier->_pCore};
        DispatchToHUD(Msg);
    }
}

void CNetCommands::ProcessTeamReport(const CNetCommandTeamReport &teamReport) {
    MTeamReportOrder Order = {GetTeamFromNetID(teamReport._team)};
    DispatchToHUD(Order);
}

void CNetCommands::ProcessUIDenyVO(const CNetCommandUIDenyVO &denyVO) {
    MTeamVOOrder Order;
    Order._TeamHandle = CAIManager::Get()._teamHandleManager.FindAITeamHandle(GetTeamFromNetID(denyVO._team));
    Order._VOMacroEventType = denyVO._voEvent;
    DispatchToHUD(Order);
}

void CNetCommands::ProcessSoldierReorient(const CNetCommandSoldierReorient &soldierReorient) {
    CAISoldier *pSoldier = GetSoldierFromNetID(soldierReorient._soldierSelected);
    if (!pSoldier)
        return;  // the original reads through a null pointer
    MSoldierFireOrder Order;
    Order._pCore = pSoldier->_pCore;
    Order._OrderType = MSoldierFireOrder::SOLDIER_REORIENT;
    Order._ReorientFacing = soldierReorient._direction;
    DispatchOrder(Order);
}

void CNetCommands::ProcessSoldierFireM4203(const CNetCommandSoldierFireM4203 &soldierFireM4203) {
    CAISoldier *pSoldier = GetSoldierFromNetID(soldierFireM4203._soldierSelected);
    if (!pSoldier)
        return;
    MSoldierFireOrder Order;
    Order._pCore = pSoldier->_pCore;
    Order._OrderType = MSoldierFireOrder::SOLDIER_FIRE_M4203;
    Order._FireTargetBox = soldierFireM4203._hugeBoxStructure;
    DispatchOrder(Order);
}

void CNetCommands::ProcessSoldierGPSOrderBegin(const CNetCommandSoldierGPSOrderBegin &soldierGPSOrderBegin) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(soldierGPSOrderBegin._soldierSelected)) {
        MSoldierGPSOrder Order = {pSoldier->_pCore, true};
        DispatchOrder(Order);
    }
}

void CNetCommands::ProcessSoldierGPSOrderEnd(const CNetCommandSoldierGPSOrderEnd &soldierGPSOrderEnd) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(soldierGPSOrderEnd._soldierSelected)) {
        MSoldierGPSOrder Order = {pSoldier->_pCore, false};
        DispatchOrder(Order);
    }
}

void CNetCommands::ProcessTeamResurrect(const CNetCommandTeamResurrect &teamResurrect) {
    MTeamResurrect Msg = {teamResurrect._team};
    DispatchOrder(Msg);
}

void CNetCommands::ProcessTeamRespawn(const CNetCommandTeamRespawn &teamRespawn) {
    MTeamRespawn Msg = {teamRespawn._team, teamRespawn._pos, teamRespawn._dir};
    DispatchOrder(Msg);
}

void CNetCommands::ProcessTeamSplitRegroup(const CNetCommandTeamSplitRegroup &teamSplit) {
    MTeamSplitRegroup Msg = {teamSplit._team, teamSplit._bSplit};
    DispatchOrder(Msg);
}

void CNetCommands::ProcessTeamReload(const CNetCommandTeamReload &teamReload) {
    MTeamReload Msg = {teamReload._team};
    DispatchOrder(Msg);
}

void CNetCommands::ProcessSetManualTrigger(const CNetCommandSetManualTrigger &setManualTrigger) {
    MSetManualTrigger Msg = {setManualTrigger._cTrigger, setManualTrigger._cCoreName, setManualTrigger._bValue};
    DispatchToScript(Msg);
}

void CNetCommands::ProcessSendReportCommand(const CNetCommandSendReportCommand &reportCommand) {
    MReportActivate Msg = {reportCommand._index, reportCommand._cTargetSoldier};
    CScriptManager::Get().ActivateReport(Msg);
}

void CNetCommands::ProcessSendReportVisibleCommand(const CNetCommandSendReportVisibleCommand &reportVisibleCommand) {
    CReportingManager::Get().NetActivateReportCinematic(reportVisibleCommand._index, reportVisibleCommand._cRoot);
}

void CNetCommands::ProcessSendCinematic(const CNetCommandSendCinematic &sendCinematic) {
    MCinematic Msg = {sendCinematic._uniqueID};
    DispatchToScript(Msg);
}

void CNetCommands::ProcessSoldierPrecisionFire(const CNetCommandSoldierPrecisionFire &soldierPrecisionFire) {
    CAISoldier *pSoldier = GetSoldierFromNetID(soldierPrecisionFire._soldier);
    if (!pSoldier)
        return;
    MSoldierPrecisionFire Msg;
    Msg._pCore = pSoldier->_pCore;
    Msg._Type = (MSoldierPrecisionFire::Type)soldierPrecisionFire._precisionType;
    Msg._Origin = soldierPrecisionFire._Origin;
    Msg._Direction = soldierPrecisionFire._Direction;
    Msg._CosineOfCurrentArc = soldierPrecisionFire._CosineOfCurrentArc;
    Msg._Accuracy = soldierPrecisionFire._Accuracy;
    DispatchOrder(Msg);
}

void CNetCommands::ProcessPosseOrder(const CNetCommandPosseOrder &posseOrder) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(posseOrder._soldier)) {
        MPosseOrder Order = {posseOrder._bHold, pSoldier->_pCore, posseOrder._bUsePos, posseOrder._pos};
        DispatchOrder(Order);
    }
}

void CNetCommands::ProcessFakeFire(const CNetCommandFakeFire &fakeFire) {
    if (CAISoldier *pSoldier = GetSoldierFromNetID(fakeFire._soldier)) {
        MFakeFire Msg = {pSoldier->_pCore, fakeFire._Dir};
        DispatchOrder(Msg);
    }
}

void CNetCommands::ProcessMPSetup(const CNetCommandMPSetup &mpCommand) {
    CScriptManager::Get()._pMPGameManager->ProcessMPSetupCommand(mpCommand._MPCommand);
}

void CNetCommands::ProcessPlayerDisconnected(const CNetCommandPlayerDisconnected &disconnect) {
    for (uint32_t i = 0; i < disconnect._NumPlayers && i < 8; i++) {
        CPlayerManager::Get().PlayerDisconnected(disconnect._iUniqueID[i]);
        player_view::Remove(disconnect._iUniqueID[i]);
        CNetManager::Get().PlayerIsOut(disconnect._iUniqueID[i]);
    }
}

static void SetGroupMemberController(CRC cCoreName, int controlState) {
    CCore *pCore = CSpawnManager::Get().GetCore(cCoreName);
    if (!pCore || (pCore->_eType != CCore::CT_CIVILIAN && pCore->_eType != CCore::CT_SOLDIER) || !pCore->_pScript)
        return;
    pCore->GetGroupMemberScript()->SetController((CEntityScript::ControllerType)controlState);
}

void CNetCommands::ProcessSetGroupAI(const CNetCommandSetGroupAI &setGroupAI) {
    SetGroupMemberController(setGroupAI._soldier, setGroupAI._controlState);
    SetGroupMemberController(setGroupAI._soldier2, setGroupAI._controlState2);
}

void CNetCommands::ProcessUseObject(const CNetCommandUseObject &useObject) {
    CCore *pCore = CSpawnManager::Get().GetCore(useObject._cTargetSoldier);
    if (pCore && pCore->_pActor && useObject._useObjectID != -1) {
        const ZeroVector3 position(useObject._targetX, useObject._targetY, useObject._targetZ);
        MovementCursor().ActivateUseObject(useObject._useObjectID, position, pCore->_pActor);
    }
}

void CNetCommands::ProcessSpawn(const CNetCommandSpawn &spawn) {
    CSpawnManager &manager = CSpawnManager::Get();
    CSpawnNode *pNode = manager.FindSpawnNode(spawn._spawnNodeCRC);
    CCore *pCore = pNode ? manager.GetCore(spawn._soldierCoreCRC) : nullptr;
    CSpawnEncounter *pEncounter = pCore ? manager.FindEncounter(spawn._spawnEncounterCRC) : nullptr;
    if (pEncounter)
        manager.SpawnFrom(pEncounter, pCore, pNode, spawn._pathNodeIndex);
}

static CAIVehicle *VehicleOf(CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
}

void CNetCommands::ProcessVehicleMove(const CNetCommandVehicleMove &move) {
    CCore *pCore = CSpawnManager::Get().GetCore(move._vehicleCoreCRC);
    CAIVehicle *pVehicle = VehicleOf(pCore);
    if (!pVehicle)
        return;
    CMovementCursor &cursor = MovementCursor();
    CRC crcCinematic;
    bool bCommon = false;
    int cid = 0;
    const bool bNoGo = cursor.IsTempNoGo(move._destination, crcCinematic, bCommon, pVehicle) ||
            cursor.IsPermNoGo(move._destination, crcCinematic, bCommon, pVehicle);
    if (!bNoGo) {
        const bool bCinematic = cursor.IsCinematic(move._destination, cid, pVehicle);
        cursor.ActivateManualTriggers(move._destination, pVehicle);
        if (!bCinematic) {
            pVehicle->KillActions(true, pVehicle->GetVehicleFireActionPtr(), true, false, AER_ABORTED_CANCEL);
            pCore->GetVehicleScript()->RemoveBehavior();
            pCore->GetVehicleScript()->KillAutoFire(true);
            TAIActionQueueType queue = AQT_DEFAULT;
            CAIVehiclePathAction *pPath = pVehicle->GetVehiclePathActionPtr();
            if (pPath && !(pPath->_ActionFlags >> 1 & 1))
                queue = pVehicle->FindAction(pPath);
            CAIVehiclePathActionSetup setup(pVehicle, move._destination);
            CAIActionHandle handle = CAIResourceManager::Get().AllocAction((CAIVehiclePathAction *)nullptr, &setup);
            pVehicle->QueueAction(handle, queue, nullptr, false);
            return;
        }
    }
    CAITeam *pTeam = pVehicle->GetTeam();
    if (!pTeam) {
        CFaction *pFaction = CFactionManager::Get().GetFaction(pVehicle->_pCore->_cFaction);
        CGroup *pGroup = CGroupManager::Get().GetGroup(pFaction->_alphaGroup);
        if (!pGroup)
            return;
        pTeam = pGroup->GetTeam();
        if (!pTeam) {
            auto *pMember = pGroup->_memberList.GetFirst();
            if (!pMember || !pMember->info->_pActor)
                return;
            pTeam = pMember->info->_pActor->GetTeam();
            if (!pTeam)
                return;
        }
    }
    if (pTeam->_Label == CRC())
        return;
    MActionSetupFailed Msg;
    Msg._Team = pTeam->_Label;
    Msg._BuddyTeam = BUDDY_TEAM_NONE;
    Msg._bNoGoZone = bNoGo;
    Msg._crcCinematic = crcCinematic;
    Msg._bCommonCinematic = bCommon;
    Msg._CID = cid;
    DispatchMsg(Msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
}

void CNetCommands::ProcessVehicleFire(const CNetCommandVehicleFire &fire) {
    CCore *pCore = CSpawnManager::Get().GetCore(fire._vehicleCoreCRC);
    CAIVehicle *pVehicle = VehicleOf(pCore);
    if (!pVehicle || !pVehicle->GetVehicle())
        return;
    ZeroVector3 target = fire._Origin + fire._Direction * 200.0f;
    ZeroVector3 hit, normal;
    if (CPhysicsManager::Get().TraceLineNoDyn(fire._Origin, target, &hit, &normal, false))
        target = hit;
    float fDot = fire._CosineOfArc;
    CVehicleScript *pScript = pCore->GetVehicleScript();
    pScript->RemoveBehavior();
    pScript->KillAutoFire(false);
    const EVehicleWeapons WEAPON_TYPE = fire._bCannon ? WEAPON_CANNON : fire._bSmoke ? WEAPON_SMOKE : WEAPON_MACHINEGUN;
    pScript->PointFire(target, &fDot, 0, WEAPON_TYPE, WEAPON_TYPE == WEAPON_MACHINEGUN, nullptr, true);
}

void CNetCommands::ProcessVehicleCancel(const CNetCommandVehicleCancel &cancel) {
    CCore *pCore = CSpawnManager::Get().GetCore(cancel._vehicleCoreCRC);
    CAIVehicle *pVehicle = VehicleOf(pCore);
    if (!pVehicle || !pVehicle->GetVehicle())
        return;
    pVehicle->KillActions(true, nullptr, true, false, AER_ABORTED);
    pCore->GetVehicleScript()->RemoveBehavior();
    pCore->GetVehicleScript()->KillAutoFire(true);
}

void CNetCommands::SendSoldierFireSuppressEnd(const CAISoldier *const ) {
    UNPORTED("CNetCommands::SendSoldierFireSuppressEnd");  // inlined
}

CNetCommands::CNetCommands() {}

void CNetCommands::ProcessFireSuppress(const CNetCommandFireSuppress &fireSuppress) {}

MCommandOrder::MCommandOrder(const MCommandOrder &__that) = default;

MCommandOrder::MCommandOrder()
    : _OrderType(MOVE_ORDER_CMDORD),
      _BuddyTeam(BUDDY_TEAM_NONE),
      _BuddyFacing(1.0f, 0.0f, 0.0f),
      _pIndividualCore(nullptr),
      _Target(0.0f, 0.0f, 0.0f),
      _pDeadOrInjuredCore(nullptr),
      _bUseFormationDir(false),
      _FormationDir(1.0f, 0.0f, 0.0f),
      _bCASEVAC(false),
      _UseObjectID(-1) {}

CNetCommandCancel::CNetCommandCancel()
    : _type(0x06),
      _team(),
      _buddyTeam(0),
      _individual(0) {}

CNetCommandFakeFire::CNetCommandFakeFire()
    : _type(0x26),
      _soldier(0),
      _Dir(0.0f, 0.0f, 0.0f) {}

CNetCommandFallBack::CNetCommandFallBack()
    : _type(0x0a),
      _team(),
      _directionX(0.0f),
      _directionY(0.0f),
      _directionZ(0.0f) {}

CNetCommandFirePoint::CNetCommandFirePoint()
    : _type(0x02),
      _buddyTeam(0),
      _sectorsUsage(0),
      _team(0),
      _PriorityTarget(0),
      _individualCRC(),
      _fireType(0),
      _bTeamSplit(false),
      _SoldierInfo() {}

CNetCommandGrenade::CNetCommandGrenade()
    : _type(0x08),
      _nudgeInfo(),
      _originX(0.0f),
      _originY(0.0f),
      _originZ(0.0f),
      _directionX(0.0f),
      _directionY(0.0f),
      _directionZ(0.0f),
      _targetX(0.0f),
      _targetY(0.0f),
      _targetZ(0.0f),
      _offset(),
      _grenadeType(),
      _hightoss(false) {}

CNetCommandInteract::CNetCommandInteract()
    : _type(0x0b),
      _soldier(0) {}

CNetCommandMPSetup::CNetCommandMPSetup()
    : _type(0x1f),
      _MPCommand(0) {}

CNetCommandPing::CNetCommandPing()
    : _type(0x07),
      _team(0),
      _pingEvent(0),
      _pos(0.0f, 0.0f, 0.0f) {}

CNetCommandPlayerDisconnected::CNetCommandPlayerDisconnected()
    : _type(0x27),
      _iUniqueID(),
      _NumPlayers(0) {}

CNetCommandPosseOrder::CNetCommandPosseOrder()
    : _type(0x25),
      _soldier(0),
      _bHold(false),
      _bUsePos(false),
      _pos(0.0f, 0.0f, 0.0f) {}

CNetCommandSelected::CNetCommandSelected()
    : _type(0x0d),
      _soldier(0) {}

CNetCommandSendCinematic::CNetCommandSendCinematic()
    : _type(0x1d),
      _uniqueID(0) {}

CNetCommandSendReportCommand::CNetCommandSendReportCommand()
    : _type(0x1b),
      _index(0),
      _cTargetSoldier() {}

CNetCommandSendReportVisibleCommand::CNetCommandSendReportVisibleCommand()
    : _type(0x1c),
      _index(0),
      _cRoot() {}

CNetCommandSetGroupAI::CNetCommandSetGroupAI()
    : _type(0x20),
      _soldier(),
      _soldier2(),
      _controlState(0),
      _controlState2(0) {}

CNetCommandSetManualTrigger::CNetCommandSetManualTrigger()
    : _type(0x1a),
      _cTrigger(),
      _cCoreName(),
      _bValue(false) {}

CNetCommandSoldierFireM4203::CNetCommandSoldierFireM4203()
    : _type(0x13),
      _soldierSelected(0),
      _hugeBoxStructure() {}

CNetCommandSoldierGPSOrderBegin::CNetCommandSoldierGPSOrderBegin()
    : _type(0x14),
      _soldierSelected(0) {}

CNetCommandSoldierGPSOrderEnd::CNetCommandSoldierGPSOrderEnd()
    : _type(0x15),
      _soldierSelected(0) {}

CNetCommandSoldierPrecisionFire::CNetCommandSoldierPrecisionFire()
    : _type(0x1e),
      _Origin(0.0f, 0.0f, 0.0f),
      _Direction(0.0f, 0.0f, 0.0f),
      _soldier(0),
      _precisionType(0),
      _CosineOfCurrentArc(0.0f),
      _Accuracy(0.0f) {}

CNetCommandSoldierReorient::CNetCommandSoldierReorient()
    : _type(0x10),
      _soldierSelected(0),
      _direction(1.0f, 0.0f, 0.0f) {}

CNetCommandSpawn::CNetCommandSpawn()
    : _type(0x21),
      _spawnEncounterCRC(),
      _soldierCoreCRC(),
      _spawnNodeCRC(),
      _pathNodeIndex(0) {}

CNetCommandTakeCover::CNetCommandTakeCover()
    : _type(0x05),
      _team(),
      _buddyTeam(0) {}

CNetCommandTeamReload::CNetCommandTeamReload()
    : _type(0x19),
      _team() {}

CNetCommandTeamReorient::CNetCommandTeamReorient()
    : _type(0x09),
      _team(),
      _directionX(0.0f),
      _directionY(0.0f),
      _directionZ(0.0f) {}

CNetCommandTeamReport::CNetCommandTeamReport()
    : _type(0x0e),
      _team(0) {}

CNetCommandTeamRespawn::CNetCommandTeamRespawn()
    : _type(0x17),
      _team(),
      _pos(0.0f, 0.0f, 0.0f),
      _dir(0.0f, 0.0f, 0.0f) {}

CNetCommandTeamResurrect::CNetCommandTeamResurrect()
    : _type(0x16),
      _team() {}

CNetCommandTeamSplitRegroup::CNetCommandTeamSplitRegroup()
    : _type(0x18),
      _team(),
      _bSplit(false) {}

CNetCommandUIDenyVO::CNetCommandUIDenyVO()
    : _type(0x0f),
      _team(0),
      _voEvent(0) {}

CNetCommandUseObject::CNetCommandUseObject()
    : _type(0x28),
      _targetX(0.0f),
      _targetY(0.0f),
      _targetZ(0.0f),
      _useObjectID(-1),
      _cTargetSoldier() {}

CNetCommandVehicleCancel::CNetCommandVehicleCancel()
    : _type(0x24),
      _vehicleCoreCRC() {}

CNetCommandVehicleFire::CNetCommandVehicleFire()
    : _type(0x23),
      _vehicleCoreCRC(),
      _Origin(0.0f, 0.0f, 0.0f),
      _Direction(0.0f, 0.0f, 0.0f),
      _CosineOfArc(0.0f),
      _bCannon(false),
      _bSmoke(false) {}

CNetCommandVehicleMove::CNetCommandVehicleMove()
    : _type(0x22),
      _vehicleCoreCRC(),
      _destination(0.0f, 0.0f, 0.0f) {}

CNetCommandViewed::CNetCommandViewed()
    : _type(0x0c),
      _soldier(0) {}

CTargetBoxInfo::CTargetBoxInfo()
    : _ReferencePoint(0.0f, 0.0f, 0.0f),
      _Center(0.0f, 0.0f, 0.0f),
      _SoldierPos(0.0f, 0.0f, 0.0f),
      _CosOfAngle(0.0f) {}

CNetCommandMoveFast::CNetCommandMoveFast()
    : _type(0x01),
      _buddyFacing(1.0f, 0.0f, 0.0f),
      _formationDir(1.0f, 0.0f, 0.0f),
      _targetX(0.0f),
      _targetY(0.0f),
      _targetZ(0.0f),
      _team(),
      _moveOrderType(0),
      _buddyTeam(0),
      _useObjectID(-1),
      _useFormationDir(false),
      _bCASEVAC(false),
      _individual(0),
      _bodyToSecure(0) {}

CNetCommandFireSuppress::CNetCommandFireSuppress()
    : _type(0x03),
      _team(),
      _hugeBoxStructure(),
      _bHourglass(false) {}

}  // namespace fswth
