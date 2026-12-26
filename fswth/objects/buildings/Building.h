#pragma once
#include "fswth/fwd.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

struct WLDWorld {
    CRC behavior_version;
    CRC mesh;
    CRC singlePlayerFaction;
    CRC introMovie;
    CRC outroMovie;
    int padding[3];
    ZeroMatrix worldCamera;
};

class CBuilding : public CGameObject {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CBuilding(CBuilding &) = default;
    CBuilding();
    virtual ~CBuilding();
    void InitInstance(const WLDWorld *pDesc);
    CBuilding &operator=(const CBuilding &) = default;

    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
