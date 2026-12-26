#include "fswth/spawning/cores/CCore.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/objects/vehicles/CVehicleEffects.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const int CCore::RANDOM_SPAWN_DESTINATION = -1;

CCore::CCore() {
    _RSPIndex = -1;
    _pStorage = nullptr;
    _pShadow = nullptr;
    CCore::ClearData();
    CAIRSPManager::Get().RegisterActor(this);
}

CCore::~CCore() {
    CAIRSPManager::Get().UnregisterActor(this);
}

void CCore::Initialize() {
    if (!_pStorage) {
        _pStorage = CScriptManager::Get()._pMPGameManager->CreateSoldierStorage();
        _pStorage->_pParentCore = this;
    }
}

void CCore::ClearData() {
    _pActor = nullptr;
    _pScript = nullptr;
    _pCurrentGroup = nullptr;
    _pControllingPlayer = nullptr;
    _eType = CT_UNKNOWN;
    _coreState = CSTATE_INACTIVE;
    _cEncounterName = CRC();
    _cCoreName = CRC();
    _cSpawnNodePathName = CRC("Random");
    _cFaction = CRC("Default");
    _iSpawnValue = 1;
    _iSpawnPriority = 0;
    _iSpawnDestinationNode = -1;
    _iNumberOfDeaths = 0;
    _fSpawnDelay = 0;
    _fSpawnDelayCounter = 0;  // Unset in the original
    _bSpawnNodeMandatory = false;
    _bStartsActive = false;
    _bCanRearmExplosives = false;
    _bDiedPreviousLevel = false;
    _LastRootTeam.Clear();
    _mSpawnMatrix = ZeroMatrix(ZeroVector4(1, 0, 0, 0), ZeroVector4(0, 1, 0, 0), ZeroVector4(0, 0, 1, 0),
            ZeroVector4(0, 0, 0, 1));
    _currentOrder.ClearData();
}

void CCore::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteI32(_coreState);
        pStream->WriteCRC(_cFaction);
        pStream->WriteF32(_fSpawnDelayCounter);
        pStream->WriteCRC(_cEncounterName);
        pStream->WriteI32(_iNumberOfDeaths);
        _coreStats.LoadSave(pStream, LSP_TYPE_SAVE);
        _currentOrder.LoadSave(pStream, LSP_TYPE_SAVE);
        pStream->WriteBit(_bCanRearmExplosives);
        pStream->WriteBit(_bDiedPreviousLevel);
        break;
    case LSP_TYPE_LOAD:
        _coreState = static_cast<TCoreState>(pStream->ReadI32());
        _cFaction = pStream->ReadCRC();
        _fSpawnDelayCounter = pStream->ReadF32();
        _cEncounterName = pStream->ReadCRC();
        _iNumberOfDeaths = pStream->ReadI32();
        _coreStats.LoadSave(pStream, LSP_TYPE_LOAD);
        _currentOrder.LoadSave(pStream, LSP_TYPE_LOAD);
        _bCanRearmExplosives = pStream->ReadBit();
        _bDiedPreviousLevel = pStream->ReadBit();
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pActor);
        CLoadSave::SavePtr(pStream, _pScript);
        _LastRootTeam.Save(pStream);
        pStream->WriteI32(_pStorage ? _pStorage->_iID : -1);
        pStream->WriteBit(_pControllingPlayer != nullptr);
        if (_pControllingPlayer)
            pStream->WriteI32(_pControllingPlayer->_playerID._UniqueID);
        break;
    case LSP_LINK_LOAD:
        _pActor = static_cast<CAIActor *>(CLoadSave::LoadPtr(pStream));
        _pScript = static_cast<CScript *>(CLoadSave::LoadPtr(pStream));
        _LastRootTeam.Load(pStream);
        _pStorage = static_cast<CSoldierStorage *>(
                CScriptManager::Get()._pMPGameManager->GetGameplayObject(pStream->ReadI32()));
        if (_pStorage)
            _pStorage->_pParentCore = this;
        if (pStream->ReadBit())
            _pControllingPlayer = CPlayerManager::Get().GetPlayer(pStream->ReadI32());
        break;
    case LSP_SAVE:
        pStream->WriteCRC(_pCurrentGroup ? _pCurrentGroup->_crcGroupName : CRC());
        break;
    case LSP_LOAD:
        _pCurrentGroup = CGroupManager::Get().GetGroup(pStream->ReadCRC());
        break;
    default:
        break;
    }
}

void CCoreStats::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteI32(_iTimesSpawned);
        for (float *pTime : {&_fTimeAlive, &_fTimeWithActiveThreats, &_fTimeBusy, &_fTimeUntilFirstContact,
                     &_fTimeSuppressed, &_fTimeEngaged, &_fTimeEngagedWhileVulnerable, &_fTimeEngaging,
                     &_fTimeEngagingVulnerableTarget})
            pStream->WriteF32(*pTime);
        pStream->WriteI32(_iNumMoveOrders);
        pStream->WriteI32(_iNumHotMoveOrders);
        pStream->WriteI32(_iNumFallbackOrders);
        pStream->WriteI32(_iPrecisionShotsAttempted);
        pStream->WriteI32(_iPrecisionShotsHit);
        pStream->WriteI32(_iNumberOfKills);
        pStream->WriteI32(_iTimesCASEVACed);
        pStream->WriteBit(_bFirstContactMade);
    } else if (pass == LSP_TYPE_LOAD) {
        _iTimesSpawned = pStream->ReadI32();
        for (float *pTime : {&_fTimeAlive, &_fTimeWithActiveThreats, &_fTimeBusy, &_fTimeUntilFirstContact,
                     &_fTimeSuppressed, &_fTimeEngaged, &_fTimeEngagedWhileVulnerable, &_fTimeEngaging,
                     &_fTimeEngagingVulnerableTarget})
            *pTime = pStream->ReadF32();
        _iNumMoveOrders = pStream->ReadI32();
        _iNumHotMoveOrders = pStream->ReadI32();
        _iNumFallbackOrders = pStream->ReadI32();
        _iPrecisionShotsAttempted = pStream->ReadI32();
        _iPrecisionShotsHit = pStream->ReadI32();
        _iNumberOfKills = pStream->ReadI32();
        _iTimesCASEVACed = pStream->ReadI32();
        _bFirstContactMade = pStream->ReadBit();
    }
}

void CCore::SetLastRootTeam(CAITeamHandle team) {
    _LastRootTeam._hID._iID = team._hID._iID;
}

void CCore::SetCoreState(CCore::TCoreState coreState) {
    _coreState = coreState;
}

CCore::TCoreState CCore::GetCoreState() {
    return _coreState;
}

void CCore::SanityCheck() {
    // The original looks for the core in its team and does nothing with the answer
}

void CCore::SetSpawnMatrix(const ZeroMatrix &matrix) {
    _mSpawnMatrix = matrix;
}

void CCore::SetSpawnPosition(const ZeroVector3 &vPosition) {
    _mSpawnMatrix.posit___.x = vPosition.x;
    _mSpawnMatrix.posit___.y = vPosition.y;
    _mSpawnMatrix.posit___.z = vPosition.z;
    _mSpawnMatrix.posit___.w = 1.0f;
}

ZeroVector3 CCore::GetSpawnPosition() {
    return ZeroVector3(_mSpawnMatrix.posit___.x, _mSpawnMatrix.posit___.y, _mSpawnMatrix.posit___.z);
}

ZeroVector3 CCore::GetSpawnDirection() {
    return ZeroVector3(_mSpawnMatrix.right___.x, 0.0f, _mSpawnMatrix.right___.z);
}

void CCore::SetActor(CAIActor *pNewActor) {
    _pActor = pNewActor;
}

void CCore::SetScript(CScript *pNewScript) {
    _pScript = pNewScript;
}

CRC CCore::GetCoreName() const {
    return _cCoreName;
}

CRC CCore::GetFactionName() const {
    return _cFaction;
}

void CCore::SetFactionName(CRC cFaction) {
    _cFaction = cFaction;
}

bool CCore::HasGroupAI() {
    return false;
}

CAITeam *CCore::GetLastRootTeam() const {
    return _LastRootTeam.GetAITeam();
}

CAIActor *CCore::GetAIActor() const {
    return _pActor;
}

CAISoldier *CCore::GetAISoldier() const {
    return _pActor ? _pActor->GetSoldierPtr() : nullptr;
}

CAIVehicle *CCore::GetAIVehicle() const {
    return _pActor ? _pActor->GetVehiclePtr() : nullptr;
}

CSoldier *CCore::GetSoldier() const {
    CHuman *const pHuman = GetHuman();
    return pHuman ? pHuman->GetSoldier() : nullptr;
}

CHuman *CCore::GetHuman() const {
    CAISoldier *const pSoldier = GetAISoldier();
    return pSoldier ? pSoldier->_pSoldier : nullptr;
}

CVehicle *CCore::GetVehicle() const {
    CAIVehicle *const pVehicle = GetAIVehicle();
    return pVehicle ? pVehicle->GetVehicle() : nullptr;
}

CCivilian *CCore::GetCivilian() const {
    CHuman *const pHuman = GetHuman();
    return pHuman ? pHuman->GetCivilian() : nullptr;
}

CScript *CCore::GetScript() const {
    return _pScript;
}

CHumanScript *CCore::GetHumanScript() const {
    return _eType == CT_CIVILIAN || _eType == CT_SOLDIER ? static_cast<CHumanScript *>(_pScript) : nullptr;
}

CGroupMemberScript *CCore::GetGroupMemberScript() const {
    CHumanScript *const pScript = GetHumanScript();
    return pScript ? pScript->GetGroupMemberScript() : nullptr;
}

CVehicleScript *CCore::GetVehicleScript() const {
    return _eType == CT_VEHICLE ? static_cast<CVehicleScript *>(_pScript) : nullptr;
}

bool CCore::IsSpawningOrDespawning() const {
    CGroupMemberScript *const pScript = GetGroupMemberScript();
    return pScript && (pScript->IsSpawning() || pScript->IsDespawning() || pScript->IsPreDespawning());
}

CSoundSource *CCore::GetSoundSource() const {
    if (_eType == CT_VEHICLE)
        return GetVehicle()->_pEffects->GetSoundSource();
    return GetHuman()->GetSoundSource();
}

void CCore::ResetSpawnDelayCounter() {
    _fSpawnDelayCounter = _fSpawnDelay;
}

void CCore::ResetSpawnDelayCounter(float fDelay) {
    _fSpawnDelayCounter = fDelay;
}

float CCore::GetSpawnDelayCounter() {
    return _fSpawnDelayCounter;
}

void CCore::UpdateSpawnDelayCounter(float fElapsedTime) {
    _fSpawnDelayCounter = _fSpawnDelayCounter - fElapsedTime;
}

void CCore::SetSpawnEncounterName(CRC cEncounterName) {
    _cEncounterName = cEncounterName;
}

CRC CCore::GetSpawnEncounterName() {
    return _cEncounterName;
}

CGroup *CCore::GetGroup() {
    return _pCurrentGroup;
}

void CCore::AttachToGroup(CGroup *pGroup) {
    CCore *const pCore = CSpawnManager::Get().GetCore(_cCoreName);
    if (!pGroup->MemberExists(pCore))
        pGroup->_memberList.Append(pCore);
    _pCurrentGroup = pGroup;
}

void CCore::DetachFromGroup() {
    if (_pCurrentGroup) {
        _pCurrentGroup->RemoveMemeber(_cCoreName);
        _pCurrentGroup = nullptr;
    }
}

void CCore::GiveOrder(const CGroupOrder &order) {
    _currentOrder = order;
    if (_currentOrder._eOrderType == CGroupOrder::ORDER_MP_CURRENT_HOLD || _currentOrder._eOrderType == CGroupOrder::ORDER_MP_CURRENT_SOLO) {
        _currentOrder._eOrderType = CGroupOrder::ORDER_HOLD;
    } else if (_currentOrder._eOrderType == CGroupOrder::ORDER_MP_FORM_FOLLOW) {
        _currentOrder._bCustomOrder = true;
        _currentOrder._cIdle = CRC("Follow");
        _currentOrder._cAdvance = CRC("Normal");
        _currentOrder._cEngage = CRC("Normal");
        _currentOrder._cSelfPres = CRC("Normal");
        _currentOrder._cSearch = CRC("AimAtLast");
    }
}

CSoldierStorage *CCore::GetStorage() {
    return _pStorage;
}

CCore::CoreType CCore::GetCoreType() const {
    return _eType;  // inlined
}

int CCore::GetSpawnValue() {
    return _iSpawnValue;  // inlined
}

int CCore::GetSpawnPriority() {
    return _iSpawnPriority;  // inlined
}

int CCore::GetSpawnNode() {
    return _iSpawnDestinationNode;  // inlined
}

CRC CCore::GetSpawnPathName() {
    return _cSpawnNodePathName;  // inlined
}

bool CCore::IsSpawnNodeMandatory() {
    return _bSpawnNodeMandatory;  // inlined
}

void CCore::IncrementDeaths() {
    _iNumberOfDeaths++;  // inlined
}

int CCore::GetDeaths() {
    return _iNumberOfDeaths;  // inlined
}

const CGroupOrder &CCore::GetCurrentOrder() {
    return _currentOrder;  // inlined
}

bool CCore::StartsActive() {
    return _bStartsActive;  // inlined
}

int CCore::GetRSPIndex() {
    return _RSPIndex;  // inlined
}

void CCore::SetRSPIndex(int value) {
    _RSPIndex = value;  // inlined
}

void CCore::ReplacementCoreCopy(CCore *pCore) {}

CCoreStats &CCore::GetStats() {
    return _coreStats;  // inlined
}

void CCore::SetCanRearmExplosives(bool value) {
    _bCanRearmExplosives = value;  // inlined
}

bool CCore::GetCanRearmExplosives() {
    return _bCanRearmExplosives;  // inlined
}

void CCore::SetDiedPreviousLevel(bool value) {
    _bDiedPreviousLevel = value;  // inlined
}

bool CCore::GetDiedPreviousLevel() {
    return _bDiedPreviousLevel;  // inlined
}

CPlayer *CCore::GetControllingPlayer() {
    return _pControllingPlayer;  // inlined
}

void CCore::SetControllingPlayer(CPlayer *value) {
    _pControllingPlayer = value;  // inlined
}

CCoreStats::CCoreStats() {
    // inlined
    _iTimesSpawned = 0;
    _fTimeAlive = 0;
    _fTimeWithActiveThreats = 0;
    _fTimeBusy = 0;
    _fTimeUntilFirstContact = 0;
    _fTimeSuppressed = 0;
    _fTimeEngaged = 0;
    _fTimeEngagedWhileVulnerable = 0;
    _fTimeEngaging = 0;
    _fTimeEngagingVulnerableTarget = 0;
    _iNumMoveOrders = 0;
    _iNumHotMoveOrders = 0;
    _iNumFallbackOrders = 0;
    _iPrecisionShotsAttempted = 0;
    _iPrecisionShotsHit = 0;
    _iNumberOfKills = 0;
    _iTimesCASEVACed = 0;
    _bFirstContactMade = false;
}

const char *CCore::GetDebugName() const {
    return "CCore";
}

const char *CCore::GetDisplayName() {
    return "#ERR:NOT SUPPORTED BY CORE TYPE";
}

}  // namespace fswth
