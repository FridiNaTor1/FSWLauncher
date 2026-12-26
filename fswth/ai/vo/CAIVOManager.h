#pragma once
#include <map>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/ai/vo/CAIVOBucket.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"

namespace fswth {

class CAIVORelationship {
public:
    CAIVORelationship(CAISoldier * = {}, CAISoldier * = {}, float = {});

    CAISoldier *_pSoldierSource;
    CAISoldier *_pSoldierDest;
    float _Time;
};

class CAIVOManager {
public:
    ~CAIVOManager();
    CAIVOManager();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    CAIVOBucket *FindBucketByName(char *pName);
    CAIVOBucket *FindBucketByCRC(CRC);
    CAIVORelationship *FindRelationship(CAISoldier *pFrom, CAISoldier *pTo);
    void AddRelationship(CAIVORelationship &);
    void SetEnabled(bool);
    void NullBucketPointers(CAIActor *pActor);
    static CAIVOManager &Get();
    ZeroID GetID();
    ZeroMsgGroup &GetMsgGroup();
    ZeroMsgHandlerResult HandleMsg(MVOMacroEvent &Msg, const ZeroMsgInfo &Info);
    CSoundSource *GetRadioSource();
    float GetRadioLength() const;
    float GetRadioOffset() const;
    void PlayRadioSound(CSoundSource *pSource, CSoundController *pController);
    // Something happened, of or at a point, a soldier or a team: every bucket that counts it fills up
    template <class T>
    void MicroEvent(TVOMicroEventType eventType, T subject) {
        if (!_bEnabled)
            return;
        for (CAIVOBucket *pBucket : GetBucketsFor(eventType))
            pBucket->ProcessMicroEvent(eventType, subject);
    }
    // Those it matters to, in the order of all. Of a hundred and more a few count the same event
    const std::vector<CAIVOBucket *> &GetBucketsFor(TVOMicroEventType eventType);

    ZeroMsgHandler<CAIVOManager,MVOMacroEvent> _MVOMacroEvent;
    CSoundSource *_pRadioSource;
    ZeroList<CAIVORadioCall *> _kRadioCalls;
    ZeroList<CAIVOBucket> _Buckets;
    std::map<TVOMicroEventType, std::vector<CAIVOBucket *>> _BucketsFor;  // of the events there have been
    int _nBucketsThen = 0;  // when these were looked for
    ZeroList<CAIVORelationship> _Relationships;
    ZeroID _zID;
    ZeroMsgGroup _MsgGroup;
    unsigned int _bEnabled : 1;
};

class CAIVORadioCall {
public:

    CAIVORadioCall(CSoundSource *pSource, CSoundController *pController, bool bEffects);
    ~CAIVORadioCall();
    bool Update(float fDelta);

    enum : int {
        STATE_INIT, STATE_VOICE, STATE_EXIT,
    } _eState;
    const bool _bEffects;
    float _fTime;
    CSoundSource *_pSource;
    CSoundController *_pVoiceController;
    CSoundController *_pStaticController;
};

extern bool g_AISubtitles;
extern bool g_bVODisplay;

}  // namespace fswth
