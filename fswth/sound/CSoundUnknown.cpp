#include "fswth/sound/CSoundUnknown.h"

namespace fswth {

CSoundUnknown::CSoundUnknown() : _lRefCount(1) {}

int CSoundUnknown::AddRef() {
    return ++_lRefCount;
}

int CSoundUnknown::GetRefCount() const {
    return _lRefCount;
}

int CSoundUnknown::Release() {
    const int lRefCount = --_lRefCount;
    if (lRefCount < 1) {
        delete this;
        return 0;
    }
    return lRefCount;
}

CSoundUnknown::~CSoundUnknown() = default;

}  // namespace fswth
