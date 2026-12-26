#include "fswth/ai/actors/CAIBuddyTeam.h"

#include "fswth/ai/actors/CAISquad.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"

namespace fswth {

CAIBuddyTeam::CAIBuddyTeam(const char *sLabel) : CAITeam(sLabel), _pParentTeam(nullptr), _pSiblingTeam(nullptr) {

}

CAIBuddyTeam::CAIBuddyTeam(CRC label) : CAITeam(label), _pParentTeam(nullptr), _pSiblingTeam(nullptr) {

}

CAIBuddyTeam::~CAIBuddyTeam() {

}

void CAIBuddyTeam::Setup(unsigned short, CAITeam *pParentTeam, CAIBuddyTeam *pSiblingTeam) {
    _pParentTeam = pParentTeam;
    if (!_pInventory) {
        _pInventory = pParentTeam->_pInventory;
        _bOwnInventory = 0;
    }
    _pSiblingTeam = pSiblingTeam;
}

void CAIBuddyTeam::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAITeam::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pParentTeam);
        CLoadSave::SavePtr(pStream, _pSiblingTeam);
    } else if (pass == LSP_LINK_LOAD) {
        _pParentTeam = static_cast<CAITeam *>(CLoadSave::LoadPtr(pStream));
        _pSiblingTeam = static_cast<CAIBuddyTeam *>(CLoadSave::LoadPtr(pStream));
    }
}

CAIBuddyTeam *CAIBuddyTeam::GetSibling() {
    return _pSiblingTeam;  // inlined
}

void CAIBuddyTeam::Regroup() {
    _pParentTeam->Regroup();
}

CAITeam *CAIBuddyTeam::GetParent() {
    return _pParentTeam;
}

CAITeam *CAIBuddyTeam::GetRoot() {
    return _pParentTeam;
}

CAISquad *CAIBuddyTeam::GetSquad() {
    return GetRoot()->GetSquad();
}

void CAIBuddyTeam::SetSquad(CAISquad *pSquad) {
    GetRoot()->SetSquad(pSquad);
}

const char *CAIBuddyTeam::GetDebugName() const {
    return "CAIBuddyTeam";
}

}  // namespace fswth
