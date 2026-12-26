#include "fswth/script/behaviors/opfor_behaviors/static/CStatic.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierUseCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// Values of _target
enum { TARGET_LOCATOR, TARGET_PATH, TARGET_THREAT, TARGET_CORE };
// Values of _fireMode
enum { FIRE_FINDCOVER, FIRE_CORNER, FIRE_LOWCOVER, FIRE_SUPPRESS, FIRE_POINT, FIRE_NOFIRE, FIRE_NOFIRE_TAKECOVER };

static CAISoldier *SoldierOf(const CCore *pCore) {
    return pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static void QueueFire(CAISoldier *pSoldier, CAISoldierFireActionSetup &setup) {
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

static CAISoldierFireActionSetup FireSetup(CAISoldier *pSoldier, const ZeroVector3 &target, TMode mode,
        const ZeroVector3 &position, bool bStanding) {
    return CAISoldierFireActionSetup(pSoldier, target, mode, position, bStanding, nullptr, 0.0f, nullptr, true, true, false,
            false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false, false, WEAPON_NONE, false, -1,
            FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr,
            nullptr, nullptr);
}

[[maybe_unused]] static CBehaviorFactoryT<CStatic> g_CStatic("[CStaticDescriptor]");
[[maybe_unused]] static CRC crcOnStatic = RegisterScriptAction<CStatic>(&CStatic::OnStatic, CRC("CStatic::OnStatic"));
[[maybe_unused]] static CRC crcOnLurk = RegisterScriptAction<CStatic>(&CStatic::OnLurk, CRC("CStatic::OnLurk"));
[[maybe_unused]] static CRC crcOnOutOfAmmo = RegisterScriptAction<CStatic>(&CStatic::OnOutOfAmmo,
        CRC("CStatic::OnOutOfAmmo"));
[[maybe_unused]] static CRC crcOnDontFire = RegisterScriptAction<CStatic>(&CStatic::OnDontFire,
        CRC("CStatic::OnDontFire"));

CStatic::CStatic() {
    _pPath = nullptr;
    _pathIndex = 0;
    _maxPath = 0;
    _pLocator = nullptr;
    _target = 0;
    _fireMode = 0;
    _bUseRPG = false;
    _bRPGAlreadyLoaded = false;
    _nCurrentNode = 0;
    _bSequential = false;
    _fFireDelay = 0.0f;
    _fActivateDelay = 0.0f;
    _cLocator = CRC();
    _szOutOfAmmo = CRC();
    _lFlags = 0;
    _bFiniteShots = false;
    _numShots = 0;
    // Unset in the original
    _bTargetLock = false;
    _RPGAmmo = 0;
    _shotsLeft = 0;
    _bDontFire = false;
}

bool CStatic::Setup() {
    COpforBehavior::Setup();
    GetTargetType();
    _pathIndex = -1;
    _maxPath = 0;
    return true;
}

bool CStatic::OnDontFire() {
    KillAllScriptActions(this);
    SoldierOf(_pCore)->KillActions(true, nullptr, false, false, AER_ABORTED);
    if (_target == TARGET_THREAT || _target == TARGET_CORE) {
        CreateScriptAction(this, crcOnStatic, !_tDontFire && _tThreatTrigger, 0.0f);
    } else {
        if (_target == TARGET_PATH)
            _maxPath = _pPath->_kLocatorList.GetCount();
        const CTrigger tFireTimer = CTimerTrigger::CreateTrigger(_fFireDelay, false, true, false);
        CreateScriptAction(this, crcOnStatic, !_tDontFire && tFireTimer, 0.0f);
    }
    CreateScriptAction(this, crcOnOutOfAmmo, CCondition(_tOutofAmmo), 0.0f);
    return false;
}

void CStatic::OnActivate(bool bActivated) {
    if (_pCore->_coreState != CCore::CSTATE_ACTIVE) {
        KillAllScriptActions(this);
        if (CAISoldier *pSoldier = SoldierOf(_pCore))
            pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
        return;
    }
    _shotsLeft = _numShots;
    COpforBehavior::OnActivate(bActivated);
    if (!_pCore)
        return;
    CAISoldier *pSoldier = SoldierOf(_pCore);
    if ((_fireMode == FIRE_NOFIRE || _fireMode == FIRE_NOFIRE_TAKECOVER) && pSoldier) {
        pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
        _pCore->GetSoldier()->SetIdlePosture(pSoldier->IsKneeling() ? IDLE_KNL : IDLE_STD);
    }
    if (_bDontFire) {
        _tDontFire = CScriptManager::Get().CreateTrigger(_cDontFire);
        CreateScriptAction(this, crcOnDontFire, CCondition(_tDontFire), 0.0f);
    }
    if (_target == TARGET_THREAT || _target == TARGET_CORE) {
        CreateScriptAction(this, crcOnStatic, CCondition(_tThreatTrigger), _fActivateDelay);
    } else {
        const CTrigger tTrue = CManualTrigger::CreateTrigger(true, true, CRC());
        if (_target == TARGET_PATH)
            _maxPath = _pPath->_kLocatorList.GetCount();
        CreateScriptAction(this, crcOnStatic, CCondition(tTrue), _fActivateDelay);
    }
    CreateScriptAction(this, crcOnOutOfAmmo, CCondition(_tOutofAmmo), 0.0f);
}

void CStatic::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CNPCBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteBits(static_cast<uint8_t>(_pathIndex), 8);
    else if (pass == LSP_LOAD)
        _pathIndex = static_cast<uint8_t>(pStream->ReadBits(8));
}

bool CStatic::OnOutOfAmmo() {
    if (const CScript *pScript = CScriptManager::Get().GetScript(_szOutOfAmmo))
        ChangeBehavior(pScript->_ID);
    return false;
}

void CStatic::GetTargetType() {
    _pPath = CScriptManager::Get().GetPath(_cTargetName);
    _pLocator = CScriptManager::Get().GetLocator(_cTargetName);
    if (_pPath)
        _target = TARGET_PATH;
    else if (_pLocator)
        _target = TARGET_LOCATOR;
    else
        _target = _pTargetCore ? TARGET_CORE : TARGET_THREAT;
}

int CStatic::increment() {
    ++_pathIndex;
    if (_pathIndex >= _maxPath)
        _pathIndex = 0;
    return _pathIndex;
}

void CStatic::SetThreatLock() {
    CAIThreatTracker &kTracker = _pCore->_pActor->_ThreatTracker;
    kTracker.SetThreatLock(false, nullptr);
    if (_pTargetCore && _pTargetCore->_pActor)
        kTracker.SetThreatLock(true, _pTargetCore);
    else if (_target == TARGET_PATH || _target == TARGET_LOCATOR)
        kTracker.SetThreatLock(true, nullptr);
}

void CStatic::TakeCoverNoFire() {
    CAISoldier *pSoldier = SoldierOf(_pCore);
    CAISoldierTakeCoverActionSetup setup(pSoldier, CAITakeCoverSearchShape(30.0f), false, nullptr, nullptr, COVER_EITHER,
            false, false, true, nullptr, nullptr, false, false, nullptr, SEARCH_NEUTRAL, false, 0.0f, 0);
    setup._bProneAllowed = false;
    setup._bStandIfPossible = true;
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

bool CStatic::OnStatic() {
    CAISoldier *pSoldier = SoldierOf(_pCore);
    if (!pSoldier || pSoldier->IsOut()) {
        KillAllScriptActions(this);
        return false;
    }
    if (_bDontFire) {
        KillScriptAction(this, crcOnDontFire, true);
        CreateScriptAction(this, crcOnDontFire, CCondition(_tDontFire), 0.0f);
    }
    SetThreatLock();
    ZeroVector3 pos;
    if (_target == TARGET_LOCATOR) {
        pos = _pLocator->_position;
    } else if (_target == TARGET_PATH) {
        if (!_bSequential) {
            if (_pCore->_coreState != CCore::CSTATE_ACTIVE) {
                KillAllScriptActions(this);
                pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
                return false;
            }
            pos = _pPath->GetLocator(static_cast<int>(CRandomManager::Get()._missionRand.GetRand(_maxPath)))->_position;
        } else {
            if (_nCurrentNode >= _pPath->_kLocatorList.GetCount())
                _nCurrentNode = 0;
            pos = _pPath->GetLocator(_nCurrentNode)->_position;
            ++_nCurrentNode;
        }
    } else {
        CExpression *pExp = _tThreatTrigger.GetExpression();
        if (!pExp || !pExp->Evaluate() || !pExp->GetCore() || !pExp->GetCore()->_pActor) {
            // Busy or not busy: always, at the next update.
            CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
            CreateScriptAction(this, crcOnLurk, tBusy || !tBusy, 0.0f);
            return false;
        }
        pos = pExp->GetCore()->_pActor->GetEyePos(false, false);
    }
    int nShots = -1;
    if (_bFiniteShots) {
        if (_shotsLeft == 0) {
            pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
            KillAllScriptActions(this);
            OnOutOfAmmo();
            return false;
        }
        if (_bUseRPG && _fFireDelay > 0.0f) {
            --_shotsLeft;
            nShots = 1;
        } else {
            nShots = _numShots;
        }
    } else if (_bUseRPG && _fFireDelay > 0.0f) {
        nShots = 1;
    }
    pSoldier->KillActions(true, nullptr, false, false, AER_ABORTED);
    const ZeroVector3 ray = Normalize(pos - pSoldier->GetEyePos(false, false));
    ZeroVector3 target = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetEyePos(false, false), ray, nullptr, true,
            false, 100.0f);
    const bool bFireAtPath = _pPath || _pLocator;
    switch (_fireMode) {
    case FIRE_FINDCOVER: {
        CAISoldierUseCoverActionSetup setup(pSoldier, COVER_EITHER, false, false, true, &target, bFireAtPath, false, false,
                -1);
        setup._nShots = nShots;
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierUseCoverAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
        break;
    }
    case FIRE_CORNER: {
        CAISoldierFireActionSetup setup = FireSetup(pSoldier, target, MODE_CORNER, pSoldier->GetFeetPos(),
                pSoldier->IsStanding());
        setup._nShots = nShots;
        QueueFire(pSoldier, setup);
        break;
    }
    case FIRE_LOWCOVER:
        LowCoverFire(pos, nShots);
        break;
    case FIRE_SUPPRESS: {
        CAISoldierFireActionSetup setup = FireSetup(pSoldier, target, MODE_POINT, pSoldier->GetFeetPos(), true);
        setup._bCheckInitialPos = false;
        setup._bFullAuto = true;
        setup._bSuppression = true;
        setup._bFireAtPointOnly = bFireAtPath;
        setup._BulletType = BT_SUPPRESS;
        setup._nShots = nShots;
        QueueFire(pSoldier, setup);
        break;
    }
    case FIRE_POINT: {
        CAISoldierFireActionSetup setup = FireSetup(pSoldier, target, MODE_POINT, pSoldier->GetFeetPos(), false);
        setup._bCheckInitialPos = false;
        setup._bAllowReadjust = false;
        setup._bFireAtPointOnly = bFireAtPath;
        setup._nShots = nShots;
        QueueFire(pSoldier, setup);
        break;
    }
    case FIRE_NOFIRE_TAKECOVER:
        TakeCoverNoFire();
        break;
    default:
        break;
    }
    if (_bUseRPG && _fFireDelay != 0.0f && _fireMode != FIRE_NOFIRE && _fireMode != FIRE_NOFIRE_TAKECOVER) {
        CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnStatic, !tBusy, _fFireDelay);
    }
    if (_bFiniteShots && _shotsLeft == 0) {
        CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnStatic, !tBusy, 0.0f);
    }
    return false;
}

void CStatic::LowCoverFire(ZeroVector3 vPos, int nShots) {
    CAISoldier *pSoldier = SoldierOf(_pCore);
    if (!pSoldier)
        return;
    const ZeroVector3 kOrgPosition = pSoldier->GetFeetPos();
    ZeroVector3 kNewPosition = kOrgPosition;
    CAIManager::Get().SnapPoint(kNewPosition, kOrgPosition);
    if (!CAISoldier::CloseToPoint(kNewPosition, kOrgPosition, 0.25f)) {
        CAISoldierPathActionSetup setup(*pSoldier, kNewPosition, pSoldier->GetStopFacing(),
                MOVE_RUN, pSoldier->_pSoldier->_IdleReq, false, nullptr, nullptr, false,
                false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    }
    ZeroVector3 kNewTarget = vPos;
    const bool bFireAtPath = _pPath || _pLocator;
    if (bFireAtPath) {
        const ZeroVector3 ray = Normalize(vPos - pSoldier->GetWeapon()->GetMuzzlePos());
        kNewTarget = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetWeapon()->GetMuzzlePos(), ray, nullptr, false,
                false, 100.0f);
    }
    const bool bStand = pSoldier->_pCellEdge && pSoldier->_pCellEdge->IsCover() && _bUseRPG;
    CAISoldierFireActionSetup setup = FireSetup(pSoldier, kNewTarget, MODE_COVER, kNewPosition, bStand);
    setup._bFireAtPointOnly = bFireAtPath;
    setup._nShots = nShots;
    QueueFire(pSoldier, setup);
}

bool CStatic::OnLurk() {
    if (_tThreatTrigger.GetExpression())
        CreateScriptAction(this, crcOnStatic, CCondition(_tThreatTrigger), 0.0f);
    return false;
}

int CStatic::EnumFireType(const char *sFireType) {
    static const char *const kTypes[] = {"FINDCOVER", "CORNERFIRE", "LOWCOVER", "SUPPRESS", "POINTFIRE", "NOFIRE",
            "NOFIRE_TAKECOVER"};
    for (int i = 0; i < 7; ++i) {
        if (!str::CompareNoCase(sFireType, kTypes[i]))
            return i;
    }
    return -1;
}

void CStatic::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
    else if (!str::CompareNoCase("FireMode", sToken))
        _fireMode = EnumFireType(GetString(buf));
    else if (!str::CompareNoCase("ActivateDelay", sToken))
        _fActivateDelay = GetFloat(buf);
    else if (!str::CompareNoCase("Delay", sToken))
        _fFireDelay = GetFloat(buf);
    else if (!str::CompareNoCase("OutOfAmmo", sToken))
        _szOutOfAmmo = GetCRC(buf);
    else if (!str::CompareNoCase("RandomizePath", sToken))
        _bSequential = '\x01' - (GetInt(buf) != 0);
    else if (!str::CompareNoCase("UseRPG", sToken))
        _bUseRPG = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Locator", sToken))
        _cLocator = GetCRC(buf);
    else if (!str::CompareNoCase("bDontFire", sToken))
        _bDontFire = GetInt(buf) == 1;
    else if (!str::CompareNoCase("DontFireTrigger", sToken))
        _cDontFire = GetCRC(buf);
    else if (!str::CompareNoCase("FiniteShots", sToken))
        _bFiniteShots = GetInt(buf) == 1;
    else if (!str::CompareNoCase("NumShots", sToken))
        _numShots = GetInt(buf);
}

CScriptAction *CStatic::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CStatic::GetDebugName() const {
    return "CStatic";
}

}  // namespace fswth
