#include "fswth/script/behaviors/scriptbehaviors/CActivateCasevac.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMedicScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CIdleTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateCasevac> g_CActivateCasevac("[CActivateCasevacDescriptor]");
[[maybe_unused]] static CRC crcOnUnregister = RegisterScriptAction<CActivateCasevac>(&CActivateCasevac::OnUnregister,
        CRC("CActivateCasevac::OnUnregister"));
[[maybe_unused]] static CRC crcOnMedicIdleKneel = RegisterScriptAction<CActivateCasevac>(
        &CActivateCasevac::OnMedicIdleKneel, CRC("CActivateCasevac::OnMedicIdleKneel"));

CActivateCasevac::CActivateCasevac() {
    _crcUnregisterTrigger = CRC();
    _crcLocation = CRC();
    _crcMedic = CRC();
    _crcCasualtyDest = CRC();
    _crcSpawnLoc = CRC();
    _crcAmmoSource = CRC();
    _bHeals = false;
    _bGivesAmmo = false;
    _bAmmoHidden = false;
    CCASEVACManager::Get().SetActivateCASEVAC(true);
}

bool CActivateCasevac::Setup() {
    if (CCore *pCore = CSpawnManager::Get().GetCore(_crcLocation))
        _CASEVAC._pPositionCharacter = pCore;
    if (_bHeals) {
        if (CCore *pCore = CSpawnManager::Get().GetCore(_crcMedic))
            _CASEVAC._pMedic = pCore;
        if (const CLocator *pLocator = CScriptManager::Get().GetLocator(_crcCasualtyDest))
            _CASEVAC._CasualtyDest = pLocator->GetPosition();
        else if (CProp *pProp = CPropManager::Get().FindProp(_crcCasualtyDest))
            _CASEVAC._pCasualtyDest = pProp;
        if (const CLocator *pLocator = CScriptManager::Get().GetLocator(_crcSpawnLoc)) {
            _CASEVAC._bSpawnLocation = true;
            _CASEVAC._SpawnLocation = pLocator->GetPosition();
        } else if (CProp *pProp = CPropManager::Get().FindProp(_crcSpawnLoc)) {
            _CASEVAC._bSpawnLocation = true;
            _CASEVAC._pSpawnLocation = pProp;
        }
    }
    if (!_bGivesAmmo) {
        _CASEVAC._bAutoRefill = false;
        return true;
    }
    CCore *pCore = nullptr;
    CProp *pProp = CPropManager::Get().FindProp(_crcAmmoSource);
    if (!pProp)
        pCore = CSpawnManager::Get().GetCore(_crcAmmoSource);
    _CASEVAC.SetAmmoSource(pProp);
    _CASEVAC._pAmmoCharacter = pCore;
    return true;
}

void CActivateCasevac::OnActivate(bool Activate) {
    _bActivated = Activate;
    if (Activate)
        Setup();
    ZeroVector3 pos(0.0f, 0.0f, 0.0f);
    if (const CLocator *pLocator = CScriptManager::Get().GetLocator(_crcLocation)) {
        pos = pLocator->GetPosition();
    } else if (CProp *pProp = CPropManager::Get().FindProp(_crcLocation)) {
        pos = pProp->_WorldMtx.posit___;
        const CRC crcMesh = pProp->_crcMesh;
        if (crcMesh != CRC("GB_prp_casevacsupply_01") &&
                (crcMesh == CRC("VH_drv_M923med_01") || crcMesh == CRC("VH_drv_M923HH_01") ||
                        crcMesh == CRC("VH_drv_M923Transport_01") || crcMesh == CRC("VH_drv_M923Transport_02"))) {
            // Behind the truck.
            const ZeroVector3 front = pProp->_WorldMtx.front___;
            const float fDist = -5.0f - _CASEVAC._fRadius;
            pos.x = front.x * fDist + pos.x;
            pos.z = pos.z + front.z * fDist;
        }
        pos.y = 0.0f;
    } else if (CCore *pCore = CSpawnManager::Get().GetCore(_crcLocation)) {
        CAISoldier *pSoldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
        if (pSoldier) {
            pos = pSoldier->GetFeetPos();
            ZeroVector3 facing;
            pSoldier->GetCurrFacing(&facing);
            const float fDist = _CASEVAC._fRadius + 1.0f;
            pos.x = facing.x * fDist + pos.x;
            pos.z = pos.z + facing.z * fDist;
            pos.y = 0.0f;
        }
    } else {
        const CTrigger tBox = CScriptManager::Get().CreateTrigger(_crcLocation);
        if (CBoxTrigger *pBox = static_cast<CBoxTrigger *>(tBox.GetExpression()))
            if (const CBoxTriggerParser *pParser = pBox->GetParserData())
                pos = pParser->_Matrix.posit___;
    }
    _CASEVAC._Position = pos;

    if (_bHeals) {
        if (_CASEVAC._pMedic && _CASEVAC._pMedic->_pScript &&
                !static_cast<CHumanScript *>(_CASEVAC._pMedic->_pScript)->GetMedicScript())
            _CASEVAC._pMedic = nullptr;
        CAIActor *pActor = nullptr;
        if (_CASEVAC.IsCasualtyDestM923() && _CASEVAC._pMedic)
            pActor = _CASEVAC._pMedic->_pActor;
        if (CAISoldier *pMedic = pActor ? pActor->GetSoldierPtr() : nullptr) {
            // The medic kneels on the truck.
            const ZeroObject *pLocator = _CASEVAC._pCasualtyDest->Find("omc_medic_locator");
            const ZeroVector3 vMedic = pLocator->_WorldMtx.posit___;
            const ZeroVector3 front = pLocator->_WorldMtx.front___;
            const ZeroVector3 dir(0.0f - front.z, 0.0f, front.x);
            if (pMedic->GetTeam())
                pMedic->GetTeam()->_bIgnoreVehicles = true;
            pMedic->_pSoldier->SetInitialPosition(vMedic);
            pMedic->_pSoldier->SetInitialOrientation(dir);
            pMedic->_pSoldier->SetCurrPosition(vMedic);
            pMedic->_PrePosture = pMedic->_pSoldier->_IdleReq;
            pMedic->_pSoldier->SetIdlePosture(IDLE_KNL_SIGHT);
            pMedic->_pSoldier->_crcProp = _CASEVAC._pCasualtyDest->id;
            pMedic->_pSoldier->SetEnteringVehicle(true);
            if (pMedic->_pCore && pMedic->_pCore->GetGroupMemberScript())
                pMedic->_pCore->GetGroupMemberScript()->PauseAI();
            CreateScriptAction(this, crcOnMedicIdleKneel, CIdleTrigger::CreateTrigger(pMedic->_pCore, true), 0.0f);
        }
    }

    _CASEVAC._bEnabled = true;
    if (_CASEVAC._pMedic)
        static_cast<CCivilianCore *>(_CASEVAC._pMedic)->AssignCASEVAC(_CASEVAC._id, nullptr, nullptr);
    CCASEVACManager::Get().Register(&_CASEVAC);
    if (_CASEVAC._pAmmoProp && _CASEVAC._pAmmoProp->_crcMesh == CRC("GB_prp_casevacsupply_01")) {
        _CASEVAC._pAmmoProp->SetHidden(false);
        static_cast<ZeroObject *>(_CASEVAC._pAmmoProp)->ZeroObject::SetHidden(false);
        if (_CASEVAC._pAmmoProp->_pDynamicCell)
            _CASEVAC._pAmmoProp->_pDynamicCell->SetActive(true);
    }
    _bAmmoHidden = false;
    const CTrigger tUnregister = CScriptManager::Get().CreateTrigger(_crcUnregisterTrigger);
    CreateScriptAction(this, crcOnUnregister, tUnregister, 0.0f);
}

bool CActivateCasevac::OnMedicIdleKneel() {
    if (_CASEVAC._pMedic && _CASEVAC._pMedic->_pActor)
        if (CAISoldier *pMedic = _CASEVAC._pMedic->_pActor->GetSoldierPtr())
            pMedic->_pSoldier->SetRidingInVehicle(true);
    return false;
}

void CActivateCasevac::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteBit(_bAmmoHidden);
    else if (pass == LSP_LOAD)
        _bAmmoHidden = HideAmmoProp(pStream->ReadBit());
    _CASEVAC.LoadSave(pStream, pass);
}

bool CActivateCasevac::OnUnregister() {
    if (_CASEVAC._RefCount >= 2)
        return true;
    if (_CASEVAC.HasMedic() && (_CASEVAC._bMedicActive || _CASEVAC._InjuredList.GetCount() >= 1))
        return true;
    _bAmmoHidden = HideAmmoProp(true);
    CCASEVACManager::Get().Unregister(&_CASEVAC);
    return false;
}

bool CActivateCasevac::HideAmmoProp(bool bHide) {
    if (!_CASEVAC._pAmmoProp || _CASEVAC._pAmmoProp->_crcMesh != CRC("GB_prp_casevacsupply_01"))
        return false;
    _CASEVAC._pAmmoProp->SetHidden(bHide);
    static_cast<ZeroObject *>(_CASEVAC._pAmmoProp)->ZeroObject::SetHidden(bHide);
    if (_CASEVAC._pAmmoProp->_pDynamicCell)
        _CASEVAC._pAmmoProp->_pDynamicCell->SetActive(!bHide);
    return bHide;
}

void CActivateCasevac::ParseLine(const char *token, char *buf) {
    struct AmmoToken {
        const char *_pszName;
        int _type;
        bool _bTwoDigits;
    };
    static constexpr AmmoToken ammoTokens[] = {
            {"M4AmmoCount", 0, false}, {"AK47AmmoCount", 1, false}, {"FragCount", 4, true}, {"SmokeCount", 5, true},
            {"M4203Count", 6, true}, {"RPG7Count", 7, true}, {"RPG27Count", 8, true}, {"M82Count", 9, true},
            {"M24Count", 2, false}, {"M1014Count", 10, true}, {"SMAWCount", 11, true}, {"MINI50Count", 12, true},
            {"HKPSG1Count", 3, false}, {"SA7Count", 13, true}};
    CBehavior::ParseLine(token, buf);
    if (!str::CompareNoCase(token, "UnregisterTrigger")) {
        _crcUnregisterTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "Faction")) {
        _CASEVAC._Faction = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "Location")) {
        _crcLocation = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "fRadius")) {
        _CASEVAC._fRadius = GetFloat(buf);
    } else if (!str::CompareNoCase(token, "Heals")) {
        _bHeals = GetInt(buf) == 1;
    } else if (!str::CompareNoCase(token, "Medic")) {
        _crcMedic = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "AutoHeal")) {
        GetInt(buf);  // read, not used
    } else if (!str::CompareNoCase(token, "CasualtyDest")) {
        _crcCasualtyDest = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "SpawnLocation")) {
        _crcSpawnLoc = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "AlphaCinema")) {
        _CASEVAC.SetAlphaCinema(GetCRC(buf));
    } else if (!str::CompareNoCase(token, "BravoCinema")) {
        _CASEVAC.SetBravoCinema(GetCRC(buf));
    } else if (!str::CompareNoCase(token, "GivesAmmo")) {
        _bGivesAmmo = GetInt(buf) == 1;
    } else if (!str::CompareNoCase(token, "AmmoBox")) {
        _crcAmmoSource = GetCRC(buf);
    } else if (!str::CompareNoCase(token, "AutoRefill")) {
        _CASEVAC._bAutoRefill = GetInt(buf) == 1;
    } else if (!str::CompareNoCase(token, "CASEVACInUse")) {
        const CRC crcTrigger = GetCRC(buf);
        if (crcTrigger != CRC("<None>") && crcTrigger != CRC("none"))
            _CASEVAC._InUseTrigger = crcTrigger;
    } else {
        for (const AmmoToken &ammo : ammoTokens) {
            if (str::CompareNoCase(token, ammo._pszName))
                continue;
            int count = GetInt(buf);
            if (ammo._bTwoDigits && count > 99)
                count = 99;
            _CASEVAC._Inventory._MaxCount[ammo._type] = count;
            _CASEVAC._Inventory._Count[ammo._type] = count;
            break;
        }
    }
}

CScriptAction *CActivateCasevac::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateCasevac::GetDebugName() const {
    return "CActivateCasevac";
}

}  // namespace fswth
