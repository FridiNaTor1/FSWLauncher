#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CEffect {
public:
    CEffect(const CEffect &) = default;
    CEffect();
    virtual ~CEffect();
    virtual bool Update(float) = 0;
    virtual void Render(ZeroCamera *pCam);
    CEffect &operator=(const CEffect &) = default;
};

}  // namespace fswth
