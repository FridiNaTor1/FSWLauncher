#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDCircularListNode.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

enum HUDPanelType : int {
    HUD_PANEL_TYPE_NONE, HUD_PANEL_TYPE_3D, HUD_PANEL_TYPE_3D_TWO_TONE, HUD_PANEL_TYPE_3D_NO_Z, HUD_PANEL_TYPE_COUNT,
};

class HUDPanel {
public:
    HUDPanel(const HUDPanel &) = default;
    HUDPanel();
    ~HUDPanel() = default;
    void Setup(HUDPanelType);
    bool Setup(HUDPanelType Type, CRC);
    void Cleanup();
    bool IsValid() const;
    HUDPanelType GetType() const;
    void SetTexGroup(ZeroTexGroup *);
    ZeroTexGroup *GetTexGroup() const;
    void Clear();
    HUDPanel &operator=(const HUDPanel &) = default;

    ZeroMatrix _Mat;
    HUDCircularListNode<HUDPanel> _ListNode;
    ZeroColor _Color;
    ZeroColor _OccludedColor;
    float _SortOrder;
    HUDPanelType _Type;
    ZeroTexGroup *_pTexGroup;
    bool _bAim;  // ours: the mouse moves it between two steps
};

}  // namespace fswth
