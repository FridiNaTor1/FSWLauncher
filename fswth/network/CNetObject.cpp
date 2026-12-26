#include "fswth/network/CNetObject.h"

namespace fswth {

CNetObject &CNetObject::Get() {
    static CNetObject singleton;
    return singleton;
}

void CNetObject::Reset() {
    _CurID = 0;
}

void CNetObject::AddActor(CAIActor *pActor) {
    if (GetActor(_CurID))
        return;
    _map.Insert(pActor, _CurID);
    _CurID++;
}

void CNetObject::DelActor(CAIActor *pActor) {
    for (auto *pNode = _map.Minimum(); pNode; pNode = pNode->Next()) {
        if (pNode->info == pActor) {
            _map.Remove(pNode);
            return;
        }
    }
}

CAIActor *CNetObject::GetActor(unsigned int key) {
    auto *pNode = _map.Find(key);
    return pNode ? pNode->info : nullptr;
}

unsigned int CNetObject::GetID(CAIActor *pActor) {
    for (auto *pNode = _map.Minimum(); pNode; pNode = pNode->Next())
        if (pNode->info == pActor)
            return pNode->key;
    return 0xffffffff;
}

CNetObject::CNetObject()
    : _CurID(0) {}

}  // namespace fswth
