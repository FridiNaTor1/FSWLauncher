#include "fswth/script/triggers/CNearDownedTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CNearDownedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CNearDownedTrigger::CreateInstance,
        "CNearDownedTrigger");

CTrigger CNearDownedTrigger::CreateTrigger(CCore *pObserver, float fProximity, unsigned short Side) {
    return CTrigger(new CNearDownedTrigger(pObserver, fProximity, Side));
}

CNearDownedTrigger::CNearDownedTrigger(CCore *pObserver, float fProximity, unsigned short Side)
    : CTriggerExpression(true), _Side(Side), _pObserver(pObserver), _fProximity(fProximity), _TargetList() {}

void CNearDownedTrigger::Clear() {
    _fProximity = 0.0f;
    _TargetList.RemoveAll();
}

bool CNearDownedTrigger::Update(float fDelta) {
    if (!_pObserver || _pObserver->_coreState != CCore::CSTATE_ACTIVE)
        return false;
    const ZeroVector3 pos = _pObserver->_pActor->GetFeetPos();
    _TargetList.RemoveAll();
    const float proximitySq = _fProximity * _fProximity;
    for (auto *node = CScriptManager::Get()._DeadPeople.GetFirst(); node; node = node->GetNext()) {
        CAISoldier *pDowned = node->info->GetAISoldier();
        if (!pDowned || !pDowned->IsOut() || pDowned->_Side != _Side || pDowned->_bSecure || pDowned->IsCarried())
            continue;
        CSoldier *pSoldier = pDowned->_pSoldier->GetSoldier();
        if (pSoldier && pSoldier->IsInPickUpPosition() && DistanceSq2D(pDowned->GetFeetPos(), pos) <= proximitySq)
            _TargetList.Append(node->info);
    }
    return _TargetList.GetCount() > 0;
}

void CNearDownedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pObserver); break;
    case LSP_LINK_LOAD: _pObserver = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE:
        pStream->WriteF32(_fProximity);
        pStream->WriteI16(_Side);
        break;
    case LSP_LOAD:
        _fProximity = pStream->ReadF32();
        _Side = pStream->ReadI16();
        break;
    default: break;
    }
}

const ZeroList<CCore *> &CNearDownedTrigger::GetCoreList() const {
    return _TargetList;
}

CNearDownedTrigger::CNearDownedTrigger()
    : CTriggerExpression(true), _Side(), _pObserver(), _fProximity(), _TargetList() {}

CExpression *CNearDownedTrigger::CreateInstance(CBitStream *pStream) {
    return new CNearDownedTrigger();
}

CRC CNearDownedTrigger::GetTypeID() const {
    return _crcTrigger;
}

CCore *CNearDownedTrigger::GetCore() const {
    return FirstCore(_TargetList);
}

const char *CNearDownedTrigger::GetDebugName() const {
    return "CNearDownedTrigger";
}

}  // namespace fswth
