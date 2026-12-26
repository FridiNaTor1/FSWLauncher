#include "fswth/script/gameplayobjects/CExplosiveTarget.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/gameplayobjects/CExplosiveObject.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static CRC NONE_VALUE("<None>");

CExplosiveTarget::CExplosiveTarget() {
    _pCursorArea = nullptr;
    _pViewArea = nullptr;
    CExplosiveTarget::ClearData();
}

CExplosiveTarget::CExplosiveTarget(int iID) : CPhysicalObject(iID) {
    _pCursorArea = nullptr;
    _pViewArea = nullptr;
    CExplosiveTarget::ClearData();
}

void CExplosiveTarget::ClearData() {
    CPhysicalObject::ClearData();
    _cOwnerFaction = ANY_FACTION;
    _cPlantingCinematic = CRC();
    _cDetonateMsg = CRC();
    _cTargetActiveTrigger = CRC();
    _bUseCountdown = false;
    _iDetonationsReceived = 0;
    _bCanDisarm = false;
    _iDetonationsRequired = 1;
    _fCountdownTimer = 0.0f;
    _objectType = EXPLOSIVE_TARGET;
    _bExplosivesUsed = true;
    _cPlantedMsg = CRC();
    _pBombPlanter = nullptr;
    _bRunToPos = false;
    _iCinematicID = -1;
    _cCursorArea = CRC();
    _cViewArea = CRC();
}

CExplosiveTarget::~CExplosiveTarget() {
    if (_pCursorArea)
        _pCursorArea->RemPassiveRef();
    if (_pViewArea)
        _pViewArea->RemPassiveRef();
}

void CExplosiveTarget::Update(float fElapsedTime) {
    if (!_bActive)
        return;
    CPhysicalObject::Update(fElapsedTime);
    if (_iCinematicID == -1)
        return;
    if (!CCinematicManager::Get().FindPlayingOrQueuedCinematic(_iCinematicID, nullptr)) {
        if (!CCinematicManager::Get().WasCinematicKilled(_iCinematicID))
            PlantBomb(_pBombPlanter);
    } else if (_pBombPlanter && _pBombPlanter->GetAISoldier() && !_pBombPlanter->GetAISoldier()->IsOut()) {
        return;
    }
    _iCinematicID = -1;
    _pBombPlanter = nullptr;
}

void CExplosiveTarget::SetData(int iDetonationsRequired, bool bUseCountdown, float fCountdownTimer, CRC cOwnerFaction, CRC cPlantingCinematic, CRC cDetonateCinematic, CRC cTargetActiveTrigger, bool bExplosivesUsed, CRC cCursorArea, CRC cViewArea, bool bCanDisarm, CRC cTargetDestroyedTrigger, CRC cDetonateReportMsg, CRC cPlantedMsg, bool bRunToPos) {
    _iDetonationsRequired = iDetonationsRequired;
    _bUseCountdown = bUseCountdown;
    _fCountdownTimer = fCountdownTimer;
    _cOwnerFaction = cOwnerFaction;
    _cPlantingCinematic = cPlantingCinematic;
    _cDetonateCinematic = cDetonateCinematic;
    _cTargetActiveTrigger = cTargetActiveTrigger;
    _bExplosivesUsed = bExplosivesUsed;
    _bCanDisarm = bCanDisarm;
    _cTargetDestroyedTrigger = cTargetDestroyedTrigger;
    _cDetonateMsg = cDetonateReportMsg;
    _cPlantedMsg = cPlantedMsg;
    _bRunToPos = bRunToPos;
    _cCursorArea = cCursorArea;
    _cViewArea = cViewArea;
}

bool CExplosiveTarget::CanUseObject(CCore *pUser) {
    if (!pUser || !pUser->_pActor || !_bActive || _iCinematicID != -1 || !pUser->GetGroupMemberScript() ||
            (pUser->GetSoldier() && pUser->GetSoldier()->_pCarriedBody))
        return false;
    if (!_bRunToPos && !pUser->GetGroupMemberScript()->PositionClear(GetPosition()))
        return false;
    if (_cOwnerFaction != ANY_FACTION && _cOwnerFaction != pUser->_cFaction)
        return false;
    if (!(DistanceToNearestBomb() > 8.0f))
        return false;
    CAITeam *pTeam = pUser->_pActor->GetTeam();
    if (!pTeam)
        return false;
    for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_pStorage->GetObjectCount(EXPLOSIVE) > 0)
            return true;
    return false;
}

void CExplosiveTarget::UseObject(CCore *pUser) {
    if (!CanUseObject(pUser))
        return;
    if (_cPlantingCinematic == 0 || _cPlantingCinematic == NONE_VALUE) {
        if (_bRunToPos)
            PlantBomb(pUser);
        return;
    }
    auto *pSetup = new CIncidentalCinematicSetup(pUser, _cPlantingCinematic, false, true, false, false, false, false, false,
            false, false, false, false, -1.0f, false, 0, false);
    pSetup->_bInterruptOnOrder = true;
    _iCinematicID = CCinematicManager::Get().StartIncidentalCinematic(pSetup);
    _pBombPlanter = pUser;
}

void CExplosiveTarget::PlantBomb(CCore *pPlanter) {
    if (!pPlanter || !pPlanter->GetAISoldier() || pPlanter->GetAISoldier()->IsOut())
        return;
    auto *pNode = pPlanter->_pActor->GetTeam()->_Soldiers.GetFirst();
    while (pNode && pNode->info->_pStorage->GetObjectCount(EXPLOSIVE) <= 0)
        pNode = pNode->next;
    if (!pNode)
        return;
    CExplosiveObject *pBomb;
    if (!_bExplosivesUsed) {
        pBomb = CScriptManager::Get()._pMPGameManager->CreateExplosiveObject();
        pBomb->SetPosition(pPlanter->_pActor->GetFeetPos());
    } else {
        pBomb = static_cast<CExplosiveObject *>(pNode->info->_pStorage->GetObject(EXPLOSIVE));
    }
    ZeroVector3 vPos = pPlanter->_pActor->GetFeetPos();
    vPos.y += 0.2f;
    pBomb->SetDropped();
    pBomb->SetPosition(vPos);
    if (_bUseCountdown)
        pBomb->Arm(_fCountdownTimer, pPlanter);
    else
        pBomb->Arm(_cDetonateMsg, pPlanter);
    pBomb->_bDefusable = _bCanDisarm;
    CScriptManager::Get()._pMPGameManager->DisplayFlagMsg(_cPlantedMsg, pPlanter);
}

void CExplosiveTarget::Detonation(const ZeroVector3 &vPosition, CCore *pOwner) {
    if (!_bActive || !_pCursorArea || !_pCursorArea->PointInside(vPosition, nullptr) ||
            _pCursorArea->GetHeightDiff(vPosition) > 2.0f)
        return;
    if (++_iDetonationsReceived >= _iDetonationsRequired) {
        Deactivate();
        CManualTrigger::SetManualTrigger(_cTargetDestroyedTrigger, true, CRC());
    }
}

bool CExplosiveTarget::IsDestroyed() {
    return _iDetonationsRequired <= _iDetonationsReceived;
}

void CExplosiveTarget::Reset() {
    Deactivate();
    _iDetonationsReceived = 0;
}

void CExplosiveTarget::Activate() {
    _bActive = true;
    CManualTrigger::SetManualTrigger(_cTargetActiveTrigger, true, CRC());
    const CTrigger tTempPickupArea = CScriptManager::Get().CreateTrigger(_cCursorArea);
    if (_pCursorArea)
        _pCursorArea->RemPassiveRef();
    if (_pViewArea)
        _pViewArea->RemPassiveRef();
    _pViewArea = nullptr;
    _pCursorArea = static_cast<CBoxTrigger *>(tTempPickupArea.GetExpression());
    if (!_pCursorArea)
        return;
    _pCursorArea->AddPassiveRef();
    const CTrigger tTempViewArea = CScriptManager::Get().CreateTrigger(_cViewArea);
    _pViewArea = static_cast<CBoxTrigger *>(tTempViewArea.GetExpression());
    if (_pViewArea)
        _pViewArea->AddPassiveRef();
    MovementCursor().RemoveUseObject(this);
    MovementCursor().AddUseObject(this, _pCursorArea, _pViewArea, _bRunToPos);
}

void CExplosiveTarget::Deactivate() {
    _bActive = false;
    CManualTrigger::SetManualTrigger(_cTargetActiveTrigger, false, CRC());
}

float CExplosiveTarget::DistanceToNearestBomb() {
    if (!_pCursorArea)
        return 0.0f;
    float fMinDistance = 9999.0f;
    for (auto *pNode = CScriptManager::Get()._pMPGameManager->_baseObjectList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_objectType != EXPLOSIVE)
            continue;
        auto *pBomb = static_cast<CExplosiveObject *>(pNode->info);
        if (pBomb->_pParentContainer || !pBomb->_bActive ||
                !_pCursorArea->PointInside(pBomb->GetPosition(), nullptr) || !pBomb->_bArmed)
            continue;
        const float fCurBombDistance = Distance(pBomb->GetPosition(), GetPosition());
        if (fCurBombDistance < fMinDistance)
            fMinDistance = fCurBombDistance;
    }
    return fMinDistance;
}

void CExplosiveTarget::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        for (const CRC &c : {_cOwnerFaction, _cPlantingCinematic, _cDetonateMsg, _cPlantedMsg, _cDetonateCinematic,
                     _cTargetActiveTrigger, _cTargetDestroyedTrigger, _cCursorArea, _cViewArea})
            pStream->WriteCRC(c);
        pStream->WriteBits(_iDetonationsRequired, 32);
        pStream->WriteBits(_iDetonationsReceived, 32);
        pStream->WriteBits(_iCinematicID, 32);
        pStream->WriteF32(_fCountdownTimer);
        for (const bool b : {_bUseCountdown, _bExplosivesUsed, _bCanDisarm, _bRunToPos})
            pStream->WriteBit(b);
        break;
    case LSP_TYPE_LOAD:
        for (CRC *p : {&_cOwnerFaction, &_cPlantingCinematic, &_cDetonateMsg, &_cPlantedMsg, &_cDetonateCinematic,
                     &_cTargetActiveTrigger, &_cTargetDestroyedTrigger, &_cCursorArea, &_cViewArea})
            *p = pStream->ReadCRC();
        _iDetonationsRequired = pStream->ReadBits(32);
        _iDetonationsReceived = pStream->ReadBits(32);
        _iCinematicID = pStream->ReadBits(32);
        _fCountdownTimer = pStream->ReadF32();
        for (bool *p : {&_bUseCountdown, &_bExplosivesUsed, &_bCanDisarm, &_bRunToPos})
            *p = pStream->ReadBit();
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCursorArea);
        CLoadSave::SavePtr(pStream, _pViewArea);
        CLoadSave::SavePtr(pStream, _pBombPlanter);
        break;
    case LSP_LINK_LOAD:
        _pCursorArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        if (_pCursorArea)
            _pCursorArea->AddPassiveRef();
        _pViewArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        if (_pViewArea)
            _pViewArea->AddPassiveRef();
        _pBombPlanter = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        MovementCursor().AddUseObject(this, _pCursorArea, _pViewArea, _bRunToPos);
        break;
    default:
        break;
    }
}

void CExplosiveTarget::SetCursorArea(CRC value) {
    _cCursorArea = value;  // inlined
}

void CExplosiveTarget::SetViewArea(CRC value) {
    _cViewArea = value;  // inlined
}

CRC CExplosiveTarget::GetDescriptionKey() {
    return CRC("GameObject.PlantExplosive");
}

}  // namespace fswth
