#include "fswth/script/gameplayobjects/CFlagObject.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static const float FLAG_OBJECT_RADIUS = 2.5f;
static const float FLAG_VIEW_RADIUS = 9999.0f;
CRC CFlagObject::ANY_FACTION("ANY_FACTION");
CRC CFlagObject::NO_FACTION("NO_FACTION");

CFlagObject::CFlagObject(int iID) : CPhysicalObject(iID) {
    _objectType = FLAG;
    _iCarrierDeaths = 0;
    _bDeactivateOnDrop = false;
    _bCaptureOnPickup = false;
    _cOwner = ANY_FACTION;
    _bCaptured = false;
    _bShowDroppedObj = false;
}

CFlagObject::~CFlagObject() {
    CFlagObject::RemoveObjectiveMarkers();
}

void CFlagObject::Update(float fElapsedTime) {
    if (!_bActive)
        return;
    CPhysicalObject::Update(fElapsedTime);
    if (CCore *pCore = GetCarrier()) {
        // a carrier who is up keeps the flag; one who died since, or lies on the ground without a ragdoll, loses it
        const bool bUp = pCore->GetAISoldier() && pCore->_iNumberOfDeaths == _iCarrierDeaths &&
                (pCore->GetAISoldier()->_pSoldier->_DmgState != DMG_IMMOBILE || !pCore->GetSoldier() ||
                        (pCore->GetSoldier()->_bUseRagdoll && pCore->GetSoldier()->_pRagdoll));
        if (!bUp)
            SetDropped();
    }
    CCore *pCore = GetCarrier();
    if (pCore && pCore->_pActor)
        _vPosition = pCore->_pActor->GetWorldPos();
}

void CFlagObject::SetParentContainer(CContainerObject *pParent) {
    CPhysicalObject::SetParentContainer(pParent);
    CManualTrigger::SetManualTrigger(_cPickup, true, CRC());
    MovementCursor().RemoveUseObject(this);
    RemoveObjectiveMarkers();
}

void CFlagObject::SetCarrier(CCore *pCarrier) {
    SetParentContainer(pCarrier->_pStorage);
    _iCarrierDeaths = pCarrier->_iNumberOfDeaths;
    CManualTrigger::SetManualTrigger(_cPickup, true, CRC());
    MovementCursor().RemoveUseObject(this);
    RemoveObjectiveMarkers();
}

CCore *CFlagObject::GetCarrier() {
    return _pParentContainer ? _pParentContainer->GetParentCore() : nullptr;
}

int CFlagObject::GetCarrierDeaths() {
    return _iCarrierDeaths;
}

void CFlagObject::SetDropped() {
    CCore *pCore = _pParentContainer->GetParentCore();
    if (pCore && _bActive)
        CScriptManager::Get()._pMPGameManager->DisplayFlagMsg(_cDroppedMsg, pCore);
    CPhysicalObject::SetDropped();
    CManualTrigger::SetManualTrigger(_cDropped, true, CRC());
    if (_bDeactivateOnDrop) {
        Deactivate();
        return;
    }
    RemoveObjectiveMarkers();
    if (_bShowDroppedObj)
        AddObjectiveMarker(GetPosition(), CRC("Any"));
    MovementCursor().RemoveUseObject(this);
    MovementCursor().AddUseObject(this, FLAG_OBJECT_RADIUS, FLAG_VIEW_RADIUS, GetPosition(), true);
}

void CFlagObject::SetDroppedObjectiveMsg(CRC cDroppedObjMsg) {
    _cDroppedObjMsg = cDroppedObjMsg;
    _bShowDroppedObj = true;
}

void CFlagObject::UseObject(CCore *pUser) {
    if (!CanUseObject(pUser))
        return;
    SetCarrier(pUser);
    if (_bCaptureOnPickup)
        SetCaptured();
    else if (CCore *pCore = _pParentContainer->GetParentCore())
        CScriptManager::Get()._pMPGameManager->DisplayFlagMsg(_cCollectedMsg, pCore);
}

bool CFlagObject::CanUseObject(CCore *pUser) {
    return pUser && _bActive && !_pParentContainer && pUser->_eType == CCore::CT_SOLDIER && _cOwner != NO_FACTION &&
            (_cOwner == pUser->_cFaction || _cOwner == ANY_FACTION) &&
            !CScriptManager::Get()._pMPGameManager->CoreHasFlag(pUser);
}

void CFlagObject::SetCaptured() {
    if (!_pParentContainer)
        return;
    if (CCore *pCore = _pParentContainer->GetParentCore())
        CScriptManager::Get()._pMPGameManager->DisplayFlagMsg(_cCapturedMsg, pCore);
    SetParentContainer(nullptr);
    Deactivate();
    CManualTrigger::SetManualTrigger(_cCaptured, true, CRC());
    _bCaptured = true;
}

void CFlagObject::Deactivate() {
    _bActive = false;
    SetParentContainer(nullptr);
    MovementCursor().RemoveUseObject(this);
    RemoveObjectiveMarkers();
}

void CFlagObject::AddObjectiveMarker(const ZeroVector3 &vPosition, CRC cGroup) {
    auto *pObjective = new CGenericObjective;
    pObjective->_bActive = true;
    pObjective->_vPos = vPosition;
    pObjective->_cGroup = cGroup;
    pObjective->_cDesc = _cDroppedObjMsg;
    pObjective->_cShortDesc = _cDroppedObjMsg;
    _objectiveList.Append(pObjective);
    CObjectiveManager::Get().AddObjective(pObjective);
}

void CFlagObject::RemoveObjectiveMarkers() {
    for (auto *pNode = _objectiveList.GetFirst(); pNode; pNode = pNode->next)
        CObjectiveManager::Get().RemoveObjective(pNode->info);
    _objectiveList.DeleteAll();
}

void CFlagObject::SetMPMessages(CRC cCollectedMsg, CRC cCapturedMsg, CRC cDroppedMsg, CRC cCarriedMsg) {
    _cCollectedMsg = cCollectedMsg;
    _cCapturedMsg = cCapturedMsg;
    _cDroppedMsg = cDroppedMsg;
    _cInventoryDescKey = cCarriedMsg;
}

void CFlagObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        for (const CRC &c : {_cPickup, _cDropped, _cCaptured, _cOwner, _cDroppedObjMsg, _cCapturedMsg, _cCollectedMsg,
                     _cDroppedMsg, _cInventoryDescKey})
            pStream->WriteCRC(c);
        pStream->WriteBits(_iCarrierDeaths, 32);
        pStream->WriteBit(_bDeactivateOnDrop);
        pStream->WriteBit(_bCaptureOnPickup);
        pStream->WriteBit(_bCaptured);
        pStream->WriteBit(_bShowDroppedObj);
        break;
    case LSP_TYPE_LOAD:
        for (CRC *p : {&_cPickup, &_cDropped, &_cCaptured, &_cOwner, &_cDroppedObjMsg, &_cCapturedMsg,
                     &_cCollectedMsg, &_cDroppedMsg, &_cInventoryDescKey})
            *p = pStream->ReadCRC();
        _iCarrierDeaths = pStream->ReadBits(32);
        _bDeactivateOnDrop = pStream->ReadBit();
        _bCaptureOnPickup = pStream->ReadBit();
        _bCaptured = pStream->ReadBit();
        _bShowDroppedObj = pStream->ReadBit();
        break;
    case LSP_LINK_SAVE:
        pStream->WriteBits(_objectiveList.GetCount(), 32);
        for (auto *pNode = _objectiveList.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info->GetObjectiveID());
        break;
    case LSP_LINK_LOAD:
        for (int iCount = pStream->ReadBits(32); iCount > 0; --iCount) {
            // the original's test is the wrong way round: it drops the objective it found and keeps the null pointers,
            // which the next save would read
            if (auto *pNewObj = CObjectiveManager::Get().GetObjective(pStream->ReadCRC()))
                _objectiveList.Append(static_cast<CGenericObjective *>(pNewObj));
        }
        if (!_pParentContainer && _bActive)
            MovementCursor().AddUseObject(this, FLAG_OBJECT_RADIUS, FLAG_VIEW_RADIUS, GetPosition(), true);
        break;
    default:
        break;
    }
}

void CFlagObject::SetDroppedTrigger(CRC value) {
    _cDropped = value;  // inlined
}

void CFlagObject::SetPickedUpTrigger(CRC value) {
    _cPickup = value;  // inlined
}

void CFlagObject::SetCaptureTrigger(CRC value) {
    _cCaptured = value;  // inlined
}

void CFlagObject::DeactivateOnDrop(bool value) {
    _bDeactivateOnDrop = value;  // inlined
}

void CFlagObject::CaptureOnPickup(bool value) {
    _bCaptureOnPickup = value;  // inlined
}

void CFlagObject::SetOwner(CRC value) {
    _cOwner = value;  // inlined
}

bool CFlagObject::IsCaptured() {
    return _bCaptured;  // inlined
}

CFlagObject::CFlagObject() {
    _objectType = FLAG;
    _cPickup = CRC();
    _cDropped = CRC();
    _cCaptured = CRC();
    _iCarrierDeaths = 0;
    _bDeactivateOnDrop = false;
    _bCaptureOnPickup = false;
    _cOwner = ANY_FACTION;
    _bCaptured = false;
    _bShowDroppedObj = false;
    _cDroppedObjMsg = CRC();
    _cInventoryDescKey = CRC();
}

CRC CFlagObject::GetDescriptionKey() {
    return CRC("GameObject.Flag");
}

CRC CFlagObject::GetInventoryDescKey() {
    return _cInventoryDescKey;
}

bool CFlagObject::IsDropped() {
    return !GetCarrier() && !_pParentContainer;
}

}  // namespace fswth
