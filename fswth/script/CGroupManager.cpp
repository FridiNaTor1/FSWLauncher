#include "fswth/script/CGroupManager.h"

#include <cmath>
#include <cstdio>

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

constexpr float PROXIMITY_GROUP_RADIUS = 20.0f;

CAISoldier *GetSoldier(CCore *pCore) {
    return pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

// Z first, as the original's sums of squares
float DistanceSquared(const ZeroVector3 &a, const ZeroVector3 &b) {
    const ZeroVector3 v = a - b;
    return v.z * v.z + v.y * v.y + v.x * v.x;
}

}  // namespace

CGroupManager::CGroupManager() {
    _strategicData._encounterList.count = 0;
    _strategicData._encounterList.last = nullptr;
    _strategicData._encounterList.first = nullptr;
    // Unset in the original
    _iProxGroupCounter = 0;
    _bDebugDisplay = false;
    _bStrategicDisplay = false;
}

void CGroupManager::Initialize() {
    ClearData();
}

void CGroupManager::ConvertGroupDefinitions() {
    for (auto *pNode = _groupDefList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->ConvertToCores();
}

CGroupManager::~CGroupManager() {
    ClearData();
}

void CGroupManager::Update(float fElapsedTime) {
    _strategicData.UpdateWeights(fElapsedTime);
    // The groups' own part (UpdateStrategicBrain) is empty in the original
}

CGroupManager &CGroupManager::Get() {
    return fsw::Once([]() -> auto & {
        static CGroupManager Manager;
        return Manager;
    });
}

void CGroupManager::ClearData() {
    _groupList.DeleteAll();
    _groupDefList.DeleteAll();
    _iProxGroupCounter = 0;
    _bDebugDisplay = false;
    _bStrategicDisplay = false;
}

void CGroupManager::Shutdown() {
    ClearData();
}

bool CGroupManager::GroupDefContainsCore(CCore *pCore, CRC crcGroupName) {
    if (!pCore || !crcGroupName.GetCRC())
        return false;
    CGroupDefinition *pDefinition = GetGroupDefinition(crcGroupName);
    return pDefinition && pDefinition->ContainsCore(pCore);
}

CGroup *CGroupManager::FormProximityGroup(const ZeroVector3 &vPosition, CRC cFaction) {
    ZeroList<CCore *> memberList;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pCore = pNode->info->_pCore;
        if (pCore->_cFaction != cFaction || pCore->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        const ZeroVector3 v = vPosition - pNode->info->GetFeetPos();
        if (std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) < PROXIMITY_GROUP_RADIUS)
            memberList.Append(pCore);
    }
    const CRC cName = GetProximityGroupName();
    return memberList.GetCount() > 0 ? CreateGroup(cName, memberList) : nullptr;
}

CRC CGroupManager::GetProximityGroupName() {
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "_ProxGroup_%d", _iProxGroupCounter++);
    return CRC(buffer);
}

void CGroupManager::GiveOrder(CRC crcGroupName, const CGroupOrder &order) {
    CGroup *pGroup = nullptr;
    switch (order._eOrderType) {
    case CGroupOrder::ORDER_MP_CURRENT_HOLD:
        pGroup = CSpawnManager::Get().GetCore(order._cTargetSoldier)->_pCurrentGroup;
        break;
    case CGroupOrder::ORDER_MP_FORM_FOLLOW: {
        CCore *pCore = CSpawnManager::Get().GetCore(order._cTargetSoldier);
        const ZeroVector3 vPosition = GetSoldier(pCore)->GetFeetPos();
        pGroup = FormProximityGroup(vPosition, pCore->_cFaction);
        break;
    }
    case CGroupOrder::ORDER_MP_CURRENT_SOLO: {
        CCore *pCore = CSpawnManager::Get().GetCore(order._cTargetSoldier);
        pCore->DetachFromGroup();
        pCore->GiveOrder(order);
        return;
    }
    default:
        pGroup = CreateGroup(crcGroupName);
        break;
    }
    if (pGroup)
        pGroup->GiveOrder(order);
}

CGroupDefinition::CGroupDefinition() {
    _coreList.count = 0;
    _coreList.last = nullptr;
    _coreList.first = nullptr;
    _CRCList.count = 0;
    _CRCList.last = nullptr;
    _CRCList.first = nullptr;
    _bChanged = false;
}

void CGroupDefinition::ConvertToCores() {
    for (auto *pNode = _CRCList.GetFirst(); pNode; pNode = pNode->next) {
        if (CCore *pCore = CSpawnManager::Get().GetCore(pNode->info))
            _coreList.Append(pCore);
    }
    _CRCList.RemoveAll();
}

void CGroupDefinition::AddCharacterCRC(CRC cName) {
    _CRCList.Append(cName);
}

void CGroupDefinition::AddCore(CCore *pCore) {
    if (!pCore)
        return;
    _bChanged = true;
    _coreList.Append(pCore);
}

void CGroupDefinition::RemoveCore(CCore *pCore) {
    if (!pCore)
        return;
    _bChanged = true;
    _coreList.Remove(pCore);
}

void CGroupDefinition::RemoveAll() {
    _bChanged = true;
    _coreList.RemoveAll();
}

void CGroupDefinition::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteBit(_bChanged);
        if (_bChanged)
            LoadSave_PtrList(_coreList, pStream, pass);
        pStream->WriteBit(_bFireteam);
    } else if (pass == LSP_LINK_LOAD) {
        _bChanged = pStream->ReadBit();
        if (_bChanged) {
            _coreList.RemoveAll();
            LoadSave_PtrList(_coreList, pStream, pass);
        }
        _bFireteam = pStream->ReadBit();
    }
}

bool CGroupDefinition::ContainsCore(CCore *pCore) {
    if (!pCore)
        return false;
    for (auto *pNode = _coreList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info == pCore)
            return true;
    }
    return false;
}

CGroup *CGroupManager::GetGroup(CRC crcGroupName) {
    for (auto iter = _groupList.GetHead(); iter; ++iter) {
        if ((*iter)->_crcGroupName == crcGroupName)
            return *iter;
    }
    return nullptr;
}

CGroup *CGroupManager::CreateGroup(CRC crcGroupName) {
    CGroup *pNewGroup = nullptr;
    for (auto iter = _groupDefList.GetHead(); iter; ++iter) {
        CGroupDefinition *pDefinition = *iter;
        if (pDefinition->_crcGroupName != crcGroupName)
            continue;
        for (auto *pNode = pDefinition->_coreList.GetFirst(); pNode; pNode = pNode->next) {
            CCore *pCore = pNode->info;
            CAIVehicle *pVehicle = pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
            if (pVehicle) {
                // A vehicle makes no group, it is told the name
                pVehicle->GetVehicle()->_crcGroup = crcGroupName;
                HUDFacade::SoldierSpawned(pCore, false);
                return nullptr;
            }
            pCore->DetachFromGroup();
        }
        pNewGroup = GetGroup(crcGroupName);
        if (!pNewGroup) {
            pNewGroup = new CGroup(crcGroupName, pDefinition->_bFireteam);
            _groupList.Append(pNewGroup);
        }
        for (auto *pNode = pDefinition->_coreList.GetFirst(); pNode; pNode = pNode->next)
            pNode->info->AttachToGroup(pNewGroup);
    }
    return pNewGroup;
}

CGroup *CGroupManager::CreateGroup(CRC crcGroupName, ZeroList<CCore *> &memberList) {
    for (auto memberIter = memberList.GetHead(); memberIter; ++memberIter)
        (*memberIter)->DetachFromGroup();
    CGroup *pNewGroup = new CGroup(crcGroupName, false);
    _groupList.Append(pNewGroup);
    for (auto memberIter = memberList.GetHead(); memberIter; ++memberIter)
        (*memberIter)->AttachToGroup(pNewGroup);
    return pNewGroup;
}

CGroupDefinition *CGroupManager::CreateGroupDefinition(CRC cName) {
    if (CGroupDefinition *pExisting = GetGroupDefinition(cName))
        return pExisting;
    CGroupDefinition *pDef = new CGroupDefinition;
    pDef->_crcGroupName = cName;
    _groupDefList.Append(pDef);
    return pDef;
}

CGroupDefinition *CGroupManager::GetGroupDefinition(CRC cName) {
    for (auto iter = _groupDefList.GetHead(); iter; ++iter) {
        if ((*iter)->_crcGroupName == cName)
            return *iter;
    }
    return nullptr;
}

bool CGroupManager::GroupAtMissionArea(CRC crcGroup) {
    CGroup *pGroup = GetGroup(crcGroup);
    return pGroup && pGroup->AtMissionArea();
}

CAITeam *CGroupManager::FindTeamByGroup(CGroup *pGroup) {
    return pGroup ? pGroup->GetTeam() : nullptr;
}

CAITeam *CGroupManager::FindTeamByGroup(CRC crcGroupName) {
    if (CGroup *pGroup = GetGroup(crcGroupName)) {
        if (CAITeam *pTeam = pGroup->GetTeam())
            return pTeam->GetRoot();
    }
    CGroupDefinition *pDefinition = GetGroupDefinition(crcGroupName);
    if (!pDefinition || pDefinition->_coreList.GetCount() < 1)
        return nullptr;
    CCore *pCore = pDefinition->_coreList.GetFirst()->info;
    if (pCore->_pActor && pCore->_pActor->GetVehiclePtr())
        return nullptr;
    CHumanScript *pScript = pCore->GetHumanScript();
    if (pScript && pScript->_pActor && pScript->_pActor->GetTeam())
        return pScript->_pActor->GetTeam()->GetRoot();
    return nullptr;
}

void CGroupManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteI32(_groupList.GetCount());
        for (auto it = _groupList.GetHead(); it; ++it)
            pStream->WriteCRC((*it)->_crcGroupName);
        break;
    case LSP_TYPE_LOAD:
        for (int count = static_cast<int>(pStream->ReadI32()); count > 0; count--) {
            CGroupDefinition *pDefinition = GetGroupDefinition(pStream->ReadCRC());
            _groupList.Append(new CGroup(pDefinition->_crcGroupName, pDefinition->_bFireteam));
        }
        break;
    default:
        for (auto groupDefIt = _groupDefList.GetHead(); groupDefIt; ++groupDefIt)
            (*groupDefIt)->LoadSave(pStream, pass);
        for (auto groupIt = _groupList.GetHead(); groupIt; ++groupIt)
            (*groupIt)->LoadSave(pStream, pass);
        break;
    }
}

void CGroupManager::PostPublicMessage(CGroupMessage &newMsg) {
    for (auto *pNode = _groupList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->_Blackboard.AddMessage(newMsg);
}

CGroup::CGroup(CRC crcGroupName, bool bIsFireteam) {
    _fBrainUpdateCounter = 0.0f;
    _crcGroupName = crcGroupName;
    _bFireteam = bIsFireteam;
}

CRC CGroup::GetNameCRC() {
    return _crcGroupName;
}

CAITeam *CGroup::GetTeam() {
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if (CAIActor *pActor = (*iter)->_pActor) {
            if (CAITeam *pTeam = pActor->GetTeam())
                return pTeam;
        }
    }
    return nullptr;
}

void CGroup::AddMember(CRC crcMemberName) {
    CCore *pCore = CSpawnManager::Get().GetCore(crcMemberName);
    if (!MemberExists(pCore))
        _memberList.Append(pCore);
}

void CGroup::RemoveMemeber(CRC crcMemberName) {
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if ((*iter)->_cCoreName == crcMemberName) {
            _memberList.Remove(iter);
            return;
        }
    }
}

bool CGroup::MemberExists(CCore *pCore) {
    if (!pCore)
        return false;
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if (*iter == pCore)
            return true;
    }
    return false;
}

void CGroup::GiveOrder(const CGroupOrder &order) {
    _currentOrder = order;
    _Brain.SetStrategicEncounter(order._cStrategicEncounter);
    for (auto iter = _memberList.GetHead(); iter; ++iter)
        (*iter)->GiveOrder(_currentOrder);
}

bool CGroup::CheckAllThreatsCE(float fMinCE, float fMaxCE) {
    // The original walks the threats of the members and looks at nothing
    return true;
}

bool CGroup::AtMissionArea() {
    bool bAtArea = false;
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        CScript *pScript = (*iter)->_pScript;
        if (!pScript)
            continue;
        if (CGroupMemberScript *pMember = (*iter)->GetHumanScript()->GetGroupMemberScript()) {
            if (!pMember->AtMissionArea())
                return false;
        }
        bAtArea = true;
    }
    return bAtArea;
}

int CGroup::GetGroupSize() {
    return _memberList.count;
}

int CGroup::GetUnitCountAtLocation(const ZeroVector3 &vPosition) {
    int iCount = 0;
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if ((*iter)->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        const ZeroVector3 vDifference = vPosition - (*iter)->_pActor->GetFeetPos();
        if (vDifference.z * vDifference.z + vDifference.x * vDifference.x < 4.0f)
            iCount++;
    }
    return iCount;
}

int CGroup::UnitsCloserToPosition(CCore *pUnit, const ZeroVector3 &vPosition) {
    int iCount = 0;
    const float fDistance = DistanceSquared(pUnit->_pActor->GetFeetPos(), vPosition);
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if ((*iter)->_coreState == CCore::CSTATE_ACTIVE && *iter != pUnit &&
                DistanceSquared(vPosition, (*iter)->_pActor->GetFeetPos()) < fDistance)
            iCount++;
    }
    return iCount;
}

int CGroup::UnitsFurtherFromPosition(CCore *pUnit, const ZeroVector3 &vPosition) {
    int iCount = 0;
    const float fDistance = DistanceSquared(pUnit->_pActor->GetFeetPos(), vPosition);
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if ((*iter)->_coreState == CCore::CSTATE_ACTIVE && *iter != pUnit &&
                fDistance < DistanceSquared(vPosition, (*iter)->_pActor->GetFeetPos()))
            iCount++;
    }
    return iCount;
}

int CGroup::UnitsAttackingAlpha() {
    return 0;
}

int CGroup::UnitsAttackingBeta() {
    return 0;
}

int CGroup::UnitsMoving() {
    int iCount = 0;
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if ((*iter)->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        CAISoldier *pSoldier = GetSoldier(*iter);
        if (pSoldier && pSoldier->_bMoving)
            iCount++;
    }
    return iCount;
}

ZeroVector3 CGroup::GetAveragePosition() {
    ZeroVector3 vAveragePosition(0.0f, 0.0f, 0.0f);
    float fCount = 0.0f;
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        CAISoldier *pSoldier = GetSoldier(*iter);
        if (!pSoldier || pSoldier->IsOut())
            continue;
        CHumanScript *pScript = static_cast<CHumanScript *>((*iter)->_pScript);
        const CGroupOrder currentOrder((*iter)->_currentOrder);
        float fWeight = 1.0f;
        if (currentOrder._eOrderType == CGroupOrder::ORDER_FOLLOW ||
                currentOrder._eOrderType == CGroupOrder::ORDER_MP_FORM_FOLLOW || currentOrder._cIdle == CRC("Follow")) {
            // A group that follows goes by its human player
            fWeight = pScript->_eController == CEntityScript::CONTROLLER_HUMAN ? 3.0f
                    : pScript->_eController == CEntityScript::CONTROLLER_COMPUTER ? 0.1f
                                                                               : 0.0f;
        }
        const ZeroVector3 vPosition = pScript->GetPosition();
        vAveragePosition.x += vPosition.x * fWeight;
        vAveragePosition.y += vPosition.y * fWeight;
        vAveragePosition.z += vPosition.z * fWeight;
        fCount += fWeight;
    }
    if (fCount > 0.0f) {
        const float fScale = 1.0f / fCount;
        vAveragePosition.x = fScale * vAveragePosition.x;
        vAveragePosition.y = fScale * vAveragePosition.y;
        vAveragePosition.z = vAveragePosition.z * fScale;
    }
    return vAveragePosition;
}

CAIActor *CGroup::GetGroupTarget(CCore *pUnit) {
    CAIActor *pTarget = nullptr;
    const ZeroVector3 vUnitPosition = pUnit->_pActor->GetFeetPos();
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        if ((*iter)->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        CAIActor *pActor = (*iter)->_pActor;
        // The original never lowers the limit: the last member's threat wins
        if (std::sqrt(DistanceSquared(pActor->GetFeetPos(), vUnitPosition)) >= 99999.0f && pTarget)
            continue;
        CAIThreat *pThreat = pActor->_ThreatTracker.ChooseThreat();
        if (pThreat && pThreat->_Radius == 0.0f && !pThreat->_bTargetLost)
            pTarget = pThreat->_pActor->_pActor;
    }
    return pTarget;
}

bool CGroup::PositionTaken(CCore *pUnit, const ZeroVector3 &vPosition, float fSearchRadius) {
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        CCore *pMember = *iter;
        if (!pMember->_pActor || pMember->_pActor->IsOut() || pMember == pUnit)
            continue;
        const ZeroVector3 vMember = pMember->_pActor->GetFeetPos();
        const float x = vPosition.x - vMember.x, z = vPosition.z - vMember.z;
        if (std::sqrt(z * z + x * x) < fSearchRadius)
            return true;
    }
    return false;
}

bool CGroup::OfficerPresent() {
    for (auto iter = _memberList.GetHead(); iter; ++iter) {
        CCore *pMember = *iter;
        if (pMember->_coreState != CCore::CSTATE_ACTIVE || GetSoldier(pMember)->IsOut())
            continue;
        if (pMember->_pScript && static_cast<CHumanScript *>(pMember->_pScript)->IsOfficer())
            return true;
    }
    return false;
}

CRC CGroup::GetGroupName() {
    return _crcGroupName;
}

bool CGroup::IsCentralized() {
    return _bFireteam;
}

void CGroup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    LoadSave_PtrList(_memberList, pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        pStream->WriteI32(_memberList.GetCount());
        for (auto *pNode = _memberList.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info->_cCoreName);
        break;
    case LSP_LINK_LOAD:
        _memberList.RemoveAll();
        for (int count = static_cast<int>(pStream->ReadI32()); count > 0; count--)
            _memberList.Append(CSpawnManager::Get().GetCore(pStream->ReadCRC()));
        break;
    case LSP_SAVE: pStream->WriteF32(_fBrainUpdateCounter); break;
    case LSP_LOAD: _fBrainUpdateCounter = pStream->ReadF32(); break;
    default: break;
    }
}

CGroup::CGroup() {
    _fBrainUpdateCounter = 0.0f;  // inlined
    _bFireteam = false;
}

void CGroup::UpdateStrategicBrain(float fElapsedTime) {}

void CGroup::DebugRender(ZeroCamera *) {
    // inlined
}

const ZeroList<CCore *> &CGroup::GetMemberList() {
    return _memberList;
}

CGroupBrain &CGroup::GetBrain() {
    return _Brain;  // inlined
}

CGroupBlackboard &CGroup::GetBlackboard() {
    return _Blackboard;  // inlined
}

void CGroupManager::DebugRender(ZeroCamera *) {
    // inlined
}

bool CGroupManager::GroupDefinitionExists(CRC cName) {
    return GetGroupDefinition(cName) != nullptr;  // inlined
}

CStrategicData &CGroupManager::GetStrategicData() {
    return _strategicData;  // inlined
}

const ZeroList<CGroupDefinition *> &CGroupManager::GetGroupDefinitionList() {
    return _groupDefList;  // inlined
}

const ZeroList<CGroup *> &CGroupManager::GetGroupList() {
    return _groupList;
}

bool CGroupDefinition::IsFireTeam() {
    return _bFireteam;  // inlined
}

CRC CGroupDefinition::GetName() {
    return _crcGroupName;  // inlined
}

const ZeroList<CCore *> &CGroupDefinition::GetCoreList() {
    return _coreList;
}

void CGroupDefinition::SetFireTeam(bool value) {
    _bFireteam = value;  // inlined
}

void CGroupDefinition::SetName(CRC crcGroupName) {
    _crcGroupName = crcGroupName;  // inlined
}

}  // namespace fswth
