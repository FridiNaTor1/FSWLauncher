#include "fswth/objects/CObjectiveManager.h"

#include <cstdio>

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

namespace {

CObjectiveManager::CObjective *GetObjectiveAt(int iIndex) {
    auto &list = CObjectiveManager::Get()._ObjectiveList;
    if (iIndex < 0 || iIndex >= list.GetCount())
        return nullptr;
    auto *pNode = list.GetFirst();
    while (iIndex-- > 0)
        pNode = pNode->next;
    return pNode->info;
}

bool IsSelectable(int iIndex) {
    CObjectiveManager::CObjective *pObjective = GetObjectiveAt(iIndex);
    return pObjective && pObjective->IsObjectiveActive() && pObjective->CanSee(CHUDCmd::Get()._pViewedCore);
}

}  // namespace

[[maybe_unused]] static float maxActiveTimer = 5.0f;

CObjectiveManager &CObjectiveManager::Get() {
    return fsw::Once([]() -> auto & {
        static CObjectiveManager singleton;
        return singleton;
    });
}

void CObjectiveManager::Initialise() {
    _ObjectiveList.RemoveAll();
    _View->_bObjectiveMode = false;
    _View->_bSeenRequest = false;
    _View->_bSeen = false;
}

bool CObjectiveManager::AddObjective(CObjectiveManager::CObjective *pObjective) {
    _ObjectiveList.Append(pObjective);
    return true;
}

bool CObjectiveManager::RemoveObjective(CObjectiveManager::CObjective *pObjective) {
    _ObjectiveList.Remove(pObjective);
    return true;
}

void CObjectiveManager::DeActivateObjective(CRC id) {
    for (auto i = _ObjectiveList.GetHead(); i; ++i) {
        if ((*i)->GetObjectiveID() == id)
            (*i)->SetObjectiveActive(false);
    }
}

void CObjectiveManager::DeActivateAllObjectives() {
    for (auto i = _ObjectiveList.GetHead(); i; ++i)
        (*i)->SetObjectiveActive(false);
}

CObjectiveManager::CObjectiveManager() {
    Initialise();
}

CObjectiveManager::~CObjectiveManager() {}

void CObjectiveManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {}

void CObjectiveManager::Update(float dt) {
    local_players::ForEach([&] { UpdateView(); });
}

void CObjectiveManager::UpdateView() {
    if (GetVisibleButtonCount() && _View->_selectedIndex < 0)
        MoveRight();
    if (_View->_bSeenRequest == _View->_bSeen)
        return;
    if (!_View->_bSeenRequest) {
        _View->_bSeen = false;
        return;
    }
    // The map is seen when the leader kneels with his, and at once when he carries somebody or in a vehicle
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAIActor *pActor = pViewed ? pViewed->_pActor : nullptr;
    if (!pActor)
        return;
    if (pActor->GetTeam() && pActor->GetTeam()->GetRoot() && g_HUD->GetTeam()->_pHUDTeamData) {
        CAITeam *pTeam = g_HUD->GetTeam();
        CAISoldier *pLeader = pTeam->GetLeader();
        if (pLeader && (((pTeam->_pHUDTeamData->_GPS._Vis._Flags & CHUDGPSVis::VISIBLE) && pLeader->IsIdle(IDLE_KNL_MAP)) ||
                               pLeader->IsCarrying())) {
            _View->_bSeen = true;
            return;
        }
    }
    if (pActor->GetVehiclePtr())
        _View->_bSeen = true;
}

void CObjectiveManager::UIInit() {
    int iIndex = 0;
    _View->_selectedIndex = -1;
    for (auto it = _ObjectiveList.GetHead(); it; ++it, iIndex++) {
        if ((*it)->IsObjectiveActive() && (*it)->CanSee(CHUDCmd::Get()._pViewedCore)) {
            _View->_selectedIndex = iIndex;
            return;
        }
    }
}

bool CObjectiveManager::ButtonVisible(unsigned int dt, CUIControl *pControl) {
    const int iIndex = pControl->_pParent ? pControl->_pParent->GetIndexOfChild(pControl) : -1;
    CObjective *pObjective = GetObjectiveAt(iIndex);
    return pObjective && pObjective->IsObjectiveActive();
}

unsigned int CObjectiveManager::GetVisibleButtonCount() {
    unsigned int iCount = 0;
    for (auto it = Get()._ObjectiveList.GetHead(); it; ++it) {
        if ((*it)->IsObjectiveActive())
            iCount++;
    }
    return iCount;
}

void CObjectiveManager::ButtonUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUIInputSystem &input = CUIInputSystem::Get();
    _View->_bObjectiveDone = false;
    if (input.QueryAndClearEvent(CUIInputSystem::eBack) || input.QueryAndClearEvent(CUIInputSystem::eStart))
        _View->_bObjectiveDone = true;
    else if (input.QueryAndClearEvent(CUIInputSystem::eLeft))
        MoveLeft();
    else if (input.QueryAndClearEvent(CUIInputSystem::eRight))
        MoveRight();
}

void CObjectiveManager::MoveLeft() {
    const int iStart = _View->_selectedIndex;
    bool bWrapped = false;
    while (_View->_selectedIndex >= 0 && !(bWrapped && _View->_selectedIndex == iStart)) {
        if (--_View->_selectedIndex < 0) {
            _View->_selectedIndex = _ObjectiveList.GetCount();
            bWrapped = true;
        } else if (IsSelectable(_View->_selectedIndex)) {
            return;
        }
    }
}

void CObjectiveManager::MoveRight() {
    const int iStart = _View->_selectedIndex;
    bool bWrapped = false;
    while (_View->_selectedIndex < _ObjectiveList.GetCount() && !(bWrapped && _View->_selectedIndex == iStart)) {
        if (++_View->_selectedIndex >= _ObjectiveList.GetCount()) {
            _View->_selectedIndex = -1;
            bWrapped = true;
        } else if (IsSelectable(_View->_selectedIndex)) {
            return;
        }
    }
}

CRC CObjectiveManager::GetCurrentObjectiveCRC() {
    CObjective *pObjective = GetObjectiveAt(_View->_selectedIndex);
    return pObjective ? pObjective->GetObjectiveDescription() : CRC(0);
}

CGenericObjective::CGenericObjective() {
    static int iCounter;
    _cDesc = 0;
    _cShortDesc = 0;
    _cGroup = CRC("Any");
    _bActive = false;
    _bSecondary = false;
    _vPos.Set(0.0f, 0.0f, 0.0f);
    _cID = FormGenericObjectName(++iCounter);
}

CRC CGenericObjective::GetObjectiveID() {
    return _cID;
}

ZeroVector3 CGenericObjective::GetObjectivePos() {
    return _vPos;
}

bool CGenericObjective::IsObjectiveActive() {
    return _bActive;
}

void CGenericObjective::SetObjectiveActive(bool bActive) {
    _bActive = bActive;
}

CRC CGenericObjective::GetObjectiveDescription() {
    return _cDesc;
}

CRC CGenericObjective::GetObjectiveShortDescription() {
    return _cShortDesc;
}

CRC CGenericObjective::GetObjectiveGroup() {
    return _cGroup;
}

bool CGenericObjective::IsObjectiveSecondary() {
    return _bSecondary;
}

CRC CGenericObjective::FormGenericObjectName(int iIndex) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%d", iIndex);
    return CRC(CalcLowerCRC(buffer, CRC("GenericObject_").GetCRC()));
}

bool CGenericObjective::CanSee(CCore *pCore) {
    return GetObjectiveGroup() == CRC("Any") || CGroupManager::Get().GroupDefContainsCore(pCore, GetObjectiveGroup());
}

bool CScoreZoneObjective::CanSee(CCore *pCore) {
    return pCore && pCore->_pControllingPlayer && pCore->_pControllingPlayer->_bHasFlag;
}

CObjectiveManager::CObjective *CObjectiveManager::GetObjective(CRC cID) {
    for (auto *pNode = _ObjectiveList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->GetObjectiveID() == cID)
            return pNode->info;
    }
    return nullptr;
}

void CObjectiveManager::RefreshStrings() {
    int iIndex = 1;
    for (auto it = _ObjectiveList.GetHead(); it; ++it, iIndex++) {
        if (!(*it)->CanSee(CHUDCmd::Get()._pViewedCore))
            continue;
        char tempstring[256];
        std::snprintf(tempstring, sizeof(tempstring), "ObjectiveText%d", iIndex);
        CUIDataRegistry::Get().UIRegisterUnicodeString(CRC(tempstring), LocationGetString((*it)->GetObjectiveDescription()));
    }
}

void CObjectiveManager::RequestToBeSeen(bool bSeenRequest, bool bImmediate) {
    if (CReplayManager::Get()._pPlaybackData)
        return;
    _View->_bSeenRequest = bSeenRequest;
    if (bImmediate)
        _View->_bSeen = bSeenRequest;
}

void CGenericObjective::GetObjectiveShortDescription(CRC cShortDesc) {
    _cShortDesc = cShortDesc;  // inlined; sets it, whatever its name says
}

void CGenericObjective::SetObjectivePos(const ZeroVector3 &vPos) {
    _vPos = vPos;  // inlined
}

void CGenericObjective::Activate() {
    _bActive = true;  // inlined
}

void CGenericObjective::Deactivate() {
    _bActive = false;  // inlined
}

void CGenericObjective::SetObjectiveDescription(CRC cDesc) {
    _cDesc = cDesc;  // inlined
}

void CGenericObjective::SetIsSecondary(bool bSecondary) {
    _bSecondary = bSecondary;  // inlined
}

void CGenericObjective::SetObjectiveGroup(CRC cGroup) {
    _cGroup = cGroup;  // inlined
}

const ZeroList<CObjectiveManager::CObjective *> &CObjectiveManager::GetObjectiveList() {
    return _ObjectiveList;  // inlined
}

bool CObjectiveManager::IsObjectiveDone() {
    return _View->_bObjectiveDone;  // inlined
}

void CObjectiveManager::SetObjectiveDone(bool value) {
    _View->_bObjectiveDone = value;  // inlined
}

void CObjectiveManager::SetObjectiveMode(bool value) {
    _View->_bObjectiveMode = value;  // inlined
}

bool CObjectiveManager::GetObjectiveMode() {
    return _View->_bObjectiveMode;  // inlined
}

int CObjectiveManager::GetSelectedIndex() {
    return _View->_selectedIndex;  // inlined
}

bool CObjectiveManager::WantToBeSeen() {
    return _View->_bSeenRequest;  // inlined
}

}  // namespace fswth
