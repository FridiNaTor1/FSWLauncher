#include "fswth/ai/actions/CAISoldierGrenadeAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierGrenadeAction::CreateNewInstance, "CAISoldierGrenadeAction");
CRC CAISoldierGrenadeAction::_TypeName;

bool CAISoldierGrenadeAction::Init(CAISoldierGrenadeActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    return true;
}

bool CAISoldierGrenadeAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    _ReturnDir = pSoldier->GetStopFacing();
    ZeroVector3 Direction = _Data._Direction.GetNormalizeXZ();
    pSoldier->_Scanner.Scan(&Direction, false, true, true, false, true);
    pSoldier->SetStopPosture(IDLE_KNL, true, true);
    return true;
}

bool CAISoldierGrenadeAction::Process(float dt) {
    CAISoldier *pSoldier = GetSoldier();
    if (!CAIAction::Process(dt))
        return false;
    CHuman *pHuman = pSoldier->_pSoldier;
    const bool bIdle = pHuman->_pAnim->_Mode == CHuman::MODE_IDLE;
    if (_bGrenadeOut) {
        if (bIdle)
            End(AER_COMPLETED);
        return true;
    }
    ZeroVector3 currFacing;
    pSoldier->GetCurrFacing(&currFacing);
    const ZeroVector3 stopFacing = pSoldier->GetStopFacing();
    if (!bIdle || fabsf(currFacing.x - stopFacing.x) > 0.05f || fabsf(currFacing.y - stopFacing.y) > 0.05f ||
            fabsf(currFacing.z - stopFacing.z) > 0.05f)
        return true;
    if (_Data._GrenadeType == GRENADE_FRAG && pSoldier->IsLeader())
        CAIManager::Get().SendVO(VOMACROEVENT_GRENADETHROWN, ZeroVector3(), CAITeamHandle(), _pCore);
    const TFiring fireType = _Data._Offset == NO_SIDE_OFFSET     ? FIRE_SECONDARY
                             : _Data._Offset == LEFT_SIDE_OFFSET ? FIRE_SECONDARY_LEFT
                                                                 : FIRE_SECONDARY_RIGHT;
    pHuman->ThrowGrenade(_Data._bOriginSet ? &_Data._Origin : nullptr, _Data._Direction,
            _Data._bTargetSet ? &_Data._Target : nullptr, _Data._bHighToss, fireType, _Data._GrenadeType);
    _bGrenadeOut = 1;
    return true;
}

bool CAISoldierGrenadeAction::End(TActionEndReason kReason) {
    CAISoldier *pSoldier = GetSoldier();
    if (kReason == AER_COMPLETED || kReason == AER_ABORTED_CANCEL) {
        if (!_bFinalTurn) {
            pSoldier->SetStopFacing(_ReturnDir);
            _bFinalTurn = 1;
        }
        if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            return false;
    }
    CAISoldierFireAction *pFire = pSoldier->GetFirePtr(false);
    if (pFire && pFire->_Data._Mode == MODE_CORNER)
        pFire->_Data._bHoldFire = 0;
    CAIAction::End(kReason);
    return true;
}

void CAISoldierGrenadeActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Origin, _Direction, _Target, _Offset, _GrenadeType, _Flags);
}

void CAISoldierGrenadeAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _ReturnDir, _Flags);
}

TAIActionQueueType CAISoldierGrenadeAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierGrenadeAction *CAISoldierGrenadeAction::GetSoldierGrenadePtr() {
    return this;
}

bool CAISoldierGrenadeAction::IsGrenadeOut() {
    return _bGrenadeOut != 0;  // inlined
}

ZeroVector3 CAISoldierGrenadeAction::GetDirection() {
    return _Data._Direction;  // inlined
}

CAISoldierGrenadeActionSetup::CAISoldierGrenadeActionSetup() {}

CAISoldierGrenadeActionSetup::CAISoldierGrenadeActionSetup(CAISoldier *pSoldier, const ZeroVector3 &Direction,
        const ZeroVector3 *Origin, const ZeroVector3 *Target, bool bHighToss, TUISideOffset offset,
        GRENADE_TYPE grenadeType)
    : CAIActionSetup(pSoldier) {
    _Direction = Direction;
    _Offset = offset;
    _GrenadeType = grenadeType;
    _bHighToss = bHighToss;
    if (Target) {
        _bTargetSet = 1;
        _Target = *Target;
    }
    if (Origin) {
        _bOriginSet = 1;
        _Origin = *Origin;
    }
}

CRC CAISoldierGrenadeAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierGrenadeAction::GetDebugName() const {
    return "CAISoldierGrenadeAction";
}

CAIAction *CAISoldierGrenadeAction::CreateNewInstance() {
    return new CAISoldierGrenadeAction;
}

}  // namespace fswth
