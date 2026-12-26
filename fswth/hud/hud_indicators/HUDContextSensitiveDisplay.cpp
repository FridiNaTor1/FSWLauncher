#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"

#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/runtime/local_players.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

[[maybe_unused]] static const TIconDisplayType s_IconType[18] = {DISPLAY_TYPE_NONE, HUD_ICON_CE_CORNER,
        HUD_ICON_CE_PROP, HUD_ICON_CE_WINDOW, HUD_ICON_CE_STAIRS, HUD_ICON_CE_NO_GO, HUD_ICON_CE_NEVER_GO,
        HUD_ICON_CE_DESPAWN, HUD_ICON_CE_PICKUPSOLDIER, HUD_ICON_CE_CASEVAC_HEAL, HUD_ICON_CE_CASEVAC_AMMO,
        HUD_ICON_CE_CASEVAC_HEAL_AMMO, HUD_ICON_CE_GETC4, HUD_ICON_CE_SETC4, HUD_ICON_CE_EMPLACED_WEAPON,
        HUD_ICON_CE_CAPTURE, HUD_ICON_CE_CAPTURE_SPAWN, HUD_ICON_CE_SPECIAL_ACTION};
local_players::PerPlayer<HUDContextSensitiveDisplay> g_HUDContextSensitiveDisplay;

void HUDContextSensitiveDisplay::Setup() {
    _HUDFormationIndicator.Setup();
    _Icon._RenderOrder = 2;
    g_HUDIconManager->Add(&_Icon);
}

void HUDContextSensitiveDisplay::Cleanup() {
    _HUDFormationIndicator.Cleanup();
    _Icon.Clear();
    Clear();
}

void HUDContextSensitiveDisplay::Update(float dt) {
    const bool bShow = _bVisible && _Type != HUD_CSD_TYPE_NONE && CHUDCmd::Get().GetViewedCore() &&
            !CHUDCmd::Get().IsBusyIndicatorShowing();
    HUDLinearUpdate(_Alpha, bShow ? 1.0f : 0.0f, 4.0f, dt);
    if (_Type == HUD_CSD_TYPE_NONE && _Alpha == 0.0f)
        _Icon._pTexGroup = nullptr;
    _Icon._Color = s_HUDCSDObjectColor;
    _Icon._Color.a = static_cast<uint8_t>(_Icon._Color.a * _Alpha);
    _HUDFormationIndicator.Update(dt);
}

void HUDContextSensitiveDisplay::SetVisible(bool bVisible) {
    if (bVisible == _bVisible)
        return;
    if (!bVisible)
        SetType(HUD_CSD_TYPE_NONE);
    _bVisible = bVisible;
}

void HUDContextSensitiveDisplay::SetType(HUDCSDType Type) {
    if (_Type == Type || !_bVisible)
        return;
    _Type = Type;
    _HUDFormationIndicator._CSDType = Type;
    _HUDFormationIndicator._bVisible = Type >= HUD_CSD_TYPE_CORNER && Type <= HUD_CSD_TYPE_STAIRS;
    _HUDFormationIndicator._bShowFormation = Type >= HUD_CSD_TYPE_CORNER && Type <= HUD_CSD_TYPE_WINDOW;
    if (_HUDFormationIndicator._bVisible) {
        _HUDFormationIndicator._pObjectIcon = &_Icon;
    } else {
        _HUDFormationIndicator._pObjectIcon = nullptr;
        if (Type != HUD_CSD_TYPE_NONE) {
            _Icon._UVs[0].x = 0.0f;
            _Icon._HUDJustifyFlags = 0x22;
            _Icon._UVs[1].x = 1.0f;
            HUDChangeRes(HUDUtil::AtRight(s_HUDCSDPos), _Icon._Pos, 640.0f, 480.0f);
            _Icon._Orientation = 0.0f;
        }
    }
    if (_Type == HUD_CSD_TYPE_NONE)
        return;
    const float size = _HUDFormationIndicator._bVisible ? s_HUDFormationObjectSize : s_HUDCSDIconSize;
    const ZeroPoint<float> scale = GetAspectScale();
    _Icon._Dims.x = scale.x * size;
    _Icon._Dims.y = scale.y * size;
    _Icon._pTexGroup = CHUDTexGroups::Get().GetTexGroup(s_IconType[_Type]);
    if (_Icon._pTexGroup && _Icon._pTexGroup->_nTextures > 0) {
        const ZeroSurface *pTexture = _Icon._pTexGroup->_pTextures[0];
        if (pTexture && pTexture->widthInPixels > 0)
            _Icon._Dims.y = static_cast<float>(pTexture->heightInPixels) * _Icon._Dims.y /
                    static_cast<float>(pTexture->widthInPixels);
    }
}

void HUDContextSensitiveDisplay::Clear() {
    _Alpha = 0.0f;
    _Type = HUD_CSD_TYPE_NONE;
    _bVisible = false;
}

bool HUDContextSensitiveDisplay::IsVisible() const {
    return _bVisible;  // inlined
}

HUDCSDType HUDContextSensitiveDisplay::GetType() const {
    return _Type;  // inlined
}

float HUDContextSensitiveDisplay::GetAlpha() const {
    return _Alpha;  // inlined
}

HUDContextSensitiveDisplay::HUDContextSensitiveDisplay() {
    Clear();
}

HUDContextSensitiveDisplay::~HUDContextSensitiveDisplay() {
}

}  // namespace fswth
