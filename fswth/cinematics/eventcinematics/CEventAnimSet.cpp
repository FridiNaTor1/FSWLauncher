#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

ZeroList<CEventAnimSet *> CEventAnimSet::_EventAnimSetList;

CEventAnimSet::CEventAnimSet() : _RefCount(0) {
    _EventAnimSetList.Append(this);
    _LoadSaveType = ANIMSET_LOADSAVE;
}

CEventAnimSet::~CEventAnimSet() {
    if (auto *node = _EventAnimSetList.Find(this))
        _EventAnimSetList.Remove(node);
}

void CEventAnimSet::AddRef() {
    _RefCount++;
}

void CEventAnimSet::Release() {
    if (--_RefCount < 1)
        Kill();
}

void CEventAnimSet::Setup(CRC Name) {
    _Name = Name;
}

void CEventAnimSet::Play() {
    if (CCinematicManager::Get().LoadCinematicData(this, false)) {
        CCinematicManager::Get()._LoadingCinematics.Append(this);
        _bIsDone = false;
    }
}

void CEventAnimSet::Update(float) {
    if (_RefCount >= 1 || _bIsDone)
        return;
    if (_pCinData && (CHuman::IsAnimationSetUsed(&_pCinData->_SoldierAnims) ||
            CHuman::IsAnimationSetUsed(&_pCinData->_CivilianAnims)))
        return;
    _bIsDone = true;
}

CEventAnimSetPtr CEventAnimSet::Create(CRC Name) {
    for (auto *node = _EventAnimSetList.GetFirst(); node; node = node->next) {
        if (node->info->_Name == Name && !node->info->_bIsDone)
            return CEventAnimSetPtr(node->info);
    }
    auto *set = new CEventAnimSet;
    set->Setup(Name);
    set->Play();
    return CEventAnimSetPtr(set);
}

void CEventAnimSet::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCinematic::LoadSave(pStream, pass);
    if (pass == LSP_TYPE_SAVE)
        pStream->WriteBits(_RefCount & 0xff, 8);
    else if (pass == LSP_TYPE_LOAD)
        _RefCount = static_cast<int>(pStream->ReadBits(8));
}

void CEventAnimSet::Save(CBitStream *pStream, const CEventAnimSetPtr &EventAnimSet) {
    CEventAnimSet *set = EventAnimSet.Get();
    pStream->WriteBit(set != nullptr);
    if (set)
        pStream->WriteBits(static_cast<uint32_t>(set->_uniqueID), 32);
}

void CEventAnimSet::Load(CBitStream *pStream, CEventAnimSetPtr &EventAnimSet) {
    if (pStream->ReadBit()) {
        const int uniqueID = static_cast<int>(pStream->ReadBits(32));
        EventAnimSet = static_cast<CEventAnimSet *>(
                CCinematicManager::Get().FindPlayingOrQueuedCinematic(uniqueID, nullptr));
    }
}

void CEventAnimSet::Kill() {}

bool CEventAnimSet::UsesCamera() {
    return false;
}

void CEventCinematic::Play() {}

void CEventCinematic::Kill() {}

}  // namespace fswth
