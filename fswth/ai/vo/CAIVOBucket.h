#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum TVOMicroEventType : int {
    VOMICROEVENT_INVALID, VOMICROEVENT_NONE = -907046631, VOMICROEVENT_BULLETDETECTED = -1718988445,
    VOMICROEVENT_ORDERGIVEN = -135221665, VOMICROEVENT_STILLWOUNDED = -1577809725,
    VOMICROEVENT_STILLINCAPACITATED = -1295740456, VIMICROEVENT_WOUNDMODERATE = 610145875,
    VIMICROEVENT_WOUNDSERIOUS = -1175054970, VIMICROEVENT_WOUNDSEVERE = 1478174294,
    VOMICROEVENT_INCOMINGFIRE = -642779020, VOMICROEVENT_INCOMINGHEAVYFIRE = -211468986,
    VOMICROEVENT_USMISS = 803392308, VOMICROEVENT_CARRYING = -1290760914, VOMICROEVENT_PROJECTILE = -22799572,
};

struct VOMicroEvent {
    TVOMicroEventType _Type;
    float _Weight;
};

class CAIVOBucket {
public:
    enum TFlags : int {
        FLAG_NONE, FLAG_FLUSH, FLAG_THROUGHRADIO = 16,
    };

    CAIVOBucket(const CAIVOBucket &original);
    CAIVOBucket(char *name = {}, float size = {}, float decay = {}, float delay = {}, float priority = {},
            float probability = {}, CAIVOBucket::TFlags flags = {});
    ~CAIVOBucket();
    void SetLevel(float);
    float GetLevel() const;
    float GetSize() const;
    ZeroList<VOMicroEvent> &GetMicroEventList();
    void Update(float dt);
    void AddEvent(TVOMicroEventType event, float weight);
    void AddSubscriber(CAIVOSubscriber &);
    ZeroID GetID();
    bool Heeds(TVOMicroEventType eventType);
    void ProcessMicroEvent(TVOMicroEventType eventType);
    void ProcessMicroEvent(TVOMicroEventType eventType, ZeroVector3 &point);
    void ProcessMicroEvent(TVOMicroEventType eventType, CCore *pSoldier);
    void ProcessMicroEvent(TVOMicroEventType eventType, CAITeam *pTeam);
    void ProcessMacroEvent(MVOMacroEvent &Msg);
    void Activate();
    CAIVOBucket &operator=(const CAIVOBucket &) = default;

    ZeroID _zID;
    CRC _Name;
    float _Level;
    float _Size;
    float _Decay;
    float _Delay;
    float _DelayTime;
    float _Priority;
    float _Probability;
    ZeroList<VOMicroEvent> _MicroEvents;
    CAIVOBucket::TFlags _Flags;
    ZeroList<CAIVOSubscriber> _Subscribers;
    MVOMacroEvent _EventBuffer;
};

}  // namespace fswth
