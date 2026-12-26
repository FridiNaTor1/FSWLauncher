#include "fswth/hud/hud_util/CHUDTexGroups.h"

#include "engine/once.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/prompts.h"

namespace fswth {

static const char *const s_TextureName[DISPLAY_TYPE_COUNT] = {
        "HUD_ICON_ARROW", "HUD_ICON_ARROW_COVER", "", "", "HUD_ENEMYENGAGED", "HUD_ENEMYSUPPRESSED", "", "",
        "HUD_ICON_LAST_VISIBLE", "HUD_ICON_DEAD", "HUD_ICON_DEAD_SKULL", "1_HUD_DPADFRAME", "HUD_DPADBCKGRND",
        "HUD_LINK", "2_HUD_TL", "2_HUD_AR", "2_HUD_R", "2_HUD_G", "2_HUD_A", "2_HUD_B", "2_HUD_C", "2_HUD_D",
        "1_HUD_AMMOFRAME", "1_HUD_AMMOFRAMEBKGR", "", "2_HUD_RADIO", "2_HUD_AIRSTIKE", "2_HUD_C4", "HUD_AButton",
        "HUD_HOLDAButton", "SHL_LEGEND_B", "BUTTON_RADAR_TOGGLE_SPAWN", "SHL_LEGEND_Y", "RIGHTSTICK_LEFT",
        "RIGHTSTICK_RIGHT", "HUD_RADAR_SCREEN", "HUD_GPS_CUBBYHOLE", "HUD_RADAR_ARROW", "RADAR_INFO_BAR",
        "HUD_GPS_FIRETEAM", "HUD_GPS_BUDDYTEAM", "HUD_GPS_SINGLESOLDIER", "HUD_GPS_APC", "HUD_GPS_BMP",
        "HUD_GPS_PERSONNELCARRIER", "UI_SLOT_TANK", "HUD_GPS_BUDDYTEAM", "HUD_GPS_CASEVAC", "HUD_GPS_FIRETEAM",
        "HUD_GPS_OBJECTIVE", "HUD_GPS_PERSONNELCARRIER", "HUD_GPS_SINGLESOLDIER", "HUD_GPS_SMALLARMS", "HUD_GPS_BMP",
        "HUD_GPS_APC", "HUD_GPS_CUBBYHOLE", "HUD_GPS_LABELA", "HUD_GPS_LABELB", "HUD_GPS_LABELC", "HUD_GPS_LABELD",
        "", "HUD_GPS_LARGECIRCLE", "", "1_HUD_RADIALCENTER", "1_HUD_RADIALARROW", "1_HUD_RADIALARROW_ACTIVE",
        "HUD_DPADBCKGRND", "5_HUD_CEFILL", "5_HUD_CEFRAMELEFT", "5_HUD_CEFRAMERIGHT", "5_HUD_CEFRAMETICKS",
        "HUD_BUTTONWHITE", "HUD_BUTTONBLACK", "2_HUD_POSSY", "2_HUD_STAY", "2_HUD_FOLLOW", "2_HUD_MOVE", "HUD_CE_TL",
        "HUD_CE_PEON", "HUD_CE_CORNER", "HUD_CE_PROP", "HUD_CE_WINDOW", "HUD_CE_STAIRS", "HUD_CE_NOGO",
        "HUD_CE_NEVERGO", "HUD_CE_DESPAWN", "HUD_CE_PICKUPSLDR", "HUD_CE_GETC4", "HUD_CE_SETC4", "HUD_CE_HEAL",
        "HUD_CE_AMMO", "HUD_CE_HEALAMMO", "HUD_CE_EMPLWEAPON", "HUD_CE_CAPTURE", "HUD_CE_CAPTURESPAWN",
        "HUD_CE_ACTION"};

CHUDTexGroups &CHUDTexGroups::Get() {
    return fsw::Once([]() -> auto & {
        static CHUDTexGroups singleton;
        return singleton;
    });
}

void CHUDTexGroups::Initialize() {
    for (int i = 0; i < DISPLAY_TYPE_COUNT; i++) {
        _pTexGroups[i] = prompts::GetHUDPicture(CRC(s_TextureName[i]));
        if (!_pTexGroups[i] && s_TextureName[i][0])
            _pTexGroups[i] = HUDUtil::CreateTexGroup(CRC(s_TextureName[i]));
    }
}

void CHUDTexGroups::Cleanup() {
    for (ZeroTexGroup *&pTexGroup : _pTexGroups)
        pTexGroup = nullptr;
}

ZeroTexGroup *CHUDTexGroups::GetTexGroup(TIconDisplayType icon) {
    return icon > DISPLAY_TYPE_NONE && icon < DISPLAY_TYPE_COUNT ? _pTexGroups[icon] : nullptr;
}

CHUDTexGroups::CHUDTexGroups() : _pTexGroups{} {}

}  // namespace fswth
