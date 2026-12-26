#include "fswth/script/behaviors/scriptbehaviors/CCASEVACHere.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIMedicTreatAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CSpawningDoneTrigger.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCASEVACHere> g_CCASEVACHere("[CCASEVACHereDescriptor]");
[[maybe_unused]] static CRC crcOnMedicSpawned = RegisterScriptAction<CCASEVACHere>(&CCASEVACHere::OnMedicSpawned,
        CRC("CCASEVACHere::OnMedicSpawned"));
[[maybe_unused]] static CRC crcOnMedicDone = RegisterScriptAction<CCASEVACHere>(&CCASEVACHere::OnMedicDone,
        CRC("CCASEVACHere::OnMedicDone"));

CCASEVACHere::CCASEVACHere() {
    _bActive = false;
    _pPatient = nullptr;
    _pNearestNode = nullptr;
    CCASEVACManager::Get().SetCASEVACHere(this);
}

CCASEVACHere::~CCASEVACHere() {}

void CCASEVACHere::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    _bActive = Activated;
}

bool CCASEVACHere::CallForMedic(CCore *pDownedSoldier) {
    if (!pDownedSoldier || pDownedSoldier->_coreState != CCore::CSTATE_ACTIVE || !pDownedSoldier->_pActor->IsOut() ||
            pDownedSoldier->_cFaction != _crcFaction)
        return false;
    CCore *pMedic = CSpawnManager::Get().GetCore(_crcMedic);
    if (!pMedic || pMedic->_coreState == CCore::CSTATE_ACTIVE)
        return false;
    const ZeroVector3 vDowned = pDownedSoldier->_pActor->GetFeetPos();
    CSpawnNode *pNearest = nullptr;
    float fNearest = 1000000.0f;
    for (auto *node = CSpawnManager::Get()._SpawnNodeList.GetFirst(); node; node = node->next) {
        CSpawnNode &spawn = node->info;
        if (spawn._eStatus != CSpawnNode::ACTIVE || !spawn._bCASEVAC || !spawn.CoreCanSpawnHere(pDownedSoldier))
            continue;
        const ZeroVector3 pos = spawn._pPath->GetLocator(0)->GetPosition();
        const float x = pos.x - vDowned.x, z = pos.z - vDowned.z;
        const float fDist = std::sqrt(x * x + z * z);
        if (fDist < fNearest || !pNearest) {
            pNearest = &spawn;
            fNearest = fDist;
        }
    }
    if (!pNearest)
        return false;
    CLocator *pLocator = pNearest->_pPath->GetLocator(0);
    CSpawnManager::Get().SpawnCore(pMedic, pLocator, pLocator, false, false);
    CreateScriptAction(this, crcOnMedicSpawned, CSpawningDoneTrigger::CreateTrigger(pMedic), 0.0f);
    _pPatient = pDownedSoldier;
    _pNearestNode = pNearest;
    return true;
}

bool CCASEVACHere::OnMedicSpawned() {
    CCore *pCore = CSpawnManager::Get().GetCore(_crcMedic);
    CAISoldier *pMedic = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    CAISoldier *pPatient = _pPatient->_pActor ? _pPatient->_pActor->GetSoldierPtr() : nullptr;
    if (!pMedic || !pPatient)
        return false;
    if ((pCore->_eType == CCore::CT_CIVILIAN || pCore->_eType == CCore::CT_SOLDIER) && pCore->_pScript)
        static_cast<CEntityScript *>(pCore->_pScript)->SetController(static_cast<CEntityScript::ControllerType>(2));
    // He goes away to one of the inner points of the path, chosen at random when there are several.
    const CPath *pPath = _pNearestNode->_pPath;
    int index = pPath->GetNbLocators();
    if (index == 1)
        index = 0;
    else if (index < 4)
        index = 1;
    else
        index = CRandomManager::Get().GetAIRand().GetRand(index - 2) + 1;
    CAIMedicTreatActionSetup setup(pMedic, _pPatient, pMedic->GetFeetPos(), pPath->GetLocator(index)->GetPosition());
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAIMedicTreatAction *>(nullptr), &setup);
    pMedic->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CreateScriptAction(this, crcOnMedicDone, CActionTrigger::CreateTrigger(actionH), 0.0f);
    return false;
}

bool CCASEVACHere::OnMedicDone() {
    CCore *pCore = CSpawnManager::Get().GetCore(_crcMedic);
    CAISoldier *pMedic = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    if (!pMedic)
        return false;
    if (!pMedic->IsOut()) {
        CSpawnManager::Get().DespawnCore(pCore);
        return false;
    }
    CAISoldier *pPatient = _pPatient->_pActor ? _pPatient->_pActor->GetSoldierPtr() : nullptr;
    if (pPatient && pPatient->_bSecure) {
        pPatient->_pSoldier->ResetIdle();
        pPatient->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
        pPatient->SetDamageState(DMG_DEAD, nullptr, true, DAMAGE_ST_UNKNOWN);
    }
    return false;
}

void CCASEVACHere::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Faction", sToken))
        _crcFaction = GetCRC(buf);
    else if (!str::CompareNoCase("Medic", sToken))
        _crcMedic = GetCRC(buf);
}

void CCASEVACHere::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    // The base classes are not saved.
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bActive);
        SavePtr(pStream, _pPatient);
        pStream->WriteBits(_pNearestNode ? _pNearestNode->_pPath->GetNameCRC().GetCRC() : 0, 32);
    } else if (pass == LSP_LOAD) {
        _bActive = pStream->ReadBit();
        _pPatient = static_cast<CCore *>(LoadPtr(pStream));
        _pNearestNode = CSpawnManager::Get().GetSpawnNode(CRC(static_cast<int>(pStream->ReadBits(32))));
    }
}

CScriptAction *CCASEVACHere::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCASEVACHere::GetDebugName() const {
    return "CCASEVACHere";
}

}  // namespace fswth
