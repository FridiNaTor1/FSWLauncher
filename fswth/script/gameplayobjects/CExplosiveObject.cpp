#include "fswth/managers/CScoreManager.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"
#include "fswth/script/gameplayobjects/CExplosiveObject.h"
#include "fswth/script/gameplayobjects/CExplosiveTarget.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include <cstdio>

namespace fswth {

CRC CExplosiveObject::ANY_FACTION("ANY_FACTION");
CRC CExplosiveObject::NO_FACTION("NO_FACTION");

CExplosiveObject::CExplosiveObject(int iID) : CPhysicalObject(iID) {
    _pOwner = nullptr;
    _bTimerActive = false;
    _bArmed = false;
    _bDefusable = false;
    _objectType = EXPLOSIVE;
    _fTimer = 0.0f;
    _fDebugBeepTimer = 0.0f;
    _cRemoteDetonationTrigger = CRC();
    _cReportName = CRC();
}

CExplosiveObject::~CExplosiveObject() {}

CRC CExplosiveObject::GetDescriptionKey() {
    return _bArmed ? CRC(0xa39f42a3) : CRC(0xc65bdffc);
}

void CExplosiveObject::Update(float fElapsedTime) {
    if (!_bActive)
        return;
    CPhysicalObject::Update(fElapsedTime);
    if (!_bArmed)
        return;
    if (_cRemoteDetonationTrigger != 0 && _cRemoteDetonationTrigger != NO_VALUE) {
        if (CManualTrigger *pTrigger = CManualTrigger::FindTrigger(_cRemoteDetonationTrigger)) {
            const bool bSet = pTrigger->IsFlaged();
            CCore *pCore = pTrigger->GetCore();
            if (bSet) {
                Detonate(pCore);
                return;
            }
        }
    }
    if (_bTimerActive) {
        _fTimer -= fElapsedTime;
        if (_fTimer <= 0.0f)
            Detonate(nullptr);
    }
}

void CExplosiveObject::UseObject(CCore *pUser) {
    if (!CanUseObject(pUser))
        return;
    if (_bArmed)
        Disarm();
    else
        Arm(pUser);
}

bool CExplosiveObject::CanUseObject(CCore *pUser) {
    return pUser && _bDefusable;
}

void CExplosiveObject::Detonate(CCore *pCore) {
    if (!_bArmed || !_bActive)
        return;
    if (!pCore)
        pCore = _pOwner;
    CExplosion::CreateExplosion(GetPosition(), CExplosion::TYPE_RPGGRENADE, CExplosion::FLAG_ALL, pCore,
            ZeroVector3(0.0f, 0.0f, 0.0f), CRC(), CRC());
    for (auto *pNode = CScriptManager::Get()._pMPGameManager->_baseObjectList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_objectType == EXPLOSIVE_TARGET)
            static_cast<CExplosiveTarget *>(pNode->info)->Detonation(GetPosition(), pCore);
    Deactivate();
}

void CExplosiveObject::Disarm() {
    _bArmed = false;
    CReportingManager::Get().DeleteReport(_cReportName);
}

void CExplosiveObject::Arm(CCore *pCore) {
    if (!_bActive)
        return;
    _bArmed = true;
    _pOwner = pCore;
    if (_cReportName != 0 && _cReportName != NO_VALUE) {
        CReportingManager::Get().DeleteReport(_cReportName);
        CReportingManager::Get().AddReport(
                _cReportName, _cRemoteDetonationTrigger, true, pCore->_cFaction, CRC(), nullptr);
    }
}

void CExplosiveObject::Arm(CRC cReportDesc, CCore *pCore) {
    if (!_bActive)
        return;
    _bArmed = true;
    _pOwner = pCore;
    _bTimerActive = false;
    char szObjectID[20];
    std::snprintf(szObjectID, sizeof(szObjectID), "%d", _iID);
    _cReportName = cReportDesc;
    _cRemoteDetonationTrigger = CRC(CalcLowerCRC(szObjectID, CalcLowerCRC("_trig", cReportDesc.crc)));
    CManualTrigger::SetManualTrigger(_cRemoteDetonationTrigger, false, CRC());
    CReportingManager::Get().DeleteReport(_cReportName);
    CReportingManager::Get().AddReport(
            _cReportName, _cRemoteDetonationTrigger, true, pCore->_cFaction, CRC(), nullptr);
}

void CExplosiveObject::Arm(float fTimer, CCore *pCore) {
    if (!_bActive)
        return;
    _bArmed = true;
    _bTimerActive = true;
    _fTimer = fTimer;
    _pOwner = pCore;
}

void CExplosiveObject::Deactivate() {
    _bActive = false;
    MovementCursor().RemoveUseObject(this);
    CReportingManager::Get().DeleteReport(_cReportName);
    _bArmed = false;
    _bTimerActive = false;
    _pOwner = nullptr;
    _fTimer = 0.0f;
}

void CExplosiveObject::SetDropped() {
    CPhysicalObject::SetDropped();
    MovementCursor().RemoveUseObject(this);
    MovementCursor().AddUseObject(this, 2.5f, 400.0f, GetPosition(), true);
}

void CExplosiveObject::SetParentContainer(CContainerObject *pNewParent) {
    CPhysicalObject::SetParentContainer(pNewParent);
    MovementCursor().RemoveUseObject(this);
}

void CExplosiveObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteF32(_fTimer);
        pStream->WriteF32(_fDebugBeepTimer);
        pStream->WriteCRC(_cRemoteDetonationTrigger);
        pStream->WriteCRC(_cReportName);
        pStream->WriteBit(_bTimerActive);
        pStream->WriteBit(_bArmed);
        pStream->WriteBit(_bDefusable);
        break;
    case LSP_TYPE_LOAD:
        _fTimer = pStream->ReadF32();
        _fDebugBeepTimer = pStream->ReadF32();
        _cRemoteDetonationTrigger = pStream->ReadCRC();
        _cReportName = pStream->ReadCRC();
        _bTimerActive = pStream->ReadBit();
        _bArmed = pStream->ReadBit();
        _bDefusable = pStream->ReadBit();
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pOwner);
        break;
    case LSP_LINK_LOAD:
        _pOwner = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        if (!_pParentContainer && _bActive)
            MovementCursor().AddUseObject(this, 2.5f, 400.0f, GetPosition(), true);
        break;
    default:
        break;
    }
}

void CExplosiveObject::SetDefusable(bool value) {
    _bDefusable = value;  // inlined
}

bool CExplosiveObject::GetDefusable() {
    return _bDefusable;  // inlined
}

bool CExplosiveObject::IsArmed() {
    return _bArmed;  // inlined
}

CExplosiveObject::CExplosiveObject() {
    _pOwner = nullptr;
    _bTimerActive = false;
    _bArmed = false;
    _bDefusable = false;
    _objectType = EXPLOSIVE;
    _fTimer = 0.0f;
    _fDebugBeepTimer = 0.0f;
    _cRemoteDetonationTrigger = CRC();
    _cReportName = CRC();
}

CRC CExplosiveObject::GetInventoryDescKey() {
    return CRC("code.inventory.explosive");
}

}  // namespace fswth
