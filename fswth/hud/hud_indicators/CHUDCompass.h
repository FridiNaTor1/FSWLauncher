#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CHUDCompass {
public:
    enum : int {
        MAX_OBJECTIVES = 10,
    };
    enum TTypes : int {
        eOBJECTIVE, eALPHA, eBRAVO, eCount,
    };
    enum : int {
        eLeft, eRight, eNoLists, eFirst = 0, eSecond, eThird, eFourth, eNoItems, eFirstPoint = 0, eSecondPoint,
        eThirdPoint, eCharPt, eTotalPoints,
    };
    struct CObjective {
        CObjective(const CHUDCompass::CObjective &) = default;
        CObjective();
        ~CObjective();
        CObjective &operator=(const CObjective &) = default;

        CRC _id;
        ZeroObject *_pZObject;
        ZeroVector3 *_pPos;
    };

    static CHUDCompass &Get();
    void Render(ZeroCamera *pCam);
    void Cleanup();
    CHUDCompass(const CHUDCompass &) = default;
    CHUDCompass();
    ~CHUDCompass();
    void DrawCompass(ZeroCamera *pCam, CUIFont *pFont);
    void RenderLine(ZeroCamera *pCam, ZeroVector3 &p0, ZeroVector3 &p1, ZeroColor &color);
    void RenderText(ZeroCamera *pCam, ZeroVector3 &p, int i, ZeroColor &col, CUIFont *pFont);
    bool AddObjective(CRC, ZeroObject *);
    bool AddObjective(CRC, ZeroVector3 *);
    bool RemoveObjective(CRC);
    bool RemoveAllObjectives();
    int FindObjective(CRC);
    CHUDCompass &operator=(const CHUDCompass &) = default;

    ZeroMatrix _matrix;
    float _radius;
    float _height;
    float _up;
    float _away;
    ZeroVector3 _center;
    ZeroColor _compassColor;
    int _numsegments;
    float _dAngle;
    float _compassAngle;
    float _invCompassAngle;
    float _sradtodeg;
    float _currCameraDirection;
    ZeroColor BLACK;
    int _objectiveCount;
    CHUDCompass::CObjective _objectives[10];
    static const char *_dirs[8];
    static const char *_otherchars[3];
};

extern ZeroMaterial *s_pMaterial;

}  // namespace fswth
