#include "fswth/script/gameplayobjects/CFlagStand.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/gameplayobjects/CFlagObject.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static void Release(CBoxTrigger *&pArea) {
    if (pArea) {
        pArea->RemPassiveRef();
        pArea = nullptr;
    }
}

CFlagStand::CFlagStand() {
    CFlagStand::ClearData();
}

CFlagStand::CFlagStand(int iID) : CContainerObject(iID) {
    CFlagStand::ClearData();
}

void CFlagStand::ClearData() {
    CPhysicalObject::ClearData();
    _cOwner = CRC();
    _pPickupArea = nullptr;
    _pViewArea = nullptr;
    _cPickupArea = CRC();
    _cViewArea = CRC();
    _captureMode = PROXIMITY;
    _cPickupCinematic = CRC();
    _objectType = FLAG_STAND;
    _bCursorSetup = false;
    _cStandActiveTrig = CRC();
    _cObjectAvailableTrig = CRC();
    _fRegenDelay = 0.0f;
    _bRegenOnDrop = false;
    _bRegenOnCap = false;
    _bRegenOnCollect = false;
    _fRegenCounter = 0.0f;
    _bShowDroppedObjective = false;
    _cDroppedObjectiveMsg = CRC();
    _bRegenRequested = false;
    _cCollectedMsg = CRC();
    _cCapturedMsg = CRC();
    _cDroppedMsg = CRC();
    _cCarriedMsg = CRC();
    _cTrigDrop = CRC();
    _cTrigPickup = CRC();
    _bNoDrop = false;
    _bCaptureOnCollection = false;
    _cTrigCap = CRC();
    _pLastFlag = nullptr;
    _pCarrier = nullptr;
    _iCinematicID = -1;
    MovementCursor().RemoveUseObject(this);
}

CFlagStand::~CFlagStand() {
    Release(_pPickupArea);
    Release(_pViewArea);
}

void CFlagStand::Update(float fElapsedTime) {
    if (!_bActive)
        return;
    if (_bRegenRequested) {
        _fRegenCounter -= fElapsedTime;
        if (_fRegenCounter <= 0.0f) {
            GenerateFlag();
            _bRegenRequested = false;
        }
    }
    if (_iCinematicID != -1) {
        bool bWait = false;
        if (!CCinematicManager::Get().FindPlayingOrQueuedCinematic(_iCinematicID, nullptr)) {
            if (!CCinematicManager::Get().WasCinematicKilled(_iCinematicID))
                GetFlag(_pCarrier);
        } else if (_pCarrier && _pCarrier->GetAISoldier()) {
            bWait = !_pCarrier->GetAISoldier()->IsOut();
        }
        if (!bWait) {
            _iCinematicID = -1;
            _pCarrier = nullptr;
        }
    }
    if (_captureMode == PROXIMITY)
        UpdateProximity(fElapsedTime);
    else if (_captureMode == MOVEMENT_CURSOR)
        UpdateMovementCursor(fElapsedTime);
    if (_pLastFlag && _fRegenCounter <= 0.0f &&
            ((_pLastFlag->GetCarrier() && _bRegenOnCollect) || (_pLastFlag->IsDropped() && _bRegenOnDrop) ||
                    (_pLastFlag->_bCaptured && _bRegenOnCap)))
        RequestRegen();
    CManualTrigger::SetManualTrigger(_cObjectAvailableTrig, _inventory.GetCount() > 0, CRC());
}

void CFlagStand::Activate() {
    _bActive = true;
}

void CFlagStand::UpdateProximity(float fElapsedTime) {
    if (_inventory.GetCount() == 0)
        return;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.GetFirst(); pNode; pNode = pNode->next) {
        CAIActor *pActor = pNode->info;
        if (pActor->IsOut() || !_pPickupArea || !_pPickupArea->PointInside(pActor->GetWorldPos(), nullptr) ||
                !FactionAllowed(pActor->_pCore->_cFaction))
            continue;
        // the original goes on with the next man after the flag is gone and reads a null pointer
        auto *pFlag = static_cast<CFlagObject *>(GetFirstObject());
        if (!pFlag)
            return;
        RemoveObject(pFlag);
        pFlag->SetCarrier(pActor->_pCore);
    }
}

void CFlagStand::UpdateMovementCursor(float fElapsedTime) {
    if (_bCursorSetup)
        return;
    Release(_pPickupArea);
    Release(_pViewArea);
    const CTrigger tTempPickupArea = CScriptManager::Get().CreateTrigger(_cPickupArea);
    _pPickupArea = static_cast<CBoxTrigger *>(tTempPickupArea.GetExpression());
    _pPickupArea->AddPassiveRef();
    const CTrigger tTempViewArea = CScriptManager::Get().CreateTrigger(_cViewArea);
    _pViewArea = static_cast<CBoxTrigger *>(tTempViewArea.GetExpression());
    _pViewArea->AddPassiveRef();
    MovementCursor().AddUseObject(this, _pPickupArea, _pViewArea, false);
    _bCursorSetup = true;
}

bool CFlagStand::FactionAllowed(CRC cFaction) {
    return _cOwner == ANY_FACTION || _cOwner == cFaction;
}

void CFlagStand::SetViewArea(CRC cViewArea) {
    _cViewArea = cViewArea;
    MovementCursor().RemoveUseObject(this);
    _bCursorSetup = false;
    _captureMode = MOVEMENT_CURSOR;
}

void CFlagStand::SetPickupArea(CRC cPickupArea) {
    _cPickupArea = cPickupArea;
    MovementCursor().RemoveUseObject(this);
    _bCursorSetup = false;
}

void CFlagStand::SetPickupCinematic(CRC cCin) {
    _cPickupCinematic = cCin;
}

void CFlagStand::SetOwner(CRC cFactionName) {
    _cOwner = cFactionName;
}

void CFlagStand::UseObject(CCore *pUser) {
    if (!pUser || !CanUseObject(pUser) || _cPickupCinematic == 0 || _cPickupCinematic == NO_VALUE)
        return;
    auto *pSetup = new CIncidentalCinematicSetup(pUser, _cPickupCinematic, false, true, false, false, false, false, false,
            false, false, false, false, -1.0f, false, 0, false);
    _iCinematicID = CCinematicManager::Get().StartIncidentalCinematic(pSetup);
    _pCarrier = pUser;
}

void CFlagStand::GetFlag(CCore *pCarrier) {
    if (!pCarrier || !pCarrier->GetAISoldier() || pCarrier->GetAISoldier()->IsOut())
        return;
    auto *pFlag = static_cast<CFlagObject *>(GetFirstObject());
    if (!pFlag)
        return;
    RemoveObject(pFlag);
    pFlag->SetCarrier(pCarrier);
    MVOMacroEvent vo;
    vo._Type = VOMACROEVENT_CAPTUREDITEM;
    vo._pSoldier = pCarrier;
    SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    CScriptManager::Get()._pMPGameManager->DisplayFlagMsg(_cCollectedMsg, pCarrier);
}

bool CFlagStand::CanUseObject(CCore *pUser) {
    return pUser && !CCinematicManager::Get().PlayingOrQueuedCinematicExists(_cPickupCinematic) &&
            !CScriptManager::Get()._pMPGameManager->CoreHasFlag(pUser) && _inventory.GetCount() > 0 &&
            FactionAllowed(pUser->_cFaction);
}

void CFlagStand::SetFlagData(CRC cTrigDrop, CRC cTrigPickup, bool bNoDrop, bool bCaptureOnCollection, CRC cTrigCap, bool bShowDroppedObjective, CRC cDroppedObjectiveMsg, CRC cCollectedMsg, CRC cCapturedMsg, CRC cDroppedMsg, CRC cCarriedMsg) {
    _cTrigDrop = cTrigDrop;
    _cTrigPickup = cTrigPickup;
    _bNoDrop = bNoDrop;
    _bCaptureOnCollection = bCaptureOnCollection;
    _cTrigCap = cTrigCap;
    _bShowDroppedObjective = bShowDroppedObjective;
    _cDroppedObjectiveMsg = cDroppedObjectiveMsg;
    _cCollectedMsg = cCollectedMsg;
    _cCapturedMsg = cCapturedMsg;
    _cDroppedMsg = cDroppedMsg;
    _cCarriedMsg = cCarriedMsg;
}

void CFlagStand::RequestRegen() {
    _fRegenCounter = _fRegenDelay;
    _bRegenRequested = true;
}

void CFlagStand::GenerateFlag() {
    if (_inventory.GetCount() > 0)
        return;
    CFlagObject *pFlag = CScriptManager::Get()._pMPGameManager->CreateFlagObject();
    pFlag->_cOwner = _cOwner;
    pFlag->_cDropped = _cTrigDrop;
    pFlag->_cPickup = _cTrigPickup;
    pFlag->_cCaptured = _cTrigCap;
    pFlag->_bDeactivateOnDrop = _bNoDrop;
    pFlag->Activate();
    pFlag->SetPosition(GetPosition());
    pFlag->_cOwner = _cOwner;
    pFlag->SetMPMessages(_cCollectedMsg, _cCapturedMsg, _cDroppedMsg, _cCarriedMsg);
    if (_bShowDroppedObjective)
        pFlag->SetDroppedObjectiveMsg(_cDroppedObjectiveMsg);
    AddObject(pFlag);
    _pLastFlag = pFlag;
    CManualTrigger::SetManualTrigger(_cStandActiveTrig, true, CRC());
}

void CFlagStand::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CContainerObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        for (const CRC &c : {_cPickupArea, _cViewArea, _cOwner, _cPickupCinematic})
            pStream->WriteCRC(c);
        pStream->WriteBits(_captureMode, 32);
        pStream->WriteBits(_iCinematicID, 32);
        pStream->WriteCRC(_cStandActiveTrig);
        pStream->WriteCRC(_cObjectAvailableTrig);
        pStream->WriteF32(_fRegenDelay);
        pStream->WriteF32(_fRegenCounter);
        for (const CRC &c : {_cTrigDrop, _cTrigPickup, _cTrigCap, _cDroppedObjectiveMsg, _cCollectedMsg, _cCapturedMsg,
                     _cDroppedMsg, _cCarriedMsg})
            pStream->WriteCRC(c);
        for (const bool b : {_bNoDrop, _bCaptureOnCollection, _bShowDroppedObjective, _bRegenOnDrop, _bRegenOnCap,
                     _bRegenOnCollect, _bRegenRequested})
            pStream->WriteBit(b);
        break;
    case LSP_TYPE_LOAD:
        for (CRC *p : {&_cPickupArea, &_cViewArea, &_cOwner, &_cPickupCinematic})
            *p = pStream->ReadCRC();
        _captureMode = static_cast<TFlagCaptureMode>(pStream->ReadBits(32));
        _iCinematicID = pStream->ReadBits(32);
        _cStandActiveTrig = pStream->ReadCRC();
        _cObjectAvailableTrig = pStream->ReadCRC();
        _fRegenDelay = pStream->ReadF32();
        _fRegenCounter = pStream->ReadF32();
        for (CRC *p : {&_cTrigDrop, &_cTrigPickup, &_cTrigCap, &_cDroppedObjectiveMsg, &_cCollectedMsg, &_cCapturedMsg,
                     &_cDroppedMsg, &_cCarriedMsg})
            *p = pStream->ReadCRC();
        for (bool *p : {&_bNoDrop, &_bCaptureOnCollection, &_bShowDroppedObjective, &_bRegenOnDrop, &_bRegenOnCap,
                     &_bRegenOnCollect, &_bRegenRequested})
            *p = pStream->ReadBit();
        _bCursorSetup = false;
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCarrier);
        CLoadSave::SavePtr(pStream, _pPickupArea);
        CLoadSave::SavePtr(pStream, _pViewArea);
        pStream->WriteBits(_pLastFlag ? _pLastFlag->_iID : -1, 32);
        break;
    case LSP_LINK_LOAD:
        _pCarrier = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        _pPickupArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        _pViewArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        // the original forgets these two, though it gives them back like the others
        if (_pPickupArea)
            _pPickupArea->AddPassiveRef();
        if (_pViewArea)
            _pViewArea->AddPassiveRef();
        _pLastFlag = static_cast<CFlagObject *>(
                CScriptManager::Get()._pMPGameManager->GetGameplayObject(static_cast<int>(pStream->ReadBits(32))));
        break;
    default:
        break;
    }
}

void CFlagStand::SetActiveTrig(CRC value) {
    _cStandActiveTrig = value;  // inlined
}

void CFlagStand::SetFlagAvailableTrig(CRC value) {
    _cObjectAvailableTrig = value;  // inlined
}

void CFlagStand::SetRegenDelay(float value) {
    _fRegenDelay = value;  // inlined
}

void CFlagStand::SetRegenOnDrop(bool value) {
    _bRegenOnDrop = value;  // inlined
}

void CFlagStand::SetRegenOnCollect(bool value) {
    _bRegenOnCollect = value;  // inlined
}

void CFlagStand::SetRegenOnCap(bool value) {
    _bRegenOnCap = value;  // inlined
}

CRC CFlagStand::GetDescriptionKey() {
    return CRC("GameObject.FlagStand");
}

}  // namespace fswth
