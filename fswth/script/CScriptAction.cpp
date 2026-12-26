#include "fswth/script/CScriptAction.h"

#include "fswth/libraries/zero/ZeroMathTypes.h"


namespace fswth {

CScriptAction::CScriptAction(CScriptInstanceCallback *pCallback, const CCondition &Condition, float fDelay)
    : _bNew(true), _bDelete(false), _fDelay(fDelay), _fDelayTime(0.0f), _kCondition(Condition), _pCallback(pCallback),
      _pParam(nullptr) {
    if (_kCondition._pExp) {
        _kCondition._pExp->AddActiveRef();
        _kCondition._pExp->AddWaiting(this);
    }
}

CScriptAction::~CScriptAction() {
    if (_kCondition._pExp) {
        _kCondition._pExp->RemWaiting(this);
        _kCondition._pExp->RemActiveRef();
    }
    delete _pCallback;
}

void CScriptAction::Replace(CExpression *pOld, CExpression *pNew) {
    if (!_kCondition._pExp)
        return;
    _kCondition._pExp->Replace(pOld, pNew);
    if (_kCondition._pExp != pOld)
        return;
    pOld->RemActiveRef();
    pNew->AddActiveRef();
    _kCondition = CCondition(pNew);
}

bool CScriptAction::Process(float fDelta) {
    return !_kCondition.IsEnabled() || Process(_kCondition.Evaluate(), fDelta);
}

bool CScriptAction::Process(bool bHolds, float fDelta) {
    if (bHolds || _fDelayTime > 0.0f)
        _fDelayTime += fDelta;
    if (_fDelayTime <= _fDelay)
        return true;
    _fDelayTime = 0.0f;
    CScriptManager::Get().SetLastExpression(_kCondition._pExp);
    CScriptManager::Get().SetLastAction(this);
    return _pCallback->Process();
}

uint32_t CScriptAction::HashState() const {
    const uint32_t hash = static_cast<uint32_t>(_bNew != _bDelete) ^ FloatBits(_fDelay) ^ FloatBits(_fDelayTime) ^
                          _kCondition.HashState();
    return _pCallback ? _pCallback->GetFuncCRC().GetCRC() ^ hash : hash;
}

bool CScriptAction::IsEqual(void *pThis) const {
    return _pCallback->IsEqual(pThis);  // inlined
}

bool CScriptAction::IsEqual(void *pThis, CScriptCallback *pCallback) const {
    return _pCallback->IsEqual(pThis, pCallback);  // inlined
}

bool CScriptAction::IsNew() const {
    return _bNew;  // inlined
}

void CScriptAction::SetNew(bool value) {
    _bNew = value;  // inlined
}

void CScriptAction::MarkDelete(bool bDelete) {
    _bDelete = bDelete;  // inlined
    CScriptManager::Get().WakeAction(*this);
}

bool CScriptAction::ShouldDelete() const {
    return _bDelete;  // inlined
}

const CScriptInstanceCallback *CScriptAction::GetCallback() const {
    return _pCallback;
}

const CCondition &CScriptAction::GetCondition() const {
    return _kCondition;  // inlined
}

float CScriptAction::GetDelay() const {
    return _fDelay;  // inlined
}

float CScriptAction::GetDelayTime() const {
    return _fDelayTime;  // inlined
}

void CScriptAction::SetDelayTime(float value) {
    _fDelayTime = value;  // inlined
}

CLoadSave *CScriptAction::GetParam() const {
    return _pParam;  // inlined
}

void CScriptAction::SetParam(CLoadSave *value) {
    _pParam = value;  // inlined
}

}  // namespace fswth
