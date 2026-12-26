#include "fswth/hud/hud_misc/HUDCASEVAC.h"

#include <algorithm>

#include "engine/once.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CMedicScript.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CCASEVACHere.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

int CCASEVACManager::_MaxCasevacID;

static CAISoldier *GetAISoldier(const CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static bool IsMeshOf(const CProp *pProp, std::initializer_list<const char *> names) {
    for (const char *pName : names)
        if (pProp && pProp->_crcMesh == CRC(pName))
            return true;
    return false;
}

static bool IsM923(const CProp *pProp) {
    return IsMeshOf(pProp,
            {"VH_drv_M923med_01", "VH_drv_M923HH_01", "VH_drv_M923Transport_01", "VH_drv_M923Transport_02"});
}

static bool IsHMMV(const CProp *pProp) {
    return IsMeshOf(pProp, {"VH_drv_Humvee_01", "VH_drv_Humvee_01_50cal"});
}

static const CFaction *GetTeamFaction(const CAITeam *pTeam) {
    const CAISoldier *pLeader = pTeam ? GetAISoldier(pTeam->_pLeaderAI) : nullptr;
    return pLeader ? CFactionManager::Get().GetFaction(pLeader->_pCore->_cFaction) : nullptr;
}

CCASEVAC::CCASEVAC()
    : _RefCount(0), _id(-1), _pPositionCharacter(nullptr), _pPositionProp(nullptr), _fRadius(0.0f), _bEnabled(false),
      _effectTime(0.0f), _DecalID(0xffffffff), _pMedic(nullptr), _bMedicActive(false), _pCasualtyDest(nullptr),
      _bDroppingCasuality(false), _bSpawnLocation(false), _pSpawnLocation(nullptr), _bAutoHeal(false),
      _pAmmoProp(nullptr), _pAmmoPropRB(nullptr), _pAmmoCharacter(nullptr), _bAutoRefill(false), _bGettingAmmo(false) {}

CCASEVAC::~CCASEVAC() {
    RemoveAmmoBody();
}

// Side, radius and places of the casualties stay as they are
CCASEVAC &CCASEVAC::operator=(const CCASEVAC &other) {
    if (this == &other)
        return *this;
    RemoveAmmoBody();
    _RefCount = 0;
    _id = other._id;
    _Position = other._Position;
    _Inventory = other._Inventory;
    _pMedic = other._pMedic;
    _bAutoHeal = other._bAutoHeal;
    _pAmmoProp = other._pAmmoProp;
    _pAmmoPropRB = other._pAmmoPropRB;
    if (_pAmmoPropRB)
        _pAmmoPropRB->addReference();
    _bAutoRefill = other._bAutoRefill;
    _bEnabled = other._bEnabled;
    return *this;
}

void CCASEVAC::Reset() {
    RemoveAmmoBody();
    _RefCount = 0;
    _effectTime = 0.0f;
    _InjuredList.RemoveAll();
    _bMedicActive = false;
    _bGettingAmmo = false;
}

// The supplies stand in the way of everybody
void CCASEVAC::PutAmmoBody() {
    if (!_pAmmoProp || _pAmmoProp->_crcMesh != CRC("GB_prp_casevacsupply_01"))
        return;
    _pAmmoPropRB = CHavokUtils::CreateStaticBox(_pAmmoProp->_WorldMtx, ZeroVector3(0.5f, 1.9f, 0.72f),
            HK_MATERIAL_METAL_HOLLOW);
    _pAmmoPropRB->_pReference = _pAmmoProp;
    CHavokManager::Get().AttachBody(_pAmmoPropRB, false);
}

void CCASEVAC::RemoveAmmoBody() {
    if (!_pAmmoPropRB)
        return;
    CHavokManager::Get().DetachBody(_pAmmoPropRB);
    _pAmmoPropRB->_pReference = nullptr;
    _pAmmoPropRB->removeReference();
    _pAmmoPropRB = nullptr;
}

void CCASEVAC::PutDecal() {
    const ZeroVector3 from(_Position.x, _Position.y + 1.0f, _Position.z);
    const ZeroVector3 to(_Position.x, _Position.y - 1.0f, _Position.z);
    _DecalID = CDecalManager::s_singleton.PutDecal(from, to, _fRadius, DECALGROUP_CASEVAC, DECALMOTIF_CASEVAC, 0.1f,
            false);
}

void CCASEVAC::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(_RefCount & 0xff, 8);
        if (!_RefCount)
            return;
        pStream->WriteI32(_id);
        pStream->WriteVector3(_Position);
        pStream->WriteBit(_bEnabled);
        pStream->WriteBit(_bMedicActive);
        pStream->WriteBit(_bDroppingCasuality);
        for (int type = AMMO_M4; type < AMMO_COUNT; type++)
            pStream->WriteI32(_Inventory.GetCount(static_cast<AMMO_TYPE>(type)));
        pStream->WriteBit(_bGettingAmmo);
    } else if (pass == LSP_LOAD) {
        _RefCount = pStream->ReadBits(8);
        if (!_RefCount)
            return;
        _id = static_cast<int>(pStream->ReadI32());
        _Position = pStream->ReadVector3();
        _bEnabled = pStream->ReadBit();
        if (_bEnabled)
            PutDecal();
        _bMedicActive = pStream->ReadBit();
        _bDroppingCasuality = pStream->ReadBit();
        // The most of a kind is lost: it becomes what is left
        for (int type = AMMO_M4; type < AMMO_COUNT; type++) {
            const uint32_t count = pStream->ReadI32();
            _Inventory._MaxCount[type] = _Inventory._Count[type] =
                    static_cast<int>(type >= AMMO_FRAGGRENADE ? std::min(count, 99u) : count);
        }
        _bGettingAmmo = pStream->ReadBit();
        _pAmmoPropRB = nullptr;
        PutAmmoBody();
        CCASEVACManager::Get()._CASEVACList.Append(this);
    }
}

bool CCASEVAC::IsEnabled() {
    return _bEnabled;
}

void CCASEVAC::Enable(bool bEnable) {
    _bEnabled = bEnable;
    if (_pMedic)
        static_cast<CCivilianCore *>(_pMedic)->AssignCASEVAC(bEnable ? _id : -1, nullptr, nullptr);
}

int CCASEVAC::GetID() {
    return _id;
}

void CCASEVAC::SetPosition(const ZeroVector3 &pos) {
    _Position.x = pos.x;
    _Position.y = pos.y;
    _Position.z = pos.z;
}

void CCASEVAC::SetPosition(CCore *pPositionCharacter) {
    _pPositionCharacter = pPositionCharacter;
}

void CCASEVAC::SetPosition(CProp *pPositionProp) {
    _pPositionProp = pPositionProp;
}

const ZeroVector3 &CCASEVAC::GetPosition() {
    return _Position;
}

float CCASEVAC::GetRadius() {
    return _fRadius;
}

bool CCASEVAC::TakesCasualties() {
    return HasMedic() || _bAutoHeal || _pCasualtyDest;
}

bool CCASEVAC::HasMedic() {
    CAISoldier *pMedic = GetMedicAI();
    return pMedic && !pMedic->IsOut();
}

CCore *CCASEVAC::GetMedic() {
    return _pMedic;
}

CAISoldier *CCASEVAC::GetMedicAI() {
    return GetAISoldier(_pMedic);
}

bool CCASEVAC::IsCasualtyDestHMMV() {
    return IsHMMV(_pCasualtyDest);
}

bool CCASEVAC::IsCasualtyDestM923() {
    return IsM923(_pCasualtyDest);
}

bool CCASEVAC::IsCasualtyDestBus() {
    return IsMeshOf(_pCasualtyDest, {"VH_drv_Bus_01"});
}

bool CCASEVAC::IsSpawnLocationM923() {
    return IsM923(_pSpawnLocation);
}

void CCASEVAC::SetAlphaCinema(CRC AlphaCinema) {
    if (AlphaCinema != CRC("none"))
        _AlphaCinema = AlphaCinema;
}

void CCASEVAC::SetBravoCinema(CRC BravoCinema) {
    if (BravoCinema != CRC("none"))
        _BravoCinema = BravoCinema;
}

void CCASEVAC::AddInjured(CCore *injured) {
    const CAISoldier *pSoldier = GetAISoldier(injured);
    if (!HasMedic() || !pSoldier)
        return;
    const CSoldier *pHuman = pSoldier->_pSoldier->GetSoldier();
    if (pHuman && pHuman->_bBody)
        return;
    _InjuredList.Prepend(injured);
    static_cast<CMedicScript *>(_pMedic->_pScript)->CheckCASEVAC();
}

void CCASEVAC::RemInjured(CCore *injured) {
    if (auto *pNode = injured ? _InjuredList.Find(injured) : nullptr)
        _InjuredList.Remove(pNode);
}

CCore *CCASEVAC::GetFirstInjured() {
    return _InjuredList.GetFirst() ? _InjuredList.GetFirst()->info : nullptr;
}

CCore *CCASEVAC::GetNearestInjured(const ZeroVector3 &pos) {
    CCore *pNearest = nullptr;
    float nearest = 1e+30f;
    for (auto *pNode = _InjuredList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CAISoldier *pSoldier = GetAISoldier(pNode->info);
        if (!pSoldier)
            continue;
        const float distance = Distance(pos, pSoldier->_pSoldier->_WorldMtx.posit___);
        if (distance < nearest) {
            pNearest = pNode->info;
            nearest = distance;
        }
    }
    return pNearest;
}

bool CCASEVAC::FindInjured(CCore *injured) {
    return injured && _InjuredList.Find(injured);
}

bool CCASEVAC::ShouldAutoHeal() {
    return _bAutoHeal;
}

bool CCASEVAC::IsMedicActive() {
    return _bMedicActive;
}

void CCASEVAC::SetMedicActive(bool medicactive) {
    _bMedicActive = medicactive;
}

bool CCASEVAC::HasAmmoSource() {
    if (_bAutoRefill)
        return true;
    CAISoldier *pCharacter = GetAmmoCharacterAI();
    if (pCharacter && !pCharacter->IsOut())
        return true;
    if (!_pAmmoProp)
        return false;
    const int health = _pAmmoProp->_lCurrentHealth;
    return health < 0 || health == _pAmmoProp->_lMaxHealth || health > 0;
}

void CCASEVAC::SetAmmoSource(CProp *pAmmoProp) {
    _pAmmoProp = pAmmoProp;
    RemoveAmmoBody();
    PutAmmoBody();
}

void CCASEVAC::SetAmmoSource(CCore *pAmmoCharacter) {
    _pAmmoCharacter = pAmmoCharacter;
}

CProp *CCASEVAC::GetAmmoProp() {
    return _pAmmoProp;
}

CCore *CCASEVAC::GetAmmoCharacter() {
    return _pAmmoCharacter;
}

CAISoldier *CCASEVAC::GetAmmoCharacterAI() {
    return GetAISoldier(_pAmmoCharacter);
}

CCASEVAC::AmmoSourceType CCASEVAC::GetAmmoSourceType() {
    if (_pAmmoCharacter)
        return AST_CHARACTER;
    if (IsMeshOf(_pAmmoProp, {"VH_drv_M923Transport_01", "VH_drv_M923Transport_02"}))
        return AST_M923;
    if (IsHMMV(_pAmmoProp))
        return AST_HMMV;
    if (_pAmmoProp && _pAmmoProp->_crcMesh == CRC("GB_prp_ammocache_01"))
        return AST_CACHE;
    return IsMeshOf(_pAmmoProp, {"GB_prp_casevacsupply_01"}) ? AST_SUPPLY : AST_NONE;
}

bool CCASEVAC::ShouldAutoRefill() {
    return _bAutoRefill;
}

void CCASEVAC::SetInventory(const CInventory *pInventory) {
    if (pInventory)
        _Inventory = *pInventory;
}

bool CCASEVAC::IsGettingAmmo() {
    return _bGettingAmmo;
}

void CCASEVAC::SetGettingAmmo(bool gettingammo) {
    _bGettingAmmo = gettingammo;
}

// The manager holds one reference, whoever uses it the next
void CCASEVAC::AddRef() {
    if (++_RefCount == 2 && _InUseTrigger != CRC())
        CManualTrigger::SetManualTrigger(_InUseTrigger, true, CRC());
}

int CCASEVAC::GetRef() {
    return _RefCount;
}

void CCASEVAC::RemRef() {
    if (--_RefCount == 0) {
        Enable(false);
        if (_DecalID != 0xffffffff)
            CDecalManager::s_singleton.RemoveDecal(DECALGROUP_CASEVAC, _DecalID);
        CCASEVACManager::Get().DetachCASEVAC(this);
    }
    if (_RefCount == 1 && _InUseTrigger != CRC())
        CManualTrigger::SetManualTrigger(_InUseTrigger, false, CRC());
}

bool CCASEVAC::IsInUse() {
    return _RefCount >= 2 || (HasMedic() && (_bMedicActive || _InjuredList.GetCount() > 0));
}

bool CCASEVAC::CanRefillInventory(CInventory *pInventory, AMMO_TYPE type) {
    return GetRefillQuantity(pInventory, type) > 0;
}

bool CCASEVAC::CanRefillInventory(CInventory *pInventory) {
    for (int type = AMMO_M4; type < AMMO_COUNT; type++)
        if (CanRefillInventory(pInventory, static_cast<AMMO_TYPE>(type)))
            return true;
    return false;
}

bool CCASEVAC::CanRefillTeam(CAITeam *pTeam) {
    if (!pTeam || !HasAmmoSource())
        return false;
    ZeroList<CCore *> soldiers;
    pTeam->GetSoldiersDeep(soldiers, false);
    // Somebody needs a free hand
    bool bFree = false;
    for (auto *pNode = soldiers.GetFirst(); pNode && !bFree; pNode = pNode->GetNext()) {
        const CAISoldier *pSoldier = GetAISoldier(pNode->info);
        const CSoldier *pHuman = pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetSoldier() : nullptr;
        bFree = pHuman && !pHuman->_pCarriedBody;
    }
    if (!bFree)
        return false;
    if (CanRefillInventory(pTeam->_pInventory))
        return true;
    for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CCore *pCore = pNode->info;
        const CAISoldier *pSoldier = GetAISoldier(pCore);
        const CSoldier *pHuman = pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetSoldier() : nullptr;
        const CWeapon *pWeapon = pHuman ? pHuman->_pCurrentWeapon : nullptr;
        if (pWeapon && pWeapon->_Ammo[0] < pWeapon->_pParams->clipSize)
            return true;
        bool bHasExplosive = false;
        for (auto *pItem = pCore->_pStorage->_inventory.GetFirst(); pItem; pItem = pItem->GetNext())
            if (pItem->info->_objectType == CBaseObject::EXPLOSIVE)
                bHasExplosive = true;
        if (!bHasExplosive && pCore->_bCanRearmExplosives)
            return true;
    }
    return false;
}

int CCASEVAC::GetRefillQuantity(CInventory *pInventory, AMMO_TYPE type) {
    if (!HasAmmoSource() || !pInventory || type < AMMO_M4 || type >= AMMO_COUNT || pInventory->_MaxCount[type] < 0)
        return 0;
    return std::max(0, std::min(_Inventory.GetCount(type), pInventory->_MaxCount[type] - pInventory->GetCount(type)));
}

void CCASEVAC::RefillInventory(CInventory *pInventory, AMMO_TYPE type) {
    const int count = GetRefillQuantity(pInventory, type);
    if (count <= 0)
        return;
    _Inventory.GetAmmo(type, count);
    pInventory->AddAmmoCASEVAC(type, count);
}

void CCASEVAC::RefillInventory(CInventory *pInventory, AMMO_TYPE type, int Quantity) {
    if (!pInventory || type < AMMO_M4 || type >= AMMO_COUNT || pInventory->_MaxCount[type] < 0)
        return;
    const int count = std::min(std::min(Quantity, _Inventory.GetCount(type)),
            pInventory->_MaxCount[type] - pInventory->GetCount(type));
    if (count <= 0)
        return;
    _Inventory.GetAmmo(type, count);
    pInventory->AddAmmoCASEVAC(type, count);
}

void CCASEVAC::RefillInventory(CInventory *pInventory) {
    for (int type = AMMO_M4; type < AMMO_COUNT; type++)
        RefillInventory(pInventory, static_cast<AMMO_TYPE>(type));
}

void CCASEVAC::RefillTeam(CAITeam *pTeam) {
    if (!HasAmmoSource() || !pTeam || !pTeam->_pInventory)
        return;
    for (auto *pNode = pTeam->_Soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CAISoldier *pSoldier = GetAISoldier(pNode->info);
        const CSoldier *pHuman = pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetSoldier() : nullptr;
        CWeapon *pWeapon = pHuman ? pHuman->_pCurrentWeapon : nullptr;
        if (pWeapon && pWeapon->_Ammo[0] < pWeapon->_pParams->clipSize)
            pWeapon->RefillClip();
    }
    RefillInventory(pTeam->_pInventory);
}

bool CCASEVAC::CanHeal(CAITeam *pTeam) {
    if (!TakesCasualties())
        return false;
    ZeroList<CCore *> soldiers;
    pTeam->GetSoldiersDeep(soldiers, false);
    for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        const CAISoldier *pSoldier = GetAISoldier(pNode->info);
        const CSoldier *pHuman = pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetSoldier() : nullptr;
        if (pHuman && pHuman->_pCarriedBody)
            return true;
    }
    return false;
}

CCASEVACManager &CCASEVACManager::Get() {
    return fsw::Once([]() -> auto & {
        static CCASEVACManager singleton;
        return singleton;
    });
}

CCASEVACManager::CCASEVACManager()
    : _bInitialized(false), _bActivateCasevac(false), _pMeshCASEVAC(nullptr), _pMeshCASEVACAmmo(nullptr),
      _pMeshCASEVACHealth(nullptr), _bounce(0.0f), _effectTime(0.0f) {}

CCASEVACManager::~CCASEVACManager() {
    Shutdown();
}

void CCASEVACManager::Initialize() {
    if (_bInitialized)
        return;
    _bInitialized = true;
    _pMeshCASEVAC = LoadMesh(nullptr, CRC("UI_casevac"), false);
    _pMeshCASEVACAmmo = LoadMesh(nullptr, CRC("UI_Casevac_Ammo"), false);
    _pMeshCASEVACHealth = LoadMesh(nullptr, CRC("UI_Casevac_Health"), false);
    _bounce = 0.0f;
    _effectTime = 0.0f;
    _ZID = ZeroID::Create();
    _MSoldierDie.Init(*this);
    CAIManager::Get()._MsgGroup.Attach(_ZID, false);
}

void CCASEVACManager::Reset() {
    _bActivateCasevac = false;
    _MaxCasevacID = 0;
    _CASEVACList.RemoveAll();
    _CASEVACHereList.RemoveAll();
}

void CCASEVACManager::Shutdown() {
    if (!_bInitialized)
        return;
    _bInitialized = false;
    CAIManager::Get()._MsgGroup.Detach(_ZID);
    Reset();
    for (ZeroObject **ppMesh : {&_pMeshCASEVAC, &_pMeshCASEVACAmmo, &_pMeshCASEVACHealth}) {
        if (*ppMesh)
            (*ppMesh)->Release();
        *ppMesh = nullptr;
    }
}

// A place that loses its last man with something to give is closed
ZeroMsgHandlerResult CCASEVACManager::HandleMsg(MAISoldierDied &Msg, const ZeroMsgInfo &Info) {
    const CAISoldier *pDead = GetAISoldier(Msg._pSoldier);
    if (!pDead)
        return PROCESSED_MSGRES;
    for (auto *pNode = _CASEVACList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCASEVAC = pNode->info;
        if (pCASEVAC->GetMedicAI() == pDead && !pCASEVAC->HasAmmoSource())
            pCASEVAC->Enable(false);
        if (pCASEVAC->GetAmmoCharacterAI() == pDead && !pCASEVAC->TakesCasualties())
            pCASEVAC->Enable(false);
    }
    return PROCESSED_MSGRES;
}

void CCASEVACManager::Update(float dt) {
    _CasevacMesh.Update(dt);
    _CasevacAmmoMesh.Update(dt);
    _CasevacHealthMesh.Update(dt);
    _bounce += dt * 2.0f;
    _effectTime += dt;
    for (auto *pNode = _CASEVACList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCASEVAC = pNode->info;
        if (pCASEVAC->_bEnabled && !pCASEVAC->HasAmmoSource() && !pCASEVAC->TakesCasualties())
            pCASEVAC->Enable(false);
        if (pCASEVAC->_pPositionCharacter && pCASEVAC->_pPositionCharacter->_pActor)
            pCASEVAC->_Position = pCASEVAC->_pPositionCharacter->_pActor->GetFeetPos();
        else if (pCASEVAC->_pPositionProp)
            pCASEVAC->_Position = pCASEVAC->_pPositionProp->_WorldMtx.posit___;
        pCASEVAC->_effectTime = std::clamp(pCASEVAC->_effectTime + (pCASEVAC->_bEnabled ? dt : -dt), 0.0f, 1.0f);
    }
}

// The turning signs above the places of the player's side: ammunition, aid or both
void CCASEVACManager::Submit(ZeroCamera *pCam) {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!_bInitialized || !pViewed || !pViewed->_pActor)
        return;
    const CFaction *pFaction = CFactionManager::Get().GetFaction(pViewed->_pActor->_pCore->_cFaction);
    if (!pFaction)
        return;
    const float grow = std::clamp(_effectTime, 0.0f, 1.0f);
    for (auto *pNode = _CASEVACList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCASEVAC = pNode->info;
        if (pCASEVAC->_Faction != pFaction->_crcFactionName)
            continue;
        const bool bAmmo = pCASEVAC->HasAmmoSource(), bHealth = pCASEVAC->TakesCasualties();
        if (!bAmmo && !bHealth)
            continue;
        CUIAnimMesh &mesh = !bAmmo ? _CasevacHealthMesh : bHealth ? _CasevacMesh : _CasevacAmmoMesh;
        mesh._pMesh = !bAmmo ? _pMeshCASEVACHealth : bHealth ? _pMeshCASEVAC : _pMeshCASEVACAmmo;
        const float scale = grow * pCASEVAC->_effectTime;
        const float grown = std::sin(scale * 1.5707964f);
        ZeroVector3 pos = pCASEVAC->_Position;
        pos.y += (s_BubbleOffset + 1.0f) * grown;
        mesh.SetPos(pos);
        mesh._Color = ZeroColorValue(1.0f, 1.0f, 1.0f, 1.0f);
        mesh.CUIMesh::SetAlpha(scale * scale * 0.45f);
        mesh._Scale = grown;
        mesh._ScaleTarget = grown;
        mesh.Update(0.0001f);
        mesh.Submit(pCam);
        mesh.SetRotation(ZeroVector3(0.0f, 1.0f, 0.0f), 0.7f);
    }
}

void CCASEVACManager::SetCASEVACHere(CCASEVACHere *pCASEVACHere) {
    if (pCASEVACHere && !_CASEVACHereList.Find(pCASEVACHere))
        _CASEVACHereList.Append(pCASEVACHere);
}

bool CCASEVACManager::IsCASEVACHere() {
    return _CASEVACHereList.GetCount() > 0;
}

void CCASEVACManager::CallForMedic(CCore *pDownedSoldier) {
    for (auto *pNode = _CASEVACHereList.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info->CallForMedic(pDownedSoldier))
            return;
}

int CCASEVACManager::Register(CCASEVAC *casevac) {
    if (!_bInitialized)
        return -1;
    _CASEVACList.Append(casevac);
    casevac->_id = _MaxCasevacID++;
    casevac->_InjuredList.RemoveAll();
    casevac->_bMedicActive = false;
    casevac->_bGettingAmmo = false;
    if (casevac->_pMedic && casevac->_pMedic->_eType == CCore::CT_CIVILIAN)
        static_cast<CCivilianCore *>(casevac->_pMedic)->AssignCASEVAC(casevac->_id, nullptr, nullptr);
    casevac->AddRef();
    if (!casevac->_pPositionCharacter && !casevac->_pPositionProp)
        casevac->PutDecal();
    return casevac->_id;
}

void CCASEVACManager::Unregister(CCASEVAC *casevac) {
    if (casevac)
        casevac->RemRef();
}

void CCASEVACManager::Unregister(int id) {
    Unregister(GetCasevac(id));
}

CCASEVAC *CCASEVACManager::Find(const CRC &faction, const ZeroVector3 &Pos) {
    for (auto *pNode = _CASEVACList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCASEVAC = pNode->info;
        if (pCASEVAC->_Faction != faction || !pCASEVAC->_bEnabled)
            continue;
        const ZeroVector3 &pos = pCASEVAC->_Position;
        const float dx = pos.x - Pos.x, dz = pos.z - Pos.z;
        if (std::sqrt(dx * dx + dz * dz) < pCASEVAC->_fRadius && std::fabs(pos.y - Pos.y) < 2.0f)
            return pCASEVAC;
    }
    return nullptr;
}

CCASEVAC *CCASEVACManager::Find(CAITeam *pTeam, const ZeroVector3 &Pos) {
    const CFaction *pFaction = GetTeamFaction(pTeam);
    return pFaction ? Find(pFaction->_crcFactionName, Pos) : nullptr;
}

CCASEVAC *CCASEVACManager::FindNearest(const CRC &faction, const ZeroVector3 &Pos) {
    CCASEVAC *pNearest = nullptr;
    float nearest = 100000.0f;
    for (auto *pNode = _CASEVACList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCASEVAC = pNode->info;
        if (pCASEVAC->_Faction != faction || !pCASEVAC->_bEnabled || !pCASEVAC->TakesCasualties())
            continue;
        const float dx = Pos.x - pCASEVAC->_Position.x, dz = Pos.z - pCASEVAC->_Position.z;
        const float distance = std::sqrt(dz * dz + dx * dx);
        if (distance < nearest) {
            pNearest = pCASEVAC;
            nearest = distance;
        }
    }
    return pNearest;
}

CCASEVAC *CCASEVACManager::FindNearest(CAITeam *pTeam, const ZeroVector3 &Pos) {
    const CFaction *pFaction = GetTeamFaction(pTeam);
    return pFaction ? FindNearest(pFaction->_crcFactionName, Pos) : nullptr;
}

CCASEVAC *CCASEVACManager::Find(CAISoldier *character) {
    for (auto *pNode = _CASEVACList.GetFirst(); character && pNode; pNode = pNode->GetNext()) {
        CCASEVAC *pCASEVAC = pNode->info;
        if (pCASEVAC->_bEnabled && (pCASEVAC->GetMedicAI() == character || pCASEVAC->GetAmmoCharacterAI() == character))
            return pCASEVAC;
    }
    return nullptr;
}

CCASEVAC *CCASEVACManager::Find(EntityID vehID) {
    const CEntityScript *pScript = CEntityScript::FindEntityScriptByID(vehID);
    CAIVehicle *pVehicle = pScript && pScript->_pActor ? pScript->_pActor->GetVehiclePtr() : nullptr;
    return pVehicle ? Find(pVehicle->GetVehicle()) : nullptr;
}

CCASEVAC *CCASEVACManager::Find(CProp *prop) {
    for (auto *pNode = _CASEVACList.GetFirst(); prop && pNode; pNode = pNode->GetNext())
        if (pNode->info->_pAmmoProp == prop)
            return pNode->info;
    return nullptr;
}

CCASEVAC *CCASEVACManager::GetCasevac(int id) {
    for (auto *pNode = _CASEVACList.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info->_id == id)
            return pNode->info;
    return nullptr;
}

void CCASEVACManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE)
        pStream->WriteI32(_MaxCasevacID);
    else if (pass == LSP_LOAD)
        _MaxCasevacID = static_cast<int>(pStream->ReadI32());
}

void CCASEVACManager::AttachCASEVAC(CCASEVAC *casevac) {
    _CASEVACList.Append(casevac);
}

void CCASEVACManager::DetachCASEVAC(CCASEVAC *casevac) {
    if (auto *pNode = _CASEVACList.Find(casevac))
        _CASEVACList.Remove(pNode);
}

void CCASEVACManager::SetActivateCASEVAC(bool bEnabled) {
    _bActivateCasevac = bEnabled;
}

bool CCASEVACManager::IsActivateCASEVAC() {
    return _bActivateCasevac;
}

bool CCASEVACManager::IsCASEVACEnabled() {
    return _bActivateCasevac || _CASEVACHereList.GetCount() > 0;
}

void CCASEVACManager::Render() {}

void CCASEVAC::SetFaction(const CRC &value) {
    _Faction = value;  // inlined
}

const CRC &CCASEVAC::GetFaction() {
    return _Faction;  // inlined
}

void CCASEVAC::SetRadius(float value) {
    _fRadius = value;  // inlined
}

void CCASEVAC::SetMedic(CCore *value) {
    _pMedic = value;  // inlined
}

void CCASEVAC::SetCasaultyDest(CProp *pProp) {
    _pCasualtyDest = pProp;  // inlined
}

void CCASEVAC::SetCasaultyDest(const ZeroVector3 &pos) {
    _CasualtyDest = pos;  // inlined
}

const ZeroVector3 &CCASEVAC::GetCasaultyDest() {
    return _pCasualtyDest ? _pCasualtyDest->_WorldMtx.posit___ : _CasualtyDest;  // inlined
}

CProp *CCASEVAC::GetCasaultyDestProp() {
    return _pCasualtyDest;  // inlined
}

void CCASEVAC::SetDroppingCasuality(bool value) {
    _bDroppingCasuality = value;  // inlined
}

bool CCASEVAC::IsDroppingCasuality() {
    return _bDroppingCasuality;  // inlined
}

void CCASEVAC::SetSpawnLocation(CProp *pProp) {
    _bSpawnLocation = true;
    _pSpawnLocation = pProp;  // inlined
}

void CCASEVAC::SetSpawnLocation(const ZeroVector3 &pos) {
    _bSpawnLocation = true;
    _SpawnLocation = pos;  // inlined
}

bool CCASEVAC::HasSpawnLocation() {
    return _bSpawnLocation;  // inlined
}

const ZeroVector3 &CCASEVAC::GetSpawnLocation() {
    return _pSpawnLocation ? _pSpawnLocation->_WorldMtx.posit___ : _SpawnLocation;  // inlined
}

CProp *CCASEVAC::GetSpawnLocationProp() {
    return _pSpawnLocation;  // inlined
}

CRC CCASEVAC::GetAlphaCinema() {
    return _AlphaCinema;  // inlined
}

CRC CCASEVAC::GetBravoCinema() {
    return _BravoCinema;  // inlined
}

void CCASEVAC::SetAutoHeal(bool bAutoHeal) {}

void CCASEVAC::SetInUseTrigger(CRC value) {
    _InUseTrigger = value;  // inlined
}

void CCASEVAC::SetAutoRefill(bool value) {
    _bAutoRefill = value;  // inlined
}

CInventory &CCASEVAC::GetInventory() {
    return _Inventory;  // inlined
}

ZeroList<CCASEVAC *>::Iterator CCASEVACManager::GetFirst() {
    return _CASEVACList.GetHead();
}

ZeroID CCASEVACManager::GetID() {
    return _ZID;
}

}  // namespace fswth
