#pragma once
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// What the triggers do with cores and groups in the same way everywhere (written out in each of them in the original)

inline uint32_t HashCore(const CCore *pCore) {
    return pCore ? pCore->_cCoreName.GetCRC() : 0;
}

inline uint32_t HashCores(const ZeroList<CCore *> &cores) {
    uint32_t hash = 0;
    for (auto *node = cores.GetFirst(); node; node = node->GetNext())
        hash ^= HashCore(node->info);
    return hash;
}

inline uint32_t HashGroup(const CGroupDefinition *pGroup) {
    return pGroup ? pGroup->_crcGroupName.GetCRC() ^ HashCores(pGroup->_coreList) : 0;
}

inline CCore *FirstCore(const ZeroList<CCore *> &cores) {
    return cores.GetCount() > 0 ? cores.GetFirst()->info : nullptr;
}

inline void SaveGroup(CBitStream *pStream, const CGroupDefinition *pGroup) {
    pStream->WriteBit(pGroup != nullptr);
    if (pGroup)
        pStream->WriteCRC(pGroup->_crcGroupName);
}

// Leaves the pointer alone if none was saved
inline void LoadGroup(CBitStream *pStream, CGroupDefinition *&pGroup) {
    if (pStream->ReadBit())
        pGroup = CGroupManager::Get().GetGroupDefinition(pStream->ReadCRC());
}

inline float DistanceSq2D(const ZeroVector3 &a, const ZeroVector3 &b) {
    const float dz = a.z - b.z, dx = a.x - b.x;
    return dz * dz + dx * dx;
}

}  // namespace fswth
