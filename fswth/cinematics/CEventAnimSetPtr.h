#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CEventAnimSetPtr {
public:
    CEventAnimSetPtr(CEventAnimSet *pObj);
    CEventAnimSetPtr();
    CEventAnimSetPtr(const CEventAnimSetPtr &ref);
    ~CEventAnimSetPtr();
    CEventAnimSet *operator=(CEventAnimSet *pObj);
    CEventAnimSetPtr &operator=(const CEventAnimSetPtr &ref);
    CEventAnimSet *Get() const;
    CEventAnimSet *operator->() const;
    bool operator==(CEventAnimSet *pObj) const;
    bool operator==(const CEventAnimSetPtr &ref) const;
    bool operator!=(CEventAnimSet *pObj) const;
    bool operator!=(const CEventAnimSetPtr &ref) const;
    operator int() const;

    int _uniqueID;
};

}  // namespace fswth
