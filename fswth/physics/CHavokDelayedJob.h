#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CHavokDelayedJob {
public:
    CHavokDelayedJob(const CHavokDelayedJob &) = default;
    CHavokDelayedJob(int nFrames);
    virtual ~CHavokDelayedJob();
    virtual bool Update(float) = 0;
    CHavokDelayedJob &operator=(const CHavokDelayedJob &) = default;

    int _nFrames;
};

class CHavokDelayedImpulse : public CHavokDelayedJob {
public:
    CHavokDelayedImpulse(const CHavokDelayedImpulse &) = default;
    CHavokDelayedImpulse(CHavokBody *pBody, const ZeroVector3 &kWorldPos, const ZeroVector3 &kWorldForce,
            int nFrames);
    virtual ~CHavokDelayedImpulse();
    virtual bool Update(float fDelta) override;
    CHavokDelayedImpulse &operator=(const CHavokDelayedImpulse &) = default;

    CHavokBody *_pBody;
    ZeroVector3 _kWorldPosition;
    ZeroVector3 _kWorldForce;
};

class CHavokDelayedActivation : public CHavokDelayedJob {
public:
    CHavokDelayedActivation(const CHavokDelayedActivation &) = default;
    CHavokDelayedActivation(CHavokBody *pBody, int nFrames);
    virtual ~CHavokDelayedActivation();
    virtual bool Update(float fDelta) override;
    CHavokDelayedActivation &operator=(const CHavokDelayedActivation &) = default;

    CHavokBody *_pBody;
};

}  // namespace fswth
