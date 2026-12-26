#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CVehicleForecast {
public:
    CVehicleForecast(CVehicle *pVehicle);
    ~CVehicleForecast();
    void Init();
    void Update(float fDeltaTime);
    bool CalcAreaToClearSoldiersFrom(ZeroMatrix &areaMatrix, ZeroVector3 &areaExtents, ZeroVector3 &suggestedDir);
    bool CalcAreaToClearSoldiersFromFromPoints(ZeroMatrix &areaMatrix, ZeroVector3 &areaExtents,
            ZeroVector3 &suggestedDir, const ZeroVector3 &p1, const ZeroVector3 &p2);
    void UpdateVehicleAvoidance(float);
    int GetAvoidancePointsFromStream(ZeroVector3 *paPoints, int maxPoints);

    CVehicle *_pVehicle;
    float _fTimeSinceAvoidanceUpdate;
    ZeroVector3 _vSize;
    static bool _sbDebugDisplayClearBoxes;
};

}  // namespace fswth
