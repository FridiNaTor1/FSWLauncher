#include "fswth/script/behaviors/CCreateAITrigger.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamMoveAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAITeamCoverPortalAction.h"
#include "fswth/ai/actions/CAITeamCoverWindowAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/CAITeamPickupAction.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetObject.h"
#include "fswth/network/player_view.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

#include <cstring>

namespace fswth {

// The commands as they lie in the network messages
enum {
    LOOK_MOVE_FAST = 0x1, LOOK_FIRE_POINT = 0x2, LOOK_FIRE_SUPPRESS = 0x3, LOOK_GRENADE = 0x8, LOOK_PRECISION_FIRE = 0x1e,
    LOOK_VEHICLE_MOVE = 0x22, LOOK_VEHICLE_FIRE = 0x23,
};

// Does an order for a team or one of its buddy teams (-1: the whole team) go to this man?
static bool IsForSoldier(CAITeam *pTeam, int iBuddyTeam, CAISoldier *pSoldier, CCore *pCore) {
    if (iBuddyTeam == -1)
        return pTeam->_Soldiers.Find(pCore) != nullptr;
    if (pSoldier->GetTeam() && pSoldier->GetTeam()->IsBuddyTeam())
        return static_cast<CAITeam *>(pTeam->_pBuddyTeams[iBuddyTeam]) == pSoldier->GetTeam();
    if ((pSoldier->_Role > 2 && iBuddyTeam == 0) || (pSoldier->_Role < 3 && iBuddyTeam == 1))
        return pTeam->_Soldiers.Find(pCore) != nullptr;
    return false;
}

template <class A>
static bool HasSoldier(const ZeroList<CAIActionHandle> &actions, CCore *pCore) {
    for (auto *pNode = actions.GetFirst(); pNode; pNode = pNode->next) {
        A *pAction = static_cast<A *>(CAIResourceManager::Get().GetActionPtrFromHandle(pNode->info));
        ZeroList<CCore *> soldiers;
        pAction->GetWorkingTeam()->GetSoldiersDeep(soldiers, false);
        if (soldiers.Find(pCore))
            return true;
    }
    return false;
}

[[maybe_unused]] static int s_maxWait = 30;
[[maybe_unused]] static CBehaviorFactoryT<CCreateAITrigger> g_CCreateAITrigger("[CCreateAITriggerDescriptor]");
bool CCreateAITrigger::s_bLookAhead;
[[maybe_unused]] static CRC crcOnDetectStateTrue = RegisterScriptAction<CCreateAITrigger>(&CCreateAITrigger::OnDetectStateTrue, CRC("CCreateAITrigger::OnDetectStateTrue"));
[[maybe_unused]] static CRC crcOnDetectStateFalse = RegisterScriptAction<CCreateAITrigger>(&CCreateAITrigger::OnDetectStateFalse, CRC("CCreateAITrigger::OnDetectStateFalse"));
ZeroList<LookAhead *> CCreateAITrigger::s_LookAheadActions;
ZeroList<CCreateAITrigger *> CCreateAITrigger::s_AllBehaviors;

CCreateAITrigger::CCreateAITrigger() {
    _cManualTriggerName = CRC();
    _cAIAction = CRC();
    _cCharacter = CRC();
    _framesWaitingForNetwork = 0;
    s_bLookAhead = true;
    // Unset in the original
    _pCore = nullptr;
}

bool CCreateAITrigger::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cCharacter);
    s_AllBehaviors.Append(this);
    return true;
}

void CCreateAITrigger::OnActivate(bool bActivated) {
    _tAlways = CManualTrigger::CreateTrigger(true, true, CRC());
    _bActivated = bActivated;
    if (!bActivated)
        return;
    Setup();
    CreateScriptAction(this, crcOnDetectStateTrue, CCondition(_tAlways), 0.0f);
    CreateScriptAction(this, crcOnDetectStateFalse, CCondition(_tAlways), 0.0f);
}

void CCreateAITrigger::SetManualTrigger(bool bValue) {
    CManualTrigger::SetManualTrigger(_cManualTriggerName, bValue, CRC());
}

void CCreateAITrigger::ForceUpdate() {
    for (auto *pNode = s_AllBehaviors.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->ResolveCore(true);
}

void CCreateAITrigger::ResolveCore(bool bForceUpdate) {
    if (!_pCore)
        _pCore = CSpawnManager::Get().GetCore(_cCharacter);
    CAISoldier *pSoldier = _pCore ? _pCore->GetAISoldier() : nullptr;
    if (!bForceUpdate && pSoldier && !pSoldier->IsOut())
        return;
    if (CCore *pCore = FindWildcard(_cCharacter))
        _pCore = pCore;
}

bool CCreateAITrigger::OnDetectStateTrue() {
    ResolveCore(false);
    if (!_pCore || !_pCore->_pActor || !DetectAIState())
        return true;
    SetManualTrigger(true);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateFalse, CCondition(_tAlways), 0.0f);
    return false;
}

void CCreateAITrigger::AddLookAhead(void *buf, int size) {
    LookAhead *pLook = new LookAhead();
    std::memcpy(pLook->_buf, buf, static_cast<size_t>(size));
    s_LookAheadActions.Append(pLook);
}

bool CCreateAITrigger::OnDetectStateFalse() {
    ResolveCore(false);
    // The action with this number (its name is not known: a body) also ends when its man is gone.
    if (!_pCore || !_pCore->_pActor ? _cAIAction.crc != 0xbed97ef3 : DetectAIState())
        return true;
    SetManualTrigger(false);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateTrue, CCondition(_tAlways), 0.0f);
    return false;
}

void CCreateAITrigger::Update(float fDelta) {
    for (auto *pNode = s_LookAheadActions.GetFirst(); pNode;) {
        LookAhead *pLook = pNode->info;
        pNode = pNode->next;
        if (pLook->_age++ > 5) {
            s_LookAheadActions.Remove(pLook);
            delete pLook;
        }
    }
}

void CCreateAITrigger::Cleanup() {
    s_bLookAhead = false;
    s_LookAheadActions.DeleteAll();
    s_AllBehaviors.RemoveAll();
}

bool CCreateAITrigger::CheckLookAhead() {
    if (!_pCore || !_pCore->_pActor)
        return false;
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    const auto TeamByCRC = [](CRC cTeam) { return CAIManager::Get().GetTeamByCRC(cTeam, false); };
    const auto Actor = [](uint32_t iNetID) { return CNetObject::Get().GetActor(iNetID); };
    for (auto *pNode = s_LookAheadActions.GetFirst(); pNode; pNode = pNode->next) {
        const char *pBuf = pNode->info->_buf;
        const int iCommand = static_cast<unsigned char>(pBuf[0]);
        const auto &move = *reinterpret_cast<const CNetCommandMoveFast *>(pBuf);
        const auto &precision = *reinterpret_cast<const CNetCommandSoldierPrecisionFire *>(pBuf);
        const auto &vehicleFire = *reinterpret_cast<const CNetCommandVehicleFire *>(pBuf);
        if (_cAIAction == CRC("moving")) {
            if (iCommand == LOOK_VEHICLE_MOVE &&
                    reinterpret_cast<const CNetCommandVehicleMove *>(pBuf)->_vehicleCoreCRC == _pCore->_cCoreName)
                return true;
            if (iCommand != LOOK_MOVE_FAST)
                continue;
            if (Actor(move._individual) == _pCore->_pActor)
                return true;
            CAITeam *pTeam = pSoldier ? TeamByCRC(move._team) : nullptr;
            if (pTeam && IsForSoldier(pTeam, move._buddyTeam, pSoldier, _pCore))
                return true;
        } else if (_cAIAction == CRC("cannon")) {
            if (iCommand == LOOK_VEHICLE_FIRE && vehicleFire._vehicleCoreCRC == _pCore->_cCoreName && vehicleFire._bCannon)
                return true;
        } else if (_cAIAction == CRC("precisionaim") || _cAIAction == CRC("precisionshoot")) {
            const uint32_t iType = _cAIAction == CRC("precisionaim") ? 0 : 2;
            if (iCommand == LOOK_PRECISION_FIRE && pSoldier && Actor(precision._soldier) == pSoldier &&
                    precision._precisionType == iType)
                return true;
        } else if (_cAIAction == CRC("grenade")) {
            if (iCommand != LOOK_GRENADE)
                continue;
            const CNudgeInfo &nudge = reinterpret_cast<const CNetCommandGrenade *>(pBuf)->_nudgeInfo;
            CAITeam *pTeam = TeamByCRC(nudge._Team);
            if (pTeam && pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(nudge._Role), false) == pSoldier)
                return true;
        } else if (_cAIAction == CRC("firing")) {
            if (iCommand == LOOK_VEHICLE_FIRE) {
                if (vehicleFire._vehicleCoreCRC == _pCore->_cCoreName && !vehicleFire._bCannon && !vehicleFire._bSmoke)
                    return true;
            } else if (iCommand == LOOK_FIRE_POINT) {
                const auto &fire = *reinterpret_cast<const CNetCommandFirePoint *>(pBuf);
                CAIActor *pActor = pSoldier ? Actor(fire._team) : nullptr;
                CAITeam *pTeam = pActor ? pActor->GetTeamPtr() : nullptr;
                if (pTeam && IsForSoldier(pTeam, fire._buddyTeam, pSoldier, _pCore))
                    return true;
            } else if (iCommand == LOOK_FIRE_SUPPRESS) {
                CAITeam *pTeam = TeamByCRC(reinterpret_cast<const CNetCommandFireSuppress *>(pBuf)->_team);
                if (pTeam && pTeam->_Soldiers.Find(_pCore))
                    return true;
            }
        } else if (_cAIAction == CRC("pickup")) {
            CAITeam *pTeam = iCommand == LOOK_MOVE_FAST ? TeamByCRC(move._team) : nullptr;
            if (pTeam && move._buddyTeam > -1)
                pTeam = pTeam->_pBuddyTeams[move._buddyTeam];
            if (!pTeam)
                continue;
            const CAIActor *pBody = move._bodyToSecure ? Actor(move._bodyToSecure) : nullptr;
            if (CAIManager::Get().NeedPickup(pTeam, pBody ? pBody->_pCore : nullptr) && pTeam->_Soldiers.Find(_pCore))
                return true;
        }
    }
    return false;
}

bool CCreateAITrigger::DetectAIState() {
    if (_framesWaitingForNetwork < 1) {
        if (CheckLookAhead())
            _framesWaitingForNetwork = 1;
    } else if (++_framesWaitingForNetwork > s_maxWait) {
        _framesWaitingForNetwork = 0;
    }
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    CVehicle *pVehicle = _pCore->GetVehicle();
    const CAIVehiclePointFireAction *pVehicleFire = pVehicle ? _pCore->GetAIVehicle()->GetVehicleFireActionPtr() : nullptr;
    const CAISoldierFireAction *pFire = pSoldier ? pSoldier->GetFirePtr(false) : nullptr;
    bool bDetected = false;
    if (_cAIAction == CRC("moving")) {
        if (pVehicle)
            bDetected = pVehicle->IsMoving();
        else if (pSoldier && !pTeam)
            return false;
        else if (pTeam)
            bDetected = pTeam->GetMoveFormationActionPtr() != nullptr;
    } else if (_cAIAction == CRC("cannon")) {
        bDetected = pVehicleFire && pVehicleFire->_Data._WEAPON_TYPE == WEAPON_CANNON;
    } else if (_cAIAction == CRC("firing")) {
        if (pVehicle)
            bDetected = pVehicleFire && pVehicleFire->_Data._WEAPON_TYPE != WEAPON_CANNON;
        else
            bDetected = pFire && !pSoldier->IsHoldingFire() && !pFire->_Data._bPrecision;
    } else if (_cAIAction == CRC("precisionaim")) {
        bDetected = pFire && pFire->_Data._bPrecision && pFire->_Data._bHoldFire;
    } else if (_cAIAction == CRC("precisionshoot")) {
        bDetected = pFire && pFire->_Data._bPrecision && !pFire->_Data._bHoldFire;
    } else if (_cAIAction == CRC("grenade")) {
        bDetected = pSoldier && pSoldier->GetGrenadePtr();
    } else if (_cAIAction == CRC("pickup")) {
        CAITeam *pRoot = pTeam ? pTeam->GetRoot() : nullptr;
        if (pRoot && pRoot->GetPickupActionPtr()) {
            bDetected = true;
        } else if (pRoot) {
            for (CAIBuddyTeam *pBuddy : pRoot->_pBuddyTeams)
                bDetected = bDetected || (pBuddy && pBuddy->GetPickupActionPtr() && pBuddy->_Soldiers.Find(_pCore));
        }
    } else if (_cAIAction == CRC("movetowindow")) {
        if (pTeam) {
            ZeroList<CAIActionHandle> actions;
            pTeam->GetAllCoverWindowActions(actions);
            pTeam->GetRoot()->GetAllCoverWindowActions(actions);
            bDetected = HasSoldier<CAITeamCoverWindowAction>(actions, _pCore);
        }
    } else if (_cAIAction.crc == 0x54e78d82) {
        if (pTeam) {
            ZeroList<CAIActionHandle> actions;
            pTeam->GetAllCoverPortalActions(actions);
            pTeam->GetRoot()->GetAllCoverPortalActions(actions);
            bDetected = HasSoldier<CAITeamCoverPortalAction>(actions, _pCore);
        }
    } else if (_cAIAction == CRC("isselected")) {
        if (player_view::IsViewed(_pCore))
            return true;
    } else if (_cAIAction.crc == 0xbed97ef3) {
        if (_pCore->GetSoldier() && _pCore->GetSoldier()->_bBody)
            return true;
    } else if (_cAIAction == CRC("isbuddyteam")) {
        if (pTeam) {
            const CAIBuddyTeamMoveAction *pMove = pTeam->GetRoot()->GetBuddyTeamMovePtr();
            if (pMove && pMove->_Data._bScout)
                return true;
            if (pTeam->IsBuddyTeam() && pTeam->GetRoot()->_bBuddiesMoved)
                return true;
        }
    }
    if (bDetected) {
        _framesWaitingForNetwork = 0;
        return true;
    }
    return _framesWaitingForNetwork > 0;
}

void CCreateAITrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("AIAction", sToken))
        _cAIAction = GetCRC(buf);
    else if (!str::CompareNoCase("Character", sToken))
        _cCharacter = GetCRC(buf);
}

CScriptAction *CCreateAITrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CCreateAITrigger::GetLookAhead() {
    return s_bLookAhead;  // inlined
}

LookAhead::LookAhead() {
    std::memset(_buf, 0, sizeof(_buf));  // inlined
    _age = 0;
}

const char *CCreateAITrigger::GetDebugName() const {
    return "CCreateAITrigger";
}

}  // namespace fswth
