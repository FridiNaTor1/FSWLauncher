#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

class CNetObject {
public:
    static CNetObject &Get();
    void Reset();
    void AddActor(CAIActor *pActor);
    void DelActor(CAIActor *pActor);
    CAIActor *GetActor(unsigned int key);
    unsigned int GetID(CAIActor *pActor);
    CNetObject(const CNetObject &) = default;
    CNetObject();
    CNetObject &operator=(const CNetObject &) = default;

    unsigned int _CurID;
    ZeroTree<CAIActor *,unsigned int> _map;
};

}  // namespace fswth
