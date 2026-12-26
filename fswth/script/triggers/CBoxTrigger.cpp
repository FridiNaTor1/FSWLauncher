#include "fswth/script/triggers/CBoxTrigger.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

// What a box waits for (names of the target types)
enum : uint32_t {
    TARGET_FACTION = 0x4643a299,
    TARGET_GROUP = 0x769a103e,
    TARGET_CHARACTER = 0x77507ffe,
    TARGET_WHOLE_GROUP = 0x9c445fe9,
    TARGET_ANY = 0x9ced8e0d,
    TARGET_VEHICLE = 0xacdd05bb,
};

// Group names that stand for one of the two buddy teams of a fire team: leader and automatic rifleman (A), grenadier and
// rifleman (B)
enum : uint32_t {
    BUDDY_A_ALPHA = 0xd329e950,
    BUDDY_A_BRAVO = 0xbf870b8e,
    BUDDY_A_BOTH = 0xd14ffc37,
    BUDDY_B_ALPHA = 0xd7e8f4e7,
    BUDDY_B_BRAVO = 0xbb461639,
    BUDDY_B_BOTH = 0xd58ee180,
};

// Whom boxes wait for. A hundred and forty of them stand in mission 1, most far from everybody, and they wait for the same few
// groups. So the first one that asks for a group in a pass finds out who it is and in what circle all its men are with theirs
struct Waited {
    uint32_t nPass = 0;
    uint32_t crc = 0;
    CGroupDefinition *pGroup = nullptr;
    CAISquad *pSquad = nullptr;
    bool bSomebody = false, bOdd = false;
    float x = 0.0f, z = 0.0f, reach = 0.0f;

    void Add(CAIActor &Actor, float fRadius) {
        const ZeroVector3 kPos = Actor.GetWorldPos();
        if (!std::exchange(bSomebody, true))
            x = kPos.x, z = kPos.z;
        const float dx = kPos.x - x, dz = kPos.z - z, d = std::sqrt(dx * dx + dz * dz) + fRadius;
        reach = std::max(reach, d);
        bOdd |= !(d < 1.0e6f);  // (no number at all is in every box)
    }
    // No man of it can be in the box, however that is turned: in CircleInside the two then are as far from each other
    bool IsFar(const CBoxTriggerParser &Box) const {
        if (!bSomebody || bOdd)
            return !bSomebody;
        const auto Size = [](const ZeroVector4 &kAxis, float f) { return (std::fabs(kAxis.x) + std::fabs(kAxis.z)) * std::fabs(f); };
        const ZeroMatrix &m = Box._Matrix;
        const float most = (Size(m.front___, Box._Extents.x) + Size(m.up___, Box._Extents.y) + Size(m.right___, Box._Extents.z) + reach) * 1.001f + 0.01f;
        const float dx = m.posit___.x - x, dz = m.posit___.z - z;
        return dx * dx + dz * dz > most * most;
    }
};
constexpr float VEHICLE_RADIUS = 4.0f;
Waited s_Groups[64], s_Factions[8];

// None outside of the pass
Waited *GetWaited(Waited *pTable, size_t nCount, CRC cName, bool &bNew) {
    const uint32_t nPass = CScriptManager::GetPass();
    if (!nPass)
        return nullptr;
    Waited &kWaited = pTable[((cName.crc * 0x9e3779b1u) >> 16) % nCount];
    bNew = kWaited.nPass != nPass || kWaited.crc != cName.crc;
    if (bNew) {
        kWaited = Waited();
        kWaited.nPass = nPass;
        kWaited.crc = cName.crc;
    }
    return &kWaited;
}

const Waited *GetGroup(CRC cName) {
    bool bNew;
    Waited *const pWaited = GetWaited(s_Groups, std::size(s_Groups), cName, bNew);
    if (!pWaited || !bNew)
        return pWaited;
    pWaited->pGroup = CGroupManager::Get().GetGroupDefinition(cName);
    for (auto *node = pWaited->pGroup ? pWaited->pGroup->_coreList.GetFirst() : nullptr; node; node = node->GetNext()) {
        CCore *const pCore = node->info;
        if (pCore->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        if (CAISoldier *const pSoldier = pCore->GetAISoldier())
            pWaited->Add(*pSoldier, pSoldier->_pSoldier->_pPhysics->_cylinderRadius);
        else if (CAIActor *const pActor = pCore->GetAIVehicle())
            pWaited->Add(*pActor, VEHICLE_RADIUS);
    }
    return pWaited;
}

const Waited *GetFaction(CRC cName) {
    bool bNew;
    Waited *const pWaited = GetWaited(s_Factions, std::size(s_Factions), cName, bNew);
    if (!pWaited || !bNew)
        return pWaited;
    CCore *cores[128];
    pWaited->pSquad = CAIManager::Get().GetSquad(cName);
    const int count = pWaited->pSquad ? pWaited->pSquad->GetCoreList(cores, 128) : 0;
    for (int i = 0; i < count; i++)
        if (cores[i]->_coreState != CCore::CSTATE_INACTIVE)
            if (CAISoldier *const pSoldier = cores[i]->GetAISoldier(); pSoldier && !pSoldier->IsOut() && pSoldier->CAIActor::_bActive)
                pWaited->Add(*pSoldier, pSoldier->_pSoldier->_pPhysics->_cylinderRadius);
    return pWaited;
}

}  // namespace

const CRC CBoxTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CBoxTrigger::CreateInstance, "CBoxTrigger");

CTrigger CBoxTrigger::CreateTrigger(CRC cName) {
    return CTrigger(new CBoxTrigger(cName));
}

CBoxTriggerParser *CBoxTrigger::GetParserData() {
    return static_cast<CBoxTriggerParser *>(_pScriptData);
}

void CBoxTrigger::AddActiveRef() {
    CExpression::AddActiveRef();
}

void CBoxTrigger::RemActiveRef() {
    CExpression::RemActiveRef();
}

int CBoxTrigger::AddPassiveRef() {
    return CExpression::AddPassiveRef();
}

int CBoxTrigger::RemPassiveRef() {
    return CExpression::RemPassiveRef();
}

CBoxTrigger::CBoxTrigger(CRC cName) : CTriggerExpression(true), _pData(), _pScriptData(), _pTargetCore() {
    _kID._n = -1;
    SetParser(cName);
}

void CBoxTrigger::SetParser(CRC cName) {
    Clear();
    _cParserName = cName;
    _pScriptData = CScriptManager::Get().GetScriptTrigger(cName);
    const CBoxTriggerParser *pParser = GetParserData();
    _bSticky = pParser->_bSticky;
    _cTargetType = pParser->_cTargetType;
    _cTargetName = pParser->_cTargetName;
    if (_cTargetType == CRC("Character") || _cTargetType == CRC("Vehicle"))
        _pTargetCore = CSpawnManager::Get().GetCore(_cTargetName);
    _pData = nullptr;
}

bool CBoxTrigger::IsBuddyTeamWildcard() {
    switch (_cTargetName.GetCRC()) {
    case BUDDY_A_ALPHA:
    case BUDDY_A_BRAVO:
    case BUDDY_A_BOTH:
    case BUDDY_B_ALPHA:
    case BUDDY_B_BRAVO:
    case BUDDY_B_BOTH: return true;
    default: return false;
    }
}

void CBoxTrigger::GetBuddyTeamSoldiers(ZeroList<CAISoldier *> *teams, int *GDefSize) {
    const uint32_t name = _cTargetName.GetCRC();
    const bool alpha = name != BUDDY_A_BRAVO && name != BUDDY_B_BRAVO;
    const bool both = name == BUDDY_A_BOTH || name == BUDDY_B_BOTH;
    const bool teamA = name == BUDDY_A_ALPHA || name == BUDDY_A_BRAVO || name == BUDDY_A_BOTH;
    if (!IsBuddyTeamWildcard())
        return;
    CFactionManager &factions = CFactionManager::Get();
    CGroupDefinition *groups[2] = {};
    groups[0] = CGroupManager::Get().GetGroupDefinition(alpha ? factions.GetUSAlpha() : factions.GetUSBravo());
    if (both)
        groups[1] = CGroupManager::Get().GetGroupDefinition(factions.GetUSBravo());
    for (int i = 0; i < 2; i++) {
        GDefSize[i] = 0;
        for (auto *node = groups[i] ? groups[i]->_coreList.GetFirst() : nullptr; node; node = node->GetNext()) {
            CAISoldier *pSoldier = node->info->GetAISoldier();
            if (!pSoldier || (teamA ? pSoldier->_Role != CAISoldier::ROLE_TEAMLEADER &&
                                              pSoldier->_Role != CAISoldier::ROLE_AUTORIFLEMAN
                                    : pSoldier->_Role != CAISoldier::ROLE_GRENADIER &&
                                              pSoldier->_Role != CAISoldier::ROLE_RIFLEMAN))
                continue;
            GDefSize[i]++;
            if (!pSoldier->IsOut() && pSoldier->CAIActor::_bActive)
                teams[i].Append(pSoldier);
        }
    }
}

bool CBoxTrigger::IsInBuddyTeam(CAIActor *pActor) {
    ZeroList<CAISoldier *> teams[2];
    int sizes[2] = {};
    GetBuddyTeamSoldiers(teams, sizes);
    CAISoldier *pSoldier = pActor->GetSoldierPtr();
    return pSoldier && (teams[0].Find(pSoldier) || teams[1].Find(pSoldier));
}

bool CBoxTrigger::CheckBuddyTeamWildcard(bool bWholeGroup) {
    ZeroList<CAISoldier *> teams[2];
    int sizes[2] = {};
    GetBuddyTeamSoldiers(teams, sizes);
    bool wholeGroup = false;
    for (int i = 0; i < 2; i++) {
        const int before = _coreList.GetCount();
        for (auto *node = teams[i].GetFirst(); node; node = node->GetNext()) {
            CAISoldier *pSoldier = node->info;
            // The original appends the target core (0 for a group), not the soldier's
            if (pSoldier && !pSoldier->IsOut() && pSoldier->CAIActor::_bActive &&
                    GetParserData()->CircleInside(pSoldier->GetWorldPos(),
                            pSoldier->_pSoldier->_pPhysics->_cylinderRadius))
                _coreList.Append(_pTargetCore);
        }
        if (bWholeGroup && _coreList.GetCount() - before == sizes[i] && sizes[i] > 0)
            wholeGroup = true;
    }
    return bWholeGroup ? wholeGroup : _coreList.GetCount() > 0;
}

bool CBoxTrigger::PointInside(const ZeroVector3 &pos, CAIActor *pActor) {
    if (!_pScriptData || !GetParserData()->PointInside(pos))
        return false;
    if (!pActor)
        return true;
    switch (_cTargetType.GetCRC()) {
    case TARGET_ANY: return true;
    case TARGET_CHARACTER:
    case TARGET_VEHICLE: return pActor->_Label == _cTargetName;
    case TARGET_FACTION: {
        const CFaction *pFaction = CFactionManager::Get().GetFaction(pActor);
        return pFaction && pFaction->_crcFactionName == _cTargetName;
    }
    case TARGET_GROUP: {
        if (IsBuddyTeamWildcard())
            return IsInBuddyTeam(pActor);
        const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(_cTargetName);
        return pGroup && pActor->_pCore && pGroup->_coreList.Find(pActor->_pCore);
    }
    default: return false;
    }
}

float CBoxTrigger::GetHeightDiff(const ZeroVector3 &vPos) {
    return std::fabs(GetParserData()->_Matrix.posit___.y - vPos.y);
}

const CBoxTriggerParser *CBoxTrigger::GetScriptData() const {
    return static_cast<const CBoxTriggerParser *>(_pScriptData);
}

void CBoxTrigger::Clear() {
    _pData = nullptr;
    _pScriptData = nullptr;
    _cTargetName = CRC();
    _cParserName = CRC();
    _coreList.RemoveAll();
    _pTargetCore = nullptr;
}

bool CBoxTrigger::Update(float fDelta) {
    if (!_pScriptData && !_pData)
        return _bFlagged;
    _coreList.RemoveAll();
    switch (_cTargetType.GetCRC()) {
    case TARGET_ANY: return true;
    case TARGET_FACTION: return CheckFaction();
    case TARGET_GROUP: return CheckGroup(false);
    case TARGET_WHOLE_GROUP: return CheckGroup(true);
    case TARGET_CHARACTER: return CheckCharacter();
    case TARGET_VEHICLE: return CheckVehicle();
    default: return false;
    }
}

bool CBoxTrigger::CheckFaction() {
    CCore *cores[128];
    const Waited *const pWaited = GetFaction(_cTargetName);
    const bool bFar = pWaited && pWaited->IsFar(*GetParserData());
    if (bFar && !CScriptManager::s_bCheckConditions)
        return false;
    CAISquad *pSquad = pWaited ? pWaited->pSquad : CAIManager::Get().GetSquad(_cTargetName);
    const int count = pSquad ? pSquad->GetCoreList(cores, 128) : 0;
    for (int i = 0; i < count; i++) {
        CAISoldier *pSoldier = cores[i]->_coreState != CCore::CSTATE_INACTIVE ? cores[i]->GetAISoldier() : nullptr;
        if (pSoldier && !pSoldier->IsOut() && pSoldier->CAIActor::_bActive &&
                GetParserData()->CircleInside(pSoldier->GetWorldPos(), pSoldier->_pSoldier->_pPhysics->_cylinderRadius))
            _coreList.Append(cores[i]);
    }
    if (bFar)
        CScriptManager::Checked(_coreList.GetCount() > 0);
    return _coreList.GetCount() > 0;
}

bool CBoxTrigger::CheckGroup(bool bWholeGroup) {
    if (IsBuddyTeamWildcard())
        return CheckBuddyTeamWildcard(bWholeGroup);
    const Waited *const pWaited = GetGroup(_cTargetName);
    const CGroupDefinition *pGroup = pWaited ? pWaited->pGroup : CGroupManager::Get().GetGroupDefinition(_cTargetName);
    if (!pGroup)
        return false;
    const bool bFar = pWaited && pWaited->IsFar(*GetParserData());
    if (bFar && !CScriptManager::s_bCheckConditions)
        return false;
    int active = 0;
    for (auto *node = pGroup->_coreList.GetFirst(); node; node = node->GetNext()) {
        CCore *pCore = node->info;
        if (pCore->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        active++;
        CAISoldier *pSoldier = pCore->GetAISoldier();
        CAIActor *pActor = pSoldier ? static_cast<CAIActor *>(pSoldier) : pCore->GetAIVehicle();
        const float radius = pSoldier ? pSoldier->_pSoldier->_pPhysics->_cylinderRadius : VEHICLE_RADIUS;
        if (pActor && GetParserData()->CircleInside(pActor->GetWorldPos(), radius) && !pActor->IsOut() &&
                pActor->_bActive)
            _coreList.Append(pCore);
    }
    if (bFar)
        CScriptManager::Checked(_coreList.GetCount() > 0);
    if (bWholeGroup)
        return _coreList.GetCount() == active && active > 0;
    return _coreList.GetCount() > 0;
}

bool CBoxTrigger::CheckCharacter() {
    if (!_pTargetCore || _pTargetCore->_coreState == CCore::CSTATE_INACTIVE)
        return false;
    CAISoldier *pSoldier = _pTargetCore->GetAISoldier();
    if (pSoldier && !pSoldier->IsOut() && pSoldier->CAIActor::_bActive &&
            GetParserData()->CircleInside(pSoldier->GetWorldPos(), pSoldier->_pSoldier->_pPhysics->_cylinderRadius))
        _coreList.Append(_pTargetCore);
    return _coreList.GetCount() > 0;
}

bool CBoxTrigger::CheckVehicle() {
    if (!_pTargetCore || _pTargetCore->_coreState == CCore::CSTATE_INACTIVE)
        return false;
    CAIActor *pActor = _pTargetCore->_pActor;
    if (pActor && pActor->_bActive && !pActor->IsOut() &&
            GetParserData()->CircleInside(pActor->GetWorldPos(), pActor->GetVehiclePtr()->GetVehicle()->GetRadius()))
        _coreList.Append(_pTargetCore);
    return _coreList.GetCount() > 0;
}

void CBoxTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteCRC(_cParserName); break;
    case LSP_LOAD: SetParser(pStream->ReadCRC()); break;
    default: break;
    }
}

CCore *CBoxTrigger::GetCore() const {
    // The one with the highest role; the first of all as long as there is no soldier
    CCore *pBest = nullptr;
    int role = -1;
    for (auto *node = _coreList.GetFirst(); node; node = node->GetNext()) {
        // CheckBuddyTeamWildcard puts 0 into the list
        const CAISoldier *pSoldier = node->info ? node->info->GetAISoldier() : nullptr;
        if (pSoldier && pSoldier->_Role > role) {
            pBest = node->info;
            role = pSoldier->_Role;
        }
        if (!pBest)
            pBest = node->info;
    }
    return pBest;
}

int CBoxTrigger::GetBuddyTeamSize() {
    ZeroList<CAISoldier *> teams[2];
    int sizes[2] = {};
    GetBuddyTeamSoldiers(teams, sizes);
    return sizes[0] + sizes[1];
}

const ZeroList<CCore *> &CBoxTrigger::GetCoreList() const {
    return _coreList;
}

CBoxTrigger::CBoxTrigger() : CTriggerExpression(true), _pData(), _pScriptData(), _pTargetCore() {
    _kID._n = -1;
}

CExpression *CBoxTrigger::CreateInstance(CBitStream *pStream) {
    return new CBoxTrigger();
}

CRC CBoxTrigger::GetTypeID() const {
    return _crcTrigger;
}

uint32_t CBoxTrigger::HashState() const {
    uint32_t hash = CExpression::HashState() ^ static_cast<uint32_t>(_kID._n);
    if (_pData) {
        hash ^= _pData->_crcName.GetCRC();
        for (int i = 0; i < 3; i++)
            hash ^= FloatBits(_pData->_Extents[i]);
        const ZeroMatrix &m = _pData->_Matrix;
        for (const ZeroVector4 *row : {&m.front___, &m.up___, &m.right___, &m.posit___})
            hash ^= FloatBits(row->x) ^ FloatBits(row->y) ^ FloatBits(row->z) ^ FloatBits(row->w);
    }
    return hash;
}

const char *CBoxTrigger::GetDebugName() const {
    return "CBoxTrigger";
}

}  // namespace fswth
