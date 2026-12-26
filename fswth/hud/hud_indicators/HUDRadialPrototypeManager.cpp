#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIBreachManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/hud/hudstate/HUDStateTeamMovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/GameWorld.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

const int32_t nSizesLSPInterpolation = 32;
static constexpr int MAX_TEXT = 64;

// By these names the lists of radial menus find its functions
#define REGISTER_RADIAL_CALLBACK(function, type) \
    static RegisterHUDRadialPrototypeCallback g_register##function(#function, reinterpret_cast<void *>(function), type)
REGISTER_RADIAL_CALLBACK(DefaultVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(HotMoveVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(FaceVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(ReloadVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(CoverVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(FallbackVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(SetFallbackVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickBuddyTeamA1VisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickBuddyTeamA2VisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickBuddyTeamB1VisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickBuddyTeamB2VisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickMoveFireTeamAlphaVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickMoveFireTeamBravoVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickMoveFireTeamCharlieVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickMoveFireTeamDeltaVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamAlphaVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamBravoVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamCharlieVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamDeltaVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamOpForAVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamOpForBVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamOpForCVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamOpForDVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(FireSectorSuppressionVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(FireSectorBuddyTeam1VisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(FireSectorBuddyTeam2VisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(PickFireOrderVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(FragVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(SmokeVisibleCallback, eRadialChoiceVisibleCB);
REGISTER_RADIAL_CALLBACK(DefaultEnterCallback, eRadialEnterCB);
REGISTER_RADIAL_CALLBACK(FireSectorEnterCallback, eRadialEnterCB);
REGISTER_RADIAL_CALLBACK(NoMoveEnterCallback, eRadialEnterCB);
REGISTER_RADIAL_CALLBACK(DefaultExitCallback, eRadialExitCB);
REGISTER_RADIAL_CALLBACK(KeepStateExitCallback, eRadialExitCB);
REGISTER_RADIAL_CALLBACK(PickMoveExitCallback, eRadialExitCB);
REGISTER_RADIAL_CALLBACK(PickMoveFireTeamExitCallback, eRadialExitCB);
REGISTER_RADIAL_CALLBACK(EnabledDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(DisabledDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(NoMoveDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(MoveHotDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(MoveTightDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFragDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickSmokeDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamAlphaDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamBravoDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamCharlieDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamDeltaDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveAlphaDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveBravoDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveCharlieDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveDeltaDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveOpForADefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveOpForBDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveOpForCDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(PickFireTeamMoveOpForDDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(CancelDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(TakeCoverDefaultCallback, eRadialDefaultCB);
REGISTER_RADIAL_CALLBACK(DefaultCancelCallback, eRadialCancelCB);
REGISTER_RADIAL_CALLBACK(PickMoveCancelCallback, eRadialCancelCB);
REGISTER_RADIAL_CALLBACK(DefaultDirectionSetupCallback, eRadialDirectionSetupCB);
REGISTER_RADIAL_CALLBACK(PickMoveTightCallback, eRadialDirectionSetupCB);
REGISTER_RADIAL_CALLBACK(PickMoveHotCallback, eRadialDirectionSetupCB);
REGISTER_RADIAL_CALLBACK(PickMoveDragScoutCallback, eRadialDirectionSetupCB);
REGISTER_RADIAL_CALLBACK(PickMoveSpecialActionCallback, eRadialDirectionSetupCB);
REGISTER_RADIAL_CALLBACK(NoMoveSpecialActionCallback, eRadialDirectionSetupCB);
REGISTER_RADIAL_CALLBACK(DefaultTextCallback, eRadialTextCB);
REGISTER_RADIAL_CALLBACK(FragTextCallback, eRadialTextCB);
REGISTER_RADIAL_CALLBACK(SmokeTextCallback, eRadialTextCB);
REGISTER_RADIAL_CALLBACK(OpforTextACallback, eRadialTextCB);
REGISTER_RADIAL_CALLBACK(OpforTextBCallback, eRadialTextCB);
REGISTER_RADIAL_CALLBACK(OpforTextCCallback, eRadialTextCB);
REGISTER_RADIAL_CALLBACK(OpforTextDCallback, eRadialTextCB);

// The words of a line are apart by blanks, tabs and =,"()
static const char *NextWord() {
    return strtok(nullptr, " =,\"\r\n\t()");
}

static void ReadAction(RadialAction (&list)[8]) {
    for (RadialAction &action : list) {
        if (action._action != CRC())
            continue;
        if (const char *pAction = NextWord()) {
            action._action = CRC(pAction);
            if (const char *pParam = NextWord())
                action._param = CRC(pParam);
        }
        return;
    }
}

// "Select = Action(NAME, PARAM)": only the first action of the line counts
static void ReadSelect(RadialAction (&list)[8]) {
    const char *pWord = NextWord();
    if (pWord && !str::CompareNoCase(pWord, "Action"))
        ReadAction(list);
}

static void ReadDirection(RadialPrototype::RadialDirection &direction, HUDRadialPrototypeManager &manager) {
    while (const char *pItem = NextWord()) {
        if (!str::CompareNoCase(pItem, "Action")) {
            ReadAction(direction._ActionList);
            continue;
        }
        const bool bText = !str::CompareNoCase(pItem, "Text"), bVisible = !str::CompareNoCase(pItem, "Vis");
        const bool bDefault = !str::CompareNoCase(pItem, "Default"), bSetup = !str::CompareNoCase(pItem, "Setup");
        if (!bText && !bVisible && !bDefault && !bSetup)
            continue;
        const char *pValue = NextWord();
        if (!pValue)
            return;
        const bool bTrue = !str::CompareNoCase(pValue, "true");
        PrototypeCallback *pCallback = manager.GetPrototypeCallback(CRC(pValue));
        if (bText && !bTrue) {
            str::Copy(direction._locStr, pValue, sizeof(direction._locStr));
            if (pCallback && pCallback->GetRadialTextCB())
                direction._pTextCB = pCallback->GetRadialTextCB();
        } else if (bVisible && !bTrue) {
            direction._pVisibleCB = pCallback ? pCallback->GetRadialChoiceVisibleCB() : nullptr;
        } else if (bDefault) {
            if (bTrue)
                direction._pDefaultCB = EnabledDefaultCallback;
            else if (!str::CompareNoCase(pValue, "false"))
                direction._pDefaultCB = DisabledDefaultCallback;
            else
                direction._pDefaultCB = pCallback ? pCallback->GetRadialDefaultCB() : nullptr;
        } else if (bSetup) {
            direction._pDirectionSetupCB = pCallback ? pCallback->GetRadialDirectionSetupCB() : nullptr;
        }
    }
}

static CAIActor *ViewedActor() {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    return pViewed ? pViewed->_pActor : nullptr;
}

static CAISoldier *ViewedSoldier() {
    CAIActor *pActor = ViewedActor();
    return pActor ? pActor->GetSoldierPtr() : nullptr;
}

static CAITeam *ViewedRootTeam() {
    CAIActor *pActor = ViewedActor();
    CAITeam *pTeam = pActor ? pActor->GetTeam() : nullptr;
    return pTeam ? pTeam->GetRoot() : nullptr;
}

// A gunner cannot leave the weapon he is behind
static bool IsBehindMountedWeapon(CAISoldier *pSoldier) {
    CWeapon *pWeapon = pSoldier->_pVehicle && pSoldier->_pSoldier && pSoldier->_pSoldier->GetSoldier()
            ? pSoldier->_pSoldier->GetSoldier()->_pCurrentWeapon : nullptr;
    return pWeapon && pWeapon->IsMounted();
}

static bool HasWeaponInHands(CAISoldier *pSoldier) {
    return pSoldier && pSoldier->GetWeapon() && !pSoldier->GetWeapon()->IsMounted();
}

static CFaction *GetLocalFaction() {
    CFactionManager &factions = CFactionManager::Get();
    CFaction *pFaction = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return pFaction ? pFaction : factions.GetFaction(CRC("FirstFaction"));
}

// A buddy team is offered while the cursor is outdoors. A team that has not split counts as if it had: of three men
// one, of four two are in the first half.
static bool IsBuddyTeamVisible(CRC CFaction::*pGroup, int buddyTeam) {
    const CFaction *pFaction = GetLocalFaction();
    if (!pFaction)
        return false;
    CAICell *pCell = MovementCursor()._PresentLocationData._pCell;
    CAITeam *pTeam = CGroupManager::Get().FindTeamByGroup(pFaction->*pGroup);
    if (!pTeam || !pCell || pCell->IsIndoor() || !HUDFacade::IsUserGroup(pFaction->*pGroup, false))
        return false;
    if (pTeam->_bSplit)
        return pTeam->_pBuddyTeams[buddyTeam]->_Soldiers.GetCount() > 0;
    return pTeam->_Soldiers.GetCount() >= 3;
}

static bool IsTeamVisible(CRC CFaction::*pGroup) {
    const CFaction *pFaction = GetLocalFaction();
    return pFaction && HUDFacade::ShowTeamQuery(pFaction->*pGroup, false);
}

static bool IsGroupVisible(CRC CFaction::*pGroup) {
    const CFaction *pFaction = GetLocalFaction();
    return pFaction && HUDFacade::ShowGroupQuery(pFaction->*pGroup, false);
}

static bool IsIndividualVisible(int index) {
    const CCore *pCore = CHUDDPad::Get()._Individuals[index]._pCore;
    CAISoldier *pSoldier = pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    return pSoldier && !pSoldier->IsOut();
}

// Once the buddy teams have moved apart, the viewed one fires alone
static CAITeam *GetFiringTeam() {
    CAITeam *pRoot = ViewedRootTeam();
    return pRoot && pRoot->_bSplit && pRoot->_bBuddiesMoved && ViewedSoldier() ? ViewedSoldier()->GetBuddyTeam()
                                                                              : pRoot;
}

static bool IsFireSectorBuddyTeamVisible(int buddyTeam) {
    CAITeam *pTeam = GetFiringTeam();
    if (!pTeam)
        return false;
    const CAIActor *pLeaderActor = pTeam->_pLeaderAI ? pTeam->_pLeaderAI->_pActor : nullptr;
    CAISoldier *pLeader = pLeaderActor ? const_cast<CAIActor *>(pLeaderActor)->GetSoldierPtr() : nullptr;
    if (pLeader && pLeader->_pCell && pLeader->_pCell->IsIndoor())
        return false;
    CAITeam *pRoot = pTeam->GetRoot();
    if (pRoot->_bSplit && pRoot->_bBuddiesMoved)
        return false;
    if (pRoot->_bSplit)
        return pRoot->_pBuddyTeams[buddyTeam]->_Soldiers.GetCount() > 0;
    return pRoot->_Soldiers.GetCount() >= 3;
}

static int GetGrenadeCount(const CInventory &inventory, AMMO_TYPE type) {
    return (CGameWorld::HasUnlimitedGrenades() ? inventory._MaxCount : inventory._Count)[type];
}

static bool IsGrenadeVisible(AMMO_TYPE type) {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    if (!pTeam || pSoldier->IsVehicleGunner() || pSoldier->IsCarried() || pSoldier->IsCarrying() ||
            pTeam->GetRoot()->GetBuddyTeamDragPtr() || (pSoldier->GetWeapon() && pSoldier->GetWeapon()->IsMounted()) ||
            pTeam->IsBusyAtomic(true))
        return false;
    const CInventory *pInventory = CHUDCmd::Get()._pViewedCore->GetSoldier()->GetInventory();
    return pInventory && GetGrenadeCount(*pInventory, type) > 0;
}

// Sets up the four directions and finds the one that a short press takes
static void EnterDirections(RadialPrototype *prototype) {
    g_HUDRadialMenu->SetEnable(true);
    for (int i = 0; i < HUDRadialMenu::DIR_NUM_DIRS; i++) {
        const RadialPrototype::RadialDirection &direction = prototype->_radialDir[i];
        const HUDRadialMenu::Direction dir = static_cast<HUDRadialMenu::Direction>(i);
        direction._pDirectionSetupCB(prototype, dir);
        if (direction._pDefaultCB(prototype))
            g_HUDRadialMenu->_DefaultDir = dir;
    }
}

static void SetDefaultHUDState() {
    CAIActor *pActor = ViewedActor();
    if (pActor && pActor->GetVehiclePtr())
        g_HUDStateMachine->SetDefaultVehicleState();
    else
        g_HUDStateMachine->SetDefaultTeamState();
}

static void SelectViewedTeamForMove() {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    if (!pTeam)
        return;
    HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    state._TeamSel = pTeam->GetRoot()->FindHandle();
    state._BuddyTeamSel = static_cast<BuddyTeam>(pSoldier->GetBuddyTeamIndex());
}

static CRC GetViewedGroup() {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    return pViewed && pViewed->_pCurrentGroup ? pViewed->_pCurrentGroup->_crcGroupName : CRC();
}

static bool IsViewedIndividual(int index) {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!pViewed)
        return false;
    for (int i = 0; i < 4; i++)
        if (CHUDDPad::Get()._Individuals[i]._pCore == pViewed)
            return i == index;
    return false;
}

static bool IsAnyoneWithoutCover(CAITeam *pTeam) {
    for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAIActor *pActor = pNode->info->_pActor;
        if (CRulesManager::Get().GetTotalCoverage(pActor ? pActor->GetSoldierPtr() : nullptr, nullptr, nullptr, true) ==
                COVERAGE_NONE)
            return true;
    }
    return false;
}

static bool IsLeaderSpawning(CAITeam *pTeam) {
    CAISoldier *pLeader = pTeam->GetLeader();
    CGroupMemberScript *pScript = pLeader ? pLeader->_pCore->GetGroupMemberScript() : nullptr;
    return pScript && (pScript->IsDespawning() || pScript->IsSpawning());
}

static void CopyText(wchar *pszOut, const wchar *pszText) {
    int i = 0;
    for (; i < MAX_TEXT - 1 && pszText[i]; i++)
        pszOut[i] = pszText[i];
    pszOut[i] = 0;
}

// "Frag (3)": more than twenty are not counted
static void SetGrenadeText(const char *pKey, AMMO_TYPE type, wchar *pszOut) {
    ZeroWideStrT<MAX_TEXT> text(LocationGetString(CRC(pKey)));
    CAISoldier *pSoldier = ViewedSoldier();
    CSoldier *pHuman = pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetSoldier() : nullptr;
    if (const CInventory *pInventory = pHuman ? pHuman->GetInventory() : nullptr) {
        const int count = GetGrenadeCount(*pInventory, type);
        if (count <= 20) {
            ZeroWideStrT<8> number;
            number.Printf(u" (%d)", count);
            text.Append(number.GetString());
        }
    }
    CopyText(pszOut, text.GetString());
}

// The letter of the man instead of a text
static void SetLetter(HUDRadialMenu::Direction dir, TIconDisplayType letter, wchar *pszOut) {
    for (HUDStandardIcon &text : g_HUDRadialMenu->_Text[dir]) {
        text._Icon._pTexGroup = CHUDTexGroups::Get().GetTexGroup(letter);
        text.SetShadow(true);
    }
    CopyText(pszOut, u" ");
}

RadialPrototype::RadialPrototype()
    : _pEnterCB(DefaultEnterCallback), _pExitCB(DefaultExitCallback), _pCancelCB(DefaultCancelCallback),
      _Mode(RADIAL_MODE_HOLD), _SelectActionList(), _SelectAlt1ActionList(), _SelectAlt2ActionList(), _radialDir(),
      _defaultDir(HUDRadialMenu::DIR_CENTER), _bButtonMonitor(true), _bDefaultLocked(false), _bOpenLocked(false),
      _bAltLocked(false), _bUnused(0) {
    for (RadialDirection &direction : _radialDir) {
        direction._pVisibleCB = DefaultVisibleCallback;
        direction._pTextCB = DefaultTextCallback;
        direction._pDefaultCB = DisabledDefaultCallback;
        direction._pDirectionSetupCB = DefaultDirectionSetupCallback;
    }
}

RegisterHUDRadialPrototypeCallback::RegisterHUDRadialPrototypeCallback(CRC name, void *pPtr,
        PrototypeCallbackItemType eType) {
    PrototypeCallback callback;
    callback._Name = name;
    callback._pPtr = pPtr;
    callback._eType = eType;
    HUDRadialPrototypeManager::Get().AddNewPrototypeCallback(callback);
}

HUDRadialPrototypeManager &HUDRadialPrototypeManager::Get() {
    static local_players::PerPlayer<HUDRadialPrototypeManager> singleton;
    return *singleton;
}

void HUDRadialPrototypeManager::Setup() {
    ZeroFile file;
    file.OpenFile("xbox_radials.ini", "rb");
    if (!file)
        file.OpenFile("pc_radials.ini", "rb");
    if (!file)
        return;
    static const struct {
        const char *pName;
        HUDRadialMenu::Direction dir;
    } DIRECTIONS[] = {
        {"up", HUDRadialMenu::DIR_UP}, {"right", HUDRadialMenu::DIR_RIGHT}, {"down", HUDRadialMenu::DIR_DOWN},
        {"left", HUDRadialMenu::DIR_LEFT},
    };
    RadialPrototype *pPrototype = nullptr;
    char line[0x100];
    while (!file.Eof()) {
        file.Gets(line, sizeof(line));
        const char *pWord = strtok(line, " =,\"\r\n\t()");
        if (!pWord)
            continue;
        if (!str::CompareNoCase(pWord, "[radial]")) {
            pPrototype = &_PrototypeList.Append()->info;
            continue;
        }
        if (!pPrototype)
            continue;
        for (const auto &direction : DIRECTIONS)
            if (!str::CompareNoCase(pWord, direction.pName))
                ReadDirection(pPrototype->_radialDir[direction.dir], *this);
        if (!str::CompareNoCase(pWord, "Select"))
            ReadSelect(pPrototype->_SelectActionList);
        else if (!str::CompareNoCase(pWord, "SelectAlt1"))
            ReadSelect(pPrototype->_SelectAlt1ActionList);
        else if (!str::CompareNoCase(pWord, "SelectAlt2"))
            ReadSelect(pPrototype->_SelectAlt2ActionList);
        const bool bName = !str::CompareNoCase(pWord, "Name"), bEnter = !str::CompareNoCase(pWord, "Enter");
        const bool bExit = !str::CompareNoCase(pWord, "Exit"), bCancel = !str::CompareNoCase(pWord, "Cancel");
        const bool bMode = !str::CompareNoCase(pWord, "Mode"), bToggle = !str::CompareNoCase(pWord, "Toggle");
        if (!bName && !bEnter && !bExit && !bCancel && !bMode && !bToggle)
            continue;
        const char *pValue = NextWord();
        const CRC value = pValue ? CRC(pValue) : CRC();
        PrototypeCallback *pCallback = GetPrototypeCallback(value);
        if (bName)
            pPrototype->_Name = value;
        else if (bEnter)
            pPrototype->_pEnterCB = pCallback ? pCallback->GetRadialEnterCB() : nullptr;
        else if (bExit)
            pPrototype->_pExitCB = pCallback ? pCallback->GetRadialExitCB() : nullptr;
        else if (bCancel)
            pPrototype->_pCancelCB = pCallback ? pCallback->GetRadialCancelCB() : nullptr;
        else if (bToggle)
            pPrototype->_ToggleRadial = value;
        else if (value == CRC("Hold"))
            pPrototype->_Mode = RADIAL_MODE_HOLD;
        else if (value == CRC("Toggle"))
            pPrototype->_Mode = RADIAL_MODE_TOGGLE;
    }
    // The PC has one menu of moves for both sides, the others one for each
    if (const RadialPrototype *pMove = GetPrototype(CRC("TeamPickMove")); pMove && !GetPrototype(CRC("OpForTeamPickMove"))) {
        RadialPrototype copy = *pMove;
        copy._Name = CRC("OpForTeamPickMove");
        _PrototypeList.Append(copy);
    }
}

void HUDRadialPrototypeManager::Cleanup() {
    _PrototypeList.RemoveAll();
}

RadialPrototype *HUDRadialPrototypeManager::GetPrototype(CRC name) {
    for (auto *pNode = _PrototypeList.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info._Name == name)
            return &pNode->info;
    return nullptr;
}

PrototypeCallback *HUDRadialPrototypeManager::GetPrototypeCallback(CRC name) {
    for (auto *pNode = _CallbackList.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info._Name == name)
            return &pNode->info;
    return nullptr;
}

void HUDRadialPrototypeManager::AddNewPrototypeCallback(PrototypeCallback &prototypeCallback) {
    if (!GetPrototypeCallback(prototypeCallback._Name))
        _CallbackList.Append(prototypeCallback);
}

bool DefaultVisibleCallback(RadialPrototype *prototype) {
    return true;
}

bool HotMoveVisibleCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    if (!pSoldier || pSoldier->IsOut() || !pSoldier->GetTeam() || pSoldier->GetTeam()->_Soldiers.GetCount() <= 1)
        return false;
    const CMovementCursor &cursor = MovementCursor();
    if (cursor._State == CMovementCursor::INACTIVE_ACTST || cursor._CursorType == STAIRS_CURSOR_TYPE)
        return true;
    return Distance(cursor._PresentLocationData._LogicalPos, pSoldier->GetFeetPos()) >=
            CRulesManager::Get().RANGE_HOTMOVE;
}

bool FaceVisibleCallback(RadialPrototype *prototype) {
    return HasWeaponInHands(ViewedSoldier());
}

bool ReloadVisibleCallback(RadialPrototype *prototype) {
    return HasWeaponInHands(ViewedSoldier());
}

bool CoverVisibleCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    return pSoldier && !IsBehindMountedWeapon(pSoldier);
}

bool FallbackVisibleCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    if (!pSoldier || IsBehindMountedWeapon(pSoldier))
        return false;
    const CAITeam *pTeam = pSoldier->GetTeam();
    return pTeam && pTeam->_pHUDTeamData && pTeam->_pHUDTeamData->_FallbackAvailable;
}

bool SetFallbackVisibleCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    if (!pSoldier || IsBehindMountedWeapon(pSoldier))
        return false;
    const CMovementCursor &cursor = MovementCursor();
    if (cursor._CursorType == TEMP_NO_GO_CURSOR_TYPE ||
            cursor._CursorType == PERM_NO_GO_CURSOR_TYPE)
        return false;
    return cursor._State != CMovementCursor::INACTIVE_ACTST || !pSoldier->_bMoving;
}

bool PickBuddyTeamA1VisibleCallback(RadialPrototype *prototype) {
    return IsBuddyTeamVisible(&CFaction::_alphaGroup, 0);
}

bool PickBuddyTeamA2VisibleCallback(RadialPrototype *prototype) {
    return IsBuddyTeamVisible(&CFaction::_alphaGroup, 1);
}

bool PickBuddyTeamB1VisibleCallback(RadialPrototype *prototype) {
    return IsBuddyTeamVisible(&CFaction::_bravoGroup, 0);
}

bool PickBuddyTeamB2VisibleCallback(RadialPrototype *prototype) {
    return IsBuddyTeamVisible(&CFaction::_bravoGroup, 1);
}

bool PickMoveFireTeamAlphaVisibleCallback(RadialPrototype *prototype) {
    return IsTeamVisible(&CFaction::_alphaGroup);
}

bool PickMoveFireTeamBravoVisibleCallback(RadialPrototype *prototype) {
    return IsTeamVisible(&CFaction::_bravoGroup);
}

bool PickMoveFireTeamCharlieVisibleCallback(RadialPrototype *prototype) {
    return IsTeamVisible(&CFaction::_charlieGroup);
}

bool PickMoveFireTeamDeltaVisibleCallback(RadialPrototype *prototype) {
    return IsTeamVisible(&CFaction::_deltaGroup);
}

bool PickFireTeamAlphaVisibleCallback(RadialPrototype *prototype) {
    return IsGroupVisible(&CFaction::_alphaGroup);
}

bool PickFireTeamBravoVisibleCallback(RadialPrototype *prototype) {
    return IsGroupVisible(&CFaction::_bravoGroup);
}

bool PickFireTeamCharlieVisibleCallback(RadialPrototype *prototype) {
    return IsGroupVisible(&CFaction::_charlieGroup);
}

bool PickFireTeamDeltaVisibleCallback(RadialPrototype *prototype) {
    return IsGroupVisible(&CFaction::_deltaGroup);
}

bool PickFireTeamOpForAVisibleCallback(RadialPrototype *prototype) {
    return IsIndividualVisible(0);
}

bool PickFireTeamOpForBVisibleCallback(RadialPrototype *prototype) {
    return IsIndividualVisible(1);
}

bool PickFireTeamOpForCVisibleCallback(RadialPrototype *prototype) {
    return IsIndividualVisible(2);
}

bool PickFireTeamOpForDVisibleCallback(RadialPrototype *prototype) {
    return IsIndividualVisible(3);
}

bool FireSectorSuppressionVisibleCallback(RadialPrototype *prototype) {
    CAITeam *pTeam = GetFiringTeam();
    return pTeam && pTeam->HasSAW(true);
}

// The names are the wrong way round in the original
bool FireSectorBuddyTeam1VisibleCallback(RadialPrototype *prototype) {
    return IsFireSectorBuddyTeamVisible(1);
}

bool FireSectorBuddyTeam2VisibleCallback(RadialPrototype *prototype) {
    return IsFireSectorBuddyTeamVisible(0);
}

bool PickFireOrderVisibleCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier && pSoldier->GetTeam() ? pSoldier->GetTeam()->GetRoot() : nullptr;
    if (!pTeam || (pTeam->_bSplit && pTeam->_bBuddiesMoved))
        return false;
    if (g_HUDStateMachine->_pState != &g_HUDStateMachine->_HUDStateTeamTargetSector)
        return true;
    const CTargetCursor &cursor = CTargetCursor::Get();
    return pTeam->HaveRoomForFullTeamFire(cursor._Pos, cursor._TargetBoxInfo._Center);
}

bool FragVisibleCallback(RadialPrototype *prototype) {
    return IsGrenadeVisible(AMMO_FRAGGRENADE);
}

bool SmokeVisibleCallback(RadialPrototype *prototype) {
    return IsGrenadeVisible(AMMO_SMOKEGRENADE);
}

bool DefaultEnterCallback(RadialPrototype *prototype) {
    EnterDirections(prototype);
    return true;
}

bool FireSectorEnterCallback(RadialPrototype *prototype) {
    if (!ViewedSoldier()) {
        SetDefaultHUDState();
        return false;
    }
    g_HUDRadialMenu->SetEnable(true);
    for (int i = 0; i < HUDRadialMenu::DIR_NUM_DIRS; i++) {
        const RadialPrototype::RadialDirection &direction = prototype->_radialDir[i];
        const HUDRadialMenu::Direction dir = static_cast<HUDRadialMenu::Direction>(i);
        if (!direction._locStr[0])
            continue;
        direction._pDirectionSetupCB(prototype, dir);
        if (direction._pDefaultCB(prototype))
            g_HUDRadialMenu->_DefaultDir = dir;
    }
    return true;
}

bool NoMoveEnterCallback(RadialPrototype *prototype) {
    if (!ViewedActor())
        return false;
    EnterDirections(prototype);
    return true;
}

void DefaultExitCallback(RadialPrototype *prototype) {
    g_HUDRadialMenu->SetEnable(false);
    SetDefaultHUDState();
}

void KeepStateExitCallback(RadialPrototype *prototype) {
    g_HUDRadialMenu->SetEnable(false);
}

void PickMoveExitCallback(RadialPrototype *prototype) {
    HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    if (!state._bLeaveCursorOpen) {
        HUDFacade::ActivateMovementCursor(false);
        state._bStateActive = false;
        const CFaction *pFaction =
                CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
        if (pFaction && pFaction->_bUseSquadInterface) {
            if (CAISoldier *pSoldier = ViewedSoldier())
                CHUDDPad::Get().SetSelectedSoldier(pSoldier->GetStartingRole());
        } else if (CCore *pViewed = CHUDCmd::Get()._pViewedCore) {
            CHUDDPad::Get().SetSelectedIndividual(pViewed, true);
        }
        g_HUDRadialMenu->SetEnable(false);
        g_HUDStateMachine->SetDefaultState();
    }
    state._bLeaveCursorOpen = false;
    SelectViewedTeamForMove();
    g_HUDRadialMenu->SetEnable(false);
}

void PickMoveFireTeamExitCallback(RadialPrototype *prototype) {
    SelectViewedTeamForMove();
    g_HUDRadialMenu->SetEnable(false);
}

bool EnabledDefaultCallback(RadialPrototype *prototype) {
    return true;
}

bool DisabledDefaultCallback(RadialPrototype *prototype) {
    return false;
}

bool NoMoveDefaultCallback(RadialPrototype *prototype) {
    return MovementCursor().GetHighestPriorityUseObjectDescriptionKey(nullptr) == CRC() &&
            !HasWeaponInHands(ViewedSoldier());
}

static const CFaction *GetViewedFaction() {
    const CAIActor *pActor = ViewedActor();
    return pActor ? CFactionManager::Get().GetFaction(pActor->_pCore->_cFaction) : nullptr;
}

bool MoveHotDefaultCallback(RadialPrototype *prototype) {
    const CFaction *pFaction = GetViewedFaction();
    return !pFaction || pFaction->_bMoveHotDefault;
}

bool MoveTightDefaultCallback(RadialPrototype *prototype) {
    const CFaction *pFaction = GetViewedFaction();
    return !pFaction || !pFaction->_bMoveHotDefault;
}

bool PickFragDefaultCallback(RadialPrototype *prototype) {
    return CGrenadeCursor::Get()._GrenadeType == GRENADE_FRAG;
}

bool PickSmokeDefaultCallback(RadialPrototype *prototype) {
    return CGrenadeCursor::Get()._GrenadeType == GRENADE_SMOKE;
}

// Another team than the viewed one that is still in the fight
bool PickTeamDefault(CRC name) {
    const CRC viewed = GetViewedGroup();
    if (HUDFacade::IsUserGroup(viewed, false) && viewed != CRC() && viewed == name &&
            CGroupManager::Get().FindTeamByGroup(viewed))
        return false;
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(name, false);
    if (pTeam && !pTeam->IsOut())
        return true;
    const CCore *pVehicle = HUDFacade::FindUserVehicle(name);
    CAIVehicle *pAIVehicle = pVehicle && pVehicle->_pActor ? pVehicle->_pActor->GetVehiclePtr() : nullptr;
    return pAIVehicle && !pAIVehicle->IsOut();
}

// Of the teams in their order, the first that PickTeamDefault takes
bool PickFireTeamAlphaDefaultCallback(RadialPrototype *prototype) {
    return PickTeamDefault(CFactionManager::Get().GetLocalAlpha());
}

bool PickFireTeamBravoDefaultCallback(RadialPrototype *prototype) {
    return !PickFireTeamAlphaDefaultCallback(prototype) && PickTeamDefault(CFactionManager::Get().GetLocalBravo());
}

bool PickFireTeamCharlieDefaultCallback(RadialPrototype *prototype) {
    CFactionManager &factions = CFactionManager::Get();
    return !PickTeamDefault(factions.GetLocalAlpha()) && !PickTeamDefault(factions.GetLocalBravo()) &&
            PickTeamDefault(factions.GetLocalCharlie());
}

bool PickFireTeamDeltaDefaultCallback(RadialPrototype *prototype) {
    CFactionManager &factions = CFactionManager::Get();
    return !PickTeamDefault(factions.GetLocalAlpha()) && !PickTeamDefault(factions.GetLocalBravo()) &&
            !PickTeamDefault(factions.GetLocalCharlie()) && PickTeamDefault(factions.GetLocalDelta());
}

bool PickFireTeamMoveAlphaDefaultCallback(RadialPrototype *prototype) {
    return GetViewedGroup() == CFactionManager::Get().GetLocalAlpha();
}

bool PickFireTeamMoveBravoDefaultCallback(RadialPrototype *prototype) {
    return GetViewedGroup() == CFactionManager::Get().GetLocalBravo();
}

bool PickFireTeamMoveCharlieDefaultCallback(RadialPrototype *prototype) {
    return GetViewedGroup() == CFactionManager::Get().GetLocalCharlie();
}

bool PickFireTeamMoveDeltaDefaultCallback(RadialPrototype *prototype) {
    return GetViewedGroup() == CFactionManager::Get().GetLocalDelta();
}

bool PickFireTeamMoveOpForADefaultCallback(RadialPrototype *prototype) {
    return IsViewedIndividual(0);
}

bool PickFireTeamMoveOpForBDefaultCallback(RadialPrototype *prototype) {
    return IsViewedIndividual(1);
}

bool PickFireTeamMoveOpForCDefaultCallback(RadialPrototype *prototype) {
    return IsViewedIndividual(2);
}

bool PickFireTeamMoveOpForDDefaultCallback(RadialPrototype *prototype) {
    return IsViewedIndividual(3);
}

bool CancelDefaultCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    return !pSoldier || (pSoldier->GetTeam() && !IsAnyoneWithoutCover(pSoldier->GetTeam()));
}

bool TakeCoverDefaultCallback(RadialPrototype *prototype) {
    CAISoldier *pSoldier = ViewedSoldier();
    return pSoldier && pSoldier->GetTeam() && IsAnyoneWithoutCover(pSoldier->GetTeam());
}

void DefaultCancelCallback(RadialPrototype *prototype) {
    g_HUDRadialMenu->SetEnable(false);
}

void PickMoveCancelCallback(RadialPrototype *prototype) {
    g_HUDStateMachine->_HUDStateTeamMovementCursor._bLeaveCursorOpen = true;
    g_HUDRadialMenu->SetEnable(false);
}

void DefaultDirectionSetupCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir) {
    RadialPrototype::RadialDirection &direction = prototype->_radialDir[dir];
    if (!direction._locStr[0])
        return;
    const bool bVisible = !direction._pVisibleCB || direction._pVisibleCB(prototype);
    if (!bVisible)
        g_HUDRadialMenu->DeselectDir(dir);
    wchar text[MAX_TEXT] = {};
    if (direction._pTextCB)
        direction._pTextCB(prototype, dir, text);
    g_HUDRadialMenu->SetDirOpts(dir, text, direction._ActionList, bVisible);
}

void PickMoveTightCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir) {
    if (!ViewedRootTeam())
        return;
    static RadialAction s_actionList[8] = {{CRC("MOVE_ORDER"), CRC("tight")}};
    g_HUDRadialMenu->_DefaultDir = HUDRadialMenu::DIR_UP;
    const bool bBreach = MovementCursor()._CursorType == STAIRS_CURSOR_TYPE;
    g_HUDRadialMenu->SetDirOpts(dir,
            LocationGetString(bBreach ? "code.radial.move.breachtight" : "code.radial.move.tight"), s_actionList,
            true);
}

void PickMoveHotCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir) {
    const bool bBreach = MovementCursor()._CursorType == STAIRS_CURSOR_TYPE;
    if (!bBreach) {
        const CFaction *pFaction =
                CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
        if (!pFaction || !pFaction->_bUseSquadInterface)
            return;
    }
    if (!ViewedRootTeam())
        return;
    static RadialAction s_actionList[8] = {{CRC("MOVE_ORDER"), CRC("hot")}};
    g_HUDRadialMenu->_DefaultDir = HUDRadialMenu::DIR_UP;
    g_HUDRadialMenu->SetDirOpts(dir, LocationGetString(bBreach ? "code.radial.move.breachhot" : "code.radial.move.hot"),
            s_actionList, true);
}

void PickMoveDragScoutCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir) {
    if (!ViewedRootTeam())
        return;
    CMovementCursor &cursor = MovementCursor();
    CAIActor *pInjured = cursor._pDeadOrInjured ? cursor._pDeadOrInjured->_pActor : nullptr;
    CAISoldier *pSoldier = ViewedSoldier();
    if (pInjured && pInjured->GetSoldierPtr() && pSoldier && pSoldier->GetTeam() && pSoldier->GetTeam()->GetRoot() &&
            !pSoldier->GetTeam()->GetRoot()->GetBuddyTeamDragPtr() && !pSoldier->GetTeam()->AllCarryingDeep()) {
        static RadialAction s_actionList[8] = {{CRC("MOVE_ORDER"), CRC("drag")}};
        const ZeroVector3 pos = cursor._PresentLocationData._LogicalPos;
        const int id = static_cast<int>(cursor.GetHighestPriorityUseObject(pos, ViewedActor()));
        CMultiplayerGameManager *pManager = CScriptManager::Get()._pMPGameManager;
        const CBaseObject *pObject = pManager ? pManager->GetGameplayObject(id) : nullptr;
        // Nobody is dragged to a flag or an explosive
        const bool bEnabled = !pObject || pObject->_objectType < CBaseObject::FLAG_STAND;
        g_HUDRadialMenu->SetDirOpts(dir, LocationGetString("code.radial.move.drag"), s_actionList, bEnabled);
        return;
    }
    if (cursor._CursorType == WINDOW_CURSOR_TYPE)
        return;
    static RadialAction s_actionList[8] = {{CRC("MOVE_ORDER"), CRC("scout")}};
    const bool bEnabled = cursor._CursorType != STAIRS_CURSOR_TYPE;
    if (!bEnabled)
        g_HUDRadialMenu->DeselectDir(dir);
    g_HUDRadialMenu->SetDirOpts(dir, LocationGetString("code.radial.move.scout"), s_actionList, bEnabled);
}

// What there is to do at the cursor, else regrouping a team whose halves are apart
void PickMoveSpecialActionCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir) {
    CAITeam *pTeam = g_HUDStateMachine->_HUDStateTeamMovementCursor._TeamSel.GetAITeam();
    CMovementCursor &cursor = MovementCursor();
    cursor.DetermineCursorType();
    const CRC description = cursor.GetHighestPriorityUseObjectDescriptionKey(nullptr);
    if (!pTeam)
        return;
    if (description != CRC()) {
        static RadialAction s_actionList[8] = {{CRC("MOVE_ORDER"), CRC("special")}};
        g_HUDRadialMenu->SetDirOpts(dir, LocationGetString(description), s_actionList, true);
        return;
    }
    if (cursor._State == CMovementCursor::INACTIVE_ACTST || !pTeam->_bSplit || !pTeam->_bBuddiesMoved)
        return;
    static RadialAction s_actionList[8] = {
        {CRC("SWITCH_MOVE_TEAM"), CRC("Selected")}, {CRC("MOVE_ORDER"), CRC("tight")},
    };
    CAITeam *pFirst = pTeam->_pBuddyTeams[0], *pSecond = pTeam->_pBuddyTeams[1];
    const bool bEnabled = !IsLeaderSpawning(pFirst) && !IsLeaderSpawning(pSecond) && !pFirst->IsOut() &&
            !pSecond->IsOut() && !pTeam->IsBusyAtomic(true);
    if (!bEnabled)
        g_HUDRadialMenu->DeselectDir(dir);
    g_HUDRadialMenu->SetDirOpts(dir, LocationGetString("code.radial.move.regroup"), s_actionList, bEnabled);
}

void NoMoveSpecialActionCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir) {
    PickMoveSpecialActionCallback(prototype, dir);
    if (MovementCursor().GetHighestPriorityUseObjectDescriptionKey(nullptr) != CRC())
        g_HUDRadialMenu->_DefaultDir = dir;
}

void DefaultTextCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    CopyText(pszOut, LocationGetString(CRC(prototype->_radialDir[dir]._locStr)));
}

void FragTextCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    SetGrenadeText("code.radial.targeting.frag", AMMO_FRAGGRENADE, pszOut);
}

void SmokeTextCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    SetGrenadeText("code.radial.targeting.smoke", AMMO_SMOKEGRENADE, pszOut);
}

void OpforTextACallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    SetLetter(dir, HUD_DPAD_ICON_INDIVIDUAL_A, pszOut);
}

void OpforTextBCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    SetLetter(dir, HUD_DPAD_ICON_INDIVIDUAL_B, pszOut);
}

void OpforTextCCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    SetLetter(dir, HUD_DPAD_ICON_INDIVIDUAL_C, pszOut);
}

void OpforTextDCallback(RadialPrototype *prototype, HUDRadialMenu::Direction dir, wchar *pszOut) {
    SetLetter(dir, HUD_DPAD_ICON_INDIVIDUAL_D, pszOut);
}

HUDRadialPrototypeManager::HUDRadialPrototypeManager() = default;

RegisterHUDRadialPrototypeCallback::RegisterHUDRadialPrototypeCallback() = default;

void RadialPrototype::SetOpenLocked(bool value) {
    _bOpenLocked = value;  // inlined
}

void RadialPrototype::SetDefaultLocked(bool value) {
    _bDefaultLocked = value;  // inlined
}

void RadialPrototype::SetAltLocked(bool value) {
    _bAltLocked = value;  // inlined
}

bool RadialPrototype::GetOpenLocked() {
    return _bOpenLocked;  // inlined
}

bool RadialPrototype::GetDefaultLocked() {
    return _bDefaultLocked;  // inlined
}

bool RadialPrototype::GetAltLocked() {
    return _bAltLocked;  // inlined
}

void (*PrototypeCallback::GetRadialDirectionSetupCB())(RadialPrototype *, HUDRadialMenu::Direction) {
    return _eType == eRadialDirectionSetupCB ? reinterpret_cast<void (*)(RadialPrototype *,
            HUDRadialMenu::Direction)>(_pPtr) : nullptr;  // inlined
}

bool (*PrototypeCallback::GetRadialChoiceVisibleCB())(RadialPrototype *) {
    return _eType == eRadialChoiceVisibleCB ?
            reinterpret_cast<bool (*)(RadialPrototype *)>(_pPtr) : nullptr;  // inlined
}

bool (*PrototypeCallback::GetRadialEnterCB())(RadialPrototype *) {
    return _eType == eRadialEnterCB ? reinterpret_cast<bool (*)(RadialPrototype *)>(_pPtr) : nullptr;  // inlined
}

void (*PrototypeCallback::GetRadialExitCB())(RadialPrototype *) {
    return _eType == eRadialExitCB ? reinterpret_cast<void (*)(RadialPrototype *)>(_pPtr) : nullptr;  // inlined
}

bool (*PrototypeCallback::GetRadialDefaultCB())(RadialPrototype *) {
    return _eType == eRadialDefaultCB ? reinterpret_cast<bool (*)(RadialPrototype *)>(_pPtr) : nullptr;  // inlined
}

void (*PrototypeCallback::GetRadialCancelCB())(RadialPrototype *) {
    return _eType == eRadialCancelCB ? reinterpret_cast<void (*)(RadialPrototype *)>(_pPtr) : nullptr;  // inlined
}

void (*PrototypeCallback::GetRadialTextCB())(RadialPrototype *, HUDRadialMenu::Direction, wchar *) {
    return _eType == eRadialTextCB ? reinterpret_cast<void (*)(RadialPrototype *, HUDRadialMenu::Direction,
            wchar *)>(_pPtr) : nullptr;  // inlined
}

HUDRadialPrototypeManager::~HUDRadialPrototypeManager() = default;

}  // namespace fswth
