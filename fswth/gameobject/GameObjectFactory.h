#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

// Factories register themselves by class name; the object type of a level's record picks one of them.
template <typename T, typename D>
class CBaseFactoryT {
public:
    explicit CBaseFactoryT(const char *pName) : _Name(pName), _Next(_List) { _List = this; }
    virtual ~CBaseFactoryT() {}
    static T *CreateObject(CRC name, const D *pDesc) {
        for (CBaseFactoryT *f = _List; f; f = f->_Next)
            if (f->_Name == name)
                return f->CreateObject(pDesc);
        return nullptr;
    }
    virtual T *CreateObject(const D *pDesc) = 0;

    CRC _Name;
    CBaseFactoryT *_Next;
    static inline CBaseFactoryT *_List = nullptr;
};

template <typename T, typename D, typename C>
class CObjectFactoryT : public CBaseFactoryT<T, D> {
public:
    using CBaseFactoryT<T, D>::CBaseFactoryT;
    T *CreateObject(const D *pDesc) override {
        C *pObject = new C;
        if constexpr (requires { pObject->InitInstance(pDesc); })
            pObject->InitInstance(pDesc);
        else
            pObject->Init(pDesc);
        return pObject;
    }
};

}  // namespace fswth
