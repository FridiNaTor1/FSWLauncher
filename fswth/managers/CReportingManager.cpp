#include "fswth/managers/CReportingManager.h"

#include <algorithm>
#include <cstdio>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/gps/CHUDGPSVis.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetState.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

bool gHackReplayDebugGlobal;
CReportingManager *CReportingManager::s_pReportingManager;
int CReportingManager::_uniqueIDs;
ZeroList<CReportButtonData *> CReportingManager::_ButtonData;

CReportButtonData::~CReportButtonData() {
    if (_bUsingBox)
        CReportingManager::RemTriggerRef(_cBoxTrigger);
    CReportingManager::RemTriggerRef(_cTrigger);
    delete _pGroupList;
}

CommandData::CommandData() {
    _orderArea.size.x = 0.0f;
    _orderArea.size.y = 0.0f;
    _orderArea.size.z = 0.0f;
    _bGiveOrder = false;
    _iMoveType = 0;
    _iOrderType = 0;
    _bSetTurret = false;
    _fRotation = 0.0f;
    _bUseOrderArea = false;
}

void CommandData::ClearData() {
    _bGiveOrder = false;
    _iMoveType = 0;
    _iOrderType = 0;
    _bSetTurret = false;
    _fRotation = 0.0f;
    _bUseOrderArea = false;
}

// The vehicle's turret was to turn, but the original only looks the vehicle up
void CommandData::Execute(CRC cTargetSoldier) {
    if (!_bGiveOrder)
        return;
    CGroupOrder order;
    order.ClearData();
    if (_bUseOrderArea) {
        order._bUseSearchArea = true;
        order._searchArea = _orderArea;
    }
    order._crcPath = _cPathName;
    order._eMovementSpeed = static_cast<CGroupOrder::MovementSpeed>(_iMoveType);
    order._eOrderType = static_cast<CGroupOrder::OrderType>(_iOrderType);
    order._cTargetSoldier = cTargetSoldier;
    CGroupManager::Get().GiveOrder(_cGroupName, order);
}

bool CommandData::IsDesyncedCommand() {
    return _bGiveOrder && (_iOrderType == CGroupOrder::ORDER_MP_FORM_FOLLOW ||
            _iOrderType == CGroupOrder::ORDER_MP_CURRENT_HOLD || _iOrderType == CGroupOrder::ORDER_MP_CURRENT_SOLO);
}

void CommandData::GetSyncData(CRC &cTargetSoldier) {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (pCore && pCore->_coreState == CCore::CSTATE_ACTIVE)
        cTargetSoldier = pCore->_cCoreName;
}

static CAITeam *ViewedTeam() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    CAITeam *pTeam = pCore && pCore->_pActor ? pCore->_pActor->GetTeam() : nullptr;
    return pTeam ? pTeam->GetRoot() : nullptr;
}

static CAISoldier *ViewedSoldier() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

// On the vehicle's radio, over the map, or with full hands
static bool AtTheRadio() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (pCore && pCore->_pActor && pCore->_pActor->GetVehiclePtr())
        return true;
    CAITeam *pTeam = ViewedTeam();
    CAISoldier *pLeader = pTeam && pTeam->_pHUDTeamData ? pTeam->GetLeader() : nullptr;
    if (!pLeader)
        return false;
    return pLeader->IsCarrying() || (pTeam->_pHUDTeamData->_GPS._Vis.IsFlag(CHUDGPSVis::VISIBLE) && pLeader->IsIdle(IDLE_KNL_MAP));
}

static CAITeamHandle HandleOf(CAITeam *pTeam) {
    return CAIManager::Get()._teamHandleManager.FindAITeamHandle(pTeam);
}

bool CReportingManager::IsInBox(CReportButtonData *pButton, CTrigger *pTrig) {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier && pSoldier->GetTeam() ? pSoldier->GetTeam()->GetRoot() : nullptr;
    if (!pTeam)
        return false;
    const CAITeamHandle handle = HandleOf(pTeam);
    if (!pButton->_bMustStayInBox && pButton->_bHasSteppedInBox[local_players::Current()])
        return true;
    if (!pTrig)
        return false;
    ZeroList<CCore *> cores = pTrig->GetCoreList();
    for (auto it = cores.GetHead(); it.GetNode(); ++it) {
        CAISoldier *pInside = (*it)->_pActor ? (*it)->_pActor->GetSoldierPtr() : nullptr;
        if (!pInside || !pInside->GetTeam() || pInside->GetTeam()->GetRoot() != pTeam)
            continue;
        if (!pButton->_bAllowAllFireTeams && !pButton->_bMustStayInBox && !pButton->_AllowedTeamList.Find(handle))
            pButton->_AllowedTeamList.Append(handle);
        pButton->_bHasSteppedInBox[local_players::Current()] = true;
        return true;
    }
    return false;
}

void CReportingManager::SetReportingDone(bool bFlag) {
    _View->_bReportingDone = bFlag;
}

void CReportingManager::Update() {
    local_players::ForEach([&] {
        UpdateVisibility();
        if (CNetState::Get()._Flow->_State != NETSTATE_REPORTING)
            _View->_selectedIndex = -1;
        if (_View->_bSeenRequest != _View->_bSeen)
            _View->_bSeen = _View->_bSeenRequest && AtTheRadio();
    });
}

bool CReportingManager::IsVisible() {
    return _View->_visibleReports > 0;
}

void CReportingManager::GetWaypointLists(ZeroList<ZeroVector3> &selectedPoints,
        ZeroList<ZeroVector3> &unselectedPoints) {
    int i = 0;
    for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it, i++)
        if ((*it)->_bVisible[local_players::Current()] && (*it)->_vWaypoint.x < 1e+08f)
            (i == _View->_selectedIndex ? selectedPoints : unselectedPoints).Append((*it)->_vWaypoint);
}

void CReportingManager::Cleanup() {
    _ButtonData.DeleteAll();
    local_players::ForEach([] {
        View &view = *_View;
        view._QueuedCRC = CRC();
        view._bQueuedMessage = false;
        view._QueuedIndex = -1;
        view._bSeenRequest = false;
        view._bSeen = false;
        view._visibleReports = 0;
        view._selectedIndex = -1;
    });
    _uniqueIDs = 0;
}

bool CReportingManager::SyncedVisibilityCheck(CReportButtonData *pButton, bool &bVisible, bool &bDeleted) {
    if (!IsTriggerSet(pButton))
        return true;
    bVisible = false;
    bDeleted = true;
    return false;
}

bool CReportingManager::UnSyncedVisibilityCheck(CReportButtonData *pButton, bool &bVisible, CTrigger *pTrig) {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = ViewedSoldier();
    const auto allowed = [&] {
        if (!pSoldier)
            return false;
        if (pButton->_pGroupList) {
            bool found = false;
            for (auto it = pButton->_pGroupList->GetHead(); it.GetNode() && !found; ++it)
                found = CGroupManager::Get().GroupDefContainsCore(pCore, *it);
            if (!found)
                return false;
        }
        CFactionManager &factions = CFactionManager::Get();
        const CFaction *pFaction = factions.GetFaction(pButton->_cFaction);
        if (pFaction && pFaction != factions.GetFaction(pCore->_pActor))
            return false;
        if (!pButton->_bUsingBox)
            return true;
        return IsInBox(pButton, pTrig) && (pButton->_bAllowAllFireTeams || pButton->_bMustStayInBox ||
                pButton->_AllowedTeamList.Find(HandleOf(pSoldier->GetTeam()->GetRoot())));
    };
    if (allowed())
        return true;
    bVisible = false;
    return false;
}

int CReportingManager::UpdateVisibility() {
    const int before = _View->_visibleReports;
    _View->_visibleReports = 0;
    for (auto it = _ButtonData.GetHead(); it.GetNode();) {
        CReportButtonData *pButton = *it;
        ++it;  // the check may delete the button
        bool bVisible = true, bDeleted = false;
        gHackReplayDebugGlobal = true;
        if (SyncedVisibilityCheck(pButton, bVisible, bDeleted)) {
            CTrigger box;
            if (pButton->_bUsingBox)
                box = CScriptManager::Get().CreateTrigger(pButton->_cBoxTrigger);
            UnSyncedVisibilityCheck(pButton, bVisible, pButton->_bUsingBox ? &box : nullptr);
        }
        gHackReplayDebugGlobal = false;
        if (bDeleted)
            continue;
        pButton->_bVisible[local_players::Current()] = bVisible;
        if (!bVisible)
            continue;
        _View->_visibleReports++;
        if (pButton->_tAddedCinematicState == NOT_PLAYED_YET && !CReplayManager::Get()._pPlaybackData) {
            const CCore *pCore = CHUDCmd::Get()._pViewedCore;
            CNetCommands::Get().SendReportVisibleCommand(pButton->_uniqueID, pCore ? pCore->_cCoreName : CRC());
            pButton->_tAddedCinematicState = SENT_MESSAGE;
        }
    }
    if (!_View->_visibleReports)
        CHUDDPad::Get().SetRadioActive(false, false);
    else if (_View->_visibleReports > before)
        CHUDDPad::Get().SetRadioActive(true, true);
    return _View->_visibleReports;
}

void CReportingManager::RequestToBeSeen(bool bSeenRequest, bool bImmediate) {
    if (bSeenRequest && (CReplayManager::Get()._pPlaybackData || g_HUD->_SpectatorMode != HUD_SPECTATOR_MODE_NONE))
        return;
    _View->_bSeenRequest = bSeenRequest;
    if (bImmediate)
        _View->_bSeen = bSeenRequest;
}

bool CReportingManager::MapVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

static CReportButtonData *Button(int index) {
    if (index < 0)
        return nullptr;
    auto it = CReportingManager::_ButtonData.GetHead();
    while (it.GetNode() && index--)
        ++it;
    return it.GetNode() ? *it : nullptr;
}

void CReportingManager::UIInit() {
    _View->_bReportingDone = false;
    _View->_selectedIndex = -1;
    int i = 0;
    for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it, i++)
        if ((*it)->_bVisible[local_players::Current()]) {
            _View->_selectedIndex = i;
            return;
        }
}

bool CReportingManager::ButtonVisible(unsigned int, CUIControl *pControl) {
    const CReportButtonData *pButton = Button(pControl->GetIndex());
    return pButton && pButton->_bVisible[local_players::Current()];
}

unsigned int CReportingManager::GetVisibleButtonCount() {
    return _View->_visibleReports;
}

// The button there has gone
void CReportingManager::MoveFrom(int index) {
    local_players::ForEach([&] {
        if (index <= _View->_selectedIndex)
            MoveLeft();
    });
}

// Takes the button away when its trigger is set
bool CReportingManager::IsTriggerSet(CReportButtonData *pButton) {
    bool bSet = false;
    if (!pButton->_bRemoveWhenSet)
        return false;
    CManualTrigger::GetManualTrigger(pButton->_cTrigger, bSet);
    if (!bSet)
        return false;
    int index = 0;
    for (auto it = _ButtonData.GetHead(); it.GetNode() && *it != pButton; ++it)
        index++;
    _ButtonData.Remove(pButton);
    delete pButton;
    RefreshStrings();
    MoveFrom(index);
    return true;
}

void CReportingManager::NetActivateReportCinematic(int id, CRC cRoot) {
    for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it) {
        CReportButtonData &button = **it;
        if (button._uniqueID != id || button._tAddedCinematicState == CINEMATIC_PLAYED)
            continue;
        CCinematicManager::Get().StartIncidentalCinematic(new CIncidentalCinematicSetup(
                CSpawnManager::Get().GetCore(cRoot), button._cAddedCinematic, false, true, false, false, false, false,
                false, false, false, false, false, -1.0f, false, '\0', false));
        button._tAddedCinematicState = CINEMATIC_PLAYED;
    }
}

void CReportingManager::NetActivateReport(int id, CRC cTargetSoldier) {
    for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it)
        if ((*it)->_uniqueID == id) {
            CommandData command = (*it)->_CommandData;
            CManualTrigger::SetManualTrigger((*it)->_cTrigger, true, cTargetSoldier);
            command.Execute(cTargetSoldier);
            return;
        }
}

void CReportingManager::MoveLeft() {
    if (_View->_selectedIndex < 0)
        return;
    for (bool bWrapped = false; _ButtonData.GetCount() > 0;) {
        if (--_View->_selectedIndex >= 0) {
            if (Button(_View->_selectedIndex)->_bVisible[local_players::Current()])
                return;
            continue;
        }
        _View->_selectedIndex = _ButtonData.GetCount();
        if (bWrapped)
            return;
        bWrapped = true;
    }
}

void CReportingManager::MoveRight() {
    if (_View->_selectedIndex >= _ButtonData.GetCount())
        return;
    for (bool bWrapped = false; _ButtonData.GetCount() > 0;) {
        if (++_View->_selectedIndex < _ButtonData.GetCount()) {
            if (Button(_View->_selectedIndex)->_bVisible[local_players::Current()])
                return;
            continue;
        }
        _View->_selectedIndex = -1;
        if (bWrapped)
            return;
        bWrapped = true;
    }
}

void CReportingManager::ButtonUpdate(unsigned int, CUIControl *, bool, unsigned int) {
    _View->_bReportingDone = false;
    if (!AtTheRadio())
        return;
    CMenuSystem &menus = CMenuSystem::Get();
    const auto pressed = [&](CUIInputSystem::TEvents event) {
        return menus.QueryAndClearEvent(event, CMenuSystem::eNone);
    };
    if (pressed(CUIInputSystem::eAction) || pressed(CUIInputSystem::eStart)) {
        CReportButtonData *pButton = Button(_View->_selectedIndex);
        if (!pButton)
            return;
        CRC cTargetSoldier;
        pButton->_CommandData.GetSyncData(cTargetSoldier);
        QueueReportNetMessage(pButton->_uniqueID, cTargetSoldier);
        _View->_bReportingDone = true;
    } else if (pressed(CUIInputSystem::eLeft)) {
        MoveLeft();
    } else if (pressed(CUIInputSystem::eRight)) {
        MoveRight();
    }
}

static CReportButtonData *NewButton(CRC cName, CRC cTrigger, bool bRemoveWhenSet, CRC cAddedCinematic,
        const ZeroVector3 *vWaypoint) {
    constexpr float NOWHERE = 1e+10f;
    CReportButtonData *pButton = new CReportButtonData();
    pButton->_uniqueID = CReportingManager::GetUniqueID();
    pButton->_cText = cName;
    pButton->_sText.Set(LocationGetString(cName));
    pButton->_cTrigger = cTrigger;
    pButton->_bRemoveWhenSet = bRemoveWhenSet;
    std::fill(std::begin(pButton->_bVisible), std::end(pButton->_bVisible), true);
    pButton->_cAddedCinematic = cAddedCinematic;
    pButton->_tAddedCinematicState = cAddedCinematic.crc ? NOT_PLAYED_YET : CINEMATIC_PLAYED;
    pButton->_vWaypoint = vWaypoint ? *vWaypoint : ZeroVector3(NOWHERE, NOWHERE, NOWHERE);
    if (cTrigger.crc)
        CReportingManager::AddTriggerRef(cTrigger);
    CReportingManager::_ButtonData.Append(pButton);
    CReportingManager::RefreshStrings();
    return pButton;
}

void CReportingManager::AddReportInBox(CRC cName, CRC cSetTrigger, bool bRemoveWhenSet, ZeroList<CRC> *pGroupList,
        CRC cBoxTrigger, bool bMustStayInBox, bool bGiveToAll, CommandData *pCommandData, CRC cAddedCinematic,
        ZeroVector3 *vWaypoint) {
    CReportButtonData *pButton = NewButton(cName, cSetTrigger, bRemoveWhenSet, cAddedCinematic, vWaypoint);
    pButton->_pGroupList = pGroupList;
    pButton->_bUsingBox = true;
    pButton->_cBoxTrigger = cBoxTrigger;
    pButton->_bMustStayInBox = bMustStayInBox;
    pButton->_bAllowAllFireTeams = bGiveToAll;
    if (pCommandData)
        pButton->_CommandData = *pCommandData;
    AddTriggerRef(cBoxTrigger);
}

void CReportingManager::AddReport(CRC cName, CRC cTrigger, bool bRemoveWhenSet, CRC cFaction, CRC cAddedCinematic,
        ZeroVector3 *vWaypoint) {
    NewButton(cName, cTrigger, bRemoveWhenSet, cAddedCinematic, vWaypoint)->_cFaction = cFaction;
}

void CReportingManager::AddReport(CRC cName, CRC cTrigger, bool bRemoveWhenSet, ZeroList<CRC> *pGroupList,
        CommandData *pCommandData, CRC cAddedCinematic, ZeroVector3 *vWaypoint) {
    CReportButtonData *pButton = NewButton(cName, cTrigger, bRemoveWhenSet, cAddedCinematic, vWaypoint);
    pButton->_pGroupList = pGroupList;
    if (pCommandData)
        pButton->_CommandData = *pCommandData;
}

void CReportingManager::DeleteReport(CRC cName) {
    int index = 0;
    for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it, index++) {
        CReportButtonData *pButton = *it;
        if (pButton->_cText != cName)
            continue;
        _ButtonData.Remove(pButton);
        delete pButton;
        MoveFrom(index);
        RefreshStrings();
        return;
    }
}

// The trigger of the name; those no script made are manual ones and made here
static CExpression *TriggerExpression(const CTrigger &trigger, CRC cTrigger) {
    if (CExpression *pExp = trigger.GetExpression())
        return pExp;
    if (CManualTrigger *pManual = CManualTrigger::FindTrigger(cTrigger))
        return pManual;
    return CManualTrigger::CreateTrigger(false, true, cTrigger).GetExpression();
}

void CReportingManager::AddTriggerRef(CRC cTrigger) {
    const CTrigger trigger = CScriptManager::Get().CreateTrigger(cTrigger);
    if (CExpression *pExp = TriggerExpression(trigger, cTrigger)) {
        pExp->AddActiveRef();
        pExp->AddPassiveRef();
    }
}

void CReportingManager::RemTriggerRef(CRC cTrigger) {
    const CTrigger trigger = CScriptManager::Get().CreateTrigger(cTrigger);
    if (CExpression *pExp = TriggerExpression(trigger, cTrigger)) {
        pExp->RemActiveRef();
        pExp->RemPassiveRef();
    }
}

CReportingManager::CReportingManager() {
}

CRC CReportingManager::GetCurrentReportCRC() {
    const CReportButtonData *pButton = Button(_View->_selectedIndex);
    return pButton ? pButton->_cText : CRC();
}

void CReportingManager::RefreshStrings() {
    int i = 1;
    for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it, i++) {
        char name[32];
        std::snprintf(name, sizeof name, "ReportingText%d", i);
        CUIDataRegistry::Get().UIRegisterUnicodeString(name, (*it)->_sText._buf);
    }
}

void CReportingManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    const auto buttons = [&] {
        for (auto it = _ButtonData.GetHead(); it.GetNode(); ++it)
            (*it)->LoadSave(pStream, pass);
    };
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteI16(static_cast<unsigned short>(_ButtonData.GetCount()));
        buttons();
        break;
    case LSP_TYPE_LOAD:
        for (int left = pStream->ReadI16(); left; left--) {
            CReportButtonData *pButton = new CReportButtonData();
            pButton->LoadSave(pStream, pass);
            _ButtonData.Append(pButton);
        }
        break;
    case LSP_SAVE:
        pStream->WriteI16(static_cast<unsigned short>(_uniqueIDs));
        pStream->WriteBit(_View->_bReportingDone);
        pStream->WriteBit(_View->_bReportingMode);
        pStream->WriteBit(_View->_bQueuedMessage);
        pStream->WriteI16(static_cast<unsigned short>(_View->_QueuedIndex));
        pStream->WriteCRC(_View->_QueuedCRC);
        pStream->WriteBit(_View->_bSeenRequest);
        pStream->WriteBit(_View->_bSeen);
        buttons();
        break;
    case LSP_LOAD:
        _uniqueIDs = pStream->ReadI16();
        _View->_bReportingDone = pStream->ReadBit();
        _View->_bReportingMode = pStream->ReadBit();
        _View->_bQueuedMessage = pStream->ReadBit();
        _View->_QueuedIndex = pStream->ReadI16();
        _View->_QueuedCRC = pStream->ReadCRC();
        _View->_bSeenRequest = pStream->ReadBit();
        _View->_bSeen = pStream->ReadBit();
        buttons();
        RefreshStrings();
        break;
    default:
        break;
    }
}

void CReportButtonData::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _CommandData.LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteCRC(_cTrigger);
        pStream->WriteBit(_bUsingBox);
        pStream->WriteCRC(_cBoxTrigger);
        break;
    case LSP_TYPE_LOAD:
        _cTrigger = pStream->ReadCRC();
        CReportingManager::AddTriggerRef(_cTrigger);
        _bUsingBox = pStream->ReadBit();
        _cBoxTrigger = pStream->ReadCRC();
        if (_bUsingBox)
            CReportingManager::AddTriggerRef(_cBoxTrigger);
        break;
    case LSP_SAVE: {
        pStream->WriteI8(static_cast<unsigned char>(_AllowedTeamList.GetCount()));
        for (auto it = _AllowedTeamList.GetHead(); it.GetNode(); ++it)
            (*it).Save(pStream);
        pStream->WriteI8(static_cast<unsigned char>(_pGroupList ? _pGroupList->GetCount() : 0));
        if (_pGroupList)
            for (auto it = _pGroupList->GetHead(); it.GetNode(); ++it)
                pStream->WriteCRC(*it);
        const int length = str::Len(_sText.GetString()) + 1;
        pStream->WriteI8(static_cast<unsigned char>(length));
        for (int i = 0; i < length; i++) {
            pStream->WriteI8(static_cast<unsigned char>(_sText._buf[i]));
            pStream->WriteI8(static_cast<unsigned char>(_sText._buf[i] >> 8));
        }
        pStream->WriteCRC(_cText);
        pStream->WriteBit(_bRemoveWhenSet);
        pStream->WriteCRC(_cFaction);
        pStream->WriteBit(_bVisible[0]);
        pStream->WriteCRC(_cAddedCinematic);
        pStream->WriteI8(static_cast<unsigned char>(_tAddedCinematicState));
        pStream->WriteVector3(_vWaypoint);
        pStream->WriteBit(_bHasSteppedInBox[0]);
        pStream->WriteBit(_bMustStayInBox);
        pStream->WriteBit(_bAllowAllFireTeams);
        pStream->WriteI16(static_cast<unsigned short>(_uniqueID));
        break;
    }
    case LSP_LOAD: {
        for (int left = pStream->ReadI8(); left; left--) {
            CAITeamHandle handle;
            handle.Load(pStream);
            _AllowedTeamList.Append(handle);
        }
        delete _pGroupList;
        const int groups = pStream->ReadI8();
        _pGroupList = groups ? new ZeroList<CRC>() : nullptr;
        for (int i = 0; i < groups; i++)
            _pGroupList->Append(pStream->ReadCRC());
        wchar text[64] = {};
        const int length = pStream->ReadI8();
        for (int i = 0; i < length; i++) {
            const int low = pStream->ReadI8();
            const wchar c = static_cast<wchar>(low | pStream->ReadI8() << 8);
            if (i < 63)
                text[i] = c;
        }
        _sText.Set(text);
        _cText = pStream->ReadCRC();
        _bRemoveWhenSet = pStream->ReadBit();
        _cFaction = pStream->ReadCRC();
        std::fill(std::begin(_bVisible), std::end(_bVisible), pStream->ReadBit());
        _cAddedCinematic = pStream->ReadCRC();
        _tAddedCinematicState = static_cast<ButtonCinematicState>(pStream->ReadI8());
        _vWaypoint = pStream->ReadVector3();
        std::fill(std::begin(_bHasSteppedInBox), std::end(_bHasSteppedInBox), pStream->ReadBit());
        _bMustStayInBox = pStream->ReadBit();
        _bAllowAllFireTeams = pStream->ReadBit();
        _uniqueID = pStream->ReadI16();
        break;
    }
    default:
        break;
    }
}

void CommandData::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bGiveOrder);
        pStream->WriteCRC(_cGroupName);
        pStream->WriteI8(static_cast<unsigned char>(_iMoveType));
        pStream->WriteI8(static_cast<unsigned char>(_iOrderType));
        pStream->WriteBit(_bUseOrderArea);
        pStream->WriteMatrix(_orderArea);
        pStream->WriteVector3(_orderArea.size);
        pStream->WriteCRC(_cPathName);
        pStream->WriteBit(_bSetTurret);
        pStream->WriteCRC(_cVehicleName);
        pStream->WriteF32(_fRotation);
    } else if (pass == LSP_LOAD) {
        _bGiveOrder = pStream->ReadBit();
        _cGroupName = pStream->ReadCRC();
        _iMoveType = pStream->ReadI8();
        _iOrderType = pStream->ReadI8();
        _bUseOrderArea = pStream->ReadBit();
        _orderArea = pStream->ReadMatrix();
        _orderArea.size = pStream->ReadVector3();
        _cPathName = pStream->ReadCRC();
        _bSetTurret = pStream->ReadBit();
        _cVehicleName = pStream->ReadCRC();
        _fRotation = pStream->ReadF32();
    }
}

CReportingManager &CReportingManager::Get() {
    return *s_pReportingManager;
}

void CReportingManager::Create() {
    s_pReportingManager = new CReportingManager();
}

bool CReportingManager::WantToBeSeen() {
    return _View->_bSeen;
}

bool CReportingManager::AreThereAnyButtons() {
    return _ButtonData.GetCount() > 0;
}

bool CReportingManager::AreThereAnyReportButtons() {
    return _View->_visibleReports > 0;
}

bool CReportingManager::IsReportingDone() {
    return _View->_bReportingDone;  // inlined
}

void CReportingManager::SetReportingMode(bool value) {
    _View->_bReportingMode = value;  // inlined
}

bool CReportingManager::GetReportingMode() {
    return _View->_bReportingMode;  // inlined
}

bool CReportingManager::HasQueuedMessage() {
    return _View->_bQueuedMessage;  // inlined
}

void CReportingManager::GetQueuedMessage(int &index, CRC &core) {
    index = _View->_QueuedIndex;
    core = _View->_QueuedCRC;
    _View->_bQueuedMessage = false;
}

int CReportingManager::GetUniqueID() {
    return ++_uniqueIDs;
}

void CReportingManager::QueueReportNetMessage(int index, CRC core) {
    _View->_bQueuedMessage = true;
    _View->_QueuedIndex = index;
    _View->_QueuedCRC = core;
}

}  // namespace fswth
