#include "fswth/script/triggers/CManualTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

ZeroTree<CManualTrigger *,CRC> CManualTrigger::_kTriggers;
CExpression *CManualTrigger::_pTrueTrigger;
const CRC CManualTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CManualTrigger::CreateInstance,
        "CManualTrigger");

CTrigger CManualTrigger::CreateTrigger(bool bFlagged, bool bEnabled, CRC crcName) {
    CManualTrigger *pTrigger = new CManualTrigger(crcName);
    pTrigger->Set(bFlagged);
    pTrigger->Enable(bEnabled);
    pTrigger->SetUpdated(true);
    if (crcName.GetCRC())
        Attach(pTrigger);
    return CTrigger(pTrigger);
}

CExpression *CManualTrigger::CreateInstance(CBitStream *pStream) {
    CManualTrigger *pTrigger = new CManualTrigger(pStream->ReadCRC());
    if (pTrigger->_crcName.GetCRC())
        Attach(pTrigger);
    return pTrigger;
}

void CManualTrigger::AddActiveRef() {
    CMsgExpression::AddActiveRef();
}

void CManualTrigger::RemActiveRef() {
    CMsgExpression::RemActiveRef();
}

CTrigger CManualTrigger::GetTrueTrigger() {
    if (!_pTrueTrigger) {
        _pTrueTrigger = new CManualTrigger(CRC());
        _pTrueTrigger->AddPassiveRef();
        _pTrueTrigger->Enable(true);
        _pTrueTrigger->Set(true);
        _pTrueTrigger->SetUpdated(true);
    }
    return CTrigger(_pTrueTrigger);
}

void CManualTrigger::LoadSaveTrueTrigger(CBitStream *pStream, TLoadSavePass ePass) {
    if (ePass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pTrueTrigger);
    } else if (ePass == LSP_LINK_LOAD) {
        _pTrueTrigger = static_cast<CExpression *>(LoadPtr(pStream));
        if (_pTrueTrigger)
            _pTrueTrigger->AddPassiveRef();
    }
}

void CManualTrigger::Cleanup() {
    if (_pTrueTrigger)
        _pTrueTrigger->RemPassiveRef();
    _pTrueTrigger = nullptr;
}

CManualTrigger::CManualTrigger(CRC crcName) : CMsgExpression(false), _crcName(crcName) {}

CManualTrigger::~CManualTrigger() {
    if (_crcName.GetCRC())
        Detach(this);
}

void CManualTrigger::Attach(CManualTrigger *pManualTrigger) {
    _kTriggers.Insert(pManualTrigger, pManualTrigger->_crcName);
}

void CManualTrigger::Detach(CManualTrigger *pManualTrigger) {
    if (auto *node = _kTriggers.Find(pManualTrigger->_crcName))
        _kTriggers.Remove(node);
}

void CManualTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CMsgExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE: pStream->WriteCRC(_crcName); break;
    case LSP_TYPE_LOAD: pStream->ReadCRC(); break;
    case LSP_SAVE: pStream->WriteCRC(_crcCoreName); break;
    case LSP_LOAD: _crcCoreName = pStream->ReadCRC(); break;
    default: break;
    }
}

CCore *CManualTrigger::GetCore() const {
    return CSpawnManager::Get().GetCore(_crcCoreName);
}

// Sets a sticky one back too, unlike SetManualTrigger
void CManualTrigger::HandleMessage(MSetManualTrigger &msg) {
    if (msg._cTrigger == _crcName) {
        _bFlagged = msg._bValue;
        Changed();
    }
}

bool CManualTrigger::SetManualTrigger(CRC crcTrigger, bool bFlagged, CRC crcCoreName) {
    CManualTrigger *pTrigger = FindTrigger(crcTrigger);
    if (!pTrigger)
        return false;
    pTrigger->Set(bFlagged);
    pTrigger->_crcCoreName = crcCoreName;
    return true;
}

bool CManualTrigger::GetManualTrigger(CRC crcTrigger, bool &bFlagged) {
    const CManualTrigger *pTrigger = FindTrigger(crcTrigger);
    if (!pTrigger)
        return false;
    bFlagged = pTrigger->_bFlagged;
    return true;
}

CManualTrigger *CManualTrigger::FindTrigger(CRC crcTrigger) {
    if (!crcTrigger.GetCRC())
        return nullptr;
    auto *node = _kTriggers.Find(crcTrigger);
    return node ? node->info : nullptr;
}

void CManualTrigger::Setup() {}

CRC CManualTrigger::GetNameCRC() const {
    return _crcName;  // inlined
}

CRC CManualTrigger::GetCoreName() const {
    return _crcCoreName;  // inlined
}

void CManualTrigger::SetCoreName(CRC value) {
    _crcCoreName = value;  // inlined
}

void CManualTrigger::ClearMessage(MActionsKilled *) {}

void CManualTrigger::Clear() {}

CRC CManualTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
