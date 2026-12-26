#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"

namespace fswth {

class CameraDummy : public Camera {
public:
    CameraDummy(const CameraDummy &) = default;
    CameraDummy();
    virtual ~CameraDummy();
    virtual void Update(float dt) override;
    virtual void Clear() override;
    CameraDummy &operator=(const CameraDummy &) = default;
};

}  // namespace fswth
