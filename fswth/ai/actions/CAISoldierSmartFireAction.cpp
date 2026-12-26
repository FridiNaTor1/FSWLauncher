#include "fswth/ai/actions/CAISoldierSmartFireAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierGetLOSAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierSmartFireAction::CreateNewInstance, "CAISoldierSmartFireAction");
CRC CAISoldierSmartFireAction::_TypeName;

bool CAISoldierSmartFireAction::Init(CAISoldierSmartFireActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _bCornerFire = false;
    _bCoverFire = false;
    const bool bEngage = GetSoldier()->ShouldEngage();
    CAIManager::Get().SendVO(bEngage ? VOMACROEVENT_AFFIRMATIVE : VOMACROEVENT_NEGATIVE, ZeroVector3(),
            CAITeamHandle(), _pCore);
    return bEngage;
}

bool CAISoldierSmartFireAction::Begin() {
    if (!CAIAction::Begin())
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    CAIResourceManager &kResources = CAIResourceManager::Get();
    ZeroVector3 coverPos;
    if (_Data._bFindCover) {
        CAISoldierTakeCoverActionSetup kSetup(pSoldier, CAITakeCoverSearchShape(5.0f), false, nullptr, nullptr,
                _Data._FiringMode == FIRE_SECONDARY ? COVER_LOW : COVER_EITHER, false, false, false, nullptr, nullptr,
                false, true, &_Data._Target, SEARCH_NEUTRAL, false, 0.0f, 0);
        CAIActionHandle coverH = kResources.AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &kSetup);
        if (auto *const pCover = static_cast<CAISoldierTakeCoverAction *>(coverH.GetPtr())) {
            if (pCover->_pCoverEdge) {
                pSoldier->QueueAction(coverH, AQT_ANYFIRE, this, false);
                _GetPositionAction = coverH;
                _Data._bGetLOS = false;
                if (pCover->_pCoverEdge->IsLowerCoverOrWindow())
                    _bCoverFire = true;
                else
                    _bCornerFire = true;
                coverPos = pCover->_CoverPos;
            } else {
                pCover->End(AER_COMPLETED);
            }
        }
    }
    if (_Data._bGetLOS && !_Data._bReturnWhenFinished) {
        CAISoldierGetLOSActionSetup kSetup(pSoldier, &_Data._Target, CAIActionHandle(), nullptr, 0.0f, true, nullptr,
                nullptr, nullptr, false, false, nullptr, nullptr, false, MOVE_RSH_SIGHT,
                _Data._bFocus ? _Data._FocusDot : -1.5f, true, true, false, _Data._FiringMode == FIRE_NORMAL,
                _Data._FiringMode == FIRE_SECONDARY, false, false);
        CAIActionHandle losH = kResources.AllocAction(static_cast<CAISoldierGetLOSAction *>(nullptr), &kSetup);
        pSoldier->QueueAction(losH, AQT_ANYFIRE, this, false);
        _GetPositionAction = losH;
    }

    const bool bCorner = _bCornerFire && _Data._FiringMode == FIRE_NORMAL;
    const bool bCover = !bCorner && _bCoverFire && _Data._FiringMode == FIRE_NORMAL;
    const WEAPON_TYPE eWeapon = _Data._bUseDesiredWeapon ? _Data._DesiredWeapon : WEAPON_NONE;
    CAIActionHandle fireH;
    if (bCorner) {
        CAISoldierFireActionSetup kSetup(pSoldier, _Data._Target, MODE_CORNER, coverPos, _Data._bStanding, nullptr,
                0.0f, nullptr, true, true, _Data._bFullAuto, _Data._bSuppression, nullptr, -1.5f, nullptr, BT_ANY,
                false, false, false, false, false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false,
                _Data._bUsePool, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr,
                nullptr);
        fireH = kResources.AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kSetup);
    } else if (bCover) {
        CAISoldierFireActionSetup kSetup(pSoldier, _Data._Target, MODE_COVER, coverPos, false, nullptr, 0.0f, nullptr,
                true, false, false, _Data._bSuppression, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false,
                false, false, eWeapon, false, -1, FIRE_NORMAL, false, false, _Data._bUsePool, false, false, false,
                false, 1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
        fireH = kResources.AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kSetup);
    } else {
        CAISoldierFireActionSetup kSetup(pSoldier, _Data._Target, MODE_POINT, pSoldier->GetFeetPos(),
                _Data._FiringMode == FIRE_SECONDARY || _Data._bStanding, nullptr, 0.0f, nullptr, false, false,
                _Data._bFullAuto, _Data._bSuppression, nullptr, _Data._bFocus ? _Data._FocusDot : -1.5f, nullptr,
                _Data._BulletType, false, _Data._bGetLOS && _Data._bReturnWhenFinished, false,
                _Data._bReturnWhenFinished, _Data._bStopWhenFinished, false, eWeapon, false, -1, _Data._FiringMode,
                false, false, _Data._bUsePool, false, false, false, false, 1.0f, true, false, 0.0f, nullptr, true,
                nullptr, nullptr, nullptr);
        fireH = kResources.AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kSetup);
    }
    pSoldier->QueueAction(fireH, AQT_DEFAULT, this, false);
    return true;
}

bool CAISoldierSmartFireAction::Process(float dt) {
    return CAIAction::Process(dt);
}

void CAISoldierSmartFireActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    // Saved as the actor of the threat; the threat itself is looked up again once everything is loaded
    switch (pass) {
        case LSP_LINK_SAVE:
            CLoadSave::SavePtr(pStream, _pThreat ? _pThreat->_pActor->_pActor : nullptr);
            break;
        case LSP_LINK_LOAD:
            _pThreat = reinterpret_cast<CAIThreat *>(static_cast<CAIActor *>(CLoadSave::LoadPtr(pStream)));
            break;
        case LSP_SAVE:
            LoadSave_Values(pStream, pass, _Target, _BulletType, _FocusDot, _ShotDelay, _FiringMode, _DesiredWeapon,
                    _Flags);
            break;
        case LSP_LOAD:
            LoadSave_Values(pStream, pass, _Target, _BulletType, _FocusDot, _ShotDelay, _FiringMode, _DesiredWeapon,
                    _Flags);
            _pThreat = _pCore->_pActor->_ThreatTracker.FindThreatByActor(reinterpret_cast<CAIActor *>(_pThreat));
            break;
        default:
            break;
    }
}

void CAISoldierSmartFireAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _GetPositionAction, _Flags);
}

TAIActionQueueType CAISoldierSmartFireAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

void CAISoldierSmartFireAction::SetPrevPosture() {
    UNPORTED("CAISoldierSmartFireAction::SetPrevPosture");  // inlined
}

CAISoldierSmartFireActionSetup::CAISoldierSmartFireActionSetup() {}

CAISoldierSmartFireActionSetup::CAISoldierSmartFireActionSetup(CAISoldier *pSoldier, const ZeroVector3 &Target,
        bool bStanding, bool bFullAuto, TBulletType BulletType, float *pFocusDot, bool bSuppression,
        bool bStopWhenFinished, bool bGetLOS, TFiring firingMode, bool bUsePool, float shotDelay,
        WEAPON_TYPE DesiredWeapon, bool bReturnWhenFinished, bool bFindCover, CAIThreat *pThreat)
    : CAIActionSetup(pSoldier) {
    _Flags = 0;
    _Target = Target;
    _BulletType = BulletType;
    _FiringMode = firingMode;
    _ShotDelay = shotDelay;
    _DesiredWeapon = DesiredWeapon;
    _pThreat = pThreat;
    _bStanding = bStanding;
    _bFullAuto = bFullAuto;
    _bSuppression = bSuppression;
    _bStopWhenFinished = bStopWhenFinished;
    _bGetLOS = bGetLOS;
    _bUsePool = bUsePool;
    _bUseDesiredWeapon = DesiredWeapon != WEAPON_NONE;
    _bReturnWhenFinished = bReturnWhenFinished;
    _bFindCover = bFindCover;
    if (pFocusDot) {
        _bFocus = true;
        _FocusDot = *pFocusDot;
    }
}

CRC CAISoldierSmartFireAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierSmartFireAction::GetDebugName() const {
    return "CAISoldierSmartFireAction";
}

CAIAction *CAISoldierSmartFireAction::CreateNewInstance() {
    return new CAISoldierSmartFireAction;
}

}  // namespace fswth
