#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_indicators/HUDFormationIndicator.h"
#include "fswth/hud/hud_util/HUDIcon.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum HUDCSDType : int {
    HUD_CSD_TYPE_NONE, HUD_CSD_TYPE_CORNER, HUD_CSD_TYPE_COVER, HUD_CSD_TYPE_WINDOW, HUD_CSD_TYPE_STAIRS,
    HUD_CSD_TYPE_NO_GO_TEMP, HUD_CSD_TYPE_NO_GO_PERM, HUD_CSD_TYPE_DESPAWN, HUD_CSD_TYPE_BODY,
    HUD_CSD_TYPE_CASEVAC_HEAL, HUD_CSD_TYPE_CASEVAC_AMMO, HUD_CSD_TYPE_CASEVAC_HEAL_AMMO,
    HUD_CSD_TYPE_ACQUIRE_EXPLOSIVES, HUD_CSD_TYPE_DEMOLITION_TARGET, HUD_CSD_TYPE_EMPLACED_WEAPON,
    HUD_CSD_TYPE_CAPTURE, HUD_CSD_TYPE_CAPTURE_SPAWN, HUD_CSD_TYPE_SPECIAL_ACTION, HUD_CSD_TYPE_COUNT,
};

class HUDContextSensitiveDisplay {
public:
    HUDContextSensitiveDisplay(const HUDContextSensitiveDisplay &) = default;
    HUDContextSensitiveDisplay();
    ~HUDContextSensitiveDisplay();
    void Setup();
    void Cleanup();
    void Update(float dt);
    void SetVisible(bool bVisible);
    bool IsVisible() const;
    void SetType(HUDCSDType Type);
    HUDCSDType GetType() const;
    float GetAlpha() const;
    void Clear();
    HUDContextSensitiveDisplay &operator=(const HUDContextSensitiveDisplay &) = default;

    HUDFormationIndicator _HUDFormationIndicator;
    HUDIcon _Icon;
    float _Alpha;
    HUDCSDType _Type;
    bool _bVisible : 1;
};

extern local_players::PerPlayer<HUDContextSensitiveDisplay> g_HUDContextSensitiveDisplay;

}  // namespace fswth
