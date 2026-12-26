#include "fswth/script/triggers/CLocatorTrigger.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CLocatorTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CLocatorTrigger::CreateInstance,
        "CLocatorTrigger");

CTrigger CLocatorTrigger::CreateTrigger(CRC crcLocator, CCore *pCore, float fDistance) {
    return CTrigger(new CLocatorTrigger(CScriptManager::Get().GetLocator(crcLocator), pCore, fDistance));
}

CTrigger CLocatorTrigger::CreateTrigger(CLocator *pLocator, CCore *pCore, float fDistance) {
    return CTrigger(new CLocatorTrigger(pLocator, pCore, fDistance));
}

CTrigger CLocatorTrigger::CreateTrigger(CRC crcLocator, unsigned int lFlags, float fDistance) {
    return CTrigger(new CLocatorTrigger(CScriptManager::Get().GetLocator(crcLocator), lFlags, fDistance));
}

CTrigger CLocatorTrigger::CreateTrigger(CLocator *pLocator, unsigned int lFlags, float fDistance) {
    return CTrigger(new CLocatorTrigger(pLocator, lFlags, fDistance));
}

CLocatorTrigger::CLocatorTrigger(CLocator *pLocator, CCore *pCore, float fDistance)
    : CTriggerExpression(true), _vLocation(pLocator->_position), _pCore(pCore), _lFlags(),
      _fDistanceSq(fDistance * fDistance), _coreList() {}

CLocatorTrigger::CLocatorTrigger(CLocator *pLocator, unsigned int lFlags, float fDistance)
    : CTriggerExpression(true), _vLocation(pLocator->_position), _pCore(), _lFlags(lFlags),
      _fDistanceSq(fDistance * fDistance), _coreList() {}

void CLocatorTrigger::Clear() {
    _lFlags = 0;
    _fDistanceSq = 0.0f;
    _pCore = nullptr;
    _coreList.RemoveAll();
}

bool CLocatorTrigger::Update(float fDelta) {
    _coreList.RemoveAll();
    const auto check = [this](CCore *pCore) {
        CAIActor *pActor = pCore->_pActor;
        if (pActor && !pActor->IsOut() && DistanceSq2D(_vLocation, pActor->GetFeetPos()) <= _fDistanceSq)
            _coreList.Append(pCore);
    };
    if (_pCore) {
        if (_pCore->_coreState != CCore::CSTATE_ACTIVE)
            return false;
        check(_pCore);
    } else {
        for (auto *node = CSpawnManager::Get()._CoreList.GetFirst(); node; node = node->GetNext())
            check(node->info);
    }
    return _coreList.GetCount() > 0;
}

void CLocatorTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE:
        pStream->WriteI8(_lFlags);
        pStream->WriteVector3(_vLocation);
        pStream->WriteF32(_fDistanceSq);
        break;
    case LSP_LOAD:
        _lFlags = pStream->ReadI8();
        _vLocation = pStream->ReadVector3();
        _fDistanceSq = pStream->ReadF32();
        break;
    default: break;
    }
}

uint32_t CLocatorTrigger::HashState() const {
    return CExpression::HashState() ^ _vLocation.HashState() ^ HashCore(_pCore) ^ _lFlags ^ FloatBits(_fDistanceSq) ^
           HashCores(_coreList);
}

CCore *CLocatorTrigger::GetCore() const {
    return FirstCore(_coreList);
}

CLocatorTrigger::CLocatorTrigger()
    : CTriggerExpression(true), _vLocation(), _pCore(), _lFlags(), _fDistanceSq(), _coreList() {}

CExpression *CLocatorTrigger::CreateInstance(CBitStream *pStream) {
    return new CLocatorTrigger();
}

CRC CLocatorTrigger::GetTypeID() const {
    return _crcTrigger;
}

const ZeroList<CCore *> &CLocatorTrigger::GetCoreList() const {
    return _coreList;
}

const char *CLocatorTrigger::GetDebugName() const {
    return "CLocatorTrigger";
}

}  // namespace fswth
