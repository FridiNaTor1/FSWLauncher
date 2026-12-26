#include "fswth/ai/vo/CAIVOBucket.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

CAIVOBucket::CAIVOBucket(char *name, float size, float decay, float delay, float priority, float probability,
        CAIVOBucket::TFlags flags)
    : _zID(ZeroID::Create()), _Name(name), _Level(0.0f), _Size(size), _Decay(decay), _Delay(delay), _DelayTime(0.0f),
      _Priority(priority), _Probability(probability), _Flags(flags) {
    _EventBuffer._Type = static_cast<TVOMacroEventType>(_Name.crc);
    _EventBuffer._Priority = priority;
    _EventBuffer._Probability = probability;
}

// The manager's list holds copies; they have no ID of their own.
CAIVOBucket::CAIVOBucket(const CAIVOBucket &original)
    : _zID(0), _Name(original._Name), _Level(0.0f), _Size(original._Size), _Decay(original._Decay),
      _Delay(original._Delay), _DelayTime(0.0f), _Priority(original._Priority), _Probability(original._Probability),
      _Flags(original._Flags), _EventBuffer(original._EventBuffer) {
    for (auto *pNode = original._MicroEvents.GetFirst(); pNode; pNode = pNode->next)
        AddEvent(pNode->info._Type, pNode->info._Weight);
    for (auto *pNode = original._Subscribers.GetFirst(); pNode; pNode = pNode->next)
        _Subscribers.Append(pNode->info);
}

CAIVOBucket::~CAIVOBucket() {}

void CAIVOBucket::Update(float dt) {
    if (_Level > 0.0f || _Decay < 0.0f) {
        _Level -= _Decay * dt;
        if (_Level < 0.0f)
            _Level = 0.0f;
    }
    if (_DelayTime > 0.0f) {
        _DelayTime -= dt;
        if (_DelayTime < 0.0f)
            _DelayTime = 0.0f;
    }
    if (_Size <= _Level)
        Activate();
    for (auto it = _Subscribers.GetHead(); it; it++)
        (*it).Update(dt);
}

void CAIVOBucket::Activate() {
    if (_Subscribers.GetCount() == 0) {
        _Level = _Size;
        return;
    }
    _Level = 0.0f;
    SendMsg(_EventBuffer, CAIVOManager::Get().GetID(), GetID());
}

// One that fills up by itself speaks of whoever the last event was about, also if it doesn't count that one
bool CAIVOBucket::Heeds(TVOMicroEventType eventType) {
    if (!(_Decay >= 0.0f) || !(_Size > 0.0f))
        return true;
    for (auto it = _MicroEvents.GetHead(); it; it++)
        if ((*it)._Type == eventType)
            return true;
    return false;
}

void CAIVOBucket::ProcessMicroEvent(TVOMicroEventType eventType, ZeroVector3 &point) {
    _EventBuffer._Point = point;
    ProcessMicroEvent(eventType);
}

void CAIVOBucket::ProcessMicroEvent(TVOMicroEventType eventType, CCore *pSoldier) {
    CAISoldier *const pAISoldier = pSoldier ? pSoldier->GetAISoldier() : nullptr;
    if (!pAISoldier)
        return;
    if (_Name == CRC("InteractiveMusic_Intensity") && !pAISoldier->GetTeam())
        return;
    _EventBuffer._pSoldier = pSoldier;
    _EventBuffer._pOther = nullptr;
    _EventBuffer._TeamHandle = pAISoldier->GetTeamHandle();
    ProcessMicroEvent(eventType);
}

void CAIVOBucket::ProcessMicroEvent(TVOMicroEventType eventType, CAITeam *pTeam) {
    _EventBuffer._pSoldier = nullptr;
    _EventBuffer._pOther = nullptr;
    _EventBuffer._TeamHandle = CAIManager::Get()._teamHandleManager.FindAITeamHandle(pTeam);
    ProcessMicroEvent(eventType);
}

void CAIVOBucket::ProcessMicroEvent(TVOMicroEventType eventType) {
    if (_DelayTime > 0.0f)
        return;
    for (auto it = _MicroEvents.GetHead(); it; it++) {
        if ((*it)._Type != eventType)
            continue;
        _Level += (*it)._Weight;
        if (_Size <= _Level)
            Activate();
    }
}

void CAIVOBucket::ProcessMacroEvent(MVOMacroEvent &Msg) {
    if (_DelayTime != 0.0f)
        return;
    Msg._Priority = _Priority;
    Msg._Probability = _Probability;
    Msg._bThroughRadio = (_Flags & FLAG_THROUGHRADIO) != 0;
    Msg._bFlush = (_Flags & FLAG_FLUSH) != 0;
    for (auto it = _Subscribers.GetHead(); it; it++)
        (*it).Activate(Msg, true);
    _DelayTime = _Delay;
}

void CAIVOBucket::AddEvent(TVOMicroEventType event, float weight) {
    _MicroEvents.Prepend({event, weight});
}

void CAIVOBucket::SetLevel(float value) {
    _Level = value;  // inlined
}

float CAIVOBucket::GetLevel() const {
    return _Level;  // inlined
}

float CAIVOBucket::GetSize() const {
    return _Size;  // inlined
}

ZeroList<VOMicroEvent> &CAIVOBucket::GetMicroEventList() {
    return _MicroEvents;  // inlined
}

void CAIVOBucket::AddSubscriber(CAIVOSubscriber &subscriber) {
    _Subscribers.Append(subscriber);  // inlined
}

ZeroID CAIVOBucket::GetID() {
    return _zID;
}

}  // namespace fswth
