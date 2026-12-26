#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class HUDIcon {
public:
    HUDIcon(const HUDIcon &) = default;
    HUDIcon();
    ~HUDIcon();
    bool Setup(ZeroTexGroup *pTexGroup);
    bool Setup(CRC, bool);
    void Cleanup();
    bool IsValid() const;
    bool IsVisible();
    void SetTexGroup(ZeroTexGroup *);
    ZeroTexGroup *GetTexGroup() const;
    int GetTextWidth();
    void Clear();
    HUDIcon &operator=(const HUDIcon &) = default;

    HUDCircularListNode<HUDIcon> _ListNode;
    ZeroPoint<float> _Pos;
    ZeroPoint<float> _Dims;
    ZeroPoint<float> _UVs[4];
    float _Orientation;
    int _HUDJustifyFlags;
    ZeroColor _Color;
    uint32_t _bSquareUVs : 1;
    uint32_t _bVisible : 1;
    uint32_t _bOffScreen : 1;
    uint32_t _bUseTextLabel : 1;
    uint32_t _bManaged : 1;
    uint32_t _bBorder : 1;
    uint32_t _bShadow : 1;
    uint32_t _nShadowDist : 4;
    uint32_t _RenderOrder : 8;
    uint32_t _bUnused : 13;
    const wchar *_pTextLabel;
    CRC _crcTextFont;
    ZeroTexGroup *_pTexGroup;
    ZeroVector3 _Place;  // in the world, if it marks one
    bool _bPlace = false;
};

}  // namespace fswth
