#include "fswth/script/triggers/CEngagedTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CEngagedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CEngagedTrigger::CreateInstance,
        "CEngagedTrigger");

CTrigger CEngagedTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CEngagedTrigger(pCore));
}

CTrigger CEngagedTrigger::CreateTrigger(CGroupDefinition *pGroupDef) {
    return CTrigger(new CEngagedTrigger(pGroupDef));
}

CEngagedTrigger::CEngagedTrigger(CCore *pCore)
    : CTriggerExpression(true), _pObserverCore(pCore), _pObserverGroupDef(), _pEngagedCore(), _EngagedList() {}

CEngagedTrigger::CEngagedTrigger(CGroupDefinition *pGroupDef)
    : CTriggerExpression(true), _pObserverCore(), _pObserverGroupDef(pGroupDef), _pEngagedCore(), _EngagedList() {}

void CEngagedTrigger::Clear() {
    _pObserverCore = nullptr;
    _pObserverGroupDef = nullptr;
    _pEngagedCore = nullptr;
    _EngagedList.RemoveAll();
}

bool CEngagedTrigger::Update(float fDelta) {
    _EngagedList.RemoveAll();
    _pEngagedCore = nullptr;
    const auto isEngaged = [](CAISoldier *pSoldier) {
        const CAIRulesHelper &rules = pSoldier->GetRulesHelperRoot();
        return (rules._State == CAIRulesHelper::STATE_ENGAGED && rules._InTeamSectorCount > 0) ||
               rules._State == CAIRulesHelper::STATE_SUPPRESSED || rules._bPotShot;
    };
    if (_pObserverCore) {
        CAISoldier *pSoldier = _pObserverCore->GetAISoldier();
        if (!pSoldier)
            return false;
        // The original appends the engaged core, which is still 0 here: the list is not empty, but GetCore gives 0
        if (isEngaged(pSoldier))
            _EngagedList.Append(_pEngagedCore);
    } else {
        for (auto *node = _pObserverGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
            CAISoldier *pSoldier = node->info ? node->info->GetAISoldier() : nullptr;
            if (pSoldier && isEngaged(pSoldier))
                _EngagedList.Append(node->info);
        }
    }
    if (_EngagedList.GetCount() < 1)
        return false;
    _pEngagedCore = _EngagedList.GetFirst()->info;
    return true;
}

void CEngagedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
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

uint32_t CEngagedTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pObserverCore) ^ HashGroup(_pObserverGroupDef) ^ HashCore(
            _pEngagedCore);
}

CCore *CEngagedTrigger::GetCore() const {
    return _pEngagedCore;
}

const ZeroList<CCore *> &CEngagedTrigger::GetCoreList() const {
    return _EngagedList;
}

CEngagedTrigger::CEngagedTrigger()
    : CTriggerExpression(true), _pObserverCore(), _pObserverGroupDef(), _pEngagedCore(), _EngagedList() {}

CExpression *CEngagedTrigger::CreateInstance(CBitStream *pStream) {
    return new CEngagedTrigger();
}

CRC CEngagedTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CEngagedTrigger::GetDebugName() const {
    return "CEngagedTrigger";
}

}  // namespace fswth
