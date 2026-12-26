#include "fswth/managers/CScoreManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CPhysicalObject::CPhysicalObject() {
    _pParentContainer = nullptr;
    CPhysicalObject::ClearData();
}

CPhysicalObject::CPhysicalObject(int iID) : CBaseObject(iID) {
    _pParentContainer = nullptr;
    CPhysicalObject::ClearData();
}

void CPhysicalObject::ClearData() {
    CBaseObject::ClearData();
    _objectType = PHYSICAL;
    if (_pParentContainer)
        _pParentContainer->RemoveObject(this);
    _pParentContainer = nullptr;
}

ZeroVector3 CPhysicalObject::GetPosition() {
    return _vPosition;
}

void CPhysicalObject::SetPosition(const ZeroVector3 &vPosition) {
    _vPosition.x = vPosition.x;
    _vPosition.y = vPosition.y;
    _vPosition.z = vPosition.z;
}

void CPhysicalObject::Update(float fElapsedTime) {
    if (_pParentContainer)
        _vPosition = _pParentContainer->GetPosition();
}

void CPhysicalObject::SetDropped() {
    if (!_pParentContainer)
        return;
    _vPosition = _pParentContainer->GetPosition();
    CPhysicalObject::SetParentContainer(nullptr);
}

void CPhysicalObject::SetPickedUp(CContainerObject *pContainer) {
    CPhysicalObject::SetParentContainer(pContainer);
}

CContainerObject *CPhysicalObject::GetParentContainer() {
    return _pParentContainer;
}

void CPhysicalObject::SetParentContainer(CContainerObject *pNewParent) {
    if (_pParentContainer)
        _pParentContainer->RemoveObject(this);
    _pParentContainer = nullptr;
    if (pNewParent)
        pNewParent->AddObject(this);
    _pParentContainer = pNewParent;
}

void CPhysicalObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBaseObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteVector3(_vPosition);
        break;
    case LSP_TYPE_LOAD:
        _vPosition = pStream->ReadVector3();
        break;
    case LSP_LINK_SAVE:
        pStream->WriteBits(_pParentContainer ? _pParentContainer->_iID : -1, 32);
        break;
    case LSP_LINK_LOAD: {
        const int iID = pStream->ReadBits(32);
        _pParentContainer =
                static_cast<CContainerObject *>(CScriptManager::Get()._pMPGameManager->GetGameplayObject(iID));
        break;
    }
    default:
        break;
    }
}

CPhysicalObject::~CPhysicalObject() {

}

CRC CPhysicalObject::GetInventoryDescKey() {
    return CRC("code.inventory.unknown");
}

}  // namespace fswth
