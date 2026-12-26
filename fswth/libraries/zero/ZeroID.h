#pragma once
#include "fswth/fwd.h"

namespace fswth {

class ZeroID {
public:
    enum : int {
        NUM_GROUP_BITS = 8, INVALID_GROUP = -1, INVALID_ID = 0,
    };

    constexpr ZeroID(unsigned int id) : _ID(id) {}
    constexpr ZeroID(const ZeroID &) = default;
    constexpr ZeroID() : _ID(0) {}
    static void SetDefaultGroup(unsigned int DefaultGroup);
    static unsigned int GetDefaultGroup();
    static void SetGroupInitialValue(unsigned int InitialValue);
    // The next ID of a group (the high byte of Group; INVALID_GROUP: the default one)
    static ZeroID Create(unsigned int Group = INVALID_GROUP);
    static ZeroID CreateNamed(CRC NameCRC, unsigned int Group = INVALID_GROUP);
    static void RegisterNamedID(CRC NameCRC, ZeroID ID);
    static ZeroID Find(CRC NameCRC);
    unsigned int GetGroup() const { return _ID & 0xff000000; }
    bool operator==(const ZeroID &o) const { return _ID == o._ID; }
    bool operator!=(const ZeroID &o) const { return _ID != o._ID; }
    bool operator<(const ZeroID &o) const { return _ID < o._ID; }
    bool operator>(const ZeroID &o) const { return _ID > o._ID; }
    operator unsigned int() const { return _ID; }
    ZeroID &operator=(const ZeroID &) = default;

    unsigned int _ID;
};

}  // namespace fswth
