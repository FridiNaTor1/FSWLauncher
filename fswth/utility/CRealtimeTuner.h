#pragma once
#include <cstdio>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

class CRealtimeTuner {
public:
    ~CRealtimeTuner();
    CRealtimeTuner();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Render(ZeroCamera *pCamera);
    CTuneVariableBase *RegisterGroup(const char *pName, CTuneVariableBase *pParent, const char *pUserData);
    template <typename T>
    void RegisterVariable(const char *pName, T *pData, T increment, CTuneVariableBase *pParent);
    void Register(CTuneVariableBase *pVariable, CTuneVariableBase *pParent);  // the end of both; takes it over
    static CRealtimeTuner &Get();
    void SetActive(bool bActive);
    bool GetActive() const;
    static void HandleKeyEvent(InputKeyEvent &Event);

    InputKeyCapture _InputKeyCapture;
    ZeroList<CTuneVariableBase *>::Iterator _CurSelection;
    ZeroList<CTuneVariableBase *> _Variables;
    ZeroList<CTuneVariableBase *> _DisplayList;
    bool _bActive : 1;
    unsigned int _bHaveKeyFocus : 1;
    unsigned int _bDirty : 1;
    bool _bWait : 1;
    static int _VisualOffset;
};

class CTuneVariableBase {
public:
    CTuneVariableBase(const CTuneVariableBase &) = default;
    CTuneVariableBase(CTuneVariableBase *, const char *);
    CTuneVariableBase();
    virtual ~CTuneVariableBase() = default;
    virtual CTuneVariableBase operator++();
    virtual CTuneVariableBase operator--();
    virtual void GetString(char *pioStr);
    virtual void SetString(const char *pStr);
    virtual bool HasChildren();
    virtual void GetChildren(ZeroList<CTuneVariableBase *> &outList);
    virtual void AddChild(CTuneVariableBase *pChild);
    virtual int GetIndent();
    CTuneVariableBase &operator=(const CTuneVariableBase &) = default;

    char _Name[64];
    CTuneVariableBase *_pParent;
};

class CTuningGroup : public CTuneVariableBase {
public:
    CTuningGroup(const CTuningGroup &) = delete;
    CTuningGroup(CTuneVariableBase *pParent, const char *pName, const char *pUserData);
    virtual ~CTuningGroup();
    virtual CTuneVariableBase operator++() override;
    virtual CTuneVariableBase operator--() override;
    virtual void GetString(char *pioStr) override;
    virtual bool HasChildren() override;
    virtual void GetChildren(ZeroList<CTuneVariableBase *> &outList) override;
    virtual void AddChild(CTuneVariableBase *pChild) override;
    CTuningGroup &operator=(const CTuningGroup &) = delete;

    ZeroList<CTuneVariableBase *> _Children;
    unsigned int _bOpen : 1;
    const char *_pUserData;
};

template <typename T>
class CTuneVariable : public CTuneVariableBase {
public:
    CTuneVariable(CTuneVariableBase *pParent, const char *pName, T *t) : CTuneVariableBase(pParent, pName), _t(t), _Increment() {}
    CTuneVariable(CTuneVariableBase *pParent, const char *pName, T *t, T increment)
        : CTuneVariableBase(pParent, pName), _t(t), _Increment(increment) {}
    CTuneVariableBase operator++() override {
        *_t += _Increment;
        return *this;
    }
    CTuneVariableBase operator--() override {
        *_t -= _Increment;
        return *this;
    }
    void GetString(char *pioStr) override {
        std::sprintf(pioStr + std::sprintf(pioStr, " %s: ", _Name), "%5.2f", static_cast<double>(*_t));
    }

    T *_t;
    T _Increment;
};

template <typename T>
void CRealtimeTuner::RegisterVariable(const char *pName, T *pData, T increment, CTuneVariableBase *pParent) {
    Register(new CTuneVariable<T>(pParent, pName, pData, increment), pParent);
}

}  // namespace fswth
