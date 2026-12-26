#include "fswth/spawning/CAITeamHandle.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const int CAITeamHandleManager::MAX_CAITEAM_MASTERPOINTERS = 256;

CAIHandleID::CAIHandleID() {
    _iID = 0;
}

int CAIHandleID::GetIndex() {
    return _iID & 0xff;
}

void CAIHandleID::Clear() {
    _iID = 0;
}

void CAIHandleID::SetIndex(int iIndex) {
    _iID = (_iID & ~0xff) + iIndex;
}

void CAIHandleID::Increment() {
    _iID += 0x100;
}

bool CAIHandleID::IsEqual(CAIHandleID handle) {
    return _iID == handle._iID;
}

int CAIHandleID::GetIncrement() {
    return _iID >> 8;
}

void CAIHandleID::SetIncrement(int iIncrement) {
    _iID = (_iID & 0xff) | static_cast<int>(static_cast<uint32_t>(iIncrement) << 8);
}

CAITeamMasterPointer::CAITeamMasterPointer() {
    _handleID._iID = 0;
    _pAITeam = nullptr;
}

CAITeamHandle::CAITeamHandle(const CAIHandleID &hID) {
    _hID._iID = 0;
    _hID._iID = hID._iID;
}

CAITeam *CAITeamHandle::GetAITeam() const {
    return CAIManager::Get()._teamHandleManager.FindAITeam(*this);
}

CAITeam *CAITeamHandle::operator->() const {
    return GetAITeam();
}

CAITeamHandle::operator bool() const {
    return GetAITeam() != nullptr;
}

void CAITeamHandle::Clear() {
    _hID._iID = 0;
}

void CAITeamHandle::Save(CBitStream *pStream) {
    const bool bValid = *this;
    pStream->WriteBit(bValid);
    if (bValid)
        pStream->WriteI8(static_cast<unsigned char>(_hID.GetIndex()));
}

void CAITeamHandle::Load(CBitStream *pStream) {
    if (pStream->ReadBit())
        *this = CAIManager::Get()._teamHandleManager.GetAITeamHandle(pStream->ReadI8());
}

bool CAITeamHandleManager::AITeamExists(CRC cTeamName) {
    for (const auto &master : _aiTeamMasterArray)
        if (master._pAITeam && master._pAITeam->_Label.crc == cTeamName.crc)
            return true;
    return false;
}

CAITeamHandleManager::CAITeamHandleManager() {
    for (int i = 0; i < MAX_CAITEAM_MASTERPOINTERS; i++)
        _aiTeamMasterArray[i]._handleID.SetIndex(i);
}

CAITeamHandleManager::~CAITeamHandleManager() {
    Cleanup();
}

void CAITeamHandleManager::Cleanup() {
    for (auto &master : _aiTeamMasterArray) {
        delete master._pAITeam;
        master._pAITeam = nullptr;
    }
}

CAITeam *CAITeamHandleManager::FindAITeam(CAITeamHandle handle) {
    CAITeamMasterPointer &master = _aiTeamMasterArray[handle._hID.GetIndex()];
    return master._handleID.IsEqual(handle._hID) ? master._pAITeam : nullptr;
}

CAITeamHandle CAITeamHandleManager::GetNewAITeam(CRC cTeamName) {
    const CAITeamHandle found = FindAITeam(cTeamName);
    if (found)
        return found;
    CAITeamMasterPointer &master = _aiTeamMasterArray[GetFreeIndex()];
    master._pAITeam = new CAITeam(cTeamName);
    master._pAITeam->SetInventory(new CInventory, true);
    master._pAITeam->SetOwned(true);
    master._handleID.Increment();
    return CAITeamHandle(master._handleID);
}

CAITeamHandle CAITeamHandleManager::GetNewAIBuddyTeam(CRC cTeamName) {
    const CAITeamHandle found = FindAITeam(cTeamName);
    if (found)
        return found;
    CAITeamMasterPointer &master = _aiTeamMasterArray[GetFreeIndex()];
    master._pAITeam = new CAIBuddyTeam(cTeamName);
    master._pAITeam->SetOwned(true);
    master._handleID.Increment();
    return CAITeamHandle(master._handleID);
}

CAITeamHandle CAITeamHandleManager::FindAITeam(CRC cTeamName) {
    for (const auto &master : _aiTeamMasterArray)
        if (master._pAITeam && master._pAITeam->_Label.crc == cTeamName.crc)
            return CAITeamHandle(master._handleID);
    return CAITeamHandle();
}

CAITeamHandle CAITeamHandleManager::FindAITeamHandle(CAITeam *pTeam) {
    for (const auto &master : _aiTeamMasterArray)
        if (master._pAITeam == pTeam)
            return CAITeamHandle(master._handleID);
    return CAITeamHandle();
}

CAITeamHandle CAITeamHandleManager::GetAITeamHandle(int index) {
    if (index < 0 || index >= MAX_CAITEAM_MASTERPOINTERS)
        return CAITeamHandle();
    return CAITeamHandle(_aiTeamMasterArray[index]._handleID);
}

int CAITeamHandleManager::GetFreeIndex() {
    for (int i = 0; i < MAX_CAITEAM_MASTERPOINTERS; i++)
        if (!_aiTeamMasterArray[i]._pAITeam)
            return i;
    return -1;
}

void CAITeamHandleManager::DeleteDeadTeams(float fElapsedTime) {
    static float fUpdateCounter = 0.0f;
    fUpdateCounter -= fElapsedTime;
    if (fUpdateCounter > 0.0f)
        return;
    fUpdateCounter = 1.0f;
    for (auto &master : _aiTeamMasterArray)
        if (master._pAITeam && master._pAITeam->GetRoot()->GetSoldierCount(true) < 1)
            DeleteAITeam(CAITeamHandle(master._handleID));
}

void CAITeamHandleManager::DeleteAITeam(CAITeamHandle handle) {
    CAITeamMasterPointer &master = _aiTeamMasterArray[handle._hID.GetIndex()];
    if (!master._handleID.IsEqual(handle._hID))
        return;
    delete master._pAITeam;
    master._pAITeam = nullptr;
}

void CAITeamHandleManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE:
        for (auto &master : _aiTeamMasterArray) {
            CAITeam *pTeam = master._pAITeam;
            pStream->WriteBit(pTeam != nullptr);
            if (!pTeam)
                continue;
            pStream->WriteI8(static_cast<unsigned char>(master._handleID.GetIndex()));
            pStream->WriteBit(pTeam->GetRoot() != pTeam);
            pStream->WriteCRC(pTeam->_Label);
            pStream->WriteI32(pTeam->GetSaveID());
        }
        break;
    case LSP_TYPE_LOAD:
        for (int left = MAX_CAITEAM_MASTERPOINTERS; left; left--) {
            if (!pStream->ReadBit())
                continue;
            const int index = pStream->ReadI8();
            const bool bBuddy = pStream->ReadBit();
            const CRC label = pStream->ReadCRC();
            // The new team takes the ID it had.
            const uint32_t id = pStream->ReadI32(), MaxID = CLoadSave::GetMaxID();
            CLoadSave::SetMaxID(id - 1);
            CAITeamMasterPointer &master = _aiTeamMasterArray[index];
            if (bBuddy) {
                master._pAITeam = new CAIBuddyTeam(label);
            } else {
                master._pAITeam = new CAITeam(label);
                master._pAITeam->SetInventory(new CInventory, true);
            }
            master._pAITeam->SetOwned(true);
            if (CLoadSave::GetMaxID() < MaxID)
                CLoadSave::SetMaxID(MaxID);
            master._handleID.SetIndex(index);
            master._handleID.Increment();
        }
        break;
    case LSP_LINK_SAVE:
        for (auto &master : _aiTeamMasterArray) {
            CAITeam *pTeam = master._pAITeam;
            pStream->WriteBit(pTeam != nullptr);
            if (!pTeam)
                continue;
            pStream->WriteI16(pTeam->_Side);
            if (pTeam->GetRoot() != pTeam) {
                CLoadSave::SavePtr(pStream, pTeam->GetParent());
                CLoadSave::SavePtr(pStream, static_cast<CAIBuddyTeam *>(pTeam)->_pSiblingTeam);
            }
        }
        break;
    case LSP_LINK_LOAD:
        for (auto &master : _aiTeamMasterArray) {
            CAITeam *pTeam = master._pAITeam;
            if (!pStream->ReadBit())
                continue;
            const unsigned short side = pStream->ReadI16();
            // (GetRoot is called before the buddy team knows its parent: null is not the team itself.)
            if (pTeam->GetRoot() != pTeam) {
                auto *pParent = static_cast<CAITeam *>(CLoadSave::LoadPtr(pStream));
                auto *pSibling = static_cast<CAIBuddyTeam *>(CLoadSave::LoadPtr(pStream));
                static_cast<CAIBuddyTeam *>(pTeam)->Setup(side, pParent, pSibling);
            }
            pTeam->Setup(side);
        }
        break;
    default:
        break;
    }
}

CAITeamHandle::CAITeamHandle() {
    _hID._iID = 0;
}

bool CAITeamHandle::operator==(const CAITeamHandle &other) const {
    return _hID == other._hID;  // inlined
}

bool CAIHandleID::operator==(const CAIHandleID &other) const {
    return _iID == other._iID;  // inlined
}

}  // namespace fswth
