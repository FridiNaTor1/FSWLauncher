#include "ui/map_zoom.h"
#include "mmi/controller.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <string_view>
#include <utility>

#include "bolt/bolt.h"
#include "game/pc_options.h"
#include "main/level.h"
#include "main/cycle.h"
#include "import/pc/audio.h"
#include "interface/crc.h"
#include "mmi/audio.h"
#include "mmi/system.h"
#include "render/draw2d.h"
#include "sound/sound_engine.h"
#include "ui/our_art.h"
#include "ui/ui_core.h"

namespace fsw {
namespace {
using namespace render;

void Rect(float x, float y, float w, float h, uint32_t colour, bool wide = false) {
    Material2D m;
    m.wide = wide;
    DrawQuad2D(GetDisplay().list(), m, x, y, x + w, y + h, 0, 0, 1, 1, colour);
}

// `width`: in widths of the original picture. A picture narrower than a wide screen fades out at its sides into the
// one below it (`soft`). `hole`: leaves out what such a picture of this half width covers in the middle of the screen. Without a texture:
// flat `rgb`.
void Image(TextureId id, float x, float y, float r, float opacity, float width = 1, bool soft = false, float hole = 0,
           uint32_t rgb = 0xffffff) {
    const auto* image = id ? Textures().get(id) : nullptr;
    Material2D m;
    if (image) {
        m.texture = id;
        m.texWidth = image->width;
        m.texHeight = image->height;
    }
    m.wide = width > 1 || soft;
    if (image && image->levels.size() > 1) {
        m.sampler.mipmap = m.sampler.mipLinear = true;
        m.lod.mipmap = m.lod.gradients = true;
        m.lod.nearestLevel = false;
        m.lod.maxLevel = float(image->levels.size() - 1);
    }
    auto colour = [=](float part) { return rgb | (uint32_t(opacity * part * 255) << 24); };
    if (!soft && !hole) {
        DrawQuad2D(GetDisplay().list(), m, x-r*width, y-r, x+r*width, y+r, 0, 0, 1, 1, colour(1));
        return;
    }
    constexpr float inner = .68f;  // of the half width: full opacity up to here
    auto cover = [](float distance, float half) { return std::clamp((half - distance) / (half * (1 - inner)), 0.f, 1.f); };
    const float w = r * width;
    std::array<float, 8> xs{x-w, x-w*inner, x+w*inner, x+w, 320-hole, 320-hole*inner, 320+hole*inner, 320+hole};
    for (auto& v : xs) v = std::clamp(v, x-w, x+w);
    std::sort(xs.begin(), xs.end());
    std::vector<Font::Vertex> v;
    auto at = [&](float px, float side) {
        const float part = (soft ? cover(std::abs(px - x), w) : 1) * (hole ? 1 - cover(std::abs(px - 320), hole) : 1);
        return Font::Vertex{px, y + side * r, colour(part), (px - x) / (2 * w) + .5f, side * .5f + .5f};
    };
    for (size_t i = 0; i + 1 < xs.size(); ++i) {
        if (xs[i+1] <= xs[i]) continue;
        const auto a = at(xs[i], -1), b = at(xs[i+1], -1), c = at(xs[i+1], 1), d = at(xs[i], 1);
        v.insert(v.end(), {a, b, c, a, c, d});
    }
    DrawTriangles2D(GetDisplay().list(), m, v.data(), v.size());
}

// 0x170bc0. The guide closes from the viewport edges, then opens
// around the selected point as the next photograph grows. Port: `wide`, the screen's width in 4:3 frames; the guide
// marks what fills the screen next, so it has the screen's shape.
void Guide(float close, float zoom, float dx, float dy, float wide) {
    const float scale = 1 - 0.75f * zoom;
    const float x = 320 + dx * zoom * close, y = 240 + dy * zoom * close;
    const float w = 320 * wide * (1 + (scale - 1) * close), h = 240 * (1 + (scale - 1) * close);
    const float t = 3 + int((1 - zoom) * 5.8f);
    const uint32_t shade = uint32_t(70 * close) << 24;
    const float l = 320 - 320 * wide, r = 320 + 320 * wide;
    const bool full = wide > 1;
    Rect(l, 0, x-w-l, 480, shade, full);
    Rect(x+w, 0, r-x-w, 480, shade, full);
    Rect(x-w, 0, w*2, y-h, shade, full);
    Rect(x-w, y+h, w*2, 480-y-h, shade, full);
    for (float side : {-1.f, 1.f}) {
        Rect(x + side*w - (side < 0 ? t : 0), 0, t, 480, 0xffe2a032, full);
        Rect(l, y + side*h - (side < 0 ? t : 0), r-l, t, 0xffe2a032, full);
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

// The three AudioSample members of the video archive's group 2 follow its pictures: 0x20003..5, one later on the
// Japanese disc (its publisher's logo is the third picture).
uint32_t SampleMember(unsigned index) {
    const auto* first = MMI::SetupMemberInfo(MMI::mmivideo_Ptr, 0x20003);
    return (first && first->entry.type != MMI::BOLT_AudioSample ? 0x20004u : 0x20003u) + index;
}

}  // namespace

// 0x16ef40. Keep these presentation sounds outside the mission cue
// selector. The loose releases supply the samples in the mapZoom bank.
void MapZoom::Play(unsigned index) {
    if (!samples) return;
    auto* sample = static_cast<MMI::AudioSample*>(MMI::GetBOLTMember(MMI::mmivideo_Ptr, SampleMember(index)));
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
    if (quick != Quick::No || !Showing() || DoneZooming()) return;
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

MapZoom* MapZoom::shown = nullptr;

void MapZoom::Silence() {
    if (shown && shown->stage <= 20) shown->StopSound();
}

MapZoom::~MapZoom() {
    if (shown == this) shown = nullptr;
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
    extent = {};
    for (auto& job : jobs) job = {};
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
        for (int i = 2; i >= 0; --i) MMI::FreeBOLTMember(MMI::mmivideo_Ptr, SampleMember(unsigned(i)));
    }
    samples = false;
    MMI::IssueStops();  // the mission's load follows on this thread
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
    shown = this;
    targets = data.targets;
    ui::ReleaseWidePictures();
    if (maps::HavePack() && !ui::OriginalMenuArt()) {
        const float width = maps::OutputExtent();
        const int lines = maps::OutputLines();
        for (int i = 0; i < int(jobs.size()); ++i) {
            const int picture = maps::Find(i, data.images[size_t(i)]);
            if (picture < 0) continue;
            // (the Vita reads its ready ones when they are due)
            jobs[size_t(i)] = std::async(maps::Threads() ? std::launch::async : std::launch::deferred, [=, light = maps::Light(picture, data.images[size_t(i)]), own = ui::InstallMapPicture(maps::Name(picture))] {
                auto built = maps::FromFile(own, width, false);
                return built.image.levels.empty() ? maps::Build(picture, width, lines, light) : built;
            });
        }
    }
    for (size_t i = 0; i < textures.size(); ++i) {
        auto& image = data.images[i];
        uint64_t sum[3]{};
        const auto& pixels = image.levels.front();
        for (uint32_t p : pixels) for (int c = 0; c < 3; ++c) sum[c] += p >> (8 * c) & 255;
        for (auto& v : sum) v /= std::max<size_t>(1, pixels.size());
        tone[i] = uint32_t(sum[0] << 16 | sum[1] << 8 | sum[2]);
        textures[i] = render::Textures().create(image.width, image.height, std::move(image.levels));
    }
    Adopt(0);
    // CScreenNoise 0x2c2dd8. Keep visual randomness out of the simulation.
    uint32_t grey[256];
    for (auto& v : grey) v = 0x80000000 | (rng() % 255)*0x10101;
    std::vector<uint32_t> pixels(256*256);
    for (auto& v : pixels) v = grey[rng() % 255];
    noise = render::Textures().create(256,256,{std::move(pixels)});
    // Port: eight texels wide instead of one, which the Vita drew in red, green and blue
    std::vector<uint32_t> stripes(64);
    for (int i = 0; i < 64; ++i) stripes[size_t(i)] = i < 32 ? 0x80202020 : 0x80606060;
    lines = render::Textures().create(8, 8, {stripes});
    samples = !pak.Pc() && MMI::mmivideo_Ptr;
    if (samples) {
        // 0x16ef40 loads the servo together with the two opening samples.
        for (int i = 0; i < 3; ++i) MMI::GetBOLTMember(MMI::mmivideo_Ptr, SampleMember(unsigned(i)));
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
        if (textures.back()) ReleaseMap();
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
        if (stage < 20 && stage % 4 == 3) Adopt((stage - 1) / 4 + 1);
        // a picture the zoom has left behind (the last wide one lies under the mission's maps)
        if (const int left = (stage - 1) / 4 - 1; stage < 20 && left >= 0 && left < 3 && extent[size_t(left + 1)] > 0) {
            render::Textures().destroy(std::exchange(textures[size_t(left)], 0));
        }
        if (shortened && stage == 16) stage = 20;
        // Port: a wide screen's sides fade from the last map into the mission (DrawFade)
        if (stage == 21) {
            if (Wide() && !shortened) StopSound();
            else ReleaseMap();
        }
    }
}

// The wide picture takes the install's place just before it is seen; the threads have had the pictures before it to
// finish.
void MapZoom::Adopt(int i) {
    if (i < 0 || i >= int(jobs.size()) || !jobs[size_t(i)].valid() || !textures[size_t(i)]) return;
    auto built = jobs[size_t(i)].get();
    if (built.image.levels.empty()) return;
    const float wide = built.extent;
    const auto made = maps::Create(std::move(built));
    if (!made) return;
    render::Textures().destroy(textures[size_t(i)]);
    textures[size_t(i)] = made;
    extent[size_t(i)] = wide;
}

bool MapZoom::Wide() const { return maps::OutputExtent() > 1 && extent[0] > 0; }

// A picture that is only the 4:3 frame wide (the game's own maps of the mission) lies on the one before it, enlarged
// to where its square is, so that a wide screen has no empty sides.
void MapZoom::Picture(int i, float x, float y, float r, float opacity, float hole) const {
    const float screen = maps::OutputExtent(), own = std::max(1.f, extent[size_t(i)]);
    const bool narrow = Wide() && own < std::min(screen, 8.f / 3) - .01f;
    if (narrow) Below(i, x, y, r, opacity, hole);
    Image(textures[size_t(i)], x, y, r, opacity, own, narrow, hole);
}

// The enlarged picture under map `i`; the closer, the more it takes on that map's tone, so that the map stands out.
void MapZoom::Below(int i, float x, float y, float r, float opacity, float hole) const {
    if (i <= 0 || !textures[size_t(i-1)]) return;
    const float dx = (targets[size_t(i-1)].x-.5f)*640, dy = (targets[size_t(i-1)].y-.5f)*640;
    Picture(i-1, x-dx*r/80, y-dy*r/80, r*4, opacity, hole);
    const float screen = maps::OutputExtent(), fill = std::max(1.f, screen * 3 / 8);
    const float near = std::clamp((r / fill - 80) / 240, 0.f, 1.f);
    if (near > 0) Image(0, 320, 240, 320, .5f * near * opacity, screen, false, hole, tone[size_t(i)]);
}

void MapZoom::Display(bool hideLoading) const {
    using namespace render;
    auto& d = GetDisplay();
    d.BeginFrame();
    const float screen = maps::OutputExtent();
    // Port: the side bars in dark gray beside the install's own 4:3 pictures
    if (quick == Quick::No && !Wide()) ui::DrawSideBars(d.list());
    if (quick != Quick::No) {
        // 0x17203c. The shell fills the screen, while a mission uses
        // the cleared display and raises both elements by 42 pixels.
        if (quick == Quick::Shell) Rect(320 - 320 * screen, 0, 640 * screen, 480, 0xff282100, screen > 1);
        Loading(1, indicatorSeconds, std::min(1.f, float(feedbackSeconds * 2)),
                quick == Quick::Mission ? -42.f : 0.f);
        d.EndFrame();
        return;
    }
    const float fade = stage ? 1 : fraction;
    // wider than 32:9 the pictures are enlarged evenly to fill the screen
    const float wide = Wide() ? screen : 1.f, fill = std::max(1.f, wide * 3 / 8);
    auto image = [&](int i, float x, float y, float r, float opacity) {
        Picture(i, 320 + x * fill, 240 + y * fill, r * fill, opacity);
    };
    if (!stage) {
        image(0,0,0,320,fade);
    } else if (DoneZooming()) {
        image(shortened ? 4 : 5,0,0,320,1);
    } else {
        const int i = (stage - 1) / 4, phase = (stage - 1) % 4;
        const float dx = (targets[i].x-.5f)*640, dy = (targets[i].y-.5f)*640;
        if (phase < 2) {
            image(i,0,0,320,1);
            Guide(phase ? 1 : fraction,1,dx*fill,dy*fill,wide);
        } else if (phase == 2) {
            const float t = fraction;
            image(i,-4*dx*t,-4*dy*t,320*(1+3*t),1);
            image(i+1,dx*(1-t),dy*(1-t),320*(.25f+.75f*t),1);
            Guide(1,1-t,dx*fill,dy*fill,wide);
        } else {
            image(i+1,0,0,320,1);
        }
    }
    if (!hideLoading) Loading(stage ? .75f : 1.f, indicatorSeconds, fade);
    DrawNoise(fade, wide);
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

void MapZoom::DrawNoise(float fade, float wide) const {
    using namespace render;
    auto& d = GetDisplay();
    Material2D grain;
    grain.sampler.wrapU = grain.sampler.wrapV = Wrap::Repeat;
    grain.texture = lines;
    grain.texWidth = grain.texHeight = 8;
    const auto [lineAlpha, noiseAlpha] = NoiseLevels(fade);
    // Port: across a wide screen, the grain as large as in the 4:3 middle
    const float l = 320 - 320 * wide, r = 320 + 320 * wide, more = 1.25f * (wide - 1);
    grain.wide = wide > 1;
    DrawQuad2D(d.list(), grain, l, 0, r, 480, 0, scroll, 1, scroll + frequency,
               0xffffff | (uint32_t(lineAlpha * 255) << 24));
    grain.texture = noise;
    grain.texWidth = grain.texHeight = 256;
    DrawQuad2D(d.list(), grain, l, 0, r, 480, shift - more, 0, shift + 2.5f + more, 1.875f,
               0xffffff | (uint32_t(noiseAlpha * 255) << 24));
}

bool MapZoom::ProgressUpdate(bool hideLoading) {
    if (quick == Quick::No && !Showing()) return true;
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
    return (quick == Quick::No && !Showing()) || std::chrono::steady_clock::now() < nextUpdate || ProgressUpdate();
}

bool MapZoom::Finish(bool waitForPeer) {
    if (quick == Quick::No && !Showing()) return true;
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
    // Port: the last picture is the mission's first view, 4:3 wide. The map beside it goes in the first third.
    if (const float sides = 1 - 3 * fraction; sides > 0 && textures[4] && Wide()) {
        const float half = 320 * std::max(1.f, maps::OutputExtent() * 3 / 8);
        Below(5, 320, 240, half, sides, half);
    }
    Loading(.75f * fade, indicatorSeconds, fade);
    DrawNoise(fade, maps::OutputExtent());
}

}  // namespace fsw
