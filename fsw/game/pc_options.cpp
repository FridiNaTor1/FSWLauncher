#include "game/pc_options.h"

#include "platform/settings_ini.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace fsw::game {

PcOptions& Options() {
    static PcOptions o;
    return o;
}

namespace {
std::optional<SessionGameplay> ownGameplay;  // the player's values while a co-op session plays with the host's
void Apply(PcOptions& o, const SessionGameplay& g) {
    o.stressedVoices = g.stressedVoices, o.fasterAiAwareness = g.fasterAiAwareness, o.bodyLimit = g.bodyLimit;
}
}  // namespace

SessionGameplay Gameplay(const PcOptions& o) { return {o.stressedVoices, o.fasterAiAwareness, o.bodyLimit}; }

unsigned EncodeGameplay(const SessionGameplay& g) {
    return (g.stressedVoices ? 1u : 0u) | (g.fasterAiAwareness ? 2u : 0u) | (g.bodyLimit ? 4u : 0u);
}

std::optional<SessionGameplay> DecodeGameplay(unsigned bits) {
    if (bits > 7) return std::nullopt;  // a newer build's option this one does not have: not the same game
    return SessionGameplay{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0};
}

void TakeHostGameplay(const SessionGameplay& host) {
    if (!ownGameplay) ownGameplay = Gameplay(Options());
    Apply(Options(), host);
}

void RestoreOwnGameplay() {
    if (!ownGameplay) return;
    Apply(Options(), *ownGameplay);
    ownGameplay.reset();
}

bool HostGameplayActive() { return ownGameplay.has_value(); }

void SetPreferredOptions(PcOptions options, bool online) {
    if (online || ownGameplay) {
        ownGameplay = Gameplay(options);
        Apply(options, Gameplay(Options()));
    }
    Options() = options;
}

PcOptions SavedOptions() {
    PcOptions o = Options();
    if (ownGameplay) Apply(o, *ownGameplay);
    return o;
}

void PcOptions::Projection(float* fovRadians, float* zoomX, float* zoomY) const {
    constexpr float kCamera = 1.3962634f;  // CCameraManagerImp::Setup's SetZoom: 80 degrees
    constexpr float kDegree = 0.017453292f, kPs2X = 1.1f, kPs2Y = 1.07f;
    const int degrees = std::clamp(fieldOfView, kMinFieldOfView, kMaxFieldOfView);
    *fovRadians = kCamera;
    if (degrees <= kPs2FieldOfView) {  // the PS2 picture, SetProjMatrix's own scales
        *zoomX = kPs2X, *zoomY = kPs2Y;
        return;
    }
    *zoomX = *zoomY = 1.0f;
    if (degrees > kPcFieldOfView) {  // wider than the PC: the camera itself
        *fovRadians = float(degrees) * kDegree;
        return;
    }
    if (degrees == kPcFieldOfView) return;  // the PC picture
    // between: the x scale that shows `degrees` across, the y scale going from the PS2's ratio to the PC's square one
    const float half = std::tan(kCamera * 0.5f);
    const float ps2 = 2.0f * std::atan(half / kPs2X);
    const float t = (float(degrees) * kDegree - ps2) / (kCamera - ps2);
    *zoomX = half / std::tan(float(degrees) * kDegree * 0.5f);
    *zoomY = *zoomX * (kPs2Y / kPs2X + (1.0f - kPs2Y / kPs2X) * t);
}

// CSettings +0x280..291. The port's fog, distance and HUD switches are independent.
void PcOptions::setQuality(Quality value) {
    if (value == Quality::Custom) return;
    shadows = value == Quality::High ? ShadowDetail::High :
              value == Quality::Medium ? ShadowDetail::Low : ShadowDetail::Off;
    environmentHigh = value != Quality::Low;
    characterDetail = environmentHigh ? CharacterDetail::High : CharacterDetail::Low;
    textureDetail = value == Quality::High ? TextureDetail::Normal :
                    value == Quality::Medium ? TextureDetail::Lower : TextureDetail::Lowest;
    bloom = dynamicLights = value == Quality::High;
}

Quality PcOptions::quality() const {
    auto preset = *this;
    for (auto q : {Quality::Low, Quality::Medium, Quality::High}) {
        preset.setQuality(q);
        if (*this == preset) return q;
    }
    return Quality::Custom;
}

const char* TextureDetailName(TextureDetail t) {
    return t == TextureDetail::Lowest ? "lowest" : t == TextureDetail::Lower ? "lower" : "normal";
}

const char* HudAspectName(HudAspect a) {
    switch (a) {
    case HudAspect::Ratio16x9: return "16:9";
    case HudAspect::Ratio16x10: return "16:10";
    case HudAspect::Screen: return "screen";
    default: return "4:3";
    }
}

const char* DrawDistanceName(DrawDistance d) { return d == DrawDistance::Pc ? "pc" : "ps2"; }
const char* ShadowDetailName(ShadowDetail s) {
    return s == ShadowDetail::Low ? "low" : s == ShadowDetail::Off ? "off" : "high";
}
const char* CharacterDetailName(CharacterDetail c) {
    return c == CharacterDetail::Low ? "low" : c == CharacterDetail::Highest ? "highest" : "high";
}

const char* PcArtName(PcArt a) { return a == PcArt::On ? "on" : a == PcArt::Off ? "off" : "auto"; }

PcOptions ReadOptions(const ini::Document& doc) {
    PcOptions o;
    auto flag = [&](const char* key, bool& out, const char* section = "graphics") {
        if (const std::string* v = doc.find(section, key)) {
            if (*v == "1" || ini::lower(*v) == "on" || ini::lower(*v) == "true") out = true;
            else if (*v == "0" || ini::lower(*v) == "off" || ini::lower(*v) == "false") out = false;
        }
    };
    auto pick = [&](const char* key, auto& out, auto nameOf, int count) {
        if (const std::string* v = doc.find("graphics", key)) {
            const std::string l = ini::lower(*v);
            for (int i = 0; i < count; ++i) {
                using E = std::remove_reference_t<decltype(out)>;
                if (l == nameOf(E(i))) out = E(i);
            }
        }
    };
    flag("level_fog", o.levelFog);
    pick("draw_distance", o.drawDistance, DrawDistanceName, 2);
    pick("shadows", o.shadows, ShadowDetailName, 3);
    pick("character_detail", o.characterDetail, CharacterDetailName, 3);
    pick("hud_aspect", o.hudAspect, HudAspectName, 4);
    flag("bloom", o.bloom);
    flag("dynamic_lights", o.dynamicLights);
    flag("original_menu_art", o.originalMenuArt);
    pick("texture_detail", o.textureDetail, TextureDetailName, 3);
    flag("stressed_voices", o.stressedVoices, "extras");
    flag("lasting_bullet_holes", o.lastingBulletHoles, "extras");
    flag("touch_hints", o.touchHints, "extras");
    flag("visible_flies", o.visibleFlies, "extras");
    if (const std::string* v = doc.find("extras", "pc_art")) {
        const std::string l = ini::lower(*v);
        if (l == "on" || l == "1") o.pcArt = PcArt::On;
        else if (l == "off" || l == "0") o.pcArt = PcArt::Off;
        else if (l == "auto") o.pcArt = PcArt::Auto;
    }
    if (const std::string* v = doc.find("extras", "start_film")) o.startFilm = StartFilmFrom(ini::lower(*v));
    flag("burning_buildings", o.burningBuildings, "extras");
    flag("faster_ai_awareness", o.fasterAiAwareness, "extras");
    flag("body_limit", o.bodyLimit, "extras");
    if (const std::string* v = doc.find("graphics", "field_of_view")) {
        char* end = nullptr;
        const long degrees = std::strtol(v->c_str(), &end, 10);
        if (end != v->c_str() && *end == 0)
            o.fieldOfView = int(std::clamp<long>(degrees, PcOptions::kMinFieldOfView, PcOptions::kMaxFieldOfView));
    }
    if (auto* v = doc.find("graphics", "environment_detail")) o.environmentHigh = ini::lower(*v) != "low";
    return o;
}

void WriteOptions(const PcOptions& o, ini::Document& doc) {
    doc.set("graphics", "level_fog", o.levelFog ? "1" : "0");
    doc.set("graphics", "draw_distance", DrawDistanceName(o.drawDistance));
    doc.set("graphics", "shadows", ShadowDetailName(o.shadows));
    doc.set("graphics", "hud_aspect", HudAspectName(o.hudAspect));
    doc.set("graphics", "character_detail", CharacterDetailName(o.characterDetail));
    doc.set("graphics", "dynamic_lights", o.dynamicLights ? "1" : "0");
    doc.set("graphics", "texture_detail", TextureDetailName(o.textureDetail));
    doc.set("graphics", "environment_detail", o.environmentHigh ? "high" : "low");
    doc.set("graphics", "bloom", o.bloom ? "1" : "0");
    doc.set("graphics", "original_menu_art", o.originalMenuArt ? "1" : "0");
    doc.set("extras", "stressed_voices", o.stressedVoices ? "1" : "0");
    doc.set("extras", "lasting_bullet_holes", o.lastingBulletHoles ? "1" : "0");
    doc.set("graphics", "field_of_view", std::to_string(o.fieldOfView));
    doc.set("extras", "visible_flies", o.visibleFlies ? "1" : "0");
    doc.set("extras", "touch_hints", o.touchHints ? "1" : "0");
    doc.set("extras", "pc_art", PcArtName(o.pcArt));
    doc.set("extras", "start_film", StartFilmName(o.startFilm));
    doc.set("extras", "burning_buildings", o.burningBuildings ? "1" : "0");
    doc.set("extras", "faster_ai_awareness", o.fasterAiAwareness ? "1" : "0");
    doc.set("extras", "body_limit", o.bodyLimit ? "1" : "0");
}

}  // namespace fsw::game
