#include "fswth/libraries/zero/ZeroID.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

static unsigned int s_GroupIDs[256];
static unsigned int s_DefaultGroupIndex;

static ZeroTree<ZeroID, CRC> &NameMap() {
    static ZeroTree<ZeroID, CRC> singleton;
    return singleton;
}

void ZeroID::SetGroupInitialValue(unsigned int InitialValue) {
    s_GroupIDs[InitialValue >> 24] = InitialValue;
}

void ZeroID::SetDefaultGroup(unsigned int DefaultGroup) {
    s_DefaultGroupIndex = DefaultGroup >> 24;
}

unsigned int ZeroID::GetDefaultGroup() {
    return s_DefaultGroupIndex << 24;
}

ZeroID ZeroID::Create(unsigned int Group) {
    const unsigned int i = Group == static_cast<unsigned int>(INVALID_GROUP) ? s_DefaultGroupIndex : Group >> 24;
    if (!s_GroupIDs[i])
        s_GroupIDs[i] = i << 24;
    return ++s_GroupIDs[i];
}

ZeroID ZeroID::Find(CRC NameCRC) {
    const auto *node = NameMap().Find(NameCRC);
    return node ? node->info : ZeroID(INVALID_ID);
}

void ZeroID::RegisterNamedID(CRC NameCRC, ZeroID ID) {
    NameMap().Insert(ID, NameCRC);
}

ZeroID ZeroID::CreateNamed(CRC NameCRC, unsigned int Group) {
    const ZeroID id = Create(Group);
    RegisterNamedID(NameCRC, id);
    return id;
}

}  // namespace fswth
