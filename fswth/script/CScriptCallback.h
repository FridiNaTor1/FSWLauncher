#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CScriptCallback {
public:
    CScriptCallback(const CScriptCallback &) = default;
    CScriptCallback(CRC);
    virtual CScriptInstanceCallback *CreateInstance(void *) = 0;
    virtual void *GetFuncPtr() const = 0;
    CRC GetFuncCRC() const;
    CScriptCallback &operator=(const CScriptCallback &) = default;

    const CRC _crcFunc;
};

class CScriptInstanceCallback {
public:
    CScriptInstanceCallback(const CScriptInstanceCallback &) = default;
    CScriptInstanceCallback(CScriptCallback *);
    virtual ~CScriptInstanceCallback() = default;
    virtual bool Process();
    virtual bool IsEqual(void *, CScriptCallback *) const = 0;
    virtual bool IsEqual(void *) const = 0;
    virtual void *GetThisPtr() const = 0;
    virtual unsigned int GetThisID() const = 0;
    virtual CRC GetFuncCRC() const;
    CScriptInstanceCallback &operator=(const CScriptInstanceCallback &) = default;

    const CScriptCallback *_pCallback;
};

// A member function known to the scripts by its name.
template <typename C>
class TScriptInstanceCallback;

template <typename C>
class TScriptCallback : public CScriptCallback {
public:
    TScriptCallback(bool (C::*pFunc)(), CRC name) : CScriptCallback(name), _pFunc(pFunc) {}
    CScriptInstanceCallback *CreateInstance(void *pThis) override {
        return new TScriptInstanceCallback<C>(static_cast<C *>(pThis), this);
    }
    // Identifies the function; it is never called through this pointer.
    void *GetFuncPtr() const override {
        void *p;
        static_assert(sizeof(_pFunc) >= sizeof(p));
        std::memcpy(&p, &_pFunc, sizeof(p));
        return p;
    }

    bool (C::*_pFunc)();
};

template <typename C>
class TScriptInstanceCallback : public CScriptInstanceCallback {
public:
    TScriptInstanceCallback(C *pThis, CScriptCallback *pCallback) : CScriptInstanceCallback(pCallback), _pThis(pThis) {}
    bool Process() override { return (_pThis->*GetFunc())(); }
    bool IsEqual(void *pThis, CScriptCallback *pCallback) const override {
        return _pThis == pThis && _pCallback->GetFuncPtr() == pCallback->GetFuncPtr();
    }
    bool IsEqual(void *pThis) const override { return pThis == _pThis; }
    virtual bool IsEqual(void *pThis, void *pFunc) const { return _pThis == pThis && _pCallback->GetFuncPtr() == pFunc; }
    void *GetThisPtr() const override { return _pThis; }
    unsigned int GetThisID() const override { return _pThis->GetSaveID(); }
    bool (C::*GetFunc() const)() { return static_cast<const TScriptCallback<C> *>(_pCallback)->_pFunc; }

    C *_pThis;
};

}  // namespace fswth
