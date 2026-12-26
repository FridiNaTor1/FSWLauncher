#pragma once
// QoL (not in the PS2 original): the graphics settings of the PC version (FSW.dll 2004-10-07, the Options ->
// Advanced video menu) and the port's level fog switch, as options in fsw.ini [graphics]. Every option's default is
// the PS2 build's behaviour; the PC's levels are selectable. The values feed the original's own code paths (the PC's
// own branches where the PC has them): notes/RE.md "PC vs PS2 detail settings".
//
// The PC version keeps them in CSettings (applied copies +0x25c..+0x26d, the menu's working copies +0x280..+0x291,
// the preset +0x294: Low 0 / Medium 1 / High 2 / Custom 3, FUN_1019f970 / FUN_101a0780; applied by FUN_101a04f0):
//   +0x25c Shadows (0 Off, 1 Low, 2 High)       Render_Xbox FUN_101642f0: the stencil shadow pass only when != 0;
//                                                CHuman::UpdateHuman 0x10051fa0: 1 -> the low shadow LODs always
//   +0x260 Character detail (0 Low, 1 High)     CHuman::UpdateHuman: 0 -> the far body / head LOD always
//   +0x264 Environment detail (0 Low, 1 High)   CLODObject::Update 0x10045bd0: 0 -> half the LOD distance
//   +0x268 Texture detail (0 Lowest .. 2 Normal) the device's mip skip (DAT_10737ec8 +0xc)
//   +0x26c Bloom (bool)                          ProcessBloomInfo 0x101e2ec0: CScreenBloom off when 0
//   +0x26d (bool, High preset only)              Render_Xbox: DynamicLightsControl, point lights in FUN_1045ded0
// PC High = the PS2 build for every switch the port has (the PS2 code has no such settings).
#include "dev_switch.h"
#include "intro/start_film.h"
#include <optional>
#include <string>

namespace fsw::ini {
struct Document;
}

namespace fsw::game {

enum class DrawDistance { Ps2 = 0, Pc = 1 };          // the culling / projection far distance
enum class ShadowDetail { High = 0, Low = 1, Off = 2 };  // High = PS2 = PC High
enum class HudAspect { Ratio4x3, Ratio16x9, Ratio16x10, Screen };
enum class CharacterDetail { High = 0, Low = 1, Highest = 2 };

enum class Quality { Low, Medium, High, Custom };
enum class TextureDetail { Lowest, Lower, Normal };
// "PC art" (owner 2026-12-15): Auto = on when the install has the PC release's data (a PC install, or one upgraded
// with it), else off; On / Off whatever the install
enum class PcArt { Auto = 0, On = 1, Off = 2 };

struct PcOptions {
    // Level fog (owner request): off skips the level's linear viewport fog (RenderViewport's fog row) only; the fog of
    // war and the full-screen effects stay.
    bool levelFog = true;
    // PS2: g_PS2farPlane (RunLevel: aFarPlane[level + 1], 160 m in training) for the projection and the scene's
    // culling. PC: the camera's own far distance (the sky's VisibilityRange, 1500 m in training): the PC's
    // ZeroCamera::SetFrustum 0x10401390 builds the projection from it, the PS2 build replaced it by g_PS2farPlane.
    DrawDistance drawDistance = DrawDistance::Ps2;
    ShadowDetail shadows = ShadowDetail::High;
    // High: the distance LODs (3 / 6 / 2 m scaled by the zoom, the PS2 and PC High). Low: the PC's Low (the far LOD
    // at every distance). Highest: the nearest LOD at every distance (the original's own far distances 3e6 / 6e6 /
    // 2e6 that CHuman::UpdateHuman uses while CSceneManager +0x1d says so).
    CharacterDetail characterDetail = CharacterDetail::High;
    // HUD panels: 4:3 like the original by default; the Vita's small screen uses the whole width (owner 2026-12-15).
#ifdef __vita__
    HudAspect hudAspect = HudAspect::Screen;
#else
    HudAspect hudAspect = HudAspect::Ratio4x3;
#endif
    bool bloom = true;  // off: the PC's Low / Medium (CScreenBloom disabled whatever the level's BloomInfo says)

    // QoL (owner 2026-12-15): the installs' own menu pictures instead of the port's remade crisp ones
    // (ui/our_art.h RemadeArt, notes/UI_REMAKE.md). Off by default.
    bool originalMenuArt = false;

    bool environmentHigh = true;
    TextureDetail textureDetail = TextureDetail::Normal;
    bool dynamicLights = true;

    // "PC extras" (fsw.ini [extras], not part of the quality presets). Stressed voices: the PC build's sound bank lookup
    // for CAIVOSubscriber::ChooseStressedCue (FSW.dll CSoundBank::FindCueIndex 0x102e3970 searches the bank's cue
    // list; the PS2 build's 0x165738 always returns -1, so the PS2 only ever plays "_normal"). Off: the PS2 lookup.
    bool stressedVoices = true;
    // Lasting bullet holes (QoL beyond both builds): CreateScorchMark's slot is made without its fading flag (the
    // CScorchmark state that both builds' Update / RenderBuffered already handle: full alpha, kept until the 200-slot
    // ring reuses it). Off: the original 5 s fade of the PS2 and PC builds.
    bool lastingBulletHoles = true;
    // Visible flies: FSW.dll CFly::RenderAll 0x101d15f0 draws every fly of the swarms (over bodies, rubbish) as a dark
    // point fading in over 5 s; the PS2 build's 0x2ba7d8 only moves the swarm's sound. On by default (owner
    // 2026-12-15); off: the PS2 build.
    bool visibleFlies = true;
    // Burning buildings (better than the original, owner 2026-12-15): Chapter1_2's OnActivateParticles 0x1e2f338
    // (fire_structure_large / _medium at LC_Fire_Structure_Large_01..03) waits for TR_OpeningOver, whose only setter
    // in the level data is the end of the last clip (C_ChapterTwo_DeathAbove), which never comes: the mission loads
    // Chapter2_1 at that clip's pause, so no build ever shows the fires. On: the fires start when the opening (the
    // Apache strike, C_ChapterTwo_BombsAway) is over, as the trigger's name and OnWaitASec say. Drawing only (the
    // effects random stream; CreateEffect, not a physical effect: no trace or AI reads it).
    bool burningBuildings = true;
    // Faster AI awareness (gameplay, owner 2026-12-15; off = the original): CAIResourceManager::RequestResource
    // 0x2a0bc0 grants every request while the original's own switch (gp-0x6b07, 0x70efe9) is clear. Both builds ship
    // with it set: one actor per ring and frame looks for new contacts (resource 0), reports pressure (3) and its
    // cover (1), about 1.2 s per actor with 60 actors. On: every actor every tick, on both sides. Part of the co-op
    // content version.
    bool fasterAiAwareness = false;
    // Body limit (slow devices): the PS2 rule, CRagdoll::Setup 0x14ba08 -> IsOkToCreateRagDoll 0x14ded0 /
    // DeleteOldestRagDoll 0x14dee0 (the oldest dead body leaves the physics world and keeps its pose), at the PC's
    // count (15, CRagdoll::Setup 0x100a02b0). Off: no limit (every body stays simulated). Frozen bodies no longer
    // stop rays or take impulses, so it is part of the co-op content version.
#ifdef __vita__
    bool bodyLimit = true;
#else
    bool bodyLimit = fsw::Handheld();
#endif
    // QoL: the picture's horizontal field of view at 4:3, in degrees (wider screens add to the sides as before). Both
    // builds' cameras are 80 degrees (CCameraManagerImp::Setup: SetZoom(1.3962634, ...)), but the PS2 port's
    // XBVideo::SetProjMatrix 0x404198 scales the projection by 1.1 in x and 1.07 in y (the TV overscan margin), so a
    // PS2 shows 2 atan(tan 40 / 1.1) = 74.7 degrees; the PC's FSW.dll draws the camera as it is (80; the real PC
    // next to PCSX2: 0.90 / 0.93 of the PS2's sizes in side-by-side captures). 75 = the PS2 exactly, 80 = the PC exactly,
    // above that the camera itself widens. Drawing only: no game logic reads the projection (the picking, culling,
    // designators and HUD markers follow the video camera).
    static constexpr int kPs2FieldOfView = 75, kPcFieldOfView = 80, kMinFieldOfView = 75, kMaxFieldOfView = 105;
    int fieldOfView = kPcFieldOfView;
    // the video camera for fieldOfView: ZeroCamera's angle (radians) and SetProjMatrix's x / y scales
    void Projection(float* fovRadians, float* zoomX, float* zoomY) const;
    // PC art (owner 2026-12-15, notes/ASSETS.md section 10): what the PC build draws that the PS2 build does not, on
    // every level the install has. (1) Window reflections: the "evm_" materials' environment map (the windows'
    // EVM_texture_*; both releases' paks have it, only FSW.dll's PSH_T1_*_Env draws it: base x environment at the
    // reflection, added). (2) The PC-only props (the PC's own extra scenery, game/pc_art.h): shown on PC levels, hidden
    // with Off. Neither changes gameplay (collision, cover and navigation are the PS2 data on every install).
    PcArt pcArt = PcArt::Auto;
    // On the touch screen the lessons show what to touch (ui/touch_hints.h, Controls > "Touch hints")
    bool touchHints = true;
    // The films before the title: the port's own (engine/intro), the publisher's and the studio's logos, or none
    StartFilm startFilm = StartFilm::New;

    void setQuality(Quality value);
    Quality quality() const;
    bool operator==(const PcOptions& o) const {
        return levelFog == o.levelFog && drawDistance == o.drawDistance && shadows == o.shadows &&
               characterDetail == o.characterDetail && bloom == o.bloom && hudAspect == o.hudAspect &&
               environmentHigh == o.environmentHigh && textureDetail == o.textureDetail && dynamicLights == o.dynamicLights &&
               stressedVoices == o.stressedVoices && lastingBulletHoles == o.lastingBulletHoles &&
               visibleFlies == o.visibleFlies && burningBuildings == o.burningBuildings &&
               fasterAiAwareness == o.fasterAiAwareness && bodyLimit == o.bodyLimit && fieldOfView == o.fieldOfView &&
               pcArt == o.pcArt &&
               originalMenuArt == o.originalMenuArt && touchHints == o.touchHints &&
               startFilm == o.startFilm;
    }
};

// The options in use (the runtime loads them from fsw.ini at start; the options page changes them).
PcOptions& Options();

// The gameplay options in the co-op content version (fsw::ContentVersion): they change the simulation, so both
// players of a co-op session must play with the same values. Their defaults differ by platform (the body limit is on
// on the Vita / Android), so a co-op room plays with the HOST's values: the host advertises them in the room (",go=N"
// before ",cv="), the guest takes them at the session's start (TakeHostGameplay) and gets its own back when the session
// ends (RestoreOwnGameplay). Real content differences (level data, cinematics, patches) are still refused.
struct SessionGameplay {
    bool stressedVoices = true, fasterAiAwareness = false, bodyLimit = false;
    bool operator==(const SessionGameplay&) const = default;
};
SessionGameplay Gameplay(const PcOptions& o);
unsigned EncodeGameplay(const SessionGameplay& g);  // bit 0 stressed voices, 1 faster AI awareness, 2 body limit
std::optional<SessionGameplay> DecodeGameplay(unsigned bits);
// The guest: keep the player's own values (once) and play with the host's until RestoreOwnGameplay
void TakeHostGameplay(const SessionGameplay& host);
void RestoreOwnGameplay();
bool HostGameplayActive();
// Both peers edit and save their own preferences. Keep the agreed
// simulation values until the session ends, including on a reset.
PcOptions SavedOptions();
void SetPreferredOptions(PcOptions options, bool online);

// fsw.ini [graphics]: level_fog = 1 | 0, draw_distance = ps2 | pc, shadows = high | low | off, character_detail =
// high | low | highest, bloom = 1 | 0, hud_aspect = 4:3 | 16:9 | 16:10 | screen, original_menu_art = 0 | 1,
// field_of_view = 75..105 (degrees); [extras] stressed_voices = 1 | 0, lasting_bullet_holes = 1 | 0,
// visible_flies = 1 | 0, burning_buildings = 1 | 0, faster_ai_awareness = 0 | 1, body_limit = 0 | 1,
// pc_art = auto | on | off, start_film = new | original | off.
// A missing or unknown value keeps the default.
PcOptions ReadOptions(const ini::Document& doc);
void WriteOptions(const PcOptions& o, ini::Document& doc);

const char* TextureDetailName(TextureDetail t);
const char* HudAspectName(HudAspect a);
const char* DrawDistanceName(DrawDistance d);
const char* ShadowDetailName(ShadowDetail s);
const char* CharacterDetailName(CharacterDetail c);
const char* PcArtName(PcArt a);
// The PC art in use: On, or Auto with `pcData` (the install has the PC release's levels: fsw::pc::installed())
inline bool PcArtOn(const PcOptions& o, bool pcData) { return o.pcArt == PcArt::On || (o.pcArt == PcArt::Auto && pcData); }

}  // namespace fsw::game
