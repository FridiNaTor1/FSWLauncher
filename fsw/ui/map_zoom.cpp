#include "ui/map_zoom.h"
#include "mmi/controller.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <string_view>

#include "bolt/bolt.h"
#include "main/level.h"
#include "main/cycle.h"
#include "import/pc/audio.h"
#include "interface/crc.h"
#include "mmi/audio.h"
#include "mmi/system.h"
#include "render/draw2d.h"
#include "sound/sound_engine.h"
#include "ui/ui_core.h"

namespace fsw {
namespace {
using namespace render;

void Rect(float x, float y, float w, float h, uint32_t colour) {
    DrawQuad2D(GetDisplay().list(), {}, x, y, x + w, y + h, 0, 0, 1, 1, colour);
}

void Image(TextureId id, float x, float y, float r, float opacity) {
    const auto* image = Textures().get(id);
    Material2D m;
    m.texture = id;
    m.texWidth = image->width;
    m.texHeight = image->height;
    DrawQuad2D(GetDisplay().list(), m, x-r, y-r, x+r, y+r, 0, 0, 1, 1,
               0xffffff | (uint32_t(opacity * 255) << 24));
}

// 0x170bc0. The guide closes from the viewport edges, then opens
// around the selected point as the next photograph grows.
void Guide(float close, float zoom, float dx, float dy) {
    const float scale = 1 - 0.75f * zoom;
    const float x = 320 + dx * zoom * close, y = 240 + dy * zoom * close;
    const float w = 320 * (1 + (scale - 1) * close), h = 240 * (1 + (scale - 1) * close);
    const float t = 3 + int((1 - zoom) * 5.8f);
    const uint32_t shade = uint32_t(70 * close) << 24;
    Rect(0, 0, x-w, 480, shade);
    Rect(x+w, 0, 640-x-w, 480, shade);
    Rect(x-w, 0, w*2, y-h, shade);
    Rect(x-w, y+h, w*2, 480-y-h, shade);
    for (float side : {-1.f, 1.f}) {
        Rect(x + side*w - (side < 0 ? t : 0), 0, t, 480, 0xffe2a032);
        Rect(0, y + side*h - (side < 0 ? t : 0), 640, t, 0xffe2a032);
    }
}

// MapZoomDrawLoadingText 0x171800 and 0x16f2e8. Five columns and rows,
// with a shear of 0.3 glyph widths from top to bottom.
void Loading(float intensity, float clock, float opacity, float offset = 0) {
    constexpr std::string_view glyphs = "ABCDEFGHIJKLMNOPQRSTUVWXYZ[";
    constexpr uint8_t rows[][5] = {
        {14,17,31,17,17},{30,17,30,17,30},{15,16,16,16,15},{30,17,17,17,30},
        {31,16,30,16,31},{31,16,30,16,16},{15,16,23,17,15},{17,17,31,17,17},
        {31,4,4,4,31},{7,2,2,18,12},{17,18,28,18,17},{16,16,16,16,31},
        {17,27,21,17,17},{17,25,21,19,17},{14,17,17,17,14},{30,17,30,16,16},
        {14,17,17,19,15},{30,17,30,18,17},{15,16,14,1,30},{31,4,4,4,4},
        {17,17,17,17,14},{17,17,17,10,4},{17,17,21,27,17},{17,10,4,10,17},
        {17,10,4,4,4},{31,2,4,8,31},{10,14,17,31,17}
    };
    std::string_view label = "LOADING";
    switch (CurrentLanguage) {
    case 3: label = "L[DT"; break;
    case 4: label = "CHARGEMENT EN COURS"; break;
    case 5: label = "CARGANDO"; break;
    case 6: label = "CARICAMENTO"; break;
    }
    const uint32_t alpha = uint32_t(intensity * 255) << 24;
    const uint32_t edge = uint32_t(opacity * 255) << 24 | 0xf0e6d2;
    const uint32_t fill = uint32_t(std::min(255.f, opacity * 1000)) << 24 | 0x443500;
    std::vector<Font::Vertex> vertices;
    for (int pass = 0; pass < 2; ++pass) {
        const uint32_t colour = alpha | (pass ? 0xf0e6d2 : 0);
        float x = 320 - (float(label.size()-1)*12.5f + 7)*0.5f - pass*2;
        for (char c : label) {
            auto index = glyphs.find(c);
            if (index != glyphs.npos) {
                for (int i = 0; i < 5; ++i) for (int j = 0; j < 5; ++j) {
                    if (!(rows[index][i] & (16 >> j))) continue;
                    const float l = x + 2*j - 0.6f*i, t = 398.f + offset - pass*2 + 3*i;
                    vertices.insert(vertices.end(), {{l,t,colour,0,0}, {l-.6f,t+3,colour,0,0}, {l+2,t,colour,0,0},
                        {l-.6f,t+3,colour,0,0}, {l+1.4f,t+3,colour,0,0}, {l+2,t,colour,0,0}});
                }
            }
            x += 12.5f;
        }
    }
    DrawTriangles2D(GetDisplay().list(), {}, vertices.data(), vertices.size());

    // 0x1712f8, the two rotating transfer indicators.
    if (opacity < .2f) return;
    Rect(497.92f,385+offset,49.92f,32.16f,edge);
    Rect(498.92f,386+offset,47.92f,30.16f,fill);
    const uint32_t square = (fill & 0xff000000) | 0x8a7a38;
    const float angle = std::fmod(clock * 7, 3.1415927f);
    for (float sign : {-1.f, 1.f}) {
        const float a = -sign * std::sin(angle) * .01f;
        const float x = (.8f + sign * std::cos(angle)*.017f)*640;
        const float y = 385 + offset + (std::max(0.f,a)+.009f)*480;
        const float w = (.03f+a)*640, h = (.03f+a)*480;
        Rect(x,y,w,h,edge);
        Rect(x+1,y+1,w-2,h-2,square);
    }
}

}  // namespace

// 0x16ef40. Keep these presentation sounds outside the mission cue
// selector. The loose releases supply the samples in the mapZoom bank.
void MapZoom::Play(unsigned index) {
    if (!samples) return;
    auto* sample = static_cast<MMI::AudioSample*>(MMI::GetBOLTMember(MMI::mmivideo_Ptr, 0x20003 + index));
    if (!sample || !sample->sound) return;
    const float gain = gfMMIAVolumeEffects * (index == 2 ? 1.f : .8f);
    if (sound[index] >= 0) MMI::StopSample(sound[index]);
    sound[index] = MMI::PlaySampleWithFlagsVolumeRatePriChain(sample, index == 1 ? 8 : 0, 0, gain, gain, 0, nullptr);
}

namespace {
// These cues belong to the loading display. Select their tracks locally,
// without consuming a mission sound roll or changing a shared selector.
std::unique_ptr<xact::Playback> MapCue(const char* name) {
    const auto* cue = pc::levelAudio().program(CalcLowerCRC(name));
    if (!cue || cue->sounds.empty()) return {};
    auto player = std::make_unique<xact::Playback>();
    player->startLocal(cue->sounds.front());
    return player;
}
}

// PC MapZoom::Init 0x101bf670. The shared sound bank becomes available
// after texture loading, which can already have advanced the display.
void MapZoom::StartBankAudio() {
    if (quick != Quick::No || !textures.front() || DoneZooming()) return;
    sequence = MapCue("mapZoom::zoomin_sequence");
    interference = MapCue("mapZoom::staticLoop");
    UpdateBankAudio(0);
}

void MapZoom::UpdateBankAudio(float seconds) {
    // 0x101beff0 requests one loop during guide closure and another
    // during zoom. 0x101bd690 stops the old controller on each change.
    if (stage && (fraction == 0 || seconds == 0)) {
        motor.reset();
        if (stage < 20 && stage % 4 == 1) motor = MapCue("mapZoom::zoomin_telemetry_loop");
        if (stage < 20 && stage % 4 == 3) motor = MapCue("mapZoom::zoomin_servo_loop");
    }
    auto update = [seconds](auto& player, float gain) {
        if (!player) return;
        gain *= gfMMIAVolumeEffects;
        for (auto& track : player->tracks)
            track.update(unsigned(std::lround(seconds * 1000)), {gain, gain});
    };
    update(sequence, 1);
    update(motor, 1);
    update(interference, staticIntensity);
    // MapZoom::Display 0x101c0000 feeds the two screen noise levels
    // back into the static loop for the next display update.
    const auto [line, grain] = NoiseLevels(stage ? 1.f : fraction);
    const float noiseLevel = .8f * (line + grain);
    staticIntensity = .5f * (staticIntensity + std::min(1.f, noiseLevel * noiseLevel));
}

MapZoom::~MapZoom() {
    ReleaseMap();
    RemoveNoiseTextures();
}

// CScreenNoise::RemoveNoiseTextures (0x2c2fc0) from MapZoom::Exit.
// The native MapZoom itself survives until the end of the mission.
void MapZoom::RemoveNoiseTextures() {
    if (noise) render::Textures().destroy(noise);
    if (lines) render::Textures().destroy(lines);
    noise = lines = 0;
}

void MapZoom::ReleaseMap() {
    for (auto id : textures) if (id) render::Textures().destroy(id);
    textures = {};
    StopSound();
}

// MapZoomStopPS2Sound (0x16f010). Stop only this map's handles in
// the shared native mixer. Other voices can belong to the mission.
void MapZoom::StopSound() {
    for (int& handle : sound) {
        if (handle >= 0) MMI::StopSample(handle);
        handle = -1;
    }
    sequence.reset();
    interference.reset();
    motor.reset();
    if (samples) {
        for (int i = 2; i >= 0; --i) MMI::FreeBOLTMember(MMI::mmivideo_Ptr, 0x20003 + i);
    }
    samples = false;
}

// CUIFunctionHelper::Reboot (0x1d2aa8), ExitMissionCallback (0x1cb428)
// and MapZoom::SetQuickLoad (0x170170). The network launch clears the
// quick flag and uses reason 4 even when coming from another mission.
MapZoom::Quick MapZoom::QuickLoad(int reason, bool fromShell, bool toShell, bool cooperative) {
    if (!reason || reason == 4) return Quick::No;
    if (toShell) return Quick::Shell;
    if (cooperative) return Quick::No;
    return !fromShell || reason == 1 || reason == 5 ? Quick::Mission : Quick::No;
}

bool MapZoom::Init(const PakView& pak) {
    if (quick != Quick::No) return true;
    MapZoomData data;
    if (!DecodeMapZoom(pak.MapZoomBlock(), data)) return false;
    targets = data.targets;
    for (size_t i = 0; i < textures.size(); ++i) {
        auto& image = data.images[i];
        textures[i] = render::Textures().create(image.width, image.height, std::move(image.levels));
    }
    // CScreenNoise 0x2c2dd8. Keep visual randomness out of the simulation.
    uint32_t grey[256];
    for (auto& v : grey) v = 0x80000000 | (rng() % 255)*0x10101;
    std::vector<uint32_t> pixels(256*256);
    for (auto& v : pixels) v = grey[rng() % 255];
    noise = render::Textures().create(256,256,{std::move(pixels)});
    std::vector<uint32_t> stripes(8);
    for (int y = 0; y < 8; ++y) stripes[y] = y < 4 ? 0x80202020 : 0x80606060;
    lines = render::Textures().create(1, 8, {stripes});
    samples = !pak.Pc() && MMI::mmivideo_Ptr;
    if (samples) {
        // 0x16ef40 loads the servo together with the two opening samples.
        for (int i = 0; i < 3; ++i) MMI::GetBOLTMember(MMI::mmivideo_Ptr, 0x20003 + i);
        Play(0);
        Play(1);
    }
    return true;
}

// MapZoom::Display 0x171e30 and 0x1719b0. ProgressUpdate clamps its
// elapsed time before applying twice the current phase rate.
void MapZoom::Advance(float seconds) {
    if (stage >= 22) {
        if (noise || lines) RemoveNoiseTextures();
        return;
    }
    if (seconds <= 0) return;
    if (!doneLoading) seconds = std::clamp(seconds, .001f, .05f);
    indicatorSeconds += std::min(seconds, .05f);
    // FeedbackPanel::UpdateAndRender (0x15b190) accumulates time even
    // with an empty message buffer. The map animation counts toward it.
    feedbackSeconds += seconds;
    if (quick != Quick::No) return;
    constexpr float rates[] = {2.25f, 2.f, 1.75f, 1.25f};
    float rate = stage ? rates[(stage - 1) % 4] : .75f;
    // Stage 20 holds the last image until SetDoneLoading. Stage 21
    // runs on mission time and shares the same noise generator.
    // 0x1719b0 starts the servo on the first update of guide closure.
    if (stage < 20 && stage % 4 == 1 && fraction == 0) Play(2);
    if (stage == 20) {
        // 0x172490 stops the audio as soon as loading completes, before
        // advancing the final map, which can remain up for several frames.
        if (doneLoading) StopSound();
        rate = !doneLoading ? .001f : shortened ? 3.f : 100.f;
    }
    if (stage == 21) rate = .35f;
    const float step = seconds * 2 * rate;
    // CScreenNoise::Enable and Render (0x2c2a10, 0x2c2ad8).
    // Keep the generator local to the display so frame timing cannot
    // change the mission's random sequence.
    auto random = [this] { return float(rng() & 0x3fff) / 16383.f; };
    if (duration > 0) {
        duration -= seconds;
        peak = .1f + .4f * random();
        if (duration <= 0) delay = .2f + 1.8f * random();
    } else {
        peak = 0;
        delay -= seconds;
        if (delay < 0) duration = .1f + .3f * random();
    }
    shift = random();
    frequency = 3 + 12 * random();
    scroll -= (1 + 7 * random()) * seconds;
    jitter = .12f + .05f * (std::sin(elapsed*7.324f) + std::sin(elapsed*12.21f*5.23f)) + .02f * random();
    if (sequence || interference) UpdateBankAudio(seconds);
    fraction += step;
    elapsed += step;
    if (fraction > 1) {
        fraction = 0;
        ++stage;
        if (shortened && stage == 16) stage = 20;
        if (stage == 21) ReleaseMap();
    }
}

void MapZoom::Display(bool hideLoading) const {
    using namespace render;
    auto& d = GetDisplay();
    d.BeginFrame();
    ui::DrawSideBars(d.list());  // Port: the 4:3 picture's side bars in dark gray
    if (quick != Quick::No) {
        // 0x17203c. The shell fills the screen, while a mission uses
        // the cleared display and raises both elements by 42 pixels.
        if (quick == Quick::Shell) Rect(0, 0, 640, 480, 0xff282100);
        Loading(1, indicatorSeconds, std::min(1.f, float(feedbackSeconds * 2)),
                quick == Quick::Mission ? -42.f : 0.f);
        d.EndFrame();
        return;
    }
    const float fade = stage ? 1 : fraction;
    if (!stage) {
        Image(textures[0],320,240,320,fade);
    } else if (DoneZooming()) {
        Image(textures[shortened ? 4 : 5],320,240,320,1);
    } else {
        const int i = (stage - 1) / 4, phase = (stage - 1) % 4;
        const float dx = (targets[i].x-.5f)*640, dy = (targets[i].y-.5f)*640;
        if (phase < 2) {
            Image(textures[i],320,240,320,1);
            Guide(phase ? 1 : fraction,1,dx,dy);
        } else if (phase == 2) {
            const float t = fraction;
            Image(textures[i],320-4*dx*t,240-4*dy*t,320*(1+3*t),1);
            Image(textures[i+1],320+dx*(1-t),240+dy*(1-t),320*(.25f+.75f*t),1);
            Guide(1,1-t,dx,dy);
        } else {
            Image(textures[i+1],320,240,320,1);
        }
    }
    if (!hideLoading) Loading(stage ? .75f : 1.f, indicatorSeconds, fade);
    DrawNoise(fade);
    d.EndFrame();
}

std::array<float,2> MapZoom::NoiseLevels(float fade) const {
    // Shortened loads brighten the interference during the final hold
    // and remove the extra intensity in the first third of the fade.
    float boost = 0;
    if (shortened && doneLoading)
        boost = stage == 20 ? fraction : std::max(0.f, 1 - 3 * fraction);
    const float lineAlpha = std::min(1.f, (.1f + .89f * jitter) * fade + boost + peak);
    const float noiseAlpha = std::min(1.f, (.15f + .35f * jitter) * fade + .5f * (boost + peak));
    return {lineAlpha, noiseAlpha};
}

void MapZoom::DrawNoise(float fade) const {
    using namespace render;
    auto& d = GetDisplay();
    Material2D grain;
    grain.sampler.wrapU = grain.sampler.wrapV = Wrap::Repeat;
    grain.texture = lines;
    grain.texWidth = 1;
    grain.texHeight = 8;
    const auto [lineAlpha, noiseAlpha] = NoiseLevels(fade);
    DrawQuad2D(d.list(), grain, 0, 0, 640, 480, 0, scroll, 1, scroll + frequency,
               0xffffff | (uint32_t(lineAlpha * 255) << 24));
    grain.texture = noise;
    grain.texWidth = grain.texHeight = 256;
    DrawQuad2D(d.list(), grain, 0, 0, 640, 480, shift, 0, shift + 2.5f, 1.875f,
               0xffffff | (uint32_t(noiseAlpha * 255) << 24));
}

bool MapZoom::ProgressUpdate(bool hideLoading) {
    if (quick == Quick::No && !textures.front()) return true;
    if (MMI::WillPresent()) Display(hideLoading);
    if (!MMI::WaitVSync()) return false;
    // one VBlank of elapsed time: 20 ms PAL, 16 / 17 ms NTSC
    const uint32_t ms = MMI::VBlankStepMs();
    Advance(float(double(ms) / 1000.0));
    nextUpdate = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    return true;
}

bool MapZoom::Poll() {
    // The developer sweep compares absolute VBlanks across hosts. Keep
    // the explicit loading frames and omit wall-clock refreshes during I/O.
    if (cycle::shell) return true;
    return (quick == Quick::No && !textures.front()) || std::chrono::steady_clock::now() < nextUpdate || ProgressUpdate();
}

bool MapZoom::Finish(bool waitForPeer) {
    if (quick == Quick::No && !textures.front()) return true;
    // FUN_0016cb80 / FUN_0016ccd0. No additional hold after a zoom.
    while (!DoneZooming() || WaitingForFeedback())
        if (!ProgressUpdate()) return false;
    // CNetManager::UpdateInGame 0x22bb48 releases stage 20 only when
    // the two peers have synchronized. Keep refreshing the last map.
    if (waitForPeer && quick == Quick::No) return true;
    SetDoneLoading();
    if (quick != Quick::No) {
        stage = 22;
        return true;
    }
    while (stage == 20) if (!ProgressUpdate()) return false;
    return true;
}

void MapZoom::DrawFade() const {
    if (stage != 21) return;
    const float fade = 1 - fraction;
    Loading(.75f * fade, indicatorSeconds, fade);
    DrawNoise(fade);
}

}  // namespace fsw
