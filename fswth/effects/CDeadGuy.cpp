#include "fswth/effects/CDeadGuy.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/effects/CFly.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

static const float SHELL_LIFETIME = 300.0f;
static const int MAX_DEAD_GUYS = 15;
ZeroList<CDeadGuy *> CDeadGuy::_deadGuyList;

// What stays of a dead man when his core is free for the next one: a copy of his meshes in the pose he lies in
CDeadGuy::CDeadGuy(CHuman *pSoldier) : _vPosition(0.0f, 0.0f, 0.0f), _pSoldierData(nullptr), _fRemainingLife(0.0f) {
    if (!pSoldier)
        return;
    _vPosition = pSoldier->_pAISoldier->GetFeetPos();
    pSoldier->ForceLowDetail();
    CLoadSave::_bEnabled = false;
    _pSoldierData = pSoldier->Duplicate();
    CLoadSave::_bEnabled = true;
    _pSoldierData->UpdateWorldMatrix(true);
    _fRemainingLife = SHELL_LIFETIME;
    _cName = pSoldier->id;
    CSceneManager::Get().AddSceneObject(_pSoldierData, 6);
}

CDeadGuy::~CDeadGuy() {
    if (!_pSoldierData)
        return;
    CSceneManager::Get().RemoveObject(_pSoldierData);
    _pSoldierData->Release();
}

void CDeadGuy::AddDeadGuy(CHuman *pHuman) {
    if (!pHuman)
        return;
    const ZeroVector4 &pos = pHuman->_pCog->_WorldMtx.posit___;
    CFly::CreateTarget(ZeroVector3(pos.x, pos.y, pos.z), 5, 1.0f, 150.0f);
    _deadGuyList.Append(new CDeadGuy(pHuman));
}

void CDeadGuy::DeleteDeadGuy(CDeadGuy *pDeadGuy) {
    _deadGuyList.Remove(pDeadGuy);
    delete pDeadGuy;
}

void CDeadGuy::UpdateAll(float fElapsedTime) {
    // The oldest go when there are too many
    int nRemoveGuys = _deadGuyList.GetCount() - MAX_DEAD_GUYS;
    for (auto *pNode = _deadGuyList.first; pNode; nRemoveGuys--) {
        auto *const pNext = pNode->next;
        if (nRemoveGuys > 0 || !pNode->info->Update(fElapsedTime)) {
            delete pNode->info;
            _deadGuyList.Remove(pNode);
        }
        pNode = pNext;
    }
}

bool CDeadGuy::Update(float fElapsedTime) {
    _fRemainingLife = _fRemainingLife - fElapsedTime;
    return _fRemainingLife > 0.0f || IsNearFlagObject();
}

void CDeadGuy::ClearData() {
    while (_deadGuyList.first) {
        delete _deadGuyList.first->info;
        _deadGuyList.Remove(_deadGuyList.first);
    }
}

bool CDeadGuy::FindPos(CRC cName, ZeroVector3 &vPos) {
    for (auto *pNode = _deadGuyList.first; pNode; pNode = pNode->next)
        if (pNode->info->_cName == cName) {
            vPos = pNode->info->_vPosition;
            return true;
        }
    return false;
}

bool CDeadGuy::IsNearFlagObject() {
    for (auto *pNode = CScriptManager::Get()._pMPGameManager->_baseObjectList.first; pNode; pNode = pNode->next) {
        CBaseObject *const pObject = pNode->info;
        if (pObject->_objectType != CBaseObject::FLAG || !pObject->_bActive)
            continue;
        CPhysicalObject *const pFlag = static_cast<CPhysicalObject *>(pObject);
        if ((pFlag->GetPosition() - _vPosition).GetLength() < 2.5f && !pFlag->_pParentContainer)
            return true;
    }
    return false;
}

const ZeroVector3 &CDeadGuy::GetPosition() {
    return _vPosition;  // inlined
}

const ZeroList<CDeadGuy *> &CDeadGuy::GetList() {
    return _deadGuyList;  // inlined
}

}  // namespace fswth
