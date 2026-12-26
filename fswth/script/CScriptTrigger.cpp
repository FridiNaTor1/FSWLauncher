#include "fswth/script/CScriptTrigger.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CExpAnd::_crcTrigger = CScriptManager::Get().AttachCreator(CExpAnd::CreateInstance, "CExpAnd");
const CRC CExpOr::_crcTrigger = CScriptManager::Get().AttachCreator(CExpOr::CreateInstance, "CExpOr");
const CRC CExpNot::_crcTrigger = CScriptManager::Get().AttachCreator(CExpNot::CreateInstance, "CExpNot");

namespace {

void ReplaceIn(CExpression *&pArg, CExpression *pOld, CExpression *pNew) {
    if (pArg != pOld)
        return;
    pArg->RemActiveRef();
    pArg->RemPassiveRef();
    pArg = pNew;
    pArg->AddPassiveRef();
    pArg->AddActiveRef();
}

CExpression *LoadExpression(CBitStream *pStream) {
    CExpression *pExp = static_cast<CExpression *>(CLoadSave::LoadPtr(pStream));
    pExp->AddPassiveRef();
    return pExp;
}

}  // namespace

CExpression::CExpression(bool bTriggerExpression)
    : _lPassiveRefCount(1), _lActiveRefCount(0), _bFlagged(0), _bSticky(0), _bEnabled(1), _bUpdated(0),
      _bTrigger(bTriggerExpression), _bPendingRemove(0) {
    SetOwned(true);
    CScriptManager::Get().AttachExpression(this);
    if (_bTrigger)
        CScriptManager::Get().AttachTriggerExpression(this);
}

CExpression::~CExpression() {
    CExpression::Enable(false);
    // One that waits for a message is only taken from the messages' list when it is switched off; the original leaves it in
    // the triggers' list for ever then
    if (_bTrigger)
        CScriptManager::Get().DetachTriggerExpression(this);
    CScriptManager::Get().DetachExpression(this);
}

bool CExpression::Evaluate() {
    return _bEnabled && _bFlagged;
}

bool CExpression::Update(float) {
    return _bFlagged;
}

void CExpression::Reset() {}

int CExpression::GetActiveRef() const {
    return _lActiveRefCount;  // inlined
}

int CExpression::GetLowestActiveRef() const {
    return _lActiveRefCount;
}

int CExpression::GetHighestActiveRef() const {
    return _lActiveRefCount;
}

int CExpression::GetPassiveRef() const {
    return _lPassiveRefCount;
}

void CExpression::AddActiveRef() {
    _lActiveRefCount++;
    if (_lActiveRefCount == 1 || !_lActiveRefCount)
        CScriptManager::Get().NoteVisit(*this);
}

void CExpression::RemActiveRef() {
    _lActiveRefCount--;
    if (_lActiveRefCount && _lActiveRefCount != -1)
        return;
    CScriptManager::Get().NoteVisit(*this);
    CScriptManager::Get().LookForUnused();
}

void CExpression::AddWaiting(CScriptAction *pAction) {
    _Waiting.push_back(pAction);
}

void CExpression::RemWaiting(CScriptAction *pAction) {
    const auto it = std::find(_Waiting.rbegin(), _Waiting.rend(), pAction);
    if (it == _Waiting.rend())
        return;
    *it = _Waiting.back();
    _Waiting.pop_back();
}

void CExpression::Changed() {
    s_nVersion++;
    for (const CScriptAction *pAction : _Waiting)
        CScriptManager::Get().ForgetResult(*pAction);
}

int CExpression::AddPassiveRef() {
    _lPassiveRefCount++;
    if (_lPassiveRefCount == 2)
        CScriptManager::Get().LookForUnused();
    return _lPassiveRefCount;
}

// The last reference is the script manager's: with it alone the expression waits for its removal.
int CExpression::RemPassiveRef() {
    const int count = --_lPassiveRefCount;
    if (count <= 0) {
        delete this;
        return 0;
    }
    if (count == 1)
        CScriptManager::Get().RemoveExpression_Pending(this);
    else if (count == 2)
        CScriptManager::Get().LookForUnused();
    return _lPassiveRefCount;
}

void CExpression::Replace(CExpression *, CExpression *) {}

bool CExpression::Find(CExpression *pExpression) const {
    return pExpression == this;
}

// (Hundreds are set to what they are in every step: a write would send each of them back to the memory)
void CExpression::Set(bool bFlagged) {
    if (_bFlagged == static_cast<unsigned int>(bFlagged) || (_bFlagged && _bSticky))
        return;
    _bFlagged = bFlagged;
    Changed();
}

void CExpression::Enable(bool bEnable) {
    if (_bEnabled == static_cast<unsigned int>(bEnable))
        return;
    _bEnabled = bEnable;
    Changed();
    if (!_bTrigger)
        return;
    if (bEnable)
        CScriptManager::Get().AttachTriggerExpression(this);
    else
        CScriptManager::Get().DetachTriggerExpression(this);
}

void CExpression::SetSticky(bool value) {
    if (_bSticky == static_cast<unsigned int>(value))
        return;
    _bSticky = value;  // inlined
    Changed();
}

void CExpression::SetUpdated(bool value) {
    if (_bUpdated == static_cast<unsigned int>(value))
        return;
    _bUpdated = value;  // inlined
    CScriptManager::Get().NoteVisit(*this);
}

bool CExpression::IsEnabled() const {
    return _bEnabled;
}

bool CExpression::IsFlaged() const {
    return _bFlagged;
}

bool CExpression::IsUpdated() const {
    return _bUpdated != 0;  // inlined
}

bool CExpression::IsSticky() const {
    return _bSticky != 0;  // inlined
}

bool CExpression::PendingRemove() const {
    return _bPendingRemove != 0;  // inlined
}

void CExpression::PendingRemove(bool bPending) {
    _bPendingRemove = bPending;  // inlined
}

const char *CExpression::GetDebugName() const {
    return "CExpression";
}

void CExpression::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bFlagged);
        pStream->WriteBit(_bEnabled);
        pStream->WriteBit(_bUpdated);
        pStream->WriteBit(_bSticky);
    } else if (pass == LSP_LOAD) {
        _bFlagged = pStream->ReadBit();
        Enable(pStream->ReadBit());
        _bUpdated = pStream->ReadBit();
        _bSticky = pStream->ReadBit();
        _bPendingRemove = 0;
        Changed();
        CScriptManager::Get().NoteVisit(*this);
    }
}

EntityID CExpression::GetEntity() const {
    return EntityID();
}

const ZeroList<EntityID> &CExpression::GetEntityList() const {
    static const ZeroList<EntityID> none;
    return none;
}

CCore *CExpression::GetCore() const {
    return nullptr;
}

const ZeroList<CCore *> &CExpression::GetCoreList() const {
    static const ZeroList<CCore *> none;
    return none;
}

int CExpression::GetInteger() const {
    return 0;
}

float CExpression::GetFloat() const {
    return 0.0f;
}

ZeroVector3 CExpression::GetVector() const {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

ZeroVector3 CExpression::GetPosition() const {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

uint32_t CExpression::HashState() const {
    return static_cast<uint32_t>(_lActiveRefCount) ^ static_cast<uint32_t>(_lPassiveRefCount) ^ _bFlagged ^ _bEnabled ^
           _bUpdated ^ _bSticky;
}

CTriggerExpression::CTriggerExpression(bool bTriggerExpression) : CExpression(bTriggerExpression) {}  // inlined

uint32_t EntityID::HashState() const {
    return static_cast<uint32_t>(_n);  // inlined
}

int EntityID::n() {
    return _n;  // inlined
}

CMsgExpression::CMsgExpression(bool bTriggerExpression) : CTriggerExpression(bTriggerExpression) {
    CScriptManager::Get().AttachMsgExpression(this);
}

CMsgExpression::~CMsgExpression() {
    CScriptManager::Get().DetachMsgExpression(this);
}

void CMsgExpression::Enable(bool bEnable) {
    if (_bEnabled == static_cast<unsigned int>(bEnable))
        return;
    _bEnabled = bEnable;
    Changed();
    if (!_bTrigger)
        return;
    if (bEnable)
        CScriptManager::Get().AttachMsgExpression(this);
    else
        CScriptManager::Get().DetachMsgExpression(this);
}

void CMsgExpression::HandleMessage(MSetManualTrigger &) {}

void CMsgExpression::HandleMessage(MAISoldierInjured &) {}

void CMsgExpression::HandleMessage(MPickedUpMessage &) {}

void CMsgExpression::HandleMessage(MAICASEVAC &) {}

void CMsgExpression::HandleMessage(MAIGrenadeThrown &) {}

void CMsgExpression::HandleMessage(MAIFireSectorSet &) {}

void CMsgExpression::HandleMessage(MAIMoveActionDone &) {}

CExpAnd::CExpAnd() : CExpression(false) {
    CExpAnd::Clear();  // inlined
}

CExpAnd::CExpAnd(CExpression *pLeft, CExpression *pRight) : CExpression(false), _pLeft(pLeft), _pRight(pRight) {
    _pLeft->AddPassiveRef();
    _pRight->AddPassiveRef();
    _bEnabled = 1;
}

CExpAnd::~CExpAnd() {
    _pLeft->RemPassiveRef();
    _pRight->RemPassiveRef();
}

CExpression *CExpAnd::CreateInstance(CBitStream *) {
    return new CExpAnd;
}

CRC CExpAnd::GetTypeID() const {
    return _crcTrigger;
}

bool CExpAnd::Evaluate() {
    if (_bSticky && _bFlagged)
        return true;
    _bFlagged = _pLeft->Evaluate() && _pRight->Evaluate();
    return _bFlagged;
}

void CExpAnd::AddActiveRef() {
    CExpression::AddActiveRef();
    _pLeft->AddActiveRef();
    _pRight->AddActiveRef();
}

void CExpAnd::RemActiveRef() {
    _pLeft->RemActiveRef();
    _pRight->RemActiveRef();
    CExpression::RemActiveRef();
}

void CExpAnd::AddWaiting(CScriptAction *pAction) {
    CExpression::AddWaiting(pAction);
    _pLeft->AddWaiting(pAction);
    _pRight->AddWaiting(pAction);
}

void CExpAnd::RemWaiting(CScriptAction *pAction) {
    CExpression::RemWaiting(pAction);
    _pLeft->RemWaiting(pAction);
    _pRight->RemWaiting(pAction);
}

bool CExpAnd::Find(CExpression *pExpression) const {
    return pExpression == this || _pLeft->Find(pExpression) || _pRight->Find(pExpression);
}

void CExpAnd::Replace(CExpression *pOld, CExpression *pNew) {
    _pLeft->Replace(pOld, pNew);
    _pRight->Replace(pOld, pNew);
    ReplaceIn(_pLeft, pOld, pNew);
    ReplaceIn(_pRight, pOld, pNew);
}

int CExpAnd::GetLowestActiveRef() const {
    const int left = _pLeft ? _pLeft->GetLowestActiveRef() : _lActiveRefCount;
    const int right = _pRight ? _pRight->GetLowestActiveRef() : _lActiveRefCount;
    return std::min({static_cast<int>(_lActiveRefCount), left, right});
}

// The lowest one of the highest ones, as in the original
int CExpAnd::GetHighestActiveRef() const {
    const int left = _pLeft ? _pLeft->GetHighestActiveRef() : _lActiveRefCount;
    const int right = _pRight ? _pRight->GetHighestActiveRef() : _lActiveRefCount;
    return std::min({static_cast<int>(_lActiveRefCount), left, right});
}

void CExpAnd::Enable(bool bEnable) {
    _pLeft->Enable(bEnable);
    _pRight->Enable(bEnable);
}

bool CExpAnd::IsEnabled() {
    return std::as_const(*_pLeft).IsEnabled() && std::as_const(*_pRight).IsEnabled();
}

EntityID CExpAnd::GetEntity() const {
    const EntityID id = _pLeft->GetEntity();
    return id.IsValid() ? id : _pRight->GetEntity();
}

uint32_t CExpAnd::HashState() const {
    return _Hash.Get([this] { return _pLeft->HashState() ^ _pRight->HashState(); });
}

const char *CExpAnd::GetDebugName() const {
    return "CExpAnd";
}

void CExpAnd::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pLeft);
        SavePtr(pStream, _pRight);
    } else if (pass == LSP_LINK_LOAD) {
        _pLeft = LoadExpression(pStream);
        _pRight = LoadExpression(pStream);
    }
}

void CExpAnd::Clear() {
    _pLeft = nullptr;
    _pRight = nullptr;
    _bEnabled = 1;
}

CExpOr::CExpOr() : CExpression(false) {
    CExpOr::Clear();  // inlined
}

CExpOr::CExpOr(CExpression *pLeft, CExpression *pRight) : CExpression(false), _pLeft(pLeft), _pRight(pRight) {
    _pLeft->AddPassiveRef();
    _pRight->AddPassiveRef();
    _bEnabled = 1;
}

CExpOr::~CExpOr() {
    _pLeft->RemPassiveRef();
    _pRight->RemPassiveRef();
}

CExpression *CExpOr::CreateInstance(CBitStream *) {
    return new CExpOr;
}

CRC CExpOr::GetTypeID() const {
    return _crcTrigger;
}

bool CExpOr::Evaluate() {
    if (_bSticky && _bFlagged)
        return true;
    _bFlagged = _pLeft->Evaluate() || _pRight->Evaluate();
    return _bFlagged;
}

void CExpOr::AddActiveRef() {
    CExpression::AddActiveRef();
    _pLeft->AddActiveRef();
    _pRight->AddActiveRef();
}

void CExpOr::RemActiveRef() {
    _pLeft->RemActiveRef();
    _pRight->RemActiveRef();
    CExpression::RemActiveRef();
}

void CExpOr::AddWaiting(CScriptAction *pAction) {
    CExpression::AddWaiting(pAction);
    _pLeft->AddWaiting(pAction);
    _pRight->AddWaiting(pAction);
}

void CExpOr::RemWaiting(CScriptAction *pAction) {
    CExpression::RemWaiting(pAction);
    _pLeft->RemWaiting(pAction);
    _pRight->RemWaiting(pAction);
}

bool CExpOr::Find(CExpression *pExpression) const {
    return pExpression == this || _pLeft->Find(pExpression) || _pRight->Find(pExpression);
}

void CExpOr::Replace(CExpression *pOld, CExpression *pNew) {
    _pLeft->Replace(pOld, pNew);
    _pRight->Replace(pOld, pNew);
    ReplaceIn(_pLeft, pOld, pNew);
    ReplaceIn(_pRight, pOld, pNew);
}

int CExpOr::GetLowestActiveRef() const {
    const int left = _pLeft ? _pLeft->GetLowestActiveRef() : _lActiveRefCount;
    const int right = _pRight ? _pRight->GetLowestActiveRef() : _lActiveRefCount;
    return std::min({static_cast<int>(_lActiveRefCount), left, right});
}

int CExpOr::GetHighestActiveRef() const {
    const int left = _pLeft ? _pLeft->GetHighestActiveRef() : _lActiveRefCount;
    const int right = _pRight ? _pRight->GetHighestActiveRef() : _lActiveRefCount;
    return std::min({static_cast<int>(_lActiveRefCount), left, right});
}

void CExpOr::Enable(bool bEnable) {
    _pLeft->Enable(bEnable);
    _pRight->Enable(bEnable);
}

bool CExpOr::IsEnabled() {
    return std::as_const(*_pLeft).IsEnabled() || std::as_const(*_pRight).IsEnabled();
}

EntityID CExpOr::GetEntity() const {
    const EntityID id = _pLeft->GetEntity();
    return id.IsValid() ? id : _pRight->GetEntity();
}

uint32_t CExpOr::HashState() const {
    return _Hash.Get([this] { return _pLeft->HashState() ^ _pRight->HashState(); });
}

const char *CExpOr::GetDebugName() const {
    return "CExpOr";
}

void CExpOr::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pLeft);
        SavePtr(pStream, _pRight);
    } else if (pass == LSP_LINK_LOAD) {
        _pLeft = LoadExpression(pStream);
        _pRight = LoadExpression(pStream);
    }
}

void CExpOr::Clear() {
    _pLeft = nullptr;
    _pRight = nullptr;
    _bEnabled = 1;
}

CExpNot::CExpNot() : CExpression(false) {
    CExpNot::Clear();  // inlined
}

CExpNot::CExpNot(CExpression *pArg) : CExpression(false), _pArg(pArg) {
    _pArg->AddPassiveRef();
    _bEnabled = 1;
}

CExpNot::~CExpNot() {
    _pArg->RemPassiveRef();
}

CExpression *CExpNot::CreateInstance(CBitStream *) {
    return new CExpNot;
}

CRC CExpNot::GetTypeID() const {
    return _crcTrigger;
}

bool CExpNot::Evaluate() {
    if (_bSticky && _bFlagged)
        return true;
    _bFlagged = !_pArg->Evaluate();
    return _bFlagged;
}

void CExpNot::AddActiveRef() {
    CExpression::AddActiveRef();
    _pArg->AddActiveRef();
}

void CExpNot::RemActiveRef() {
    _pArg->RemActiveRef();
    CExpression::RemActiveRef();
}

void CExpNot::AddWaiting(CScriptAction *pAction) {
    CExpression::AddWaiting(pAction);
    _pArg->AddWaiting(pAction);
}

void CExpNot::RemWaiting(CScriptAction *pAction) {
    CExpression::RemWaiting(pAction);
    _pArg->RemWaiting(pAction);
}

bool CExpNot::Find(CExpression *pExpression) const {
    return pExpression == this || _pArg->Find(pExpression);
}

void CExpNot::Replace(CExpression *pOld, CExpression *pNew) {
    _pArg->Replace(pOld, pNew);
    ReplaceIn(_pArg, pOld, pNew);
}

int CExpNot::GetLowestActiveRef() const {
    return _pArg ? std::min(static_cast<int>(_lActiveRefCount), _pArg->GetLowestActiveRef()) : _lActiveRefCount;
}

int CExpNot::GetHighestActiveRef() const {
    return _pArg ? std::min(static_cast<int>(_lActiveRefCount), _pArg->GetHighestActiveRef()) : _lActiveRefCount;
}

void CExpNot::Enable(bool bEnable) {
    _pArg->Enable(bEnable);
}

bool CExpNot::IsEnabled() {
    return std::as_const(*_pArg).IsEnabled();
}

EntityID CExpNot::GetEntity() const {
    return _pArg->GetEntity();
}

uint32_t CExpNot::HashState() const {
    return _Hash.Get([this] { return _pArg->HashState(); });
}

const char *CExpNot::GetDebugName() const {
    return "CExpNot";
}

void CExpNot::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE)
        SavePtr(pStream, _pArg);
    else if (pass == LSP_LINK_LOAD)
        _pArg = LoadExpression(pStream);
}

void CExpNot::Clear() {
    _pArg = nullptr;
    _bEnabled = 1;
}

CCondition::CCondition() : _pExp(nullptr) {}  // inlined

CCondition::CCondition(CExpression *pExp) : _pExp(pExp) {
    if (_pExp)
        _pExp->AddPassiveRef();  // inlined
}

CCondition::CCondition(const CTrigger &kTrigger) : CCondition(kTrigger._pExp) {}  // inlined

CCondition::CCondition(const CCondition &kCondition) : CCondition(kCondition._pExp) {}  // inlined

CCondition::~CCondition() {
    if (_pExp)
        _pExp->RemPassiveRef();
}

CCondition &CCondition::operator=(const CCondition &kCondition) {
    CExpression *pOld = _pExp;
    _pExp = kCondition._pExp;
    if (_pExp)
        _pExp->AddPassiveRef();
    if (pOld)
        pOld->RemPassiveRef();
    return *this;  // inlined
}

bool CCondition::IsEnabled() const {
    return std::as_const(*_pExp).IsEnabled();  // inlined
}

bool CCondition::Evaluate() {
    return _pExp && _pExp->Evaluate();  // inlined
}

bool CCondition::Find(CExpression *pExpression) const {
    return _pExp && _pExp->Find(pExpression);  // inlined
}

CExpression *CCondition::GetExpression() const {
    return _pExp;  // inlined
}

uint32_t CCondition::HashState() const {
    return _pExp->HashState();  // inlined
}

// The only one that takes an empty side
CCondition CCondition::operator&&(const CCondition &b) {
    if (!_pExp && b._pExp)
        return CCondition(b._pExp);
    if (_pExp && !b._pExp)
        return CCondition(_pExp);
    return CCondition(new CExpAnd(_pExp, b._pExp));
}

CCondition CCondition::operator||(const CCondition &b) {
    return CCondition(new CExpOr(_pExp, b._pExp));
}

CCondition CCondition::operator&&(const CTrigger &b) {
    return CCondition(new CExpAnd(_pExp, b._pExp));
}

CCondition CCondition::operator||(const CTrigger &b) {
    return CCondition(new CExpOr(_pExp, b._pExp));
}

CCondition CCondition::operator!() {
    return CCondition(new CExpNot(_pExp));
}

CTrigger::CTrigger() : _pExp(nullptr) {
    SetOwned(true);  // inlined
}

CTrigger::CTrigger(CExpression *pExp) : _pExp(pExp) {
    if (_pExp)
        _pExp->AddPassiveRef();
}

CTrigger::CTrigger(const CTrigger &kTrigger) : CLoadSave(kTrigger), _pExp(kTrigger._pExp) {
    if (_pExp)
        _pExp->AddPassiveRef();
}

CTrigger::~CTrigger() {
    if (_pExp)
        _pExp->RemPassiveRef();
}

// The actions that wait for the old expression wait for the new one from here on.
CTrigger &CTrigger::operator=(const CTrigger &kTrigger) {
    if (_pExp) {
        CScriptManager::Get().RelinkActions(_pExp, kTrigger._pExp);
        _pExp->RemPassiveRef();
    }
    _pExp = kTrigger._pExp;
    if (_pExp)
        _pExp->AddPassiveRef();
    return *this;
}

const char *CTrigger::GetDebugName() const {
    return "CTrigger";
}

void CTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pExp);
    } else if (pass == LSP_LINK_LOAD) {
        CExpression *pOld = _pExp;
        _pExp = static_cast<CExpression *>(LoadPtr(pStream));
        if (_pExp)
            _pExp->AddPassiveRef();
        if (pOld)
            pOld->RemPassiveRef();
    }
}

// An expression no action waits for is not updated with the others.
CTrigger::operator bool() {
    if (!_pExp)
        return false;
    if (_pExp->GetLowestActiveRef() < 1) {
        _pExp->Set(_pExp->Update(0.0f));
        _pExp->SetUpdated(true);
    }
    return _pExp->Evaluate();
}

bool CTrigger::Evaluate() {
    return _pExp && _pExp->Evaluate();  // inlined
}

CExpression *CTrigger::GetExpression() const {
    return _pExp;  // inlined
}

EntityID CTrigger::GetEntity() const {
    return _pExp->GetEntity();  // inlined
}

const ZeroList<EntityID> &CTrigger::GetEntityList() const {
    return _pExp->GetEntityList();  // inlined
}

CCore *CTrigger::GetCore() const {
    return _pExp->GetCore();  // inlined
}

const ZeroList<CCore *> &CTrigger::GetCoreList() const {
    return _pExp->GetCoreList();  // inlined
}

int CTrigger::GetInteger() const {
    return _pExp->GetInteger();  // inlined
}

float CTrigger::GetFloat() const {
    return _pExp->GetFloat();  // inlined
}

ZeroVector3 CTrigger::GetVector() const {
    return _pExp->GetVector();  // inlined
}

ZeroVector3 CTrigger::GetPosition() const {
    return _pExp->GetPosition();  // inlined
}

void CTrigger::Set(bool bFlagged) {
    if (_pExp)
        _pExp->Set(bFlagged);  // inlined
}

void CTrigger::Enable(bool bEnable) {
    if (_pExp)
        _pExp->Enable(bEnable);  // inlined
}

void CTrigger::Reset() {
    if (_pExp)
        _pExp->Reset();  // inlined
}

bool CTrigger::IsCreated() const {
    return _pExp != nullptr;  // inlined
}

bool CTrigger::IsEnabled() const {
    return _pExp && std::as_const(*_pExp).IsEnabled();  // inlined
}

uint32_t CTrigger::HashState() const {
    return _pExp ? _pExp->HashState() : 0;  // inlined
}

CCondition CTrigger::operator&&(const CCondition &kCondition) {
    return CCondition(new CExpAnd(_pExp, kCondition._pExp));
}

CCondition CTrigger::operator||(const CCondition &kCondition) {
    return CCondition(new CExpOr(_pExp, kCondition._pExp));
}

CCondition CTrigger::operator&&(const CTrigger &kCondition) {
    return CCondition(new CExpAnd(_pExp, kCondition._pExp));
}

CCondition CTrigger::operator||(const CTrigger &kCondition) {
    return CCondition(new CExpOr(_pExp, kCondition._pExp));
}

CCondition CTrigger::operator!() {
    return CCondition(new CExpNot(_pExp));
}

}  // namespace fswth
