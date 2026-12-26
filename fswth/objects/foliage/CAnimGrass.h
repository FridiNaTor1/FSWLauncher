#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/objects/props/CAnimProp.h"

namespace fswth {

struct WLDAnimProp {
    ZeroMatrix matrix;
    CRC factory;
    CRC name;
    CRC mesh;
    float lodDistance;
    int color;
    int cell;
    CRC anim;
    bool hasActor;
    unsigned char gfxFlags;
};

class CAnimGrass : public CAnimProp {
public:
    CAnimGrass(CAnimGrass &) = default;
    CAnimGrass();
    virtual void InitInstance(const WLDAnimProp *pDesc) override;
    virtual bool Update(float fDelta) override;
    void ModifyMaterials(ZeroObject *pObject, bool bRecursive);
    CAnimGrass &operator=(const CAnimGrass &) = default;

    static XBShader *s_pShader;
};

}  // namespace fswth
