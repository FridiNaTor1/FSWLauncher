#include "fswth/script/triggers/CDownTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CDownTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CDownTrigger::CreateInstance,
        "CDownTrigger");

CTrigger CDownTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CDownTrigger(pCore));
}

CTrigger CDownTrigger::CreateTrigger(CGroupDefinition *pGroup) {
    return CTrigger(new CDownTrigger(pGroup));
}

CTrigger CDownTrigger::CreateTrigger(CRC crcPropWithActor) {
    return CTrigger(new CDownTrigger(crcPropWithActor));
}

CDownTrigger::CDownTrigger(CCore *pCore) : CTriggerExpression(true), _pCore(pCore), _pGroup(), _crcAIActor() {}

CDownTrigger::CDownTrigger(CGroupDefinition *pGroup)
    : CTriggerExpression(true), _pCore(), _pGroup(pGroup), _crcAIActor() {}

CDownTrigger::CDownTrigger(CRC crcPropWithActor)
    : CTriggerExpression(true), _pCore(), _pGroup(), _crcAIActor(crcPropWithActor) {}

void CDownTrigger::Clear() {
    _pCore = nullptr;
    _pGroup = nullptr;
    _crcAIActor = 0;
}

bool CDownTrigger::Update(float fDelta) {
    if (_pCore)
        return UpdateCore(fDelta);
    if (_pGroup)
        return UpdateGroup(fDelta);
    return UpdateProp(fDelta);
}

bool CDownTrigger::UpdateProp(float fDelta) {
    const CProp *pProp = _crcAIActor.GetCRC() ? CPropManager::Get().FindProp(_crcAIActor) : nullptr;
    if (!pProp)
        return false;
    return pProp->_pAIActor ? pProp->_pAIActor->IsOut() : pProp->_lCurrentHealth == 0;
}

bool CDownTrigger::UpdateCore(float fDelta) {
    if (CAISoldier *pSoldier = _pCore->GetAISoldier())
        return pSoldier->IsOut();
    if (CAIVehicle *pVehicle = _pCore->GetAIVehicle())
        return pVehicle->IsOut() || pVehicle->GetVehicle()->_lCurrentHealth == 0;
    return _bFlagged;
}

bool CDownTrigger::UpdateGroup(float fDelta) {
    for (auto *node = _pGroup->_coreList.GetFirst(); node; node = node->GetNext()) {
        const CCore *pCore = node->info;
        if (pCore->_pActor ? !pCore->_pActor->IsOut() : pCore->_iNumberOfDeaths == 0 && !pCore->_bDiedPreviousLevel)
            return false;
    }
    return true;
}

void CDownTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE:
        pStream->WriteCRC(_crcAIActor);
        pStream->WriteCRC(_pGroup ? _pGroup->_crcGroupName : CRC());
        break;
    case LSP_LOAD:
        _crcAIActor = pStream->ReadCRC();
        _pGroup = CGroupManager::Get().GetGroupDefinition(pStream->ReadCRC());
        break;
    default: break;
    }
}

uint32_t CDownTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore);
}

CDownTrigger::CDownTrigger() : CTriggerExpression(true), _pCore(), _pGroup(), _crcAIActor() {}  // inlined

CExpression *CDownTrigger::CreateInstance(CBitStream *pStream) {
    return new CDownTrigger();
}

CRC CDownTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CDownTrigger::GetDebugName() const {
    return "CDownTrigger";
}

}  // namespace fswth
