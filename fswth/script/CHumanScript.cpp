#include "fswth/script/CHumanScript.h"

#include <cstring>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierAnimAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierGrenadeAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierMoveAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierUseCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CCasevacTrigger.h"
#include "fswth/script/triggers/CPickUpTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

// The actor of a character's script is always a soldier's.
static CAISoldier *AISoldier(CAIActor *pActor) {
    return static_cast<CAISoldier *>(pActor);
}

static CHuman *Human(CAIActor *pActor) {
    return static_cast<CAISoldier *>(pActor)->_pSoldier;
}

static CHumanScript *HumanScript(EntityID Who) {
    return static_cast<CHumanScript *>(CEntityScript::FindEntityScriptByID(Who));
}

static ZeroVector3 AngleToFacing(float Angle) {
    const float rad = DEG2RAD * Angle;
    return ZeroVector3(Zero_cos(rad), 0.0f, Zero_sin(rad));
}

static char *CopyString(const char *psz) {
    char *pCopy = new char[std::strlen(psz) + 1];
    std::strcpy(pCopy, psz);
    return pCopy;
}

template <typename Action, typename Setup>
static void Queue(CAIActor *pActor, Setup &setup) {
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<Action *>(nullptr), &setup);
    pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

// The shot of MoveAndPath in MOVE_RSH_SIGHT: the point aimed at is the direction the man ends in, taken as a position.
static void FireWhileMoving(CAISoldier *pSoldier, const ZeroVector3 &kFacing) {
    CAISoldierFireActionSetup fireS(pSoldier, kFacing, MODE_POINT, pSoldier->GetFeetPos(), false, nullptr, 0.0f, nullptr,
            false, false, false, false, nullptr, -1.5f, nullptr, BT_NORMAL, false, false, true, false, false, false,
            WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f,
            nullptr, true, nullptr, nullptr, nullptr);
    Queue<CAISoldierFireAction>(pSoldier, fireS);
}

[[maybe_unused]] static const float ORATOR_MAXPRIORITY = 10.0f;
[[maybe_unused]] static CRC crcOnAided = RegisterScriptAction<CHumanScript>(&CHumanScript::OnAided,
        CRC("CHumanScript::OnAided"));
[[maybe_unused]] static CRC crcOnTreated = RegisterScriptAction<CHumanScript>(&CHumanScript::OnTreated,
        CRC("CHumanScript::OnTreated"));
[[maybe_unused]] static CRC crcOnNoAid = RegisterScriptAction<CHumanScript>(&CHumanScript::OnNoAid,
        CRC("CHumanScript::OnNoAid"));
[[maybe_unused]] static CRC crcOnInjuredReminder1 = RegisterScriptAction<CHumanScript>(&CHumanScript::OnInjuredReminder1, CRC("CHumanScript::OnInjuredReminder1"));
[[maybe_unused]] static CRC crcOnInjuredReminder2 = RegisterScriptAction<CHumanScript>(&CHumanScript::OnInjuredReminder2, CRC("CHumanScript::OnInjuredReminder2"));
[[maybe_unused]] static CRC crcOnInjuredReminder3 = RegisterScriptAction<CHumanScript>(&CHumanScript::OnInjuredReminder3, CRC("CHumanScript::OnInjuredReminder3"));

CHumanScript::CHumanScript() {
    _bBlocked = false;
    _bDead = false;
    _iSpawnValue = 0;
    _iSpawnPriority = 0;
    _iSpawnNode = 0;
    _pSoldierWLDInfo = nullptr;
    _pCivilianWLDInfo = nullptr;
    _pszDisplayName = nullptr;
    _pszVoice = nullptr;
    _fSpawnDelay = 0.0f;
}

CHumanScript::~CHumanScript() {
    delete _pSoldierWLDInfo;
    delete _pCivilianWLDInfo;
    delete[] _pszDisplayName;
    delete[] _pszVoice;
}

void CHumanScript::SetSpawnInfo(WLDSoldier *pDesc) {
    if (!pDesc)
        return;
    _fSpawnDelay = static_cast<float>(pDesc->spawnDelay);
    _iSpawnValue = pDesc->spawnValue;
    _iSpawnPriority = pDesc->spawnPriority;
    _iSpawnNode = pDesc->spawnNode;
    if (!_pSoldierWLDInfo)
        _pSoldierWLDInfo = new WLDSoldier;
    // The name shown and the name of the voice follow the record.
    const char *pszDisplayName = reinterpret_cast<const char *>(pDesc + 1);
    const char *pszVoice = pszDisplayName + std::strlen(pszDisplayName) + 1;
    delete[] _pszDisplayName;
    delete[] _pszVoice;
    *_pSoldierWLDInfo = *pDesc;
    _pszDisplayName = CopyString(pszDisplayName);
    _pszVoice = CopyString(pszVoice);
}

void CHumanScript::SetSpawnInfo(WLDCivilian *pDesc) {
    if (!pDesc)
        return;
    _fSpawnDelay = static_cast<float>(pDesc->spawnDelay);
    _iSpawnValue = pDesc->spawnValue;
    _iSpawnPriority = pDesc->spawnPriority;
    _iSpawnNode = pDesc->spawnNode;
    if (!_pCivilianWLDInfo)
        _pCivilianWLDInfo = new WLDCivilian;
    *_pCivilianWLDInfo = *pDesc;
}

void CHumanScript::InitData() {
    _bBlocked = false;
    _bDead = false;
    _fSpawnDelay = 0.0f;
    _iSpawnValue = 0;
    _iSpawnPriority = 0;
    _iSpawnNode = 0;
    _pSoldierWLDInfo = nullptr;
    _pCivilianWLDInfo = nullptr;
    _pszDisplayName = nullptr;
    _pszVoice = nullptr;
}

void CHumanScript::Nuke() {
    CCore *pViewedCore = CHUDCmd::Get()._pViewedCore;
    if (!pViewedCore || !pViewedCore->_pActor)
        return;
    CAIActor *pViewer = pViewedCore->_pActor;
    for (auto it = CSpawnManager::Get()._aiActorList.GetHead(); it; ++it) {
        CAISoldier *pSoldier = (*it)->GetSoldierPtr();
        if (pSoldier && !pSoldier->IsOut() && pSoldier->_bActive && pViewer->IsHostileTo(static_cast<CAIActor &>(*pSoldier)))
            pSoldier->SetDamageState(DMG_DEAD, nullptr, true, DAMAGE_ST_UNKNOWN);
    }
}

EntityID CHumanScript::FindEntityIDByRole(CAISoldier::TRole eRole, CRC crcTeam) {
    CAISoldier *pActor = nullptr;
    if (crcTeam.crc)
        if (CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(crcTeam, true))
            pActor = pTeam->FindSoldierByRole(eRole, true);
    return CEntityScript::FindEntityIDByActor(pActor);
}

ZeroVector3 CHumanScript::GetPosition() {
    if (_pActor)
        return _pActor->GetFeetPos();
    return ZeroVector3(1e6f, 0.0f, 1e6f);
}

TDamageState CHumanScript::GetDamageState() {
    return Human(_pActor)->_DmgState;
}

void CHumanScript::SetDamageState(TDamageState state) {
    AISoldier(_pActor)->SetDamageState(state, nullptr, true, DAMAGE_ST_UNKNOWN);
}

ZeroVector3 CHumanScript::GetFacing() {
    if (_pActor->_bVirtual)
        return AISoldier(_pActor)->_VirtualFacing;
    const float dir = Human(_pActor)->_RequestedDir;
    return ZeroVector3(Zero_sin(dir), 0.0f, Zero_cos(dir));
}

void CHumanScript::VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents, const ZeroMatrix &areaMatrix) {
    if (_pActor && !_pActor->IsOut())
        _pActor->VehicleForecast(pVehicle, areaExtents, areaMatrix);
}

bool CHumanScript::IsVisible() {
    if (CHuman *pHuman = Human(_pActor))
        return !pHuman->IsHidden();
    return false;
}

void CHumanScript::HideAllDummies(CRC cHumvee) {
    CProp *pProp = CPropManager::Get().FindProp(cHumvee);
    if (!pProp)
        return;
    for (const char *pszDummy : {"dummy1", "dummy2", "dummy3", "dummy4"})
        if (ZeroBaseNode *pNode = pProp->Find(CRC(pszDummy)))
            static_cast<ZeroObject *>(pNode)->SetHidden(true);
}

bool CHumanScript::IsFiring() {
    const CWeapon *pWeapon = Human(_pActor)->_pCurrentWeapon;
    return pWeapon && pWeapon->_BurstTime > pWeapon->_BurstDelay;
}

bool CHumanScript::IsOut() {
    return _pActor ? _pActor->IsOut() : _bDead;
}

bool CHumanScript::IsDead() {
    return _pActor ? _pActor->IsDead() : _bDead;
}

bool CHumanScript::IsIdle() {
    return _pActor && !_pActor->IsBusy();
}

bool CHumanScript::IsWithinRadius(ZeroVector3 posTrigger, float Radius) {
    const ZeroVector3 d = Human(_pActor)->_CurPos - posTrigger;
    return d.z * d.z + d.y * d.y + d.x * d.x < Radius * Radius;
}

bool CHumanScript::IsBlocked() {
    return _bBlocked;
}

void CHumanScript::SetBlocked(bool bBlocked) {
    _bBlocked = bBlocked;
}

void CHumanScript::SetDead(bool bDead) {
    _bDead = bDead;
}

bool CHumanScript::IsTargetThreat(EntityID TargetID) {
    CEntityScript *pTarget = CEntityScript::FindEntityScriptByID(TargetID);
    return pTarget && _pActor->_ThreatTracker.FindThreatByActor(pTarget->_pActor);
}

bool CHumanScript::IsTargetKnown(EntityID TargetID) {
    CEntityScript *pTarget = CEntityScript::FindEntityScriptByID(TargetID);
    CAIThreat *pThreat = pTarget ? _pActor->_ThreatTracker.FindThreatByActor(pTarget->_pActor) : nullptr;
    return pThreat && pThreat->_Radius == 0.0f && !pThreat->_bTargetLost && !pThreat->_bLostAndGone;
}

bool CHumanScript::IsTargetUnknown(EntityID TargetID) {
    CEntityScript *pTarget = CEntityScript::FindEntityScriptByID(TargetID);
    CAIThreat *pThreat = pTarget ? _pActor->_ThreatTracker.FindThreatByActor(pTarget->_pActor) : nullptr;
    return pThreat && (pThreat->_Radius != 0.0f || pThreat->_bTargetLost) && !pThreat->_bLostAndGone;
}

bool CHumanScript::IsTargetGone(EntityID TargetID) {
    CEntityScript *pTarget = CEntityScript::FindEntityScriptByID(TargetID);
    CAIThreat *pThreat = pTarget ? _pActor->_ThreatTracker.FindThreatByActor(pTarget->_pActor) : nullptr;
    return pThreat && pThreat->_bLostAndGone;
}

bool CHumanScript::FindThreat(EntityID &OutWho, ZeroVector3 &OutPosition) {
    CAIThreat *pThreat = _pActor->_ThreatTracker.ChooseThreat();
    if (!pThreat || pThreat->_Radius != 0.0f || pThreat->_bTargetLost || !pThreat->_pActor->_pActor)
        return false;
    const EntityID id = CEntityScript::FindEntityIDByActor(pThreat->_pActor->_pActor);
    if (!id.IsValid())
        return false;
    OutWho = id;
    OutPosition = pThreat->_Pos;
    return true;
}

void CHumanScript::SetHidden(bool bHidden) {
    Human(_pActor)->SetHidden(bHidden);
}

void CHumanScript::SetPosition(ZeroVector3 Position, float Orientation, TIdlePosture FinalPosture) {
    CHuman *pHuman = Human(_pActor);
    pHuman->SetIdlePosture(FinalPosture);
    pHuman->SetInitialPosition(Position);
    SetInitialOrientation(AngleToFacing(Orientation));
}

void CHumanScript::SetFacing(ZeroVector3 Facing) {
    Human(_pActor)->SetOrientation(Facing);
}

void CHumanScript::SetFacingAngle(float Angle) {
    Human(_pActor)->SetOrientation(AngleToFacing(Angle));
}

void CHumanScript::KillAIActions() {
    if (_pActor)
        _pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
}

void CHumanScript::KillTeamAIActions() {
    if (CAITeam *pTeam = GetSoldierPtr()->GetTeam())
        pTeam->KillActions(true, nullptr, false, false, AER_ABORTED);
}

void CHumanScript::SetInitialPosition(ZeroVector3 pos) {
    Human(_pActor)->SetInitialPosition(pos);
}

void CHumanScript::SetInitialOrientation(ZeroVector3 dir) {
    Human(_pActor)->SetInitialOrientation(dir);
}

void CHumanScript::AddToTeam(CRC crcTeam) {
    CAIManager::Get().AddSoldier(AISoldier(_pActor), crcTeam, true, false, false, false);
}

void CHumanScript::RemoveFromTeam() {
    if (CAITeam *pTeam = _pActor->GetTeam())
        pTeam->RemoveSoldier(AISoldier(_pActor), true, false, false);
}

bool CHumanScript::MoveAndPath(const char *pszLocator, const float fOrientation, TMovePosture ePosture,
        TIdlePosture eFinalPosture, bool bThroughDoors) {
    CLocator *pLocator = CScriptManager::Get().GetLocator(CRC(pszLocator));
    if (!pLocator)
        return false;
    return MoveAndPath(pLocator, fOrientation, ePosture, eFinalPosture, bThroughDoors);
}

bool CHumanScript::MoveAndPath(const CLocator *pLocator, const float fOrientation, TMovePosture ePosture,
        TIdlePosture eFinalPosture, bool bThroughDoors) {
    if (!pLocator)
        return false;
    ZeroVector3 kFacing = fOrientation == -1.0f ? pLocator->_direction : AngleToFacing(fOrientation);
    kFacing.y = 0.0f;
    KillAIActions();
    CAICell *pCell = CAICellmap::Get().GetCell(pLocator->_position, nullptr, 2.0f);
    const bool bIndoor = pCell && pCell->IsIndoor();  // then the way may lead through a door
    CAISoldierPathActionSetup setup(*AISoldier(_pActor), pLocator->_position, kFacing, ePosture, eFinalPosture, false,
            nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    setup._bCrossThresholds = bIndoor;
    Queue<CAISoldierPathAction>(_pActor, setup);
    if (ePosture == MOVE_RSH_SIGHT)
        FireWhileMoving(AISoldier(_pActor), kFacing);
    return false;
}

bool CHumanScript::MoveAndPath(ZeroVector3 pos, ZeroVector3 dir, const float fOrientation, TMovePosture ePosture,
        TIdlePosture eFinalPosture, bool) {
    const ZeroVector3 kFacing = fOrientation == -1.0f ? dir : AngleToFacing(fOrientation);
    KillAIActions();
    CAISoldierPathActionSetup setup(*AISoldier(_pActor), pos, kFacing, ePosture, eFinalPosture, false, nullptr, nullptr,
            false, false, false, false, false, false, nullptr, 0.0f);
    Queue<CAISoldierPathAction>(_pActor, setup);
    if (ePosture == MOVE_RSH_SIGHT)
        FireWhileMoving(AISoldier(_pActor), kFacing);
    return false;
}

bool CHumanScript::MoveAndPath(const CPath *pPath, const float fOrientation, TMovePosture ePosture,
        TIdlePosture eFinalPosture, bool bThroughDoors, int nStartIndex) {
    if (!pPath)
        return false;
    ZeroList<ZeroVector3> kList;
    int nIndex = nStartIndex;
    for (; const CLocator *pLocator = pPath->GetLocator(nIndex); nIndex++)
        kList.Append(pLocator->_position);
    if (!kList.first)
        return false;
    ZeroVector3 kFacing =
            fOrientation == -1.0f ? pPath->GetLocator(nIndex - 1)->_direction : AngleToFacing(fOrientation);
    kFacing.y = 0.0f;
    KillAIActions();
    // The point given as the target is uninitialised in the original too: with a list of points nothing reads it.
    CAISoldierPathActionSetup setup(*AISoldier(_pActor), ZeroVector3(0.0f, 0.0f, 0.0f), kFacing, ePosture, eFinalPosture,
            false, nullptr, &kList, false, false, false, false, false, false, nullptr, 0.0f);
    Queue<CAISoldierPathAction>(_pActor, setup);
    if (ePosture == MOVE_RSH_SIGHT)
        FireWhileMoving(AISoldier(_pActor), kFacing);
    return false;
}

bool CHumanScript::StoreRemainingPath(CPath &kPath) {
    kPath.Clear();
    for (auto it = Human(_pActor)->GetWaypointIT(); it; ++it)
        kPath._kLocatorList.Append(new CLocator((*it)._Pos, (*it)._Normal, CRC()));
    return kPath._kLocatorList.count > 0;
}

void CHumanScript::AddThreat(EntityID kThreatID) {
    CEntityScript *pScript = CEntityScript::FindEntityScriptByID(kThreatID);
    if (!pScript || !pScript->_pActor || _pActor->_ThreatTracker.FindThreatByActor(pScript->_pActor))
        return;
    CAIThreat kThreat(pScript->_pActor->_pCore, _pActor->_pCore);
    CAIThreatTracker &tracker = _pActor->_ThreatTracker;
    tracker._Threats.InsertSorted(kThreat);
    if (CAITeam *pTeam = tracker._pOwner->GetTeam())
        pTeam->AddThreatRefDeep(kThreat);
}

bool CHumanScript::GiveThreat(EntityID To, EntityID Threat) {
    CEntityScript *pTo = CEntityScript::FindEntityScriptByID(To);
    if (!pTo || !pTo->_pActor)
        return false;
    CEntityScript *pThreatScript = CEntityScript::FindEntityScriptByID(Threat);
    if (!pThreatScript || !pThreatScript->_pActor)
        return false;
    CAIThreat *pThreat = _pActor->_ThreatTracker.FindThreatByActor(pThreatScript->_pActor);
    return pThreat && _pActor->_ThreatTracker.GiveThreat(pTo->_pActor, *pThreat);
}

bool CHumanScript::Move(const ZeroVector3 &Pos, TMovePosture Posture, TIdlePosture FinalPosture) {
    ZeroVector3 facing = Pos - GetPosition();
    facing.y = 0.0f;
    const float len = Zero_sqrt(facing.x * facing.x + facing.z * facing.z);
    const float inv = len == 0.0f ? 0.0f : 1.0f / len;
    facing.x *= inv;
    facing.z *= inv;
    return Move(Pos, facing, Posture, FinalPosture);
}

bool CHumanScript::Move(const ZeroVector3 &Pos, float FinalAngle, TMovePosture Posture, TIdlePosture FinalPosture) {
    return Move(Pos, AngleToFacing(FinalAngle), Posture, FinalPosture);
}

bool CHumanScript::Move(const ZeroVector3 &Pos, const ZeroVector3 &FinalFacing, TMovePosture Posture,
        TIdlePosture FinalPosture) {
    KillAIActions();
    ZeroList<ZeroVector3> vlist;
    vlist.Append(Pos);
    CAISoldierMoveActionSetup setup(*AISoldier(_pActor), vlist, FinalFacing, Posture, FinalPosture, nullptr, false);
    Queue<CAISoldierMoveAction>(_pActor, setup);
    return true;
}

bool CHumanScript::PointFire(const ZeroVector3 &TargetPos, bool bStanding, bool bAutomatic, float delay,
        float *DotArc, int numShots, bool bPathFire, bool bUseRPG) {
    KillAIActions();
    const ZeroVector3 dir = Normalize(TargetPos - _pActor->GetEyePos(false, false));
    const ZeroVector3 vPos = CAITeamFireAction::GenerateTargetPointFromRay(_pActor->GetEyePos(false, false), dir, nullptr,
            true, false, 100.0f);
    CAISoldier *pSoldier = AISoldier(_pActor);
    CAISoldierFireActionSetup setup(pSoldier, vPos, MODE_POINT, pSoldier->GetFeetPos(), bStanding, nullptr, 0.0f, nullptr,
            false, false, false, bAutomatic, nullptr, DotArc ? *DotArc : -1.5f, nullptr, BT_ANY, false, false, false,
            false, false, bPathFire, bUseRPG ? WEAPON_RPG7 : WEAPON_NONE, false, numShots, FIRE_NORMAL, false, false,
            true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
    setup._FiringMode = bUseRPG ? FIRE_SECONDARY : FIRE_NORMAL;
    Queue<CAISoldierFireAction>(_pActor, setup);
    return true;
}

bool CHumanScript::SuppressiveFire(const ZeroVector3 &TargetPos, bool bAutofire, float fDelay, int numShots,
        bool bPathFire, float fDotArc, bool bUseRPG) {
    KillAIActions();
    const ZeroVector3 dir = Normalize(TargetPos - _pActor->GetEyePos(false, false));
    const ZeroVector3 vPos = CAITeamFireAction::GenerateTargetPointFromRay(_pActor->GetEyePos(false, false), dir, nullptr,
            true, false, 100.0f);
    CAISoldier *pSoldier = AISoldier(_pActor);
    CAISoldierFireActionSetup setup(pSoldier, vPos, MODE_POINT, pSoldier->GetFeetPos(), true, nullptr, 0.0f, nullptr, false,
            false, false, bAutofire, nullptr, fDotArc, nullptr, BT_SUPPRESS, false, false, false, false, false, bPathFire,
            bUseRPG ? WEAPON_RPG7 : WEAPON_NONE, false, numShots, FIRE_NORMAL, false, false, true, false, false, false,
            false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
    setup._FiringMode = bUseRPG ? FIRE_SECONDARY : FIRE_NORMAL;
    Queue<CAISoldierFireAction>(_pActor, setup);
    return true;
}

bool CHumanScript::CornerFire(const ZeroVector3 &kTarget, float MinBurstTime, bool bFullAuto, bool bUseRPG,
        int numShots) {
    KillAIActions();
    CAISoldier *pSoldier = AISoldier(_pActor);
    CAISoldierFireActionSetup setup(pSoldier, kTarget, MODE_CORNER, GetPosition(), pSoldier->IsStanding(), nullptr,
            MinBurstTime, nullptr, true, true, bFullAuto, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false,
            false, false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f,
            true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
    setup._DesiredWeapon = bUseRPG ? WEAPON_RPG7 : WEAPON_NONE;
    setup._nShots = numShots;
    setup._FiringMode = bUseRPG ? FIRE_SECONDARY : FIRE_NORMAL;
    Queue<CAISoldierFireAction>(_pActor, setup);
    return true;
}

bool CHumanScript::LowCoverFire(const ZeroVector3 &kTarget, float MinBurstTime, bool bHoldFire, int numShots,
        bool bPathFire, bool bUseRPG) {
    KillAIActions();
    const ZeroVector3 kOrgPosition = GetPosition();
    ZeroVector3 kNewPosition = kOrgPosition;
    CAIManager::Get().SnapPoint(kNewPosition, kOrgPosition);
    CAISoldier *pSoldier = AISoldier(_pActor);
    if (!CAISoldier::CloseToPoint(kNewPosition, kOrgPosition, 0.25f)) {
        CAISoldierPathActionSetup setup(*pSoldier, kNewPosition, GetFacing(), MOVE_RUN, pSoldier->_pSoldier->_IdleReq,
                false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
        Queue<CAISoldierPathAction>(_pActor, setup);
    }
    ZeroVector3 kNewTarget = kTarget;
    if (bPathFire) {
        const ZeroVector3 dir = Normalize(kTarget - pSoldier->GetWeapon()->GetMuzzlePos());
        kNewTarget = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetWeapon()->GetMuzzlePos(), dir, nullptr,
                true, false, 100.0f);
    }
    const bool bStanding = pSoldier->_pCellEdge->IsWindow() && bUseRPG;
    CAISoldierFireActionSetup setup(pSoldier, kNewTarget, MODE_COVER, kNewPosition, bStanding, nullptr, MinBurstTime,
            nullptr, true, false, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false,
            bPathFire, bUseRPG ? WEAPON_RPG7 : WEAPON_NONE, false, numShots, bUseRPG ? FIRE_SECONDARY : FIRE_NORMAL, false,
            bHoldFire, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
    Queue<CAISoldierFireAction>(_pActor, setup);
    return true;
}

bool CHumanScript::CoverFire(const ZeroVector3 &kTarget, bool bFireAtPath) {
    KillAIActions();
    ZeroVector3 kThreat = kTarget;
    CAISoldierUseCoverActionSetup setup(AISoldier(_pActor), COVER_EITHER, false, false, true, &kThreat, bFireAtPath, false,
            false, -1);
    Queue<CAISoldierUseCoverAction>(_pActor, setup);
    return true;
}

bool CHumanScript::ProneFire(const ZeroVector3 &kTarget) {
    KillAIActions();
    // The original looks up the point behind the target along the line of fire and then fires at the target itself.
    CAISoldier *pSoldier = AISoldier(_pActor);
    CAISoldierFireActionSetup setup(pSoldier, kTarget, MODE_POINT, GetPosition(), false, nullptr, 0.0f, nullptr, true, true,
            false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false, false, WEAPON_NONE, false, -1,
            FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr,
            nullptr, nullptr);
    Queue<CAISoldierFireAction>(_pActor, setup);
    return true;
}

bool CHumanScript::MoveToCornerAndFire(bool bAutofire) {
    KillAIActions();
    CAISoldierUseCoverActionSetup setup(AISoldier(_pActor), COVER_EITHER, bAutofire, false, true, nullptr, false, false,
            false, -1);
    Queue<CAISoldierUseCoverAction>(_pActor, setup);
    return true;
}

ZeroVector3 CHumanScript::AimProjectile(const ZeroVector3 &kPosition) {
    const ZeroVector3 startPos = _pActor->GetWorldPos();
    ZeroVector3 unit(kPosition.x - startPos.x, 0.0f, kPosition.z - startPos.z);
    float fMag = Zero_sqrt(unit.z * unit.z + unit.x * unit.x);
    unit.Normalize();
    fMag = Zero_sqrt(fMag * 1.5f);
    return ZeroVector3(unit.x * fMag, unit.y * fMag + fMag, unit.z * fMag);
}

bool CHumanScript::AimAndThrowGrenade(const ZeroVector3 &kPosition, GRENADE_TYPE GrenadeType) {
    return ThrowGrenade(AimProjectile(kPosition), NO_SIDE_OFFSET, GrenadeType);
}

bool CHumanScript::ThrowGrenade(const ZeroVector3 &kVector, TUISideOffset offset, GRENADE_TYPE GrenadeType) {
    KillAIActions();
    CAISoldierGrenadeActionSetup setup(AISoldier(_pActor), kVector, nullptr, nullptr, true, offset, GrenadeType);
    Queue<CAISoldierGrenadeAction>(_pActor, setup);
    return true;
}

void CHumanScript::Kill(EntityID kShooterID) {
    CCore *pShooterCore = nullptr;
    CWeapon *pWeapon = nullptr;
    CEntityScript *pShooter = CEntityScript::FindEntityScriptByID(kShooterID);
    if (pShooter && pShooter->_pActor) {
        pWeapon = Human(pShooter->_pActor)->_pCurrentWeapon;
        pShooterCore = pShooter->_pActor->_pCore;
    }
    CWeapon::BulletHit(AISoldier(_pActor), pShooterCore, pWeapon, 1, nullptr, DAMAGE_ST_BULLET);
}

void CHumanScript::AddWound(EntityID kShooterID, bool bForceDeath) {
    CCore *pShooterCore = nullptr;
    CWeapon *pWeapon = nullptr;
    CEntityScript *pShooter = CEntityScript::FindEntityScriptByID(kShooterID);
    if (pShooter && pShooter->_pActor) {
        pWeapon = Human(pShooter->_pActor)->_pCurrentWeapon;
        pShooterCore = pShooter->_pActor->_pCore;
    }
    CWeapon::BulletHit(AISoldier(_pActor), pShooterCore, pWeapon, bForceDeath, nullptr, DAMAGE_ST_BULLET);
}

void CHumanScript::AddWound(CCore *pShooterCore, bool bForceDeath) {
    CWeapon *pWeapon = nullptr;
    if (pShooterCore && pShooterCore->_pActor)
        if (CAISoldier *pShooter = pShooterCore->_pActor->GetSoldierPtr())
            pWeapon = pShooter->_pSoldier->_pCurrentWeapon;
    CWeapon::BulletHit(AISoldier(_pActor), pShooterCore, pWeapon, bForceDeath, nullptr, DAMAGE_ST_BULLET);
}

void CHumanScript::PointAt(const ZeroVector3 &kPosition, const char *pszSound) {
    AISoldier(_pActor)->_Orator.AddOration(pszSound, true, kPosition, false, CAITeamHandle(), ORATOR_MAXPRIORITY, false,
            false);
}

bool CHumanScript::PlayAnimation(TTriggerAnim Anim, const ZeroVector3 *pFacing, bool bKillCurrentActions) {
    if (bKillCurrentActions)
        KillAIActions();
    CAISoldierAnimActionSetup setup(AISoldier(_pActor), Anim, pFacing, 1.0f, false, IDLE_STD, IDLE_STD, false, false,
            nullptr, nullptr);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierAnimAction *>(nullptr), &setup);
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(actionH))
        return false;
    _pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    return true;
}

bool CHumanScript::PlayAnimation(const char *pszAnim, TIdlePosture eEndPosture, const ZeroVector3 *pFacing,
        bool bKillCurrentActions) {
    if (bKillCurrentActions)
        KillAIActions();
    const TIdlePosture start = Human(_pActor)->_IdleReq;
    CAISoldierAnimActionSetup setup(AISoldier(_pActor), TRIGGER_NONE, pFacing, 1.0f, true, start,
            eEndPosture == IDLE_NONE ? start : eEndPosture, false, false, pszAnim, nullptr);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierAnimAction *>(nullptr), &setup);
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(actionH))
        return false;
    _pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    return true;
}

void CHumanScript::PlaySound3D(CRC crcName) {
    CSoundSource *pSource = Human(_pActor)->GetSoundSource();
    if (!crcName.crc)
        return;
    if (pSource->IsIdle())
        pSource->Update(0.0f);
    CSoundEngine::_pInstance->InternalPlay(pSource, crcName);
}

void CHumanScript::SetIdlePosture(TIdlePosture Posture, bool bForce) {
    CHuman *pHuman = Human(_pActor);
    if (!bForce) {
        CSoldier *pSoldier = pHuman->GetSoldier();
        if (pSoldier && pSoldier->_pCarriedBody)
            Posture = IDLE_KNL_CARRY;
        AISoldier(_pActor)->_PrePosture = pHuman->_IdleReq;
    }
    pHuman->SetIdlePosture(Posture);
}

bool CHumanScript::SetDirByBase(const ZeroVector3 &base, const ZeroVector3 &dir) {
    CHuman *pHuman = Human(_pActor);
    const ZeroVector3 d = pHuman->_CurPos - base;
    const float dist = Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const ZeroVector3 pos(base.x + (0.0f - dir.x) * dist, base.y + (0.0f - dir.y) * dist, base.z + (0.0f - dir.z) * dist);
    pHuman->SetInitialPosition(pos);
    pHuman->SetInitialOrientation(dir);
    return true;
}

void CHumanScript::SetActive(bool Activate) {
    if (IsActive() == Activate)
        return;
    if (_pActor) {
        if (Activate)
            Human(_pActor)->Activate();
        else
            Human(_pActor)->DeActivate();
    }
    if (_IsActive != Activate) {
        _IsActive = Activate;
        OnActivate(Activate);
    }
}

void CHumanScript::SetScriptActive(bool Activate) {
    if (_IsActive != Activate) {
        _IsActive = Activate;
        OnActivate(Activate);
    }
}

void CHumanScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CEntityScript::LoadSave(pStream, pass);
    if (pass != LSP_LOAD)
        return;
    if (_IsActive)
        Human(_pActor)->Activate();
    else
        Human(_pActor)->DeActivate();
}

void CHumanScript::SetInvincibility(bool flag) {
    Human(_pActor)->_bIsInvincible = flag;
}

bool CHumanScript::GetInvincibility() {
    return Human(_pActor)->_bIsInvincible;
}

void CHumanScript::SetFOVDot(float d) {
    _pActor->_CurFOVDot = d;
}

float CHumanScript::GetFOVDot() {
    return _pActor->_CurFOVDot;
}

void CHumanScript::SetAllowAtEaseChange(bool flag) {
    AISoldier(_pActor)->_bAllowAtEaseChange = flag;
}

void CHumanScript::SetThreatMask(int eMask) {
    _pActor->_ThreatTracker._ThreatMask = eMask;
}

int CHumanScript::GetThreatMask() {
    return _pActor->_ThreatTracker._ThreatMask;
}

bool CHumanScript::USAroundRay(ZeroVector3 from, ZeroVector3 to, float epsilon, float dist) {
    // The list of the player's men was filled here once; now it stays empty and the answer is always no.
    ZeroList<CCore *> kList;
    ZeroVector3 nVec = to - from;
    nVec.Normalize();
    for (auto it = kList.GetHead(); it; ++it) {
        CAISoldier *pSoldier = (*it)->_pActor ? (*it)->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        const ZeroVector3 p = pSoldier->_pSoldier->_CurPos;
        ZeroVector3 closestP;
        ZeroPointRayDistance(p, from, to, closestP);
        const float len = (p - closestP).GetLength();
        ZeroVector3 v = p - from;
        v.Normalize();
        if (nVec.z * v.z + nVec.y * v.y + nVec.x * v.x > epsilon && dist > len)
            return true;
    }
    return false;
}

ZeroVector3 CHumanScript::GenerateTargetPointFromRay(const ZeroVector3 &rayOrigin, const ZeroVector3 &rayDir) {
    return CAITeamFireAction::GenerateTargetPointFromRay(rayOrigin, rayDir, nullptr, true, false, 100.0f);
}

CAISoldier::TRole CHumanScript::CRCToRole(CRC crcRole) {
    switch (crcRole.crc) {
    case 0xa8fe5759:
        return CAISoldier::ROLE_TEAMLEADER;
    case 0x6f40171b:
        return CAISoldier::ROLE_AUTORIFLEMAN;
    case 0xd821ccc5:
        return CAISoldier::ROLE_GRENADIER;
    case 0xe5fc829d:
        return CAISoldier::ROLE_RIFLEMAN;
    }
    return CAISoldier::ROLE_NONE;
}

ZeroVector3 CHumanScript::GetPosition(EntityID Who) {
    // Without a script the original returns three words of its own stack.
    CEntityScript *pScript = CEntityScript::FindEntityScriptByID(Who);
    return pScript ? pScript->GetPosition() : ZeroVector3(0.0f, 0.0f, 0.0f);
}

ZeroVector3 CHumanScript::GetFacing(EntityID Who) {
    CEntityScript *pScript = CEntityScript::FindEntityScriptByID(Who);
    return pScript ? pScript->GetFacing() : ZeroVector3(0.0f, 0.0f, 0.0f);
}

bool CHumanScript::IsVisible(EntityID Who) {
    CHumanScript *pScript = HumanScript(Who);
    return !pScript || pScript->IsVisible();
}

bool CHumanScript::IsFiring(EntityID Who) {
    CHumanScript *pScript = HumanScript(Who);
    return !pScript || pScript->IsFiring();
}

bool CHumanScript::IsOut(EntityID Who) {
    CHumanScript *pScript = HumanScript(Who);
    return !pScript || (pScript->_pActor ? pScript->_pActor->IsOut() : pScript->_bDead);
}

bool CHumanScript::IsDead(EntityID Who) {
    CHumanScript *pScript = HumanScript(Who);
    return !pScript || (pScript->_pActor ? pScript->_pActor->IsDead() : pScript->_bDead);
}

bool CHumanScript::IsIdle(EntityID Who) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript && pScript->_pActor && !pScript->_pActor->IsBusy();
}

bool CHumanScript::IsTargetThreat(EntityID Who, EntityID Target) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript && pScript->IsTargetThreat(Target);
}

bool CHumanScript::IsTargetKnown(EntityID Who, EntityID Target) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript && pScript->IsTargetKnown(Target);
}

bool CHumanScript::IsTargetUnknown(EntityID Who, EntityID Target) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript && pScript->IsTargetUnknown(Target);
}

bool CHumanScript::IsTargetGone(EntityID Who, EntityID Target) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript && pScript->IsTargetGone(Target);
}

bool CHumanScript::FindThreat(EntityID Who, EntityID &OutWho, ZeroVector3 &OutPosition) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript && pScript->FindThreat(OutWho, OutPosition);
}

bool CHumanScript::GiveThreat(EntityID From, EntityID To, EntityID Threat) {
    return HumanScript(From)->GiveThreat(To, Threat);
}

void CHumanScript::Kill(EntityID Who, EntityID kShooterID) {
    HumanScript(Who)->Kill(kShooterID);
}

void CHumanScript::AddWound(EntityID Who, EntityID kShooterID, bool bForceDeath) {
    HumanScript(Who)->AddWound(kShooterID, bForceDeath);
}

void CHumanScript::PointAt(EntityID Who, const ZeroVector3 &kPosition, const char *pszSound) {
    HumanScript(Who)->PointAt(kPosition, pszSound);
}

bool CHumanScript::PlayAnimation(EntityID Who, TTriggerAnim Anim, const ZeroVector3 *pFacing,
        bool bKillCurrentActions) {
    return HumanScript(Who)->PlayAnimation(Anim, pFacing, bKillCurrentActions);
}

bool CHumanScript::PlayAnimation(EntityID Who, const char *pszAnim, TIdlePosture eEndPosture,
        const ZeroVector3 *pFacing, bool bKillCurrentActions) {
    return HumanScript(Who)->PlayAnimation(pszAnim, eEndPosture, pFacing, bKillCurrentActions);
}

void CHumanScript::PlaySound3D(EntityID Who, CRC crcName) {
    HumanScript(Who)->PlaySound3D(crcName);
}

bool CHumanScript::GetInvincibility(EntityID Who) {
    return HumanScript(Who)->GetInvincibility();
}

bool CHumanScript::MoveAndPath(EntityID Who, const char *pszLocator, const float fOrientation,
        TMovePosture ePosture, TIdlePosture eFinalPosture, bool bThroughDoors) {
    return HumanScript(Who)->MoveAndPath(pszLocator, fOrientation, ePosture, eFinalPosture, bThroughDoors);
}

bool CHumanScript::MoveAndPath(EntityID Who, CLocator *pLocator, const float fOrientation, TMovePosture ePosture,
        TIdlePosture eFinalPosture, bool bThroughDoors) {
    return HumanScript(Who)->MoveAndPath(pLocator, fOrientation, ePosture, eFinalPosture, bThroughDoors);
}

bool CHumanScript::MoveAndPath(EntityID Who, CPath *pPath, const float fOrientation, TMovePosture ePosture,
        TIdlePosture eFinalPosture, bool bThroughDoors) {
    return HumanScript(Who)->MoveAndPath(pPath, fOrientation, ePosture, eFinalPosture, bThroughDoors, 0);
}

bool CHumanScript::PointFire(EntityID Who, const ZeroVector3 &TargetPos, bool bStanding, bool bAutomatic,
        float delay, float *DotArc, int numShots, bool bPathFire, bool bUseRPG) {
    return HumanScript(Who)->PointFire(TargetPos, bStanding, bAutomatic, delay, DotArc, numShots, bPathFire, bUseRPG);
}

bool CHumanScript::SuppressiveFire(EntityID Who, const ZeroVector3 &TargetPos, bool bAutofire, float delay,
        int numShots, bool bPathFire, float fDotArc, bool bUseRPG) {
    return HumanScript(Who)->SuppressiveFire(TargetPos, bAutofire, delay, numShots, bPathFire, fDotArc, bUseRPG);
}

bool CHumanScript::AimAndThrowGrenade(EntityID Who, ZeroVector3 &TargetPos, GRENADE_TYPE GrenadeType) {
    return HumanScript(Who)->AimAndThrowGrenade(TargetPos, GrenadeType);
}

void CHumanScript::SetHidden(EntityID Who, bool bHidden) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetHidden(bHidden);
}

void CHumanScript::SetIdlePosture(EntityID Who, TIdlePosture ePosture, bool bForce) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetIdlePosture(ePosture, bForce);
}

void CHumanScript::SetPosition(EntityID Who, ZeroVector3 Position) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetPosition(Position, 0.0f, IDLE_STD);
}

void CHumanScript::SetFacing(EntityID Who, ZeroVector3 Facing) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetFacing(Facing);
}

void CHumanScript::SetFacingAngle(EntityID Who, float Angle) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetFacingAngle(Angle);
}

void CHumanScript::KillAIActions(EntityID Who) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->KillAIActions();
}

void CHumanScript::SetInitialPosition(EntityID Who, ZeroVector3 pos) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetInitialPosition(pos);
}

void CHumanScript::SetInitialOrientation(EntityID Who, ZeroVector3 dir) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetInitialOrientation(dir);
}

void CHumanScript::AddToTeam(EntityID Who, CRC crcTeam) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->AddToTeam(crcTeam);
}

void CHumanScript::RemoveFromTeam(EntityID Who) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->RemoveFromTeam();
}

void CHumanScript::SetInvincibility(EntityID Who, bool flag) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetInvincibility(flag);
}

void CHumanScript::SetFOVDot(EntityID Who, float d) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetFOVDot(d);
}

float CHumanScript::GetFOVDot(EntityID Who) {
    CHumanScript *pScript = HumanScript(Who);
    return pScript ? pScript->GetFOVDot() : 0.0f;
}

void CHumanScript::SetAllowAtEaseChange(EntityID Who, bool flag) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetAllowAtEaseChange(flag);
}

void CHumanScript::SetThreatMask(EntityID Who, int eMask) {
    if (CHumanScript *pScript = HumanScript(Who))
        pScript->SetThreatMask(eMask);
}

void CHumanScript::SetActive(EntityID Who, bool Activate) {
    if (CEntityScript *pScript = CEntityScript::FindEntityScriptByID(Who))
        pScript->SetActive(Activate);
}

unsigned short CHumanScript::GetSide() {
    if (_pSoldierWLDInfo)
        return static_cast<unsigned short>(_pSoldierWLDInfo->team);
    if (_pCivilianWLDInfo)
        return static_cast<unsigned short>(_pCivilianWLDInfo->team);
    return 0;
}

void CHumanScript::NeedAid() {
    CreateScriptAction(this, crcOnAided, CPickUpTrigger::CreateTrigger(_ID), 0.0f);
    CreateScriptAction(this, crcOnTreated, CCasevacTrigger::CreateTrigger(_pActor ? _pActor->_pCore : nullptr), 0.0f);
    const float fSecureTime = CRulesManager::Get().GetSecureTime();
    const CTrigger tTimer1 = CTimerTrigger::CreateTrigger(fSecureTime * 0.25f, false, true, false);
    const CTrigger tTimer2 = CTimerTrigger::CreateTrigger(fSecureTime * 0.4f, false, true, false);
    const CTrigger tTimer3 = CTimerTrigger::CreateTrigger(fSecureTime * 0.7f, false, true, false);
    const CTrigger tLoseTimer = CTimerTrigger::CreateTrigger(fSecureTime, false, false, false);
    CreateScriptAction(this, crcOnInjuredReminder1, tTimer1, 0.0f);
    CreateScriptAction(this, crcOnInjuredReminder2, tTimer2, 0.0f);
    CreateScriptAction(this, crcOnInjuredReminder3, tTimer3, 0.0f);
    CreateScriptAction(this, crcOnNoAid, tLoseTimer, 0.0f);
}

void CHumanScript::KillNoAid() {
    KillScriptAction(this, crcOnAided, true);
    KillScriptAction(this, crcOnTreated, true);
    KillScriptAction(this, crcOnInjuredReminder1, true);
    KillScriptAction(this, crcOnInjuredReminder2, true);
    KillScriptAction(this, crcOnInjuredReminder3, true);
    KillScriptAction(this, crcOnNoAid, true);
}

bool CHumanScript::OnAided() {
    KillNoAid();
    return false;
}

bool CHumanScript::OnTreated() {
    KillNoAid();
    CDefaultScript::Get().Treated(this);
    return false;
}

bool CHumanScript::OnNoAid() {
    KillNoAid();
    CDefaultScript &script = CDefaultScript::Get();
    script._DeadList.Append(_ID);
    if (script._DeadList.count > script._MaxDead)
        script.OnLose();
    return false;
}

bool CHumanScript::OnInjuredReminder1() {
    // All three reminders look up the soldier of the man's team leader, only getters, and do nothing with him.
    return false;
}

bool CHumanScript::OnInjuredReminder2() {
    return false;
}

bool CHumanScript::OnInjuredReminder3() {
    return false;
}

bool CHumanScript::IsDespawning() {
    return false;
}

bool CHumanScript::IsSpawning() {
    return false;
}

bool CHumanScript::IsOfficer() {
    return false;
}

void CHumanScript::ClearSpawningFlags() {}

void CHumanScript::PauseAIUntilIdle() {}

TIdlePosture CHumanScript::GetIdlePosture() {
    UNPORTED_RETURN("CHumanScript::GetIdlePosture", TIdlePosture);  // inlined
}

TMovePosture CHumanScript::GetMovePosture() {
    UNPORTED_RETURN("CHumanScript::GetMovePosture", TMovePosture);  // inlined
}

EntityID CHumanScript::GetMe() {
    UNPORTED_RETURN("CHumanScript::GetMe", EntityID);  // inlined
}

float CHumanScript::GetSightRange() {
    UNPORTED_RETURN("CHumanScript::GetSightRange", float);  // inlined
}

int CHumanScript::GetSpawnValue() {
    return _iSpawnValue;  // inlined
}

int CHumanScript::GetSpawnPriority() {
    return _iSpawnPriority;  // inlined
}

float CHumanScript::GetSpawnDelay() {
    return _fSpawnDelay;  // inlined
}

int CHumanScript::GetSpawnNode() {
    return _iSpawnNode;  // inlined
}

void CHumanScript::SetBehavior(CNPCBehavior *pNewBehavior) {}

CCivilianScript *CHumanScript::GetCivilianScript() {
    return nullptr;
}

CMedicScript *CHumanScript::GetMedicScript() {
    return nullptr;
}

CGroupMemberScript *CHumanScript::GetGroupMemberScript() {
    return nullptr;
}

ZeroList<ZeroVector3> *CHumanScript::GetStrategicPath() {
    return nullptr;
}

void CHumanScript::SetStrategicAttackDestination(const ZeroVector3 &vAttackDestination) {}

bool CHumanScript::LineOfSight(EntityID) {
    UNPORTED_RETURN("CHumanScript::LineOfSight", bool);  // inlined
}

void CHumanScript::ChangeScript(const char *) {
    UNPORTED("CHumanScript::ChangeScript");  // inlined
}

EntityID CHumanScript::FindEntityIDByKey(unsigned int) {
    UNPORTED_RETURN("CHumanScript::FindEntityIDByKey", EntityID);  // inlined
}

int CHumanScript::GetTeam(EntityID) {
    UNPORTED_RETURN("CHumanScript::GetTeam", int);  // inlined
}

int CHumanScript::GetSoundGroup(EntityID) {
    UNPORTED_RETURN("CHumanScript::GetSoundGroup", int);  // inlined
}

int CHumanScript::GetHealth(EntityID) {
    UNPORTED_RETURN("CHumanScript::GetHealth", int);  // inlined
}

CAISoldier &CHumanScript::GetSoldier() {
    UNPORTED_RETURN("CHumanScript::GetSoldier", CAISoldier &);  // inlined
}

void CHumanScript::SetSoundGroup(EntityID, int) {
    UNPORTED("CHumanScript::SetSoundGroup");  // inlined
}

void CHumanScript::SetHealth(EntityID, int) {
    UNPORTED("CHumanScript::SetHealth");  // inlined
}

bool CHumanScript::SprayFire(EntityID, ZeroVector3 &, ZeroVector3 &) {
    UNPORTED_RETURN("CHumanScript::SprayFire", bool);  // inlined
}

CHumanScript *CHumanScript::FindCharacterScriptByID(EntityID) {
    UNPORTED_RETURN("CHumanScript::FindCharacterScriptByID", CHumanScript *);  // inlined
}

CHumanScript *CHumanScript::FindCharacterScriptByCRC(CRC) {
    UNPORTED_RETURN("CHumanScript::FindCharacterScriptByCRC", CHumanScript *);  // inlined
}

CAISoldier *CHumanScript::GetSoldierPtr() {
    return _pActor ? _pActor->GetSoldierPtr() : nullptr;
}

EntityID CHumanScript::FindEntityIDByCRC(CRC NameCRC) {
    ScriptID id;
    auto *pNode = ScriptID::_NameIdTree.Find(NameCRC);
    id._n = pNode ? pNode->info : -1;
    return id;
}

}  // namespace fswth
