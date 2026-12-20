#pragma once
// The UI's configuration from the level's "ui.ini" (C:/FSW/FSW/UI/UIConfig.cpp, SLES_531.14).
//   the statics           gp-0x75fc.. (0x70e4f4: s_UIOpt, s_Size, s_MinHorizSpeed, ...; their .data values are the
//                         defaults) and the ZeroColors at 0x710948.. (set by the file's static initialiser
//                         FUN_001f0240(1, 0xffff), stored B, G, R, A)
//   IsUIOpt 0x1eda10      (option & s_UIOpt) != 0
//   FUN_001eda20          the reader: ZeroFile("ui.ini"), ReadSectionToken per token. [Cursor] ShowRayhitVectors,
//                         FreeRoaming, MinHorizSpeed, HorizSpeedFactor, MinVertSpeed, VertSpeedFactor and Size are a
//                         chain: the first one not read ends the reader (nothing after it is read). The other
//                         [Cursor] tokens are read one by one (a value not read keeps the default). Then [Arrow]
//                         ArrowWidth / ArrowHeight / ArrowHoverDist are the next chain, which gates everything after
//                         it ([LiveMarkers], [Icon], [Text], [Targeting], ...). Colours are read " = %d, %d, %d, %d"
//                         (R, G, B, A in the file)
//   FUN_001f0208          GameFeature::PostLoadAdd(0x1094, ...) from the static initialiser: the reader runs once
//                         (the flag gp-0x51ac is never cleared), at the first level's GameFeature::PostLoadAll
// The port reads the [Cursor], [Arrow] and [LiveMarkers] sections (the movement cursor's); the later sections belong
// to the widgets that use them (HUD / targeting tasks) and join this reader with them.
#include <cstdint>

#include "scene/scene_math.h"

namespace fsw::game {

struct UIConfig {
    uint32_t uiOpt = 0x20a9;            // s_UIOpt 0x70e4f4
    bool showRayhitVectors = false;     // 0x70e4f9
    float size = 2.0f;                  // s_Size 0x70e4fc ([Cursor] Size: the cursor mesh's scale)
    float minHorizSpeed = 0.5f;         // 0x70e500
    float horizSpeedFactor = 4.0f;      // 0x70e504
    float minVertSpeed = 0.5f;          // 0x70e508
    float vertSpeedFactor = 2.0f;       // 0x70e50c
    bool freeRoaming = false;           // s_bFreeRoaming 0x70e510
    float maxCursorDist = 50.0f;        // 0x70e514
    float outOfSightDist = 2.5f;        // 0x70e518
    float deadOrInjuredRadius = 2.0f;   // 0x70e51c
    float cursorInteractDist = 1.5f;    // 0x70e520
    float minCamDist = 1.0f;            // 0x70e524
    float cursorBoundary = 0.8f;        // 0x70e528
    float cursorFactor = 1.0f;          // 0x70e52c
    float cursorMaxPush = 6.0f;         // 0x70e530
    float offscreenBoundary = 0.8f;     // 0x70e534
    float stickyCursorScale = 0.5f;     // 0x70e538
    float cursorWidth = 0.5f;           // 0x70e53c
    float cursorRotSpeed = 9.0f;        // 0x70e540
    float cursorFadeInSpeed = 2.0f;     // 0x70e544
    float cursorFadeOutSpeed = 2.0f;    // 0x70e548
    float cursorInactiveAlpha = 0.3f;   // 0x70e54c
    float cursorTrailDecay = 10.0f;     // 0x70e550
    float arrowWidth = 2.0f;            // 0x70e554
    float arrowHeight = 2.0f;           // 0x70e558
    float arrowHoverDist = 0.5f;        // 0x70e55c
    float leaveBehindWidth = 1.0f;      // 0x70e560
    float leaveBehindHeight = 1.25f;    // 0x70e564
    float liveMarkWidth = 1.0f;         // 0x70e568
    float liveMarkHeight = 1.0f;        // 0x70e56c
    float liveMarkHoverDist = 0.0f;     // 0x70e570
    // ZeroColors as the original stores them: B | G << 8 | R << 16 | A << 24
    uint32_t cursorFgColor = 0xffff9c0e;      // 0x710948
    uint32_t cursorBgColor = 0xc8c8c8c8;      // 0x710950
    uint32_t cursorHitColor = 0xffe20c0c;     // 0x710958
    uint32_t cursorErrColor = 0xffe20c0c;     // 0x710960
    uint32_t cursorMeshFgColor = 0xff00ff00;  // 0x710968
    uint32_t targetYesColor = 0xff00ff00;     // 0x710970
    uint32_t targetNoColor = 0xffff0000;      // 0x710978
    uint32_t exitYesColor = 0xff00ff00;       // 0x710980
    uint32_t exitNoColor = 0xffff0000;        // 0x710988
    uint32_t cursorMeshBgColor = 0xc8c8c8c8;  // 0x7109a0
    uint32_t liveMarkColor = 0xffffff00;      // 0x7109a8
    uint32_t liveMarkTLColor = 0xffff0000;    // 0x7109b0
    uint32_t riNameColor = 0xffffffff;        // 0x710a00 s_RINameColor (the role names; CUICompass's marks / letters)
    // [RoleIndicators] (the team / soldier designators, CHUDDesignator / CHUDDesignatorVis)
    float riOffset = 1.7f;              // gp-0x74f0 0x70e600 RIOffset
    float riNameOffset = 0.5f;          // 0x70e604 s_RINameOffset: the name's point above the soldier
    int riTriHeight = 8;                // 0x70e608 s_RITriHeight: the arrow's length (2D pixels)
    int riTriHalfWidth = 8;             // 0x70e60c s_RITriHalfWidth
    int riSeparation = 4;               // 0x70e610 s_RISeparation: arrow to name

    // [Icon] camera-relative cursor mesh settings.
    float meshIconSize = 3.0f;
    float meshIconFadeSpeed = 2.0f;
    scene::Vec3 meshIconPos{1.0f, -0.25f, -0.3f};
    scene::Vec3 meshIconAngles;

    bool IsUIOpt(uint32_t option) const { return (option & uiOpt) != 0; }
    bool Read();  // FUN_001eda20 on the current level's memory files; false where the original returns 0

    static UIConfig* Get();
    // FUN_001f0208: the reader once per run (the original's flag); Reset clears the flag for the tests
    static void PostLoad();
    static void ResetForTests();
};

}  // namespace fsw::game
