#include "fswth/script/triggers/CPinnedTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CPinnedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CPinnedTrigger::CreateInstance,
        "CPinnedTrigger");

CTrigger CPinnedTrigger::CreateTrigger(CCore *pCore) {
    return CTrigger(new CPinnedTrigger(pCore));
}

CTrigger CPinnedTrigger::CreateTrigger(CGroupDefinition *pGroupDef) {
    return CTrigger(new CPinnedTrigger(pGroupDef));
}

CPinnedTrigger::CPinnedTrigger(CCore *pCore)
    : CTriggerExpression(true), _pObserverCore(pCore), _pObserverGroupDef(), _pPinnedCore(), _PinnedList() {}

CPinnedTrigger::CPinnedTrigger(CGroupDefinition *pGroupDef)
    : CTriggerExpression(true), _pObserverCore(), _pObserverGroupDef(pGroupDef), _pPinnedCore(), _PinnedList() {}

void CPinnedTrigger::Clear() {
    _pObserverCore = nullptr;
    _pObserverGroupDef = nullptr;
    _pPinnedCore = nullptr;
    _PinnedList.RemoveAll();
}

bool CPinnedTrigger::Update(float fDelta) {
    _PinnedList.RemoveAll();
    _pPinnedCore = nullptr;
    const auto isPinned = [](CAISoldier *pSoldier) {
        const CAIRulesHelper &rules = pSoldier->GetRulesHelperRoot();
        return rules._State == CAIRulesHelper::STATE_SUPPRESSED || rules._bPotShot;
    };
    if (_pObserverCore) {
        CAISoldier *pSoldier = _pObserverCore->GetAISoldier();
        CAIVehicle *pAIVehicle = _pObserverCore->GetAIVehicle();
        const CVehicle *pVehicle = pAIVehicle ? pAIVehicle->GetVehicle() : nullptr;
        // As in CEngagedTrigger: a list with a 0 in it
        if ((pSoldier && isPinned(pSoldier)) || (pVehicle && (pVehicle->_eVehicleState == VEHICLE_STATE_DISABLED ||
                pVehicle->_eVehicleState == VEHICLE_STATE_DEAD)))
            _PinnedList.Append(_pPinnedCore);
    } else {
        for (auto *node = _pObserverGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
            CAISoldier *pSoldier = node->info ? node->info->GetAISoldier() : nullptr;
            if (pSoldier && isPinned(pSoldier))
                _PinnedList.Append(node->info);
        }
    }
    if (_PinnedList.GetCount() < 1)
        return false;
    _pPinnedCore = _PinnedList.GetFirst()->info;
    return true;
}

void CPinnedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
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

uint32_t CPinnedTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pObserverCore) ^ HashGroup(_pObserverGroupDef) ^ HashCore(_pPinnedCore);
}

CCore *CPinnedTrigger::GetCore() const {
    return _pPinnedCore;
}

const ZeroList<CCore *> &CPinnedTrigger::GetCoreList() const {
    return _PinnedList;
}

CPinnedTrigger::CPinnedTrigger()
    : CTriggerExpression(true), _pObserverCore(), _pObserverGroupDef(), _pPinnedCore(), _PinnedList() {}

CExpression *CPinnedTrigger::CreateInstance(CBitStream *pStream) {
    return new CPinnedTrigger();
}

CRC CPinnedTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CPinnedTrigger::GetDebugName() const {
    return "CPinnedTrigger";
}

}  // namespace fswth
