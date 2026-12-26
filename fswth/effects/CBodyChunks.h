#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CBodyChunks {
public:
    CBodyChunks(const ZeroVector3 &kPos);
    ~CBodyChunks();
    bool Update(float dt);
    void CreateBodyChunks(const ZeroVector3 &kPos);
    void ReleaseBodyChunks();

    ZeroObject *_pBodyChunks;
    float _fTime;
};

}  // namespace fswth
