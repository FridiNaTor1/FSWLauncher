#include "fswth/script/behaviors/CCreateNoAmmoTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateNoAmmoTrigger> g_CCreateNoAmmoTrigger("[CCreateNoAmmoTriggerDescriptor]");
CRC CCreateNoAmmoTrigger::_cOnUpdate = RegisterScriptAction<CCreateNoAmmoTrigger>(&CCreateNoAmmoTrigger::Update,
        CRC("CCreateNoAmmoTrigger::Update"));

CCreateNoAmmoTrigger::CCreateNoAmmoTrigger() {
    _cManualTrigger = CRC();
    _cTargetName = CRC();
    _pTargetCore = nullptr;
}

bool CCreateNoAmmoTrigger::Setup() {
    _pTargetCore = CSpawnManager::Get().GetCore(_cTargetName);
    return true;
}

void CCreateNoAmmoTrigger::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    const CTrigger trueTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, _cOnUpdate, CCondition(trueTrigger), 0.0f);
}

bool CCreateNoAmmoTrigger::Update() {
    const CAIActor *pActor = _pTargetCore->_pActor;
    CAISoldier *pSoldier = pActor ? const_cast<CAIActor *>(pActor)->GetSoldierPtr() : nullptr;
    bool bNoAmmo = false;
    if (pSoldier && pSoldier->_pSoldier && pSoldier->_pSoldier->GetSoldier() && pSoldier->GetTeam())
        bNoAmmo = pSoldier->GetTeam()->_pInventory->GetCount(_ammoType) == 0;
    CManualTrigger::SetManualTrigger(_cManualTrigger, bNoAmmo, CRC());
    return true;
}

void CCreateNoAmmoTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken)) {
        _cManualTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("Target", sToken)) {
        _cTargetName = GetCRC(buf);
    } else if (!str::CompareNoCase("AmmoType", sToken)) {
        const CRC crcValue = GetCRC(buf);
        if (crcValue == CRC("RPG27"))
            _ammoType = AMMO_RPG27;
        else if (crcValue == CRC("M1014"))
            _ammoType = AMMO_M1014;
        else if (crcValue == CRC("AK47"))
            _ammoType = AMMO_AK47;
        else if (crcValue == CRC("HKPSG1"))
            _ammoType = AMMO_HKPSG1;
        else if (crcValue == CRC(int(0x44ee7983)))
            _ammoType = AMMO_M4;
        else if (crcValue == CRC("M24"))
            _ammoType = AMMO_M24;
        else if (crcValue == CRC("SA7"))
            _ammoType = AMMO_SA7;
        else if (crcValue == CRC(int(0x6ad0f1e5)))
            _ammoType = AMMO_M82;
        else if (crcValue == CRC(int(0xd23b8b79)))
            _ammoType = AMMO_SMOKEGRENADE;
        else if (crcValue == CRC("RPG7"))
            _ammoType = AMMO_RPG7;
        else if (crcValue == CRC(int(0x96de5d7a)))
            _ammoType = AMMO_M203;
        else if (crcValue == CRC("SMAW"))
            _ammoType = AMMO_SMAW;
        else if (crcValue == CRC(int(0xd400e57f)))
            _ammoType = AMMO_FRAGGRENADE;
        else if (crcValue == CRC("MINI50"))
            _ammoType = AMMO_MINI50;
    }
}

CScriptAction *CCreateNoAmmoTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateNoAmmoTrigger::GetDebugName() const {
    return "CCreateNoAmmoTrigger";
}

}  // namespace fswth
