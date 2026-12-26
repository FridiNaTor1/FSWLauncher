#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/ui/UIIcon.h"

namespace fswth {

class CUICompass {
public:
    enum TTypes : int {
        eNone, eOBJECTIVE, eSECONDARYOBJECTIVE, eDOWNEDSOLDIER, eNEARESTCASEVAC, eCount,
    };
    enum : int {
        eLeft, eRight, eNoLists, eFirst = 0, eSecond, eThird, eFourth, eNoItems, eFirstPoint = 0, eSecondPoint,
        eThirdPoint, eCharPt, eTotalPoints,
    };
    struct CSideIcon {
        bool _btaken;
        CUICompass::TTypes _type;
    };

    static CUICompass &Get();
    void Setup();
    void Cleanup();
    bool ChooseObjective(ZeroCamera *pCam);
    void Render(ZeroCamera *pCam);
    void RenderMarks(ZeroCamera *pCam, float startAngle, float screenWidth, CUIFont *pFont);
    void RenderCurve(ZeroCamera *pCam, float screenWidth);
    void RenderObjective(ZeroCamera *pCam);
    void RenderDownedSoldier(ZeroCamera *pCam, const ZeroVector3 &dir);
    void RenderEnemy(ZeroCamera *pCam, const ZeroVector3 &dir);
    bool GetEnable();
    void SetEnable(bool);
    void SetUseAltText(bool);
    void SetAltDistanceText(wchar *);
    void SetAltObjectiveText(wchar *);
    CUICompass();
    ~CUICompass();
    bool MapOnCompass(ZeroCamera *pCam, ZeroVector3 &otherdir, ZeroPoint<float> &destnpt);
    void DrawIcon(ZeroCamera *pCam, ZeroPoint<float> &position, CUICompass::TTypes type, float alpha,
            ZeroColor *pColor, int dir);
    void AddtoSideLists(int side, CUICompass::TTypes type);
    void RenderSideLists(ZeroCamera *pCam);

    float _compassSize;
    float _compassAngle;
    float _compassY0;
    ZeroColor _compassColor;
    float _sradtodeg;
    int _numsegments;
    float _dAngle;
    float _invCompassA;
    float _vertOffset;
    float _maxyOffset;
    float _curveSteps;
    float _invCurveSteps;
    bool _bEnable;
    CRC _ObjectiveCRC;
    CUICompass::CSideIcon _SideListIcons[2][4];
    CUIIcon _icons[5];
    bool _bUseAltText;
    wchar _altDistStr[128];
    wchar _altObjStr[128];
    static const char *_dirs[8];
};

}  // namespace fswth
