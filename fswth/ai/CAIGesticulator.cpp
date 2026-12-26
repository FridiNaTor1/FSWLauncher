#include "fswth/ai/CAIGesticulator.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

CAIGesticulation::CAIGesticulation(TTriggerAnim anim, CAITeamHandle kHoldTeam)
        : _Animation(anim), _HoldTeam(kHoldTeam) {}

void CAIGesticulator::Setup(CAISoldier *pParent) {
    _pParent = pParent;
    _State = STATE_IDLE;
}

void CAIGesticulator::Flush() {
    _GestList.RemoveAll();
    _State = STATE_IDLE;
}

void CAIGesticulator::AddAnimation(TTriggerAnim anim, CAITeamHandle kHoldTeam) {
    _GestList.Append(CAIGesticulation(anim, kHoldTeam));
    Update(0.0f);
}

void CAIGesticulator::PointToPoint(ZeroVector3 &point, CAITeamHandle kHoldTeam) {
    const ZeroVector3 kPos = _pParent->GetWorldPos();
    ZeroVector3 toPoint(point.x - kPos.x, point.y - kPos.y, point.z - kPos.z);
    if (Zero_sqrt(toPoint.y * toPoint.y + toPoint.x * toPoint.x + toPoint.z * toPoint.z) <
            CAITuning::Get().MOVEFORMATION_MINDISTFORHANDSIGNAL)
        return;
    switch (_pParent->_pSoldier->_IdleReq) {
    case IDLE_KNL_SIGHT_SHIFT_L:
    case IDLE_KNL_SIGHT_SHIFT_R:
    case IDLE_STD_SIGHT_SHIFT_L:
    case IDLE_STD_SIGHT_SHIFT_R:
    case IDLE_STD_SIGHT_OC_L:
    case IDLE_STD_SIGHT_OC_R:
        return;
    default:
        break;
    }
    // Not for one or two men, and not with an enemy in sight
    if (!_pParent->GetTeam() || _pParent->GetTeam()->_Soldiers.GetCount() <= 2 ||
            _pParent->_ThreatTracker.ChooseThreat())
        return;
    toPoint.y = 0.0f;
    toPoint = Normalize(toPoint);
    ZeroVector3 currFacing;
    _pParent->GetCurrFacing(&currFacing);
    const float angle = CCWVectorAngleDiff(currFacing, toPoint);
    if (angle > 5.4977875f || angle < 0.7853982f)
        AddAnimation(TRIGGER_POINT_N, kHoldTeam);
    else if (angle > 0.7853982f && angle < 2.3561945f)
        AddAnimation(TRIGGER_POINT_W, kHoldTeam);
    else if (angle > 2.3561945f && angle < 3.926991f)
        AddAnimation(TRIGGER_POINT_S, kHoldTeam);
    else
        AddAnimation(TRIGGER_POINT_E, kHoldTeam);
}

void CAIGesticulator::Update(float) {
    CHuman *const pHuman = _pParent->_pSoldier;
    switch (_State) {
    case STATE_IDLE:
        if (_GestList.first)
            _State = STATE_PREVIOUSPLAYING;
        break;
    case STATE_PREVIOUSPLAYING: {
        if (pHuman->IsPlayingTrigger())
            break;
        float d = 0.0f;
        auto it = _GestList.GetHead();
        if (pHuman->TriggerAnimation((*it)._Animation, d)) {
            _State = STATE_WAITINGFORMYSTART;
        } else {
            _GestList.Remove(it);
            _State = STATE_IDLE;
        }
        break;
    }
    case STATE_WAITINGFORMYSTART:
        if (pHuman->IsPlayingTrigger())
            _State = STATE_MINEPLAYING;
        break;
    case STATE_MINEPLAYING:
        if (pHuman->IsPlayingTrigger() || (!pHuman->IsMoving() && !_pParent->IsIdle(pHuman->_IdleReq)))
            break;
        _State = STATE_IDLE;
        if (auto it = _GestList.GetHead())
            _GestList.Remove(it);
        break;
    default:
        break;
    }
}

bool CAIGesticulator::Busy(bool bCheckQueue) {
    if (_pParent->IsDead() || _pParent->IsKOd())
        return false;
    return (bCheckQueue && _pParent->_Orator.HandsignalInQueue()) || _State != STATE_IDLE;
}

void CAIGesticulation::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        _HoldTeam.Save(pStream);
        break;
    case LSP_LINK_LOAD:
        _HoldTeam.Load(pStream);
        break;
    case LSP_SAVE:
        pStream->WriteBits(static_cast<uint32_t>(_Animation), 32);
        break;
    case LSP_LOAD:
        _Animation = static_cast<TTriggerAnim>(pStream->ReadBits(32));
        break;
    default:
        break;
    }
}

void CAIGesticulator::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pParent);
        break;
    case LSP_LINK_LOAD:
        _pParent = static_cast<CAISoldier *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBits(static_cast<uint32_t>(_State), 32);
        break;
    case LSP_LOAD:
        _State = static_cast<TState>(pStream->ReadBits(32));
        break;
    default:
        break;
    }
    LoadSave_List(_GestList, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
}

uint32_t CAIGesticulation::HashState() {
    CAITeam *const pTeam = _HoldTeam.GetAITeam();
    return static_cast<uint32_t>(_Animation) ^ (pTeam ? pTeam->_Label.crc : 0);
}

uint32_t CAIGesticulator::HashState() {
    uint32_t hash = _pParent->_Label.crc;
    for (auto *pNode = _GestList.first; pNode; pNode = pNode->next)
        hash ^= pNode->info.HashState();
    return hash;
}

CAIGesticulation::CAIGesticulation() : _Animation(TTriggerAnim()) {}

}  // namespace fswth
