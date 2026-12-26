#include "fswth/ai/vo/CAIVOManager.h"

#include <cstdlib>
#include <utility>

#include "engine/once.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroUtils.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/tokens.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

bool g_AISubtitles;
bool g_bVODisplay;

CAIVOManager::CAIVOManager() : _pRadioSource(nullptr), _zID(ZeroID::Create()), _bEnabled(0) {
    ZeroMsgManagerImp::Get().RegisterGroup(&_MsgGroup, _MsgGroup.GetID());
    _MVOMacroEvent.Init(*this);
}

CAIVOManager::~CAIVOManager() {
    Cleanup();
    ZeroMsgManagerImp::Get().UnregisterGroup(_MsgGroup.GetID());
}

// The next line that has something in it; false at the end of the file
static bool SkipToLine(ZeroFile &file, char *pLine, int size) {
    do {
        if (file.Eof() || !file.Gets(pLine, size))
            return false;
    } while (!pLine[0]);
    return true;
}

static CAISoldier *FindSoldier(const char *pName) {
    CSoldier *const pSoldier = CAIManager::Get().GetSoldierByCRC(CRC(pName));
    return pSoldier ? pSoldier->_pAISoldier : nullptr;
}

// The level's VOAI.csv has three tables, each with a line of headings and an empty line behind it: the buckets with
// the small events that fill them, who says what when a bucket is full, and how long two soldiers of a team know each
// other before they use each other's names.
bool CAIVOManager::Setup() {
    _bEnabled = 1;
    ZeroFile file;
    file.OpenFile("VOAI.csv", "rt");
    char line[0x400];
    if (!file || !file.Gets(line, sizeof line))
        return false;
    while (!file.Eof() && file.Gets(line, sizeof line) && line[0]) {
        Tokens tokens(line);
        const char *const pName = tokens.Next(",");
        if (!pName)
            return false;
        float value[5];
        for (float &v : value) {
            const char *const pValue = tokens.Next(",");
            if (!pValue)
                return false;
            v = static_cast<float>(std::atof(pValue));
        }
        const char *const pFlags = tokens.Next(",");
        if (!pFlags)
            return false;
        CAIVOBucket bucket(const_cast<char *>(pName), value[0], value[1], value[2], value[3], value[4],
                static_cast<CAIVOBucket::TFlags>(std::atoi(pFlags)));
        for (const char *pEvent = tokens.Next(",:"); pEvent; pEvent = tokens.Next(":")) {
            const char *const pWeight = tokens.Next(";");
            bucket.AddEvent(static_cast<TVOMicroEventType>(CRC(pEvent).crc),
                    pWeight ? static_cast<float>(std::atof(pWeight)) : 0.0f);
        }
        _Buckets.Append(bucket);
    }

    SkipToLine(file, line, sizeof line);
    while (!file.Eof() && file.Gets(line, sizeof line) && line[0]) {
        Tokens tokens(line);
        const char *const pWho = tokens.Next(",");
        if (!pWho)
            return false;
        ZeroList<CCore *> soldiers;
        CAIVOSubscriber::TWildcard wildcard = CAIVOSubscriber::WILDCARD_NONE;
        if (*pWho == '*') {
            wildcard = CAIVOSubscriber::WildcardFromString(pWho + 1);
        } else {
            CAISoldier *const pSoldier = FindSoldier(pWho);
            if (!pSoldier || !pSoldier->_pCore)
                continue;
            soldiers.Prepend(pSoldier->_pCore);
        }
        const char *const pBucketName = tokens.Next(",");
        if (!pBucketName)
            return false;
        CAIVOBucket *const pBucket = FindBucketByCRC(CRC(pBucketName));
        if (!pBucket)
            continue;
        const char *const pHandSignal = tokens.Next(",");
        const TVOHandSignal handSignal = pHandSignal ? static_cast<TVOHandSignal>(CRC(pHandSignal).crc)
                                                     : VOHANDSIGNAL_NONE;
        char *const pCue = tokens.Next(",");
        if (!pCue)
            return false;
        // The name of the one spoken to comes from the voice of the speaker.
        if (const char *const pSoldierName = stristr(pCue, "*name"))
            pCue[pSoldierName - pCue] = '\0';
        const char *const pPriority = tokens.Next(","), *const pProbability = pPriority ? tokens.Next(",") : nullptr;
        const char *const pFlags = pProbability ? tokens.Next(",") : nullptr;
        const char *const pPreDelay = pFlags ? tokens.Next(",") : nullptr;
        if (!pPreDelay)
            return false;
        const char *const pChainEvent = tokens.Next(",");
        CAIVOSubscriber subscriber(&soldiers, wildcard, static_cast<float>(std::atof(pPriority)),
                static_cast<float>(std::atof(pProbability)), handSignal, pCue,
                static_cast<CAIVOSubscriber::TFlags>(std::atoi(pFlags)),
                pChainEvent ? static_cast<TVOMacroEventType>(CRC(pChainEvent).crc) : VOMACROEVENT_NONE,
                static_cast<float>(std::atof(pPreDelay)));
        pBucket->AddSubscriber(subscriber);
    }

    SkipToLine(file, line, sizeof line);
    while (!file.Eof() && file.Gets(line, sizeof line) && line[0]) {
        Tokens tokens(line);
        const char *const pFromName = tokens.Next(",");
        if (!pFromName)
            return false;
        CAISoldier *const pFrom = FindSoldier(pFromName);
        if (!pFrom)
            continue;
        for (const char *pName = tokens.Next(",:"); pName; pName = tokens.Next(":,")) {
            CAISoldier *const pTo = FindSoldier(pName);
            if (!pTo)
                break;
            const char *const pTime = tokens.Next(";,");
            CAIVORelationship relationship(pFrom, pTo, pTime ? static_cast<float>(std::atof(pTime)) : 0.0f);
            AddRelationship(relationship);
        }
    }
    return true;
}

void CAIVOManager::Cleanup() {
    if (_pRadioSource) {
        _pRadioSource->Release();
        _pRadioSource = nullptr;
    }
    _kRadioCalls.DeleteAll();
    _Relationships.RemoveAll();
    _Buckets.RemoveAll();
    _BucketsFor.clear();
}

const std::vector<CAIVOBucket *> &CAIVOManager::GetBucketsFor(TVOMicroEventType eventType) {
    if (std::exchange(_nBucketsThen, _Buckets.GetCount()) != _Buckets.GetCount())
        _BucketsFor.clear();
    const auto [it, bNew] = _BucketsFor.try_emplace(eventType);
    if (bNew)
        for (auto bucket = _Buckets.GetHead(); bucket; bucket++)
            if ((*bucket).Heeds(eventType))
                it->second.push_back(&*bucket);
    return it->second;
}

void CAIVOManager::Update(float dt) {
    for (auto it = _kRadioCalls.GetHead(); it;) {
        auto *const pNode = (it++).GetNode();
        CAIVORadioCall *const pCall = pNode->info;
        if (!pCall->Update(dt)) {
            _kRadioCalls.Remove(pNode);
            delete pCall;
        }
    }
    if (_bEnabled)
        for (auto it = _Buckets.GetHead(); it; it++)
            (*it).Update(dt);
}

CAIVOBucket *CAIVOManager::FindBucketByCRC(CRC name) {
    for (auto it = _Buckets.GetHead(); it; it++)
        if ((*it)._Name == name)
            return &*it;
    return nullptr;
}

CAIVOBucket *CAIVOManager::FindBucketByName(char *pName) {
    return FindBucketByCRC(CRC(pName));
}

CAIVORelationship *CAIVOManager::FindRelationship(CAISoldier *pFrom, CAISoldier *pTo) {
    if (pFrom && pTo)
        for (auto it = _Relationships.GetHead(); it; it++)
            if ((*it)._pSoldierSource == pFrom && (*it)._pSoldierDest == pTo)
                return &*it;
    return nullptr;
}

void CAIVOManager::NullBucketPointers(CAIActor *pActor) {
    for (auto it = _Buckets.GetHead(); it; it++) {
        MVOMacroEvent &event = (*it)._EventBuffer;
        if (event._TeamHandle.GetAITeam() == pActor)
            event._TeamHandle.Clear();
        for (CCore **ppCore : {&event._pSoldier, &event._pOther})
            if (*ppCore && (*ppCore)->_pActor == pActor)
                *ppCore = nullptr;
    }
}

CAIVOManager &CAIVOManager::Get() {
    return fsw::Once([]() -> auto & {
        static CAIVOManager manager;
        return manager;
    });
}

ZeroMsgHandlerResult CAIVOManager::HandleMsg(MVOMacroEvent &Msg, const ZeroMsgInfo &Info) {
    if (_bEnabled) {
        if (CAIVOBucket *const pBucket = FindBucketByCRC(CRC(Msg._Type)))
            pBucket->ProcessMacroEvent(Msg);
        DispatchMsg(Msg, _MsgGroup.GetID(), GetID());
    }
    return CAPTURED_MSGRES;
}

CSoundSource *CAIVOManager::GetRadioSource() {
    if (!_pRadioSource) {
        _pRadioSource = CSoundEngine::Get().Get2DSource(SOUNDSOURCEPRIORITY_MEDIUM);
        _pRadioSource->SetMixBin(0);
    }
    return _pRadioSource;
}

float CAIVOManager::GetRadioLength() const {
    return 0.5f;
}

float CAIVOManager::GetRadioOffset() const {
    return 0.5f;
}

void CAIVOManager::PlayRadioSound(CSoundSource *pSource, CSoundController *pController) {
    _kRadioCalls.Prepend(new CAIVORadioCall(pSource, pController, pSource == _pRadioSource));
}

CAIVORadioCall::CAIVORadioCall(CSoundSource *pSource, CSoundController *pController,
        bool bEffects)
    : _eState(STATE_INIT), _bEffects(bEffects), _fTime(0.0f), _pSource(pSource), _pVoiceController(pController),
      _pStaticController(nullptr) {
    pController->AddRef();
    pSource->AddRef();
    if (_bEffects)
        _pStaticController = pSource->PlayControlled(CRC("Effects::radio_static_lite"));
}

CAIVORadioCall::~CAIVORadioCall() {
    if (_pVoiceController)
        _pVoiceController->Release();
    if (_pStaticController)
        _pStaticController->Release();
    if (_pSource)
        _pSource->Release();
}

// Static, half a second later the voice, and a click when it is over; false: done
bool CAIVORadioCall::Update(float fDelta) {
    _fTime += fDelta;
    switch (_eState) {
    case STATE_INIT:
        if (_fTime < 0.5f)
            return true;
        _pVoiceController->Play();
        _eState = STATE_VOICE;
        _fTime -= 0.5f;
        [[fallthrough]];
    case STATE_VOICE:
        if (_pVoiceController && _pVoiceController->_pCue)
            return true;
        if (_pStaticController)
            _pStaticController->Stop(false);
        _eState = STATE_EXIT;
        _fTime = 0.0f;
        [[fallthrough]];
    case STATE_EXIT:
        if (_fTime < 0.0f)
            return true;
        if (_bEffects)
            _pSource->Play(CRC("Effects::radio_off"));
        return false;
    }
    return false;
}

void CAIVOManager::AddRelationship(CAIVORelationship &relationship) {
    _Relationships.Prepend(relationship);  // inlined
}

void CAIVOManager::SetEnabled(bool value) {
    _bEnabled = value;  // inlined
}

ZeroMsgGroup &CAIVOManager::GetMsgGroup() {
    return _MsgGroup;  // inlined
}

CAIVORelationship::CAIVORelationship(CAISoldier *pSource, CAISoldier *pDest, float time)
    : _pSoldierSource(pSource), _pSoldierDest(pDest), _Time(time) {}  // inlined

ZeroID CAIVOManager::GetID() {
    return _zID;
}

}  // namespace fswth
