#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDIcon.h"

namespace fswth {

class HUDFormationIndicator {
public:
    HUDFormationIndicator(const HUDFormationIndicator &) = default;
    HUDFormationIndicator();
    ~HUDFormationIndicator() = default;
    void Setup();
    void Cleanup();
    void Update(float dt);
    void SetLiveMarkers(const ZeroVector3 *Positions, int ArrayLen, const int *Roles);
    static ZeroVector2 ProjectOntoEdge(const ZeroVector2 &WorldPos, CAICellEdge *pCellEdge);
    void Calc2DWorldToScreenMat(const ZeroVector2 &WorldPos, const ZeroVector2 &WorldFront,
            HUDMatrix2D &outWorldToScreen, float &outFrontAngle);
    void UpdateObjectIcon();
    void Clear();
    HUDFormationIndicator &operator=(const HUDFormationIndicator &) = default;

    HUDIcon _RoleIcon[4];
    HUDIcon *_pObjectIcon;
    CAICellEdge *_pCellEdge;
    float _Alpha;
    HUDCSDType _CSDType;
    bool _bVisible : 1;
    bool _bShowFormation : 1;
    bool _bHighVertex : 1;
};

}  // namespace fswth
