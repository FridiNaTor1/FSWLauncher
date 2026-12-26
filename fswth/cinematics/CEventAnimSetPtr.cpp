#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CCinematicManager.h"

namespace fswth {

CEventAnimSetPtr::CEventAnimSetPtr(CEventAnimSet *pObj) : _uniqueID(pObj ? pObj->_uniqueID : -1) {
    if (pObj)
        pObj->AddRef();
}

CEventAnimSetPtr::CEventAnimSetPtr(const CEventAnimSetPtr &ref) : CEventAnimSetPtr(ref.Get()) {}

CEventAnimSetPtr::CEventAnimSetPtr() : _uniqueID(-1) {}

CEventAnimSetPtr::~CEventAnimSetPtr() {
    if (CEventAnimSet *old = Get())
        old->Release();
}

CEventAnimSet *CEventAnimSetPtr::operator=(CEventAnimSet *pObj) {
    if (pObj)
        pObj->AddRef();
    if (CEventAnimSet *old = Get())
        old->Release();
    _uniqueID = pObj ? pObj->_uniqueID : -1;
    return pObj;
}

CEventAnimSetPtr &CEventAnimSetPtr::operator=(const CEventAnimSetPtr &ref) {
    *this = ref.Get();
    return *this;
}

CEventAnimSet *CEventAnimSetPtr::Get() const {
    return static_cast<CEventAnimSet *>(CCinematicManager::Get().FindPlayingOrQueuedCinematic(_uniqueID, nullptr));
}

CEventAnimSet *CEventAnimSetPtr::operator->() const {
    return Get();
}

bool CEventAnimSetPtr::operator==(const CEventAnimSetPtr &ref) const {
    return _uniqueID == ref._uniqueID;
}

bool CEventAnimSetPtr::operator==(CEventAnimSet *pObj) const {
    return _uniqueID == pObj->_uniqueID;
}

bool CEventAnimSetPtr::operator!=(const CEventAnimSetPtr &ref) const {
    return _uniqueID != ref._uniqueID;
}

bool CEventAnimSetPtr::operator!=(CEventAnimSet *pObj) const {
    return _uniqueID != pObj->_uniqueID;
}

CEventAnimSetPtr::operator int() const {
    return Get() != nullptr;
}

}  // namespace fswth
