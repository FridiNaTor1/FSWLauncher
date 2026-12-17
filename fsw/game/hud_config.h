#pragma once
// The HUD's one table of placements, sizes, times and colours (C:/FSW/FSW/HUD/HUD/Util/HUDConfig.cpp, SLES_531.14).
//
// The original keeps them in CHUDConfig (HUDConfig 0x724f60): +0 the THUDConfigInt table (0x4fe480, 20 ints: the
// widgets' positions and margins in the 640 x 480 2D space), +4 the THUDConfigFloat table (0x4fe4d0, 89 floats: fade
// times, frame sizes, cursor values), +8 the THUDConfigColor table (0x724f18, 17 ZeroColors, set by the static
// initialiser 0x1fe438). CHUDConfig::SetupUsingDefaults 0x1fe400 (from CHUDCmd::InitHandlerSetup) points it at those
// tables; CHUDConfig::Int 0x492b00 reads an entry. The port keeps the same three tables with the original's values as
// the defaults and adds what the widgets need on top of the original:
//   - the training icons' corners (LessonBase::AddIcon's SetCorners) and the camera-relative depth they sit at,
//   - the widescreen anchor of each widget (which output edge it sticks to; the original draws 4:3 only).
// Everything the HUD draws reads its values from here (no constants in the drawing code), so the table can later be
// replaced as a whole (a HUD mod) without touching the widgets.
#include <cstdint>

#include "scene/scene_math.h"

#include "platform/controller_family.h"

#include "render/frame_layout.h"

namespace fsw::game {

// THUDConfigInt (the widgets' use, from their code)
enum THUDConfigInt {
    kHciInfoTextX = 0, kHciInfoTextY = 1,          // CHUDInfoText: the text's centre (HUDCalcTextArea)
    kHciInfoFrameX = 2, kHciInfoFrameY = 3,        // CHUDInfoText::CalcFrameArea: the frame's margin
    kHciCompassX = 4, kHciCompassY = 5,            // CHUDCompassBox: the primary text's centre / the hidden area
    kHciCompassFrameX = 6, kHciCompassFrameY = 7,  // CHUDCompassBox::CalcFrameArea
    kHciCompassOpenW = 8, kHciCompassOpenH = 9,    // CHUDCompassBox::SetState(2): the open frame's size
    kHciObjectiveX = 10, kHciObjectiveY = 11,      // CHUDObjectiveBox::ShowText: the word wrap's anchor point
    kHciObjectiveWrap = 12,                        // the word wrap width
    kHciObjectiveMargin = 13,                      // the frame around the text / the hidden area's x offset
    kHciObjectiveHiddenY = 14,                     // the hidden area's y offset
    kHciGPSWrap = 15,                              // CHUDGPS: HUDWordWrap width
    kHciReconLotsEnemies = 16,                 // CHUDEnemyDataManager::ReconArea
    kHciSubtitleWrap = 17, kHciSubtitleX = 18, kHciSubtitleY = 19,
    kHciIntCount = 20
};
// THUDConfigFloat (the ones the ported widgets read)
enum THUDConfigFloat {
    kHcfInfoForeTime = 3,          // CHUDCmd's SetForeText times (+0xc)
    kHcfInfoForeFade = 4,          // CHUDInfoText::Update: the fore line's fade out (+0x10)
    kHcfInfoFade = 5,              // CHUDInfoText: the lines' and the frame's fades (+0x14)
    kHcfIncomingFireTime = 6,      // CHUDDesignatorManager::IncomingFire: the team name's red time (+0x18)
    kHcfCompassFade = 7,           // CHUDCompassBox::SetState (+0x1c)
    kHcfCompassAlpha = 8,          // CHUDCompassBox::SetState(2): the frame's alpha (+0x20)
    kHcfCompassObjectiveCos = 9,   // CUICompass::RenderObjective: the objective "in view" (the view's cosine, +0x24)
    kHcfObjectiveFrameTime = 10,   // CHUDObjectiveBox: the frame's grow / shrink (+0x28)
    kHcfObjectiveTextFade = 11,    // the text's fade (+0x2c)
    kHcfCursorFrameX = 12, kHcfCursorFrameY = 13,
    kHcfCursorFrameWidth = 14, kHcfCursorFrameHeight = 15,
    kHcfFrameCornerX = 16, kHcfFrameCornerY = 17,  // CHUDFrame::Submit: the corner pieces' length (+0x40 / +0x44)
    kHcfFrameLine = 18,            // the corner pieces' thickness (+0x48)
    kHcfCursorFrameTime = 19,
    kHcfEnemyLostTime = 20, kHcfEnemyDistance = 21, kHcfEnemyFade = 22, kHcfEnemyNear = 23,
    kHcfEnemyMinSize = 24, kHcfEnemyMaxSize = 25, kHcfEnemyBlink = 26,
    kHcfBracketTop = 27, kHcfBracketBottom = 28, kHcfBracketScale = 29,
    kHcfBracketWidth = 30, kHcfBracketLeg = 31, kHcfEnemyDeadTime = 32,
    // CHUDIncomingFireIndicator (Update 0x200bc8 / Submit 0x200c30, +0x84..+0x94)
    kHcfIncomingFade = 33, kHcfIncomingHeight = 34, kHcfIncomingDepth = 35, kHcfIncomingX = 36, kHcfIncomingY = 37,
    // CHUDGPS's pages (locator units: the map spans -1..1; text and icons at CalcMat / CalcTextMat scale 0.035)
    kHcfGPSTextZ = 69, kHcfGPSTextY = 70,   // SubmitObjectivesText's pen (+0x114 / +0x118)
    kHcfGPSFontX = 71, kHcfGPSFontY = 72,   // Font::Draw3D's glyph scale (+0x11c / +0x120)
    kHcfGPSHelpIconX = 73, kHcfGPSHelpTextZ = 74, kHcfGPSHelpY = 75,  // SubmitHelp (+0x124 / +0x128 / +0x12c)
    kHcfGPSPressIconX = 77, kHcfGPSPressTextZ = 78, kHcfGPSPressY = 79,  // SubmitPressYForHelp (+0x134..+0x13c)
    kHcfGPSPageIconX = 80, kHcfGPSPageTextZ = 81,  // its second icon / text (+0x140 / +0x144)
    kHcfGPSMapLift = 82,           // SubmitMap: the map's matrix moved along its row 2 (+0x148)
    kHcfGPSViewMax = 83,           // CHUDGPS::SetWorldViewDims: the view at most this part of the map area (+0x14c)
    kHcfReconNoGoTime = 84,        // CHUDCmd's I_ReconNoGo: not again within this (+0x150)
    kHcfGPSTextLift = 85,          // the help / button text's y over its icon (+0x154)
    kHcfSubtitleFadeIn = 87, kHcfSubtitleFadeOut = 88,
    kHcfFloatCount = 89
};
// THUDConfigColor
enum THUDConfigColor {
    kHccTeamText = 0,     // the info text's team line (SetBackTextForTeam)
    kHccShadow = 2,       // the text shadows (CHUDText / CHUDTextWordWrap)
    kHccIncomingFire = 3, // CHUDDesignatorManager::IncomingFire: the team name's colour under fire (+0xc)
    kHccText = 4,         // the boxes' text (compass box, objective box)
    kHccFrameFill = 5,    // CHUDFrame's inside
    kHccFrameLine = 6,    // CHUDFrame's corner pieces
    kHccEnemyBracket = 7,  // RenderBracket 0x2137a0 (+0x1c)
    kHccIncomingMarker = 9,  // CHUDIncomingFireIndicator::Submit 0x200c30 (+0x24)
    kHccGPSHelp = 12,     // CHUDGPS: the help and button texts (+0x30)
    kHccGPSTitle = 13,    // the objectives page's title (+0x34)
    kHccGPSObjective = 14,  // its objectives (+0x38)
    kHccSubtitle = 15, kHccSubtitleShadow = 16,
    kHccColorCount = 17
};

// The action behind a HUD picture and the positional glyph used by the active controller.
struct HUDInputPrompt {
    const char* texture;
    input::PadPrompt pad;
    int count;
    int commands[4];
};

// The HUD widgets the port anchors on a wide output.
enum THUDWidget {
    kHwInfoText, kHwCompassBox, kHwObjectiveBox, kHwTrainingIcons, kHwDPad, kHwCompass, kHwDesignators,
    kHwWidgetCount
};

// CUICompass (fsw/ui/uicompass.cpp; the constructor 0x1d0250 and the gp constants its Render reads): the heading
// strip at the top of the screen, in the 640 x 480 2D space
struct HUDCompassLook {
    float width;         // +0 (Render: twice the camera's half width less `widthMargin`)
    float fov;           // +4 the degrees the strip shows
    float y;             // +8 the strip's top
    uint32_t colour;     // +0xc s_RINameColor (UIConfig's static initialiser: white; ui.ini replaces it)
    float degPerRad;     // +0x10
    int marks;           // +0x14 the ticks around the circle
    float markStep;      // +0x18 their spacing (degrees)
    float curve;         // +0x24 the strip's dip at its centre (cos of the angle)
    int widthMargin;     // gp-0x77a0
    int clampX, clampY;  // gp-0x77a8 / gp-0x77a4: MapOnCompass keeps icons this far inside the screen
    float iconSize;      // gp-0x77ac: the icons' width and height (a part of the viewport)
    float iconAspect;    // CUIIcon::_bHDTVCorrectAR (Render sets it): the icons' width x 0.75 about their centre
    float tick[3];       // RenderMarks: a tick's length (odd, even, every fourth: with a direction letter)
    float sideX, sideY;  // RenderSideLists: the left list's first icon (gp-0x779c / gp-0x7798)
    float sideStep;      // the lists' row spacing
    uint32_t shadow;     // RenderMarks' letter shadow (gp-0x5378: black)
    const char* dirs[8];  // CUICompass::_dirs 0x4fe0f0 (every fourth tick from heading 0, +z)
    // CUICompass's icons (PTR 0x4fe110): 1 the objective, 2 a downed soldier, 3 the nearest CASEVAC; 4..6 / 7..9 the
    // same at the left / right ends
    const char* icons[10];
};

// The team and soldier designators (fsw/hud/designators: CHUDDesignator, CHUDDesignatorAnim, CHUDDesignatorVis): a
// name with an arrow over a soldier or a team's leader, at the screen's edge pointing out when off screen. The 2D
// values are in the 640 x 480 viewport of the video camera (ZeroCamera +0x80..+0x8c: 0, 0, 639, 479).
struct HUDDesignatorLook {
    int triHeight;        // s_RITriHeight gp-0x74e8 (ui.ini [RoleIndicators]): the arrow's length
    int triHalfWidth;     // s_RITriHalfWidth gp-0x74e4
    int separation;       // s_RISeparation gp-0x74e0: the arrow to the name
    float nameOffset;     // s_RINameOffset gp-0x74ec: the point above the soldier's position (metres)
    uint32_t colour;      // s_RINameColor (CHUDDesignatorManager::Setup gives it to every designator)
    float edge;           // FUN_00211310: the projected point kept within +-edge of the view (then off screen)
    float minDepth;       // FUN_00211310: the depth's floor
    float centreBand;     // gp-0x71a4: UpdateStatusIndividual names a soldier within this part of the width
    float blinkTime;      // gp-0x719c: CHUDDesignatorAnim::Update's blink phase
    float fadeTime;       // gp-0x7198: SetFlag (shown again): the name's fade time
    float fadeSpeed;      // gp-0x7194: the blink alpha's speed (per second)
    float fadeStep;       // gp-0x7190: the name's fade per update
    float arrowDir[4][2];  // SubmitArrow's directions (0x726b08, filled on first use): up, right, down, left
    // SubmitText 0x6c8fe0: per direction the name's offset = (triHeight, separation, text width / 2) x the first
    // three in x, (triHeight, separation, font height / 2) x the last three in y
    int textOffset[4][6];
    uint32_t roleNames[4];      // 0x6c8f60 (CHUDCmd::GetUIRole 1..4)
    uint32_t selectedNames[4];  // 0x6c8f70 (the selected soldier in soldier mode)
    uint32_t teamNames[3];      // 0x6c8f80 (UIGetTeamID 1..3)
};

// CHUDDPad (FSW/HUD/DPadGuide/CHUDDPad.cpp): the D-pad guide (the cross of the four soldiers' roles, the HUD_FINAL
// mesh's DPAD node) and the weapon panel above it (the weapon picture, the ammunition per cent). Sizes are half
// extents in the DPAD node's units (times `scale`); the position is camera relative (depth, up, side), drawn
// through the camera-relative pass's projection centred on it (CHUDDPad::UpdateCenter).
// the GPS (CHUDGPS; static init 0x218828 and its gp constants)
struct HUDGPSLook {
    float view[2];          // s_GPSViewDims 0x726c40 (the static initialiser FUN_00218828): the map's shown width / depth
    float zoom[2];          // 0x726c48: with L1 held
    float iconSize[2];      // 0x726c50: CHUDGPS +0x24 while SubmitMap draws the map's icons
    float textScale[2];     // 0x726c58: CHUDGPS +0x24 otherwise (the help / button icons)
    float mapScale[2];      // 0x726c10 (0x3d283904 / 0x3ce56042): SubmitMap's CalcMat scale (the map's half width / depth)
    float textMatScale;     // 0x726c28 / 30 / 38 (0x3d0f5c29): the help and text pages' CalcMat / CalcTextMat scale
    float coneColour[4];    // 0x726c18..24: the cone's apex (r, g, b, a; its far side alpha 0)
    float coneLength[2];    // gp-0x70bc 0x70ea34 / gp-0x70b8 0x70ea38: the cone's reach and half width (view units)
    int teamIcons[3];       // 0x6c90b0: THUDGPSIcon per UI team (Alpha, Bravo, the third asset)
    int helpIcons[3];       // 0x6c90c0: SubmitHelp's button icons
    uint32_t helpText[3];   // 0x6c90d0: their LNG keys
    uint32_t pressYText;    // SubmitPressYForHelp: 0xfa0caf51, page 0 0xede0c3c9, page 1 0xf640b6df
    uint32_t pageText[2];
    const char* panelNames[19];  // 0x4fe768: CHUDGPSVis::Setup's icons per THUDGPSIcon (0: none)
    float scroll[2];        // gp-0x70dc / gp-0x70d8 0x70ea14 / 0x70ea18: the view's widths per second (right stick)
    float blinkTime;        // gp-0x70d4 0x70ea1c: CHUDGPS::Update's blink
};

struct HUDDPadLook {
    float position[3];      // DAT_00726c00 / 08 (the static initialiser FUN_00216398): +0x1e0 depth, +0x1e4 up, +0x1e8 side
    float wideShift;        // gp-0x710c 0x70e9e4: Initialise moves the side this far left on an aspect above 1.5
                            // (the PS2's wide setting; the port's 4:3 picture anchors the guide at the left instead)
    float scale;            // gp-0x7120 0x70e9d0: +0x1ec
    float centreSize;       // 0x70e988: DPAD_LOCATOR_CENTER's back
    float panelSize;        // 0x70e98c: the four panels (back, role, injury)
    float weaponSize[2];    // 0x70e990 / 0x70e994: the weapon picture's half width / height
    float digitSize;        // 0x70e998: the per cent digits
    float grenadeDigitSize; // 0x70e99c: the grenade count digits
    float alphaOther;       // 0x70e9a0: Update: the panels not selected
    float alphaSelected;    // 0x70e9a4
    float tiltMax[2];       // 0x70e9a8 (+0x1f0: the west / east tilt) / 0x70e9ac (+0x1f4: north / south)
    float tiltSpeed[2];     // 0x70e9b0 / 0x70e9b4 (per second)
    float backAlpha;        // 0x70e9c0: the backs, white
    float weaponAlpha;      // 0x70e9c4
    float digitAlpha;       // 0x70e9c8
    float grenadeAlpha;     // 0x70e9cc
    float lowAmmo;          // 0x70e9d4: below this per cent the digits take `lowAmmoColour`
    float blinkAmmo;        // 0x70e9d8: below this the digits blink (0x70e9dc toggles every frame)
    int meshAlpha;          // 0x70e9de (byte): the DPAD mesh's alpha in s_RINameColor (0..255)
    float injuredAlpha;     // 0x70e9e0
    float stateCycle;       // UpdateState's literal 0.5: the grenade picture's frame time (three frames)
    uint32_t lowAmmoColour; // DAT_00710c68 (FUN_00216398's bytes 0, 0, 0xff, 0xff: B G R A)
    const char* textures[44];  // 0x4fe6b8: CHUDIconPanel::Load per index 1..0x2b (0: none)
};

struct HUDBusyLook {
    scene::Vec3 position{1.0f, -0.5f, 0.8f};  // s_BusyPos 0x724e50
    float orientation = 2.09439492f;          // s_BusyAngles 0x724e60
    float size = 1.0f;                        // s_BusySize 0x70e694
    float rotationSpeed = 3.0f;               // s_BusyRotation 0x70e698
    float fadeSpeed = 5.0f;                   // s_BusyFadeSpeed 0x70e69c
    render::Anchor anchor = render::Anchor::Right;
};

struct CHUDConfig {
    int ints[kHciIntCount];
    float floats[kHcfFloatCount];
    uint32_t colours[kHccColorCount];  // ZeroColor 0xAARRGGBB (the table's bytes B, G, R, A)
    render::Anchor anchors[kHwWidgetCount];
    // the training icons (CHUDIconPanelEx): LessonBase::AddIcon 0x1e18d38's SetCorners (left, top, right, bottom in
    // camera-relative units), CHUDIconPanelEx::Init's y scale (+0x60) and AddTrainingIcon 0x2f2430's depth (the
    // identity matrix moved 2 forward)
    float iconCorners[4];
    float iconYScale;
    float iconDepth;
    // the keyboard prompts over the training icons; scale: the keycap's size as a part of the icon's quad (the round
    // button's share of the 128 x 128 icon pictures)
    const HUDInputPrompt* inputPrompts;
    int inputPromptCount;
    float keyPromptScale;
    HUDCompassLook compass;
    HUDDesignatorLook designators;
    HUDDPadLook dpad;
    HUDGPSLook gps;
    HUDBusyLook busy{};

    int Int(THUDConfigInt i) const { return ints[i]; }
    float Float(THUDConfigFloat i) const { return floats[i]; }
    uint32_t Colour(THUDConfigColor i) const { return colours[i]; }
    render::Anchor AnchorOf(THUDWidget w) const { return anchors[w]; }

    static const CHUDConfig& Defaults();  // the original's tables
};

// HUDConfig: the table the widgets read (SetupUsingDefaults puts the defaults in).
CHUDConfig& HUDConfig();
void HUDConfigSetupUsingDefaults();

}  // namespace fsw::game
