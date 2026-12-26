#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptCallback.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "platform/prefetch.h"

namespace fswth {

class CScriptAction {
public:
    CScriptAction(const CScriptAction &) = delete;
    CScriptAction(CScriptInstanceCallback *pCallback, const CCondition &Condition, float fDelay);
    ~CScriptAction();
    bool Process(float fDelta);
    bool Process(bool bHolds, float fDelta);  // for who knows that its condition is switched on, and whether it holds
    // It is neither new nor over nor on its way: nothing happens as long as its condition doesn't hold
    bool Rests() const { return !_bNew && !_bDelete && _fDelayTime == 0.0f && _fDelay >= 0.0f; }
    void FetchCallback() const { fsw::Prefetch(_pCallback); }
    bool IsEqual(void *) const;
    bool IsEqual(void *, CScriptCallback *) const;
    bool IsNew() const;
    void SetNew(bool);
    void MarkDelete(bool);
    bool ShouldDelete() const;
    void Replace(CExpression *pOld, CExpression *pNew);
    const CScriptInstanceCallback *GetCallback() const;
    const CCondition &GetCondition() const;
    float GetDelay() const;
    float GetDelayTime() const;
    void SetDelayTime(float);
    CLoadSave *GetParam() const;
    void SetParam(CLoadSave *);
    uint32_t HashState() const;
    CScriptAction &operator=(const CScriptAction &) = delete;

    bool _bNew;
    bool _bDelete;
    const float _fDelay;
    float _fDelayTime;
    CCondition _kCondition;
    CScriptInstanceCallback *_pCallback;
    CLoadSave *_pParam;
    int _nRow = -1;  // its place in the script manager's row
};

// Makes a member function known to the level scripts under its name.
template <typename C>
CRC RegisterScriptAction(bool (C::*pFunc)(), CRC crcAction) {
    if (!CScriptManager::Get().GetCallback(crcAction))
        CScriptManager::Get()._kCallbacks.Insert(new TScriptCallback<C>(pFunc, crcAction), crcAction);
    return crcAction;
}

// Runs the named member function of pThis fDelay seconds after the condition has become true; again while it returns
// true. No action without a condition.
template <typename C>
CScriptAction *CreateScriptAction(C *pThis, CRC crcAction, CCondition Condition, float fDelay) {
    CScriptCallback *pCallback = CScriptManager::Get().GetCallback(crcAction);
    if (!Condition._pExp)
        return nullptr;
    auto *pAction = new CScriptAction(pCallback->CreateInstance(pThis), Condition, fDelay);
    CScriptManager::Get().AttachAction(pAction);
    return pAction;
}

template <typename C>
bool KillScriptAction(C *pThis, CRC crcAction, bool bAll) {
    CScriptCallback *pCallback = CScriptManager::Get().GetCallback(crcAction);
    if (!pCallback)
        return false;
    bool bSuccess = false;
    while (CScriptAction *pAction = CScriptManager::Get().FindAction(pThis, pCallback, false)) {
        pAction->MarkDelete(true);
        bSuccess = true;
        if (!bAll)
            break;
    }
    return bSuccess;
}

template <typename C>
bool KillScriptActionsWithParam(C *pThis, CRC crcAction, CLoadSave *pParam) {
    CScriptCallback *pCallback = CScriptManager::Get().GetCallback(crcAction);
    if (!pCallback)
        return false;
    bool bSuccess = false;
    CScriptAction *pAction = CScriptManager::Get().FindAction(pThis, pCallback, false);
    while (pAction) {
        if (pAction->_pParam == pParam) {
            pAction->MarkDelete(true);
            bSuccess = true;
        }
        pAction = CScriptManager::Get().FindNextAction(pAction, pThis);
    }
    return bSuccess;
}

template <typename C>
void KillAllScriptActions(C *pThis) {
    CScriptAction *pAction = nullptr;
    while ((pAction = CScriptManager::Get().FindNextAction(pAction, pThis)))
        pAction->MarkDelete(true);
}

template <typename C>
CScriptAction *CScriptManager::FindAction(C *pThis, CScriptCallback *pCallback, bool bDeleted) {
    for (auto *pNode = _kActions.GetFirst(); pNode; pNode = pNode->next)
        if ((!pNode->info->_bDelete || bDeleted) && pNode->info->_pCallback->IsEqual(pThis, pCallback))
            return pNode->info;
    return nullptr;
}

// The action of pThis after pAction, or its first one; with those marked for deletion
template <typename C>
CScriptAction *CScriptManager::FindNextAction(CScriptAction *pAction, C *pThis) {
    auto *pNode = _kActions.GetFirst();
    if (pAction) {
        while (pNode && pNode->info != pAction)
            pNode = pNode->next;
        if (pNode)
            pNode = pNode->next;
    }
    for (; pNode; pNode = pNode->next)
        if (pNode->info->_pCallback->IsEqual(pThis))
            return pNode->info;
    return nullptr;
}

}  // namespace fswth
