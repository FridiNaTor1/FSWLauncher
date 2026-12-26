#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/flags/CFlag.h"

namespace fswth {

struct WLDCloth {
    ZeroMatrix matrix;
    CRC name;
    CRC texture;
    CRC instanceOf;
    int type : 8;
    int collidable : 1;
};

class CFlagManager {
public:
    struct TFlagTuning {
        float MEANK;
        float SURFACEK;
        float DAMP;
        float MASS;
        int MESHX;
        int MESHY;
        float MESHDENSITY;
        float GRAVITYMULT;
        float GRAVITY;
    };

    ~CFlagManager();
    CFlagManager(const CFlagManager &) = default;
    CFlagManager();
    bool Setup();
    void Cleanup();
    CFlag *CreateFlag(WLDCloth *pClothDescriptor);
    CFlag *CreateFlag(const CRC &kName, CFlag::TType type, ZeroVector3 &pos, ZeroVector3, bool, CRC, CFlag *);
    void Update(float dt);
    void Step();
    float GetBlend() const;  // 0: the step before, 1: the last one
    void Render();
    static CFlagManager &Get();
    ZeroVector3 &GetCurWind();
    void SetAmbientWindDir(float);
    CFlag *FindFlagByName(const CRC &kName);
    CFlagManager &operator=(const CFlagManager &) = default;

    ZeroList<CFlag *> _Flags;
    ZeroVector3 _CurWind;
    ZeroVector3 _CurWindPerturb;
    float _WindPerturbAngle;
    float _WindPerturbAngleV;
    float _WindPerturb_H;
    float _WindPerturb_V;
    float _WindPerturbV_H;
    float _WindPerturbV_V;
    unsigned int _bFirstFrame : 1;
    float _AmbientWindAngle;
    float FLAGMESH_WIND;
    float FLAGMESH_WINDPERTURB_DHV;
    float FLAGMESH_WINDPERTURB_DHMAX;
    float FLAGMESH_WINDPERTURB_DVV;
    float FLAGMESH_WINDPERTURB_DVMAX;
    float FLAGMESH_PARTICLEWINDSCALE;
    CFlagManager::TFlagTuning _Tuning[6];
    float _fStepTime;  // not in the original: the time since the last step
};

extern bool gFlags_Display;
extern bool gFlags_Active;
extern bool gFlags_DebugDisplay;

}  // namespace fswth
