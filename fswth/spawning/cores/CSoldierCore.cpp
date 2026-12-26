#include "fswth/spawning/cores/CSoldierCore.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static WLDSoldier Describe(const CSoldierCore &core) {
    WLDSoldier desc{};
    desc.matrix = core._mSpawnMatrix;
    desc.name = core._cCoreName;
    desc.mesh = core._cMesh;
    desc.head = core._cHead;
    desc.fireteam = core._iFlags;
    desc.team = core._iSide;
    desc.role = core._iRole;
    desc.script = core._cScript;
    desc.priWeapon = core._cPriWeapon;
    desc.priAmmo = core._iPriAmmo;
    desc.secWeapon = core._cSecWeapon;
    desc.secAmmo = core._iSecAmmo;
    desc.fragGrenades = core._iFragGrenades;
    desc.smokeGrenades = core._iSmokeGrenades;
    desc.maxGrenades = core._iMaxGrenades;
    desc.active = true;
    return desc;
}

// The upper bits of the fire team number are switches of the editor
static void SetFlags(CAISoldier &soldier, int iFlags) {
    soldier._bSafeShooter = iFlags >> 31 & 1;
    soldier._bPowerShooter = iFlags >> 30 & 1;
    soldier._bCoward = iFlags >> 29 & 1;
    soldier._bJuicyTarget = iFlags >> 28 & 1;
    soldier._bSloppyShooter = iFlags >> 27 & 1;
    soldier._bInvisibleToRecon = iFlags >> 26 & 1;
    soldier._bPlayable = iFlags >> 25 & 1;
}

CSoldierCore::CSoldierCore() {
    ClearData();
}

CSoldierCore::~CSoldierCore() {}

void CSoldierCore::ClearData() {
    CCore::ClearData();
    _cMesh = CRC();
    _cHead = CRC();
    _iSide = 0xffff;
    _cScript = CRC();
    _szDisplayName[0] = 0;
    _szVoiceName[0] = 0;
    _eType = CT_SOLDIER;
    _iFlags = 0;
    _iRole = 4;
    _cPriWeapon = CRC();
    _iPriAmmo = 0;
    _cSecWeapon = CRC();
    _iSecAmmo = 0;
    _iFragGrenades = 0;
    _iSmokeGrenades = 0;
    _iMaxGrenades = 0;
    _bIsReplacement = false;
}

void CSoldierCore::InitializeData(WLDSoldier *pWLDSoldier) {
    _mSpawnMatrix = pWLDSoldier->matrix;
    _cCoreName = pWLDSoldier->name;
    _iSpawnValue = pWLDSoldier->spawnValue;
    _iSpawnDestinationNode = pWLDSoldier->spawnNode;
    _cSpawnNodePathName = pWLDSoldier->spawnPath;
    _bSpawnNodeMandatory = pWLDSoldier->spawnPathMandatory;
    _iSpawnPriority = pWLDSoldier->spawnPriority;
    _fSpawnDelay = (float)pWLDSoldier->spawnDelay;
    _cMesh = pWLDSoldier->mesh;
    _cHead = pWLDSoldier->head;
    _iSide = (unsigned short)pWLDSoldier->team;
    _cScript = pWLDSoldier->script;
    _iFlags = pWLDSoldier->fireteam;
    _cPriWeapon = pWLDSoldier->priWeapon;
    _iPriAmmo = pWLDSoldier->priAmmo;
    _cSecWeapon = pWLDSoldier->secWeapon;
    _iSecAmmo = pWLDSoldier->secAmmo;
    _iFragGrenades = pWLDSoldier->fragGrenades;
    _iSmokeGrenades = pWLDSoldier->smokeGrenades;
    _iMaxGrenades = pWLDSoldier->maxGrenades;
    _iRole = pWLDSoldier->role;
    _cImageName = pWLDSoldier->image;
    _currentOrder.ClearData();
    if (pWLDSoldier->active && _iSpawnValue < 1)
        _bStartsActive = true;
    // The two names follow the record
    const char *const pDisplayName = reinterpret_cast<const char *>(pWLDSoldier + 1);
    const char *const pVoiceName = pDisplayName + std::strlen(pDisplayName) + 1;
    std::snprintf(_szDisplayName, sizeof(_szDisplayName), "%.*s", static_cast<int>(sizeof(_szDisplayName) - 1), pDisplayName);
    std::snprintf(_szVoiceName, sizeof(_szVoiceName), "%.*s", static_cast<int>(sizeof(_szVoiceName) - 1), pVoiceName);
}

CAIActor *CSoldierCore::CreateEntity() {
    const WLDSoldier desc = Describe(*this);
    CSoldier *const pSoldier = new CSoldier;
    pSoldier->SetOwned(true);
    pSoldier->InitInstance(&desc, false, _szDisplayName, _szVoiceName, false, false, this);
    CAISoldier *const pAISoldier = new CAISoldier(desc.name, *pSoldier);
    pAISoldier->SetOwned(true);
    pAISoldier->_pCore = this;
    _pActor = pAISoldier;
    pAISoldier->Setup(static_cast<CAISoldier::TRole>(desc.role), (unsigned short)desc.team);
    SetFlags(*pAISoldier, desc.fireteam);
    CAIManager::Get().AddSoldier(pAISoldier, CRC(CalcLowerCRC("_TEMP", desc.name.crc)), true, false, false, false);
    if (desc.script.NotEmpty())
        _pScript = CScript::CreateScript(desc.script, desc.name, pAISoldier, true);
    pAISoldier->UpdateCaches(false);
    pSoldier->SetAISoldier(pAISoldier);
    pSoldier->Activate();
    return _pActor;
}

void CSoldierCore::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CHumanCore::LoadSave(pStream, pass);
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteBit(_bIsReplacement);
        if (_bIsReplacement) {
            pStream->WriteCRC(_cPriWeapon);
            pStream->WriteCRC(_cSecWeapon);
            pStream->WriteI32(_iFragGrenades);
            pStream->WriteI32(_iMaxGrenades);
            pStream->WriteI32(_iPriAmmo);
            pStream->WriteI32(_iSecAmmo);
            pStream->WriteI32(_iSmokeGrenades);
            pStream->WriteI32(_iRole);
            pStream->WriteCRC(_cEncounterName);
            pStream->WriteCRC(_cFaction);
            pStream->WriteI16(_iSide);
            pStream->WriteCRC(_cScript);
        }
        pStream->WriteBit(_pActor != nullptr);
        if (_pActor) {
            pStream->WriteI32(GetSoldier()->GetSaveID());
            pStream->WriteI32(_pActor->GetSaveID());
        }
    } else if (pass == LSP_TYPE_LOAD) {
        _bIsReplacement = pStream->ReadBit();
        if (_bIsReplacement) {
            _cPriWeapon = pStream->ReadCRC();
            _cSecWeapon = pStream->ReadCRC();
            _iFragGrenades = pStream->ReadI32();
            _iMaxGrenades = pStream->ReadI32();
            _iPriAmmo = pStream->ReadI32();
            _iSecAmmo = pStream->ReadI32();
            _iSmokeGrenades = pStream->ReadI32();
            _iRole = pStream->ReadI32();
            _cEncounterName = pStream->ReadCRC();
            _cFaction = pStream->ReadCRC();
            _iSide = (unsigned short)pStream->ReadI16();
            _cScript = pStream->ReadCRC();
        }
        if (pStream->ReadBit()) {
            const WLDSoldier desc = Describe(*this);
            const uint32_t MaxID = CLoadSave::GetMaxID();
            CLoadSave::SetMaxID(pStream->ReadI32() - 1);
            CSoldier *const pSoldier = new CSoldier;
            pSoldier->SetOwned(true);
            pSoldier->InitInstance(&desc, false, _szDisplayName, _szVoiceName, false, true, this);
            CLoadSave::SetMaxID(pStream->ReadI32() - 1);
            CAISoldier *const pAISoldier = new CAISoldier(_cCoreName, *pSoldier);
            pAISoldier->SetOwned(true);
            pAISoldier->_pCore = this;
            _pActor = pAISoldier;
            pAISoldier->Setup(static_cast<CAISoldier::TRole>(desc.role), (unsigned short)desc.team);
            pAISoldier->UpdateCaches(false);
            SetFlags(*pAISoldier, desc.fireteam);
            pSoldier->Activate();
            if (CLoadSave::GetMaxID() < MaxID)
                CLoadSave::SetMaxID(MaxID);
        }
    } else if (pass == LSP_LOAD) {
        if (GetAISoldier()) {
            CScriptDescriptor kDesc{_cCoreName, _pActor, true};
            _pScript->InitInstance(&kDesc);
        }
    }
}

CInventoryData CSoldierCore::GetInventoryData() {
    CInventoryData inventory;
    inventory._cPriWeapon = _cPriWeapon;
    inventory._iPriAmmo = _iPriAmmo;
    inventory._cSecWeapon = _cSecWeapon;
    inventory._iSecAmmo = _iSecAmmo;
    inventory._iFragGrenades = _iFragGrenades;
    inventory._iSmokeGrenades = _iSmokeGrenades;
    inventory._iMaxGrenades = _iMaxGrenades;
    return inventory;
}

void CSoldierCore::SetInventoryData(const CInventoryData &inventoryData) {
    const int iPrimDiff = inventoryData._iPriAmmo - _iPriAmmo;
    const int iSecDiff = inventoryData._iSecAmmo - _iSecAmmo;
    const int iFragDiff = inventoryData._iFragGrenades - _iFragGrenades;
    const int iSmokeDiff = inventoryData._iSmokeGrenades - _iSmokeGrenades;
    _cPriWeapon = inventoryData._cPriWeapon;
    _cSecWeapon = inventoryData._cSecWeapon;
    _iFragGrenades = inventoryData._iFragGrenades;
    _iMaxGrenades = inventoryData._iMaxGrenades;
    _iPriAmmo = inventoryData._iPriAmmo;
    _iSecAmmo = inventoryData._iSecAmmo;
    _iSmokeGrenades = inventoryData._iSmokeGrenades;
    CSoldier *const pSoldier = GetSoldier();
    CInventory *const pInventory = pSoldier ? pSoldier->GetInventory() : nullptr;
    if (!pInventory)
        return;
    const int iFrag = std::clamp(pInventory->_MaxCount[AMMO_FRAGGRENADE] + iFragDiff, 0, 99);
    pInventory->_MaxCount[AMMO_FRAGGRENADE] = iFrag;
    pInventory->_Count[AMMO_FRAGGRENADE] = iFrag;
    const int iSmoke = std::clamp(pInventory->_MaxCount[AMMO_SMOKEGRENADE] + iSmokeDiff, 0, 99);
    pInventory->_MaxCount[AMMO_SMOKEGRENADE] = iSmoke;
    pInventory->_Count[AMMO_SMOKEGRENADE] = iSmoke;
    if (!pSoldier->_pPrimaryWeapon)
        return;
    const auto *const pParams = pSoldier->_pPrimaryWeapon->_pParams;
    if (pParams->projectileType == AMMO_M203) {
        pInventory->InitAddAmmo(pParams->bulletType, iPrimDiff);
        pInventory->InitAddAmmo(pParams->projectileType, iSecDiff);
    } else {
        pInventory->InitAddAmmo(pParams->bulletType != AMMO_NONE ? pParams->bulletType : pParams->projectileType,
                iPrimDiff);
    }
}

void CSoldierCore::GiveOrder(const CGroupOrder &order) {
    CCore::GiveOrder(order);
    if (_coreState != CSTATE_ACTIVE || !_pActor || _pActor->IsOut())
        return;
    CGroupMemberScript *const pScript = GetGroupMemberScript();
    pScript->SetupGoalTree();
    if (pScript->_eController == CEntityScript::CONTROLLER_COMPUTER)
        pScript->FollowOrder();
}

void CSoldierCore::ReplacementCoreCopy(CCore *pCore) {
    CSoldierCore *const pSoldier = static_cast<CSoldierCore *>(pCore);
    _cPriWeapon = pSoldier->_cPriWeapon;
    _cSecWeapon = pSoldier->_cSecWeapon;
    _iFragGrenades = pSoldier->_iFragGrenades;
    _iMaxGrenades = pSoldier->_iMaxGrenades;
    _iPriAmmo = pSoldier->_iPriAmmo;
    _iSecAmmo = pSoldier->_iSecAmmo;
    _iSmokeGrenades = pSoldier->_iSmokeGrenades;
    _iRole = pSoldier->_iRole;
    _cEncounterName = pSoldier->_cEncounterName;
    _cFaction = pSoldier->_cFaction;
    _currentOrder = pSoldier->_currentOrder;
    _iSide = pSoldier->_iSide;
    _cScript = pSoldier->_cScript;
    _bIsReplacement = true;
}

bool CSoldierCore::HasGroupAI() {
    return _cScript != CRC("Player");
}

void CSoldierCore::UpdateData() {}

int CSoldierCore::GetFireteamRole() {
    return _iRole;  // inlined
}

int CSoldierCore::GetFireTeam() {
    return _iFlags;  // inlined
}

const CRC &CSoldierCore::GetImageName() {
    return _cImageName;  // inlined
}

}  // namespace fswth
