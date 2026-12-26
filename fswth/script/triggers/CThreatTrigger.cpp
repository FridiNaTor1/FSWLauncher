#include "fswth/script/triggers/CThreatTrigger.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CThreatTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CThreatTrigger::CreateInstance,
        "CThreatTrigger");

CTrigger CThreatTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CThreatTrigger(pCore));
}

CTrigger CThreatTrigger::CreateTrigger(CGroupDefinition *pGroupDef) {
    return CTrigger(new CThreatTrigger(pGroupDef));
}

CThreatTrigger::CThreatTrigger(CCore *pCore)
    : CTriggerExpression(true), _pObserverCore(pCore), _pObserverGroupDef(), _pThreatCore(), _threatList() {}

CThreatTrigger::CThreatTrigger(CGroupDefinition *pGroupDef)
    : CTriggerExpression(true), _pObserverCore(), _pObserverGroupDef(pGroupDef), _pThreatCore(), _threatList() {}

void CThreatTrigger::Clear() {
    _pObserverCore = nullptr;
    _pObserverGroupDef = nullptr;
    _pThreatCore = nullptr;
    _threatList.RemoveAll();
}

bool CThreatTrigger::Update(float fDelta) {
    _threatList.RemoveAll();
    const CAIThreat *pThreat = nullptr;
    const auto look = [&](CAIActor *pActor) {
        for (auto *node = pActor->_ThreatTracker._Threats.GetFirst(); node; node = node->GetNext()) {
            if (const CAIActor *pThreatActor = node->info._pActor->_pActor)
                _threatList.Append(pThreatActor->_pCore);
        }
        if (!pThreat)
            pThreat = pActor->_ThreatTracker.ForceChooseThreat();
    };
    if (_pObserverCore) {
        if (_pObserverCore->_pActor)
            look(_pObserverCore->_pActor);
    } else {
        for (auto *node = _pObserverGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
            if (node->info && node->info->_pActor)
                look(node->info->_pActor);
        }
    }
    if (!pThreat)
        return false;
    _pThreatCore = pThreat->_pActor->_pActor->_pCore;
    return true;
}

void CThreatTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pObserverCore);
        if (!_pObserverCore)
            pStream->WriteCRC(_pObserverGroupDef->_crcGroupName);
    } else if (pass == LSP_LINK_LOAD) {
        _pObserverCore = static_cast<CCore *>(LoadPtr(pStream));
        if (!_pObserverCore)
            _pObserverGroupDef = CGroupManager::Get().GetGroupDefinition(pStream->ReadCRC());
    }
}

uint32_t CThreatTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pObserverCore) ^ HashGroup(_pObserverGroupDef) ^ HashCore(_pThreatCore);
}

CCore *CThreatTrigger::GetCore() const {
    return _pThreatCore;
}

CThreatTrigger::CThreatTrigger()
    : CTriggerExpression(true), _pObserverCore(), _pObserverGroupDef(), _pThreatCore(), _threatList() {}

CExpression *CThreatTrigger::CreateInstance(CBitStream *pStream) {
    return new CThreatTrigger();
}

CRC CThreatTrigger::GetTypeID() const {
    return _crcTrigger;
}

const ZeroList<CCore *> &CThreatTrigger::GetCoreList() const {
    return _threatList;
}

const char *CThreatTrigger::GetDebugName() const {
    return "CThreatTrigger";
}

}  // namespace fswth
