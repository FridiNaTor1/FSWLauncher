#include "fswth/managers/CScoreManager.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CSoldierStorage::CSoldierStorage() {
    _pParentCore = nullptr;
    _objectType = STORAGE;
}

CSoldierStorage::CSoldierStorage(int iID) : CContainerObject(iID) {
    _pParentCore = nullptr;
    _objectType = STORAGE;
}

void CSoldierStorage::ClearData() {
    _objectType = STORAGE;
}

void CSoldierStorage::SetParentCore(CCore *pParent) {
    _pParentCore = pParent;
}

void CSoldierStorage::Update(float fElapsedTime) {
    if (_pParentCore && _pParentCore->_coreState == CCore::CSTATE_ACTIVE && _pParentCore->_pActor)
        SetPosition(_pParentCore->_pActor->GetFeetPos());
}

void CSoldierStorage::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CContainerObject::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE)
        CLoadSave::SavePtr(pStream, _pParentCore);
    else if (pass == LSP_LINK_LOAD)
        _pParentCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
}

CCore *CSoldierStorage::GetParentCore() {
    return _pParentCore;
}

CSoldierStorage::~CSoldierStorage() {}

}  // namespace fswth
