#include "game/hud_config.h"

#include "game/kbm_bindings.h"

namespace fsw::game {

namespace {
using Pad = input::PadPrompt;
// The keyboard shows the PC's command for the picture's action (FSW.dll: ACTION opens the team's target cursor in the
// team state, FRAG_GRENADE .. INDIRECT_FIRE the grenade state, TAKE_COVER its own key).
const HUDInputPrompt kInputPrompts[] = {
    {"pBUTTON_BOUNDIcon.tga",         Pad::South,     1, {kbm::kActionButton}},
    {"pBUTTON_ACTIONIcon.tga",        Pad::South,     1, {kbm::kActionButton}},
    {"pBUTTON_THIRDASSETIcon.tga",    Pad::North,     1, {kbm::kSwitchTeams}},
    {"pBUTTON_SWITCHIcon.tga",        Pad::North,     1, {kbm::kSwitchTeams}},
    {"pBUTTON_GRENADECURSORIcon.tga", Pad::West,      1, {kbm::kFragGrenade}},
    {"pBUTTON_TARGETIcon.tga",        Pad::West,      1, {kbm::kActionButton}},
    {"pBUTTON_CANCELIcon.tga",        Pad::East,      1, {kbm::kCancel}},
    {"pBUTTON_TAKECOVERIcon.tga",     Pad::East,      1, {kbm::kTakeCover}},
    {"pBUTTON_REPORTIcon.tga",        Pad::LT,        1, {kbm::kReporting}},
    {"pBUTTON_GPSIcon.tga",           Pad::RT,        1, {kbm::kGps}},
    {"pTRIGGER_SECONDARYIcon.tga",    Pad::LB,        1, {kbm::kZoom}},
    {"pTRIGGER_PRIMARYIcon.tga",      Pad::RB,        1, {kbm::kSoldierView}},
    {"pDPAD_UPIcon.tga",              Pad::DpadUp,    1, {kbm::kSelectTL}},
    {"pDPAD_DOWNIcon.tga",            Pad::DpadDown,  1, {kbm::kSelectG}},
    {"pDPAD_LEFTIcon.tga",            Pad::DpadLeft,  1, {kbm::kSelectAR}},
    {"pDPAD_RIGHTIcon.tga",           Pad::DpadRight, 1, {kbm::kSelectR}},
    {"pANALOG_MOVEMENTIcon.tga",      Pad::LS,        1, {kbm::kMovementCursor}},
    // the GPS' button pictures (CHUDGPSState::HandleButton 0x1f74e0: Cross the page, Circle out, Square the recon
    // request, Triangle the help; the PC's 0x10305460: ACTION the page, CANCEL out, MOVEMENT_CURSOR the recon,
    // REPORTING the help)
    {"HUD_GPSIcon_A.tga",             Pad::South,     1, {kbm::kActionButton}},
    {"HUD_GPSIcon_B.tga",             Pad::East,      1, {kbm::kCancel}},
    {"HUD_GPSIcon_X.tga",             Pad::West,      1, {kbm::kMovementCursor}},
    {"HUD_GPSIcon_Y.tga",             Pad::North,     1, {kbm::kReporting}},
    {"pANALOG_CAMERAIcon.tga",        Pad::RS,        4, {kbm::kMoveUp, kbm::kMoveLeft, kbm::kMoveDown, kbm::kMoveRight}},
};
}  // namespace

const CHUDConfig& CHUDConfig::Defaults() {
    static const CHUDConfig c = {
        // THUDConfigInt 0x4fe480
        {
        320, 430, 8, 4, 320, 100, 8, 4, 20, 10,
        580, 100, 160, 10, 10, 310, 4, 530, 320, 410,
        },
        // THUDConfigFloat 0x4fe4d0
        {
        0.349999994f, 0.300000012f, 0.300000012f, 10.0f, 1.0f, 0.25f, 0.25f, 0.300000012f,
        0.300000012f, 0.99000001f, 0.25f, 0.25f, 540.0f, 392.0f, 100.0f, 100.0f,
        6.0f, 6.0f, 2.0f, 0.25f, 15.0f, 1.0f, 8.0f, 10.0f,
        0.100000001f, 0.400000006f, 0.5f, 0.800000012f, 1.10000002f, 1000.0f, 50.0f, 10.0f,
        5.0f, 0.75f, 200.0f, 50.0f, 270.0f, 200.0f, 0.100000001f, 1.0f,
        0.5f, 0.0f, 1.0f, 0.5f, -0.400000006f, 0.699999988f, 0.800000012f, 0.975000024f,
        30.0f, 10.0f, 0.25f, 4.0f, -1.5f, 100.0f, 2.0f, 0.349999994f,
        0.170000002f, 0.180000007f, 0.180000007f, 0.349999994f, 0.0599999987f, 0.0299999993f, 30.0f, 0.00300000003f,
        0.25f, 1.0f, 1.5f, 1.5f, 30.0f, -1.10000002f, 0.899999976f, 0.00724999979f,
        0.00724999979f, -1.0f, -0.75f, 0.899999976f, -0.100000001f, -1.03999996f, -0.829999983f, -0.75f,
        -0.349999994f, -0.129999995f, -0.125f, 0.899999976f, 5.0f, -0.0370000005f, 10.0f, 0.200000003f,
        1.0f,
        },
        // THUDConfigColor 0x724f18 (the static initialiser 0x1fe438's bytes B, G, R, A as ZeroColor)
        {
        0xffff9c0eu, 0x00000000u, 0xff000000u, 0xffff0000u, 0xffff9c0eu, 0x40000000u,
        0xc0ffff00u, 0xffa00000u, 0xffa0a000u, 0xc0ff9c0eu, 0xffff9c0eu, 0xffff9c0eu,
        0xffffffffu, 0xffffff00u, 0xffffffffu, 0xffffffffu, 0xff000000u,
        },
        // the widescreen anchors: the info text and the compass box are centred (x 320), the objective box sits at
        // the right (x 580), the training icons and the D-pad guide at the left; the designators follow the widened
        // 3D view (centred, their x spread by the output's width)
        {render::Anchor::Centre, render::Anchor::Centre, render::Anchor::Right, render::Anchor::Left,
         render::Anchor::Left, render::Anchor::Centre, render::Anchor::Centre},
        {-1.8f, 0.9f, -1.125f, 1.8f},
        0.75f,
        2.0f,
        kInputPrompts,
        int(sizeof kInputPrompts / sizeof kInputPrompts[0]),
        0.7f,
        // CUICompass
        {
            480.0f, 80.0f, 32.0f, 0xffffffffu, 57.2957764f, 32, 11.25f, 25.0f,
            80, 64, 40, 0.025f, 0.75f,
            {5.0f, 8.0f, 11.0f},
            60.0f, 65.0f, 30.0f,
            0xff000000u,
            {"S", "SE", "E", "NE", "N", "NW", "W", "SW"},
            {"", "Compass_Objective.tga", "Compass_DownedSoldier.tga", "Compass_NearestCasevac.tga",
             "LeftCompass_Objective.tga", "LeftCompass_DownedSoldier.tga", "LeftCompass_NearestCasevac.tga",
             "RightCompass_Objective.tga", "RightCompass_DownedSoldier.tga", "RightCompass_NearestCasevac.tga"},
        },
        // the designators (UIConfig's defaults; ui.ini's [RoleIndicators] replaces the first five)
        {
            8, 8, 4, 0.5f, 0xffffffffu, 0.8f, 0.1f, 0.5f, 0.25f, 5.0f, 4.0f, 0.00999999978f,
            {{0, -1}, {1, 0}, {0, 1}, {-1, 0}},
            {{0, 0, -1, 1, 1, 0}, {-1, -1, -2, 0, 0, -1}, {0, 0, -1, -1, -1, -2}, {1, 1, 0, 0, 0, -1}},
            {0x0c4bc159u, 0x579f7142u, 0x44b66066u, 0xb345607au},
            {0x4a835ff2u, 0x6e9c4876u, 0xc759a7a1u, 0xb5b48265u},
            {0xf9d249feu, 0x5b5aafaeu, 0xb20bad37u},
        },
        // CHUDDPad
        {
            {1.5f, -0.819999993f, -1.10000002f}, 0.319999993f, 11.0f,
            0.00899999961f, 0.00920000020f, {0.0350000001f, 0.00999999978f}, 0.00499999989f, 0.00499999989f,
            0.25f, 1.0f, {0.400000006f, 0.300000012f}, {1.5f, 1.5f},
            0.219999999f, 1.0f, 0.75f, 0.5f, 20.0f, 5.0f, 0x80, 1.0f, 0.5f, 0xffff0000u,
            {"",
             "_HUD_DPAD_ICON.tga", "_HUD_DPAD_ICON_ROLE_TL.tga", "_HUD_DPAD_ICON_ROLE_AR.tga",
             "_HUD_DPAD_ICON_ROLE_G.tga", "_HUD_DPAD_ICON_ROLE_R.tga", "_HUD_DPAD_ICON_GRENADE_INDIRECT_1.tga",
             "_HUD_DPAD_ICON_GRENADE_INDIRECT_2.tga", "_HUD_DPAD_ICON_GRENADE_INDIRECT_3.tga",
             "_HUD_DPAD_ICON_GRENADE_FRAG_1.tga", "_HUD_DPAD_ICON_GRENADE_FRAG_2.tga",
             "_HUD_DPAD_ICON_GRENADE_FRAG_3.tga", "_HUD_DPAD_ICON_GRENADE_M4203_1.tga",
             "_HUD_DPAD_ICON_GRENADE_M4203_2.tga", "_HUD_DPAD_ICON_GRENADE_M4203_3.tga",
             "_HUD_DPAD_ICON_GRENADE_SMOKE_1.tga", "_HUD_DPAD_ICON_GRENADE_SMOKE_2.tga",
             "_HUD_DPAD_ICON_GRENADE_SMOKE_3.tga", "_HUD_DPAD_ICON_DIGIT_0.tga", "_HUD_DPAD_ICON_DIGIT_1.tga",
             "_HUD_DPAD_ICON_DIGIT_2.tga", "_HUD_DPAD_ICON_DIGIT_3.tga", "_HUD_DPAD_ICON_DIGIT_4.tga",
             "_HUD_DPAD_ICON_DIGIT_5.tga", "_HUD_DPAD_ICON_DIGIT_6.tga", "_HUD_DPAD_ICON_DIGIT_7.tga",
             "_HUD_DPAD_ICON_DIGIT_8.tga", "_HUD_DPAD_ICON_DIGIT_9.tga", "_HUD_DPAD_ICON_PERCENT.tga",
             "_HUD_DPAD_ICON_AMMO_M4.tga", "_HUD_DPAD_ICON_TL_INJURE.tga", "_HUD_DPAD_ICON_AR_INJURE.tga",
             "_HUD_DPAD_ICON_G_INJURE.tga", "_HUD_DPAD_ICON_R_INJURE.tga", "_HUD_DPAD_ICON_INJURE_FILL.tga",
             "_HUD_DPAD_ICON_TL.tga", "_HUD_DPAD_ICON_AR.tga", "_HUD_DPAD_ICON_G.tga", "_HUD_DPAD_ICON_R.tga",
             "_HUD_DPAD_ICON_TL_BACK.tga", "_HUD_DPAD_ICON_AR_BACK.tga", "_HUD_DPAD_ICON_G_BACK.tga",
             "_HUD_DPAD_ICON_R_BACK.tga", "_HUD_DPAD_ICON_CENTER_BACK.tga"},
        },
        // the GPS (0x437b6e14 / 0x432b6e14, 0x42bc947b / 0x4280947b, 0x3ddd2f1b / 0x3e0b923a, 0x3e4ccccd)
        {{251.429993f, 171.429993f}, {94.2900009f, 64.2900009f}, {0.108000003f, 0.136299998f}, {0.2f, 0.2f},
         {0.0410699993f, 0.0279999990f}, 0.0350000001f, {0.300000012f, 1.0f, 0.5f, 0.600000024f}, {1.20000005f, 1.0f},
         {1, 2, 3}, {10, 11, 12}, {0xd17ff90bu, 0x32b2c593u, 0x7d781f8fu}, 0xfa0caf51u, {0xede0c3c9u, 0xf640b6dfu},
         {nullptr, "HUD_GPS_ICON_US_ALPHA.tga", "HUD_GPS_ICON_US_BRAVO.tga", "HUD_GPS_ICON_US_CHARLEY.tga", nullptr,
          nullptr, "HUD_GPS_ICON_ENEMY_TRIANGLE.tga", "HUD_GPS_ICON_ENEMY_TRIANGLE.tga",
          "HUD_GPS_ICON_ENEMY_TRIANGLE.tga", "HUD_GPS_ICON_ENEMY_TRIANGLE.tga", "HUD_GPSIcon_A.tga", "HUD_GPSIcon_B.tga",
          "HUD_GPSIcon_X.tga", "HUD_GPSIcon_Y.tga", "HUD_GPS_ICON_OBJECTIVE.tga", "HUD_GPS_SAVEPOINT.tga",
          "HUD_GPS_CASEVAC.tga", "HUD_GPS_ICON_OBJECTIVE.tga", "HUD_GPS_ICON_OBJECTIVE.tga"},
         {3.0f, 3.0f}, 0.25f},
    };
    return c;
}

CHUDConfig& HUDConfig() {
    static CHUDConfig c = CHUDConfig::Defaults();
    return c;
}

// 0x1fe400
void HUDConfigSetupUsingDefaults() { HUDConfig() = CHUDConfig::Defaults(); }

}  // namespace fsw::game
