#include "fswth/script/triggers/CLDRTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

float LDR_UPDATE_DELAY = 0.33f;
const CRC CLDRTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CLDRTrigger::CreateInstance, "CLDRTrigger");

CTrigger CLDRTrigger::CreateTrigger(CCore *pTargetCore, unsigned int lFlags) {
    return CTrigger(new CLDRTrigger(pTargetCore, lFlags));
}

CTrigger CLDRTrigger::CreateTrigger(CCore *pTargetCore, CGroupDefinition *pGroupDef) {
    return CTrigger(new CLDRTrigger(pTargetCore, pGroupDef));
}

CTrigger CLDRTrigger::CreateTrigger(CCore *pTargetCore, CCore *pCore) {
    return CTrigger(new CLDRTrigger(pTargetCore, pCore));
}

CTrigger CLDRTrigger::CreateTrigger(CGroupDefinition *pTargetGroupDef, CGroupDefinition *pGroupDef) {
    return CTrigger(new CLDRTrigger(pTargetGroupDef, pGroupDef));
}

CLDRTrigger::CLDRTrigger(CCore *pTargetCore, unsigned int lFlags)
    : CTriggerExpression(true), _pTargetCore(pTargetCore), _pTargetGroupDef(), _coreList(), _pCore(), _pGroupDef(),
      _lFlags(lFlags),
      _fUpdateCounter(LDR_UPDATE_DELAY) {}

CLDRTrigger::CLDRTrigger(CCore *pTargetCore, CGroupDefinition *pGroupDef)
    : CTriggerExpression(true), _pTargetCore(pTargetCore), _pTargetGroupDef(), _coreList(), _pCore(),
      _pGroupDef(pGroupDef), _lFlags(),
      _fUpdateCounter(LDR_UPDATE_DELAY) {}

CLDRTrigger::CLDRTrigger(CCore *pTargetCore, CCore *pCore)
    : CTriggerExpression(true), _pTargetCore(pTargetCore), _pTargetGroupDef(), _coreList(), _pCore(pCore),
      _pGroupDef(), _lFlags(),
      _fUpdateCounter(LDR_UPDATE_DELAY) {}

CLDRTrigger::CLDRTrigger(CGroupDefinition *pTargetGroupDef, CGroupDefinition *pGroupDef)
    : CTriggerExpression(true), _pTargetCore(), _pTargetGroupDef(pTargetGroupDef), _coreList(), _pCore(),
      _pGroupDef(pGroupDef), _lFlags(),
      _fUpdateCounter(LDR_UPDATE_DELAY) {}

void CLDRTrigger::Clear() {
    _lFlags = 0;
    _coreList.RemoveAll();
    _pCore = nullptr;
    _pGroupDef = nullptr;
    _pTargetCore = nullptr;
    _pTargetGroupDef = nullptr;
    _fUpdateCounter = LDR_UPDATE_DELAY;
}

bool CLDRTrigger::Update(float fDelta) {
    _fUpdateCounter -= fDelta;
    if (_fUpdateCounter > 0.0f)
        return _coreList.GetCount() > 0;
    _fUpdateCounter = LDR_UPDATE_DELAY;
    _coreList.RemoveAll();

    const auto near = [](CAISoldier *pSoldier, const ZeroVector3 &pos) {
        return CRulesManager::Get().WithinShortRange(pSoldier->GetWorldPos(), pos);
    };
    CAISoldier *pTarget = _pTargetCore ? _pTargetCore->GetAISoldier() : nullptr;
    if (!pTarget && (_pCore || !_pGroupDef || _pTargetCore))
        return false;

    if (_pCore) {
        CAISoldier *pSoldier = _pCore->GetAISoldier();
        // It is the target that goes into the list here
        if (pSoldier && !pSoldier->IsOut() && !pTarget->IsOut() && near(pSoldier, pTarget->GetWorldPos()))
            _coreList.Append(_pTargetCore);
    } else if (_pGroupDef && _pTargetCore) {
        const ZeroVector3 pos = pTarget->GetWorldPos();
        for (auto *node = _pGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
            CCore *pCore = node->info;
            CAISoldier *pSoldier = pCore ? pCore->GetAISoldier() : nullptr;
            if (pSoldier && pCore->_coreState == CCore::CSTATE_ACTIVE && pCore != _pTargetCore && near(pSoldier, pos))
                _coreList.Append(pCore);
        }
    } else if (_pGroupDef) {
        for (auto *target = _pTargetGroupDef->_coreList.GetFirst(); target; target = target->GetNext()) {
            CCore *pTargetCore = target->info;
            if (!pTargetCore || pTargetCore->_coreState != CCore::CSTATE_ACTIVE)
                continue;
            const ZeroVector3 pos = pTargetCore->GetAISoldier()->GetWorldPos();
            for (auto *node = _pGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
                CCore *pCore = node->info;
                if (pCore && pCore->_coreState == CCore::CSTATE_ACTIVE && pCore != pTargetCore &&
                        near(pCore->GetAISoldier(), pos))
                    _coreList.Append(pCore);
            }
        }
    } else {
        const ZeroVector3 pos = pTarget->GetWorldPos();
        for (auto *node = CSpawnManager::Get()._CoreList.GetFirst(); node; node = node->GetNext()) {
            CCore *pCore = node->info;
            CAISoldier *pSoldier = pCore->_coreState == CCore::CSTATE_ACTIVE ? pCore->GetAISoldier() : nullptr;
            if (!pSoldier || pCore == _pTargetCore)
                continue;
            if (!(_lFlags & (pSoldier->IsHostileTo(*pTarget) ? 2 : 1)) && !pSoldier->IsOut() && near(pSoldier, pos))
                _coreList.Append(pCore);
        }
    }
    return _coreList.GetCount() > 0;
}

void CLDRTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pCore);
        SavePtr(pStream, _pTargetCore);
        SaveGroup(pStream, _pGroupDef);
        SaveGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(LoadPtr(pStream));
        _pTargetCore = static_cast<CCore *>(LoadPtr(pStream));
        LoadGroup(pStream, _pGroupDef);
        LoadGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_SAVE: pStream->WriteI8(_lFlags); break;
    case LSP_LOAD:
        _lFlags = pStream->ReadI8();
        _bFlagged = false;
        break;
    default: break;
    }
}

uint32_t CLDRTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pTargetCore) ^ HashCore(_pCore) ^ _lFlags ^ HashCores(_coreList);
}

CCore *CLDRTrigger::GetCore() const {
    return FirstCore(_coreList);
}

const ZeroList<CCore *> &CLDRTrigger::GetCoreList() const {
    return _coreList;
}

CLDRTrigger::CLDRTrigger()
    : CTriggerExpression(true), _pTargetCore(), _pTargetGroupDef(), _coreList(), _pCore(), _pGroupDef(), _lFlags(),
      _fUpdateCounter(LDR_UPDATE_DELAY) {}

CExpression *CLDRTrigger::CreateInstance(CBitStream *pStream) {
    return new CLDRTrigger();
}

CRC CLDRTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CLDRTrigger::GetDebugName() const {
    return "CLDRTrigger";
}

}  // namespace fswth
