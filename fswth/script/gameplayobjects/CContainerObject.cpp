#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CContainerObject::CContainerObject() {
    CPhysicalObject::ClearData();
    _objectType = CONTAINER;
}

CContainerObject::CContainerObject(int iID) : CPhysicalObject(iID) {
    CPhysicalObject::ClearData();
    _objectType = CONTAINER;
}

void CContainerObject::AddObject(CPhysicalObject *pObject) {
    _inventory.Append(pObject);
}

bool CContainerObject::RemoveObject(CPhysicalObject *pObject) {
    auto *pNode = _inventory.Find(pObject);
    if (!pNode)
        return false;
    _inventory.Remove(pNode);
    return true;
}

CPhysicalObject *CContainerObject::GetObject(CBaseObject::TObjectType objectType) {
    for (auto *pNode = _inventory.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_objectType == objectType)
            return pNode->info;
    return nullptr;
}

CPhysicalObject *CContainerObject::GetFirstObject() {
    return _inventory.GetCount() > 0 ? _inventory.GetFirst()->info : nullptr;
}

bool CContainerObject::IsObjectInInventory(CPhysicalObject *pObject) {
    return _inventory.Find(pObject) != nullptr;
}

int CContainerObject::GetObjectCount() {
    return _inventory.count;
}

int CContainerObject::GetObjectCount(CBaseObject::TObjectType objectType) {
    int iCount = 0;
    for (auto *pNode = _inventory.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_objectType == objectType)
            ++iCount;
    return iCount;
}

void CContainerObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteBits(_inventory.GetCount(), 32);
        for (auto *pNode = _inventory.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteBits(pNode->info->_iID, 32);
    } else if (pass == LSP_LINK_LOAD) {
        for (int iCount = pStream->ReadBits(32); iCount > 0; --iCount) {
            const int iID = pStream->ReadBits(32);
            if (auto *pNewObj = CScriptManager::Get()._pMPGameManager->GetGameplayObject(iID))
                _inventory.Append(static_cast<CPhysicalObject *>(pNewObj));
        }
    }
}

CCore *CContainerObject::GetParentCore() {
    return nullptr;
}

CContainerObject::~CContainerObject() {}

}  // namespace fswth
