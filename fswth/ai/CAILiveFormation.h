#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAILiveFormation {
public:
    CAILiveFormation();
    ~CAILiveFormation() = default;
    void Setup();
    void Update(float dt);
    void Cleanup();
    void SetLastOrder(const ZeroVector3 &);
    ZeroVector3 GetLastOrder();
    ZeroVector3 GetOPFORProxy();
    bool Extract(CAITeamHandle, ZeroVector3, ZeroVector3 *, int &);
    void ComputeOwn(CAITeamHandle kTeamHandle);  // at the cursor of the current player
    void Compute(CAITeamHandle, ZeroVector3 *);

    CAIFormation *_pLiveFormation;
    ZeroVector3 _OPFORProxy;
    ZeroVector3 _LastOrder;
    CAIActionHandle _VirtualAction;
    union {
        struct {
            unsigned int _bHaveLiveFormation : 1;
        };
        unsigned int _Flags;
    };
};

}  // namespace fswth
