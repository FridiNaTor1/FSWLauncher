#include "fswth/ai/actions/CAICivilianThrowAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static char *s_ThrowAnims[4] = {const_cast<char *>("civ_std_throw001"),
        const_cast<char *>("civ_std_throw002"), const_cast<char *>("civ_std_throw003"),
        const_cast<char *>("civ_std_throw004")};
[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAICivilianThrowAction::CreateNewInstance, "CAICivilianThrowAction");
CRC CAICivilianThrowAction::_TypeName;

bool CAICivilianThrowAction::Init(CAICivilianThrowActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _State = STATE_INIT;
    CAIActor *pActor = _Data._pTarget->_pActor;
    CAISoldier *pTarget = pActor ? pActor->GetSoldierPtr() : nullptr;
    if (!pTarget)
        return false;
    _vThrowAt = pTarget->GetFeetPos();
    _pProjectile = nullptr;
    return true;
}

bool CAICivilianThrowAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    CAISoldier *pTarget = _Data._pTarget->_pActor ? _Data._pTarget->_pActor->GetSoldierPtr() : nullptr;
    if (!pSoldier || !pTarget || pTarget->IsOut()) {
        End(AER_COMPLETED);
        return true;
    }
    CHuman *pHuman = pSoldier->_pSoldier;
    switch (_State) {
    case STATE_INIT:
        _EventAnimSet = CEventAnimSet::Create(CRC("EVENT_Throw"));
        _pCore->GetHumanScript()->SetFacing((_vThrowAt - pSoldier->GetFeetPos()).GetNormalizeXZ());
        _State = STATE_FACING;
        return true;
    case STATE_FACING: {
        if (!_EventAnimSet->_pCinData->_bDone || pHuman->_pAnim->_Mode != CHuman::MODE_IDLE)
            return true;
        // Of the four throws the original only ever plays the last
        pHuman->QueueCustomAnim(CRC(s_ThrowAnims[3]), _EventAnimSet->GetCustomAnimSet(pHuman), IDLE_STD, IDLE_STD,
                false, false, nullptr);
        _fReleaseTimer = 1.0f;
        ZeroVector3 vRel = _vThrowAt - pSoldier->GetFeetPos();
        const float fDistance = vRel.GetLength();
        if (fDistance > 8.0f)
            vRel.y = (fDistance - 8.0f) * 0.16666667f + vRel.y;
        const float fSpeed = fDistance * 0.2f + 8.0f;
        vRel.Normalize();
        _pProjectile = CProjectileManager::Get().GrabRock(_pCore, pHuman->_pCtRightHand, vRel * fSpeed);
        _State = STATE_THROWING;
        return true;
    }
    case STATE_THROWING:
        if (_fReleaseTimer > 0.0f) {
            _fReleaseTimer -= dt;
            if (_fReleaseTimer <= 0.0f) {
                CProjectileManager::Get().ReleaseRock(_pProjectile);
                _pProjectile->Release();
                _pProjectile = nullptr;
            }
        }
        if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE)
            End(AER_COMPLETED);
        return true;
    default:
        return true;
    }
}

bool CAICivilianThrowAction::End(TActionEndReason reason) {
    if (_pProjectile)
        _pProjectile->Release();
    _pProjectile = nullptr;
    CAIAction::End(reason);
    return true;
}

void CAICivilianThrowActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pTarget);
}

void CAICivilianThrowAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _vThrowAt, _EventAnimSet, _fReleaseTimer);
    if (pass == LSP_SAVE) {
        CLoadSave::SavePtr(pStream, _pProjectile);
    } else if (pass == LSP_LOAD) {
        _pProjectile = static_cast<CProjectile *>(CLoadSave::LoadPtr(pStream));
        if (_pProjectile)
            _pProjectile->AddRef();
    }
}

TAIActionQueueType CAICivilianThrowAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAICivilianThrowActionSetup::CAICivilianThrowActionSetup(CAISoldier *pSoldier, CAISoldier *pTarget)
    : CAIActionSetup(pSoldier) {
    _pTarget = pTarget->_pCore;  // inlined
}

CAICivilianThrowActionSetup::CAICivilianThrowActionSetup() {}

CRC CAICivilianThrowAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAICivilianThrowAction::GetDebugName() const {
    return "CAICivilianThrowAction";
}

CAIAction *CAICivilianThrowAction::CreateNewInstance() {
    return new CAICivilianThrowAction;
}

}  // namespace fswth
