#include "fswth/script/CMultiplayerGameManager.h"

#include <cstdio>

#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CCapturableSpawnNode.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"
#include "fswth/script/gameplayobjects/CExplosiveObject.h"
#include "fswth/script/gameplayobjects/CExplosiveTarget.h"
#include "fswth/script/gameplayobjects/CFlagObject.h"
#include "fswth/script/gameplayobjects/CFlagStand.h"
#include "fswth/script/gameplayobjects/CGameplayTimer.h"
#include "fswth/script/gameplayobjects/CKOH_Hill.h"
#include "fswth/script/gameplayobjects/CManualTriggerActivator.h"
#include "fswth/script/gameplayobjects/CScoreZone.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/gameplayobjects/CUseEmplacedWeapon.h"
#include "fswth/script/mpgamemodules/CGM_Capture.h"
#include "fswth/script/mpgamemodules/CGM_Explosives.h"
#include "fswth/script/mpgamemodules/CGM_KOH.h"
#include "fswth/script/mpgamemodules/CMPGameModule.h"
#include "fswth/script/shadowobjects/CShadowSoldier.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

template <class T>
static T *Create(CMultiplayerGameManager &kManager) {
    T *pObject = new T(kManager._baseObjectList.GetCount());
    pObject->_bCreatedDuringPakLoad = kManager._bPakLoading;
    kManager._baseObjectList.Append(pObject);
    return pObject;
}

// Messages are for a game with others in it
static bool InNetGame() {
    const auto eState = CNetManager::Get()._state;
    return eState == MULTIPLAYER_GAME_STATE_IN_GAME || eState == MULTIPLAYER_GAME_STATE_IN_LOBBY ||
            eState == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC;
}

static const float MP_MESSAGE_DISPLAY_TIME = 3.0f;
[[maybe_unused]] static ZeroColor red = ZeroColor(0xffff0000);
[[maybe_unused]] static ZeroColor lightRed = ZeroColor(0xffff6464);
[[maybe_unused]] static ZeroColor green = ZeroColor(0xff00ff00);
[[maybe_unused]] static ZeroColor lightGreen = ZeroColor(0xff64ff64);
[[maybe_unused]] static ZeroColor blue = ZeroColor(0xff0000ff);
[[maybe_unused]] static ZeroColor lightBlue = ZeroColor(0xff6464ff);
[[maybe_unused]] static ZeroColor black = ZeroColor(0xff000000);
[[maybe_unused]] static ZeroColor white = ZeroColor(0xffffffff);
[[maybe_unused]] static ZeroColor grey = ZeroColor(0xff808080);
[[maybe_unused]] static ZeroColor yellow = ZeroColor(0xffffff00);
[[maybe_unused]] static ZeroColor orange = ZeroColor(0xffff8014);
[[maybe_unused]] static ZeroColor purple = ZeroColor(0xffff32ff);

CMultiplayerGameManager::CMultiplayerGameManager() {
    _szPublicMessage[0] = '0';
    _fMessageDisplayCounter = 0.0f;
    _bRender = false;
    _bPakLoading = true;
}

CMultiplayerGameManager::~CMultiplayerGameManager() {
    Cleanup();
}

void CMultiplayerGameManager::Cleanup() {
    _moduleList.DeleteAll();
    _baseObjectList.DeleteAll();
    _bPakLoading = true;
    _bRender = false;
    _szPublicMessage[0] = '0';
}

void CMultiplayerGameManager::ResetGame() {
    for (auto *pNode = _moduleList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->Reset();
}

void CMultiplayerGameManager::Update(float fElapsedTime) {
    for (auto *node = _moduleList.GetFirst(); node; node = node->next)
        node->info->Update(fElapsedTime);
    for (auto *node = _baseObjectList.GetFirst(); node; node = node->next)
        node->info->Update(fElapsedTime);
    _fMessageDisplayCounter -= fElapsedTime;
}

void CMultiplayerGameManager::AddCaptureModule(int iObjectsAtStart, int iObjectsToWin, ZeroList<CRC> &startPositions, CRC cScorePositions, CRC cPickupCin, CRC cTrigPickup, CRC cTrigDrop, CRC cTrigCap, bool bCaptureOnCollection, bool bDespawnOnCapture, bool bNoDrop, CRC cCarriedMsg, CRC cCollectedMsg, CRC cCapturedMsg, CRC cDroppedMsg, CRC cCaptureCountMsg, bool bShowDroppedObjective, bool bShowScoreObjective, CRC cDroppedObjectiveMsg, CRC cScoreObjectiveMsg) {
    auto *pModule = new CGM_Capture(this, iObjectsAtStart, iObjectsToWin, startPositions, cScorePositions, cPickupCin,
            cTrigPickup, cTrigDrop, cTrigCap, bCaptureOnCollection, bDespawnOnCapture, bNoDrop, cCarriedMsg,
            cCollectedMsg, cCapturedMsg, cDroppedMsg, cCaptureCountMsg, bShowDroppedObjective, bShowScoreObjective,
            cDroppedObjectiveMsg, cScoreObjectiveMsg);
    _moduleList.Append(pModule);
    pModule->Reset();
}

CGM_Explosives *CMultiplayerGameManager::AddExplosiveModule() {
    auto *pModule = new CGM_Explosives(this);
    _moduleList.Append(pModule);
    return pModule;
}

void CMultiplayerGameManager::DisplayMessage(const char *pMsg) {
    if (!pMsg)
        return;
    std::snprintf(_szPublicMessage, sizeof(_szPublicMessage), "%s", pMsg);
    _fMessageDisplayCounter = MP_MESSAGE_DISPLAY_TIME;
}

void CMultiplayerGameManager::ProcessMPSetupCommand(int32_t iMPCommand) {
    switch (iMPCommand) {
    case 0:
        ResetGame();
        break;
    case 1:
        _bRender = !_bRender;
        break;
    case 3: {
        CExplosiveObject *pBomb = CreateExplosiveObject();
        pBomb->SetPosition(ZeroVector3(-50.0f, 0.5f, 60.0f));
        pBomb->SetDropped();
        pBomb->Arm(10.0f, nullptr);
        break;
    }
    case 4: {
        ZeroList<CRC> winnerList;
        winnerList.Append(CUIPlayerManager::Get()._players[0]._factionName);
        CDefaultScript::Get().EndGame(CRC(), CRC(), 0, 1.0f, nullptr, winnerList, CRC(), false);
        break;
    }
    case 6:
        CUIPlayerManager::Get()._bHasHostEnded = true;
        CScoreManager::Get()._bGameAborted = true;
        CScoreManager::Get()._bWantDisplay = true;
        break;
    default:
        break;
    }
}

CFlagObject *CMultiplayerGameManager::CreateFlagObject() {
    return Create<CFlagObject>(*this);
}

CFlagStand *CMultiplayerGameManager::CreateFlagStand() {
    return Create<CFlagStand>(*this);
}

CContainerObject *CMultiplayerGameManager::CreateContainerObject() {
    return Create<CContainerObject>(*this);
}

CScoreZone *CMultiplayerGameManager::CreateScoreZone() {
    return Create<CScoreZone>(*this);
}

CCapturableSpawnNode *CMultiplayerGameManager::CreateCapturableSpawnNode() {
    return Create<CCapturableSpawnNode>(*this);
}

CManualTriggerActivator *CMultiplayerGameManager::CreateManualTriggerActivator() {
    return Create<CManualTriggerActivator>(*this);
}

CExplosiveObject *CMultiplayerGameManager::CreateExplosiveObject() {
    return Create<CExplosiveObject>(*this);
}

CExplosiveTarget *CMultiplayerGameManager::CreateExplosiveTarget() {
    return Create<CExplosiveTarget>(*this);
}

CSoldierStorage *CMultiplayerGameManager::CreateSoldierStorage() {
    return Create<CSoldierStorage>(*this);
}

CShadowSoldier *CMultiplayerGameManager::CreateShadowSoldier() {
    return Create<CShadowSoldier>(*this);
}

CUseEmplacedWeapon *CMultiplayerGameManager::CreateUseEmplacedWeapon() {
    return Create<CUseEmplacedWeapon>(*this);
}

CKOH_Hill *CMultiplayerGameManager::CreateKOH_Hill() {
    return Create<CKOH_Hill>(*this);
}

CGameplayTimer *CMultiplayerGameManager::CreateGameplayTimer() {
    return Create<CGameplayTimer>(*this);
}

CBaseObject *CMultiplayerGameManager::GetGameplayObject(CRC cObjectName) {
    for (auto *pNode = _baseObjectList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_cName == cObjectName)
            return pNode->info;
    return nullptr;
}

CBaseObject *CMultiplayerGameManager::GetGameplayObject(int iID) {
    if (iID < 0)
        return nullptr;
    for (auto *pNode = _baseObjectList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_iID == iID)
            return pNode->info;
    return nullptr;
}

bool CMultiplayerGameManager::CoreHasFlag(CCore *pCore) {
    if (!pCore)
        return false;
    for (auto *pNode = _baseObjectList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_objectType == CBaseObject::FLAG &&
                static_cast<CFlagObject *>(pNode->info)->GetCarrier() == pCore)
            return true;
    return false;
}

void CMultiplayerGameManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE: {
        pStream->WriteBits(_moduleList.GetCount(), 32);
        for (auto *pNode = _moduleList.GetFirst(); pNode; pNode = pNode->next) {
            pStream->WriteBits(pNode->info->_moduleType, 32);
            pNode->info->LoadSave(pStream, LSP_TYPE_SAVE);
        }
        int iCount = 0;
        for (auto *pNode = _baseObjectList.GetFirst(); pNode; pNode = pNode->next)
            iCount += !pNode->info->_bCreatedDuringPakLoad;
        pStream->WriteBits(iCount, 32);
        for (auto *pNode = _baseObjectList.GetFirst(); pNode; pNode = pNode->next)
            if (!pNode->info->_bCreatedDuringPakLoad)
                pStream->WriteBits(pNode->info->_objectType, 32);
        pStream->WriteBits(_baseObjectList.GetCount(), 32);
        break;
    }
    case LSP_TYPE_LOAD:
        for (int iCount = pStream->ReadBits(32); iCount > 0; --iCount) {
            CMPGameModule *pModule = nullptr;
            switch (pStream->ReadBits(32)) {
            case CMPGameModule::EXPLOSIVES:
                pModule = new CGM_Explosives;
                break;
            case CMPGameModule::CAPTURE:
                pModule = new CGM_Capture;
                break;
            case CMPGameModule::KOH:
                pModule = new CGM_KOH;
                break;
            }
            if (pModule) {
                pModule->LoadSave(pStream, LSP_TYPE_LOAD);
                _moduleList.Append(pModule);
            }
        }
        for (int iCount = pStream->ReadBits(32); iCount > 0; --iCount) {
            switch (pStream->ReadBits(32)) {
            case CBaseObject::CONTAINER:
                CreateContainerObject();
                break;
            case CBaseObject::STORAGE:
                CreateSoldierStorage();
                break;
            case CBaseObject::HILL:
                CreateKOH_Hill();
                break;
            case CBaseObject::TIMER:
                CreateGameplayTimer();
                break;
            case CBaseObject::SCORE_ZONE:
                CreateScoreZone();
                break;
            case CBaseObject::CAP_SPAWN:
                CreateCapturableSpawnNode();
                break;
            case CBaseObject::MAN_TRIG_ACT:
                CreateManualTriggerActivator();
                break;
            case CBaseObject::EMPLACED_WEAP:
                CreateUseEmplacedWeapon();
                break;
            case CBaseObject::FLAG_STAND:
                CreateFlagStand();
                break;
            case CBaseObject::FLAG:
                CreateFlagObject();
                break;
            case CBaseObject::EXPLOSIVE_TARGET:
                CreateExplosiveTarget();
                break;
            case CBaseObject::EXPLOSIVE:
                CreateExplosiveObject();
                break;
            }
        }
        pStream->ReadBits(32);
        break;
    case LSP_LINK_SAVE:
        pStream->WriteBits(_baseObjectList.GetCount(), 32);
        break;
    case LSP_LINK_LOAD:
        pStream->ReadBits(32);
        break;
    default:
        return;
    }
    for (auto *pNode = _baseObjectList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->LoadSave(pStream, pass);
}

void CMultiplayerGameManager::DisplayPlayerKilledMsg(CCore *pKiller, CCore *pKilled) {
    DisplayKillMsg(pKiller, pKilled, KILL);
}

void CMultiplayerGameManager::DisplayPlayerSnipedMsg(CCore *pKiller, CCore *pKilled) {
    DisplayKillMsg(pKiller, pKilled, SNIPE);
}

void CMultiplayerGameManager::DisplayPlayerExplodedMsg(CCore *pKiller, CCore *pKilled) {
    DisplayKillMsg(pKiller, pKilled, EXPLODE);
}

void CMultiplayerGameManager::DisplayPlayerTankedMsg(CCore *pKiller, CCore *pKilled) {
    DisplayKillMsg(pKiller, pKilled, TANKED);
}

void CMultiplayerGameManager::DisplayTankDestroyedMsg(CCore *pKiller, CCore *pKilled) {
    DisplayKillMsg(pKiller, pKilled, TANK_DEST);
}

void CMultiplayerGameManager::DisplayKillMsg(CCore *pKiller, CCore *pKilled,
        CMultiplayerGameManager::TMPMsgType msgType) {
    if (!InNetGame() || !pKiller || !pKilled)
        return;
    ZeroWideStrT<80> shooterPlayer, killedPlayer;
    shooterPlayer.Printf(u"%s (%s)", CScoreManager::Get().GetPlayerName(pKiller),
            CScoreManager::Get().GetFactionName(pKiller->_cFaction));
    killedPlayer.Printf(u"%s (%s)", CScoreManager::Get().GetPlayerName(pKilled),
            CScoreManager::Get().GetFactionName(pKilled->_cFaction));
    CRC cKey;
    switch (msgType) {
    case KILL:
        cKey = CRC("code.mp.killed");
        break;
    case SNIPE:
        cKey = CRC("code.mp.sniped");
        break;
    case EXPLODE:
        cKey = CRC("code.mp.explode");
        break;
    case TANKED:
        cKey = CRC("code.mp.tanked");
        break;
    case TANK_DEST:
        cKey = CRC("code.mp.tank_dest");
        break;
    }
    const wchar *players[] = {killedPlayer.GetString(), shooterPlayer.GetString()};
    wchar msgBuffer[256];
    LocationFormatStringArray(msgBuffer, 256, LocationGetString(cKey), players, 2);
    local_players::ForEach([&] { g_HUDMessageTicker->AddString(msgBuffer); });
}

void CMultiplayerGameManager::DisplayFlagMsg(CRC cKey, CCore *pCore) {
    if (!InNetGame() || !pCore || cKey == 0 || cKey == CRC("<None>"))
        return;
    ZeroWideStrT<40> playerName;
    playerName.Printf(u"%s", CScoreManager::Get().GetPlayerName(pCore));
    ZeroWideStrT<256> msgBuffer;
    msgBuffer.Printf(u"%s (%s) %s", playerName.GetString(), CScoreManager::Get().GetFactionName(pCore->_cFaction),
            LocationGetString(cKey));
    local_players::ForEach([&] { g_HUDMessageTicker->AddString(msgBuffer.GetString()); });
}

void CMultiplayerGameManager::Render(ZeroCamera *pCamera) {}

CGM_KOH *CMultiplayerGameManager::AddKOHModule() {
    auto *pModule = new CGM_KOH(this);  // inlined
    _moduleList.Append(pModule);
    return pModule;
}

ZeroList<CBaseObject *> &CMultiplayerGameManager::GetObjectList() {
    return _baseObjectList;  // inlined
}

void CMultiplayerGameManager::DisplayPlayerJoinedFactionMsg(CPlayer *, CRC) {
    UNPORTED("CMultiplayerGameManager::DisplayPlayerJoinedFactionMsg");  // inlined
}

void CMultiplayerGameManager::DisplayPlayerTakesSlotMsg(CPlayer *, CRC) {
    UNPORTED("CMultiplayerGameManager::DisplayPlayerTakesSlotMsg");  // inlined
}

void CMultiplayerGameManager::DisplayHillMsg(CRC, CRC) {
    UNPORTED("CMultiplayerGameManager::DisplayHillMsg");  // inlined
}

void CMultiplayerGameManager::SetPakLoading(bool value) {
    _bPakLoading = value;  // inlined
}

}  // namespace fswth
