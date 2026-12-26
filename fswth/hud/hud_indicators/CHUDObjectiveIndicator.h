#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CHUDObjectiveIndicator {
public:
    static CHUDObjectiveIndicator &Get();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Render(ZeroCamera *pCam);
    CHUDObjectiveIndicator();
    ~CHUDObjectiveIndicator();
    void Initialise();
};

}  // namespace fswth
