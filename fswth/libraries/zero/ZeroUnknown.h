#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class ZeroRttiInfo {
public:
    constexpr ZeroRttiInfo(const char *name) : typeId(name) {}
    CRC GetTypeID() const { return typeId; }
    bool IsTypeID(CRC idcrc) const { return typeId == idcrc; }

    CRC typeId;
};

class ZeroUnknown;

// While two threads draw a picture (XBTwoLists) nothing goes: whoever is given here goes when both are through. False: now
bool GoesLater(ZeroUnknown &Thing);

// Reference counted, with a name and a type name
class ZeroUnknown {
public:
    ZeroUnknown(CLoadData *file);
    ZeroUnknown(const ZeroUnknown &) = default;
    ZeroUnknown(CRC name) : ref(1), id(name) {}
    ZeroUnknown(const char *name) : ref(1), id(name) {}
    ZeroUnknown() : ref(1) {}
    virtual ~ZeroUnknown() {}
    virtual ZeroUnknown *CreateClone() { return nullptr; }
    ZeroUnknown *AddRef() {
        ref++;
        return this;
    }
    int Release() {
        if (--ref)
            return ref;
        if (!GoesLater(*this))
            delete this;
        return 0;
    }
    int GetRefCount() const { return ref; }
    void SetRefCount(int count) { ref = count; }
    virtual bool IsTypeID(CRC idcrc) const { return rtti.IsTypeID(idcrc); }
    virtual CRC GetTypeID() const { return rtti.GetTypeID(); }
    static CRC GetRttiTypeID() { return rtti.GetTypeID(); }
    bool IsTypeIDByName(const char *name) const { return IsTypeID(CRC(name)); }
    void SetNameCRC(CRC name) { id = name; }
    virtual void SetName(const char *name) { id = CRC(name); }
    CRC GetNameCRC() const { return id; }
    void CheckPointer() {}
    ZeroUnknown &operator=(const ZeroUnknown &) = default;

    unsigned int ref;
    CRC id;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
