#include "fswth/physics/CHavokDelayedJob.h"

#include "fswth/physics/CHavokBody.h"

namespace fswth {

CHavokDelayedJob::CHavokDelayedJob(int nFrames) : _nFrames(nFrames) {}

CHavokDelayedJob::~CHavokDelayedJob() {}

CHavokDelayedImpulse::CHavokDelayedImpulse(CHavokBody *pBody, const ZeroVector3 &kWorldPos,
        const ZeroVector3 &kWorldForce, int nFrames)
    : CHavokDelayedJob(nFrames), _pBody(pBody), _kWorldPosition(kWorldPos), _kWorldForce(kWorldForce) {
    if (_pBody)
        _pBody->addReference();
}

CHavokDelayedImpulse::~CHavokDelayedImpulse() {
    if (_pBody)
        _pBody->removeReference();
    _pBody = nullptr;
}

bool CHavokDelayedImpulse::Update(float fDelta) {
    if (!_pBody)
        return false;
    if (--_nFrames > 0)
        return true;
    _pBody->activate();
    _pBody->applyLinearImpulse(hkVector4(_kWorldForce));  // at the centre of mass: the original ignores the position
    return false;
}

CHavokDelayedActivation::CHavokDelayedActivation(CHavokBody *pBody, int nFrames)
    : CHavokDelayedJob(nFrames), _pBody(pBody) {
    if (_pBody)
        _pBody->addReference();
}

CHavokDelayedActivation::~CHavokDelayedActivation() {
    if (_pBody)
        _pBody->removeReference();
    _pBody = nullptr;
}

bool CHavokDelayedActivation::Update(float fDelta) {
    if (!_pBody)
        return false;
    if (--_nFrames > 0)
        return true;
    _pBody->activate();
    return false;
}

}  // namespace fswth
