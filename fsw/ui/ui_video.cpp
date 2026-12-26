#include "ui/ui_video.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "game/pc_options.h"
#include "interface/crc.h"
#include "main/location.h"
#include "main/settings.h"
#include "media/ipustream.h"
#include "media/bink.h"
#include "import/pc/files.h"
#include "media/pss.h"
#ifdef __vita__
#include "platform/vita_movie.h"
#include "platform/vita_pcm.h"
#include "platform/vita_panels.h"
#endif
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "platform/tick_rate.h"
#include "mmi/system.h"
#include "render/display_list.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "sound/sound_engine.h"
#include "video/video_table.h"
#include "zero/input.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "utility/zero_file.h"
#include "assets/trace.h"

using namespace fsw::render;

namespace {

// g_pIPUmaterial: the IPU stream playing (the panels draw a sixth of it), its texture
std::weak_ptr<MMI::IPUSTREAM> gIPU;
TextureId gIPUTexture = 0;
int gIPUTexW = 0, gIPUTexH = 0;
bool gIPUPlanar = false;
int gIPUFrameUploaded = -2;
std::weak_ptr<const MMI::IPUSTREAM> gIPUOwner;  // the one it is of (not by its address: the next film can lie there)

// the video material (CVideoObject::_pMaterial: the IPU texture, modulate, RGBA, blend type 0)
Material2D VideoMaterial(TextureId tex, int w, int h) {
    Material2D m;
    m.texture = tex;
    m.texWidth = w;
    m.texHeight = h;
    m.texFunc = TexFunc::Modulate;
    m.texAlpha = true;  // TCC
    return m;
}

void UploadIPU(const std::shared_ptr<const MMI::IPUSTREAM>& stream) {
    const MMI::IPUSTREAM& s = *stream;
    if (s.CurrentFrame() == gIPUFrameUploaded && gIPUOwner.lock() == stream) return;
    if (!gIPUTexture || gIPUTexW != s.Width() || gIPUTexH != s.Height() || gIPUPlanar != s.Planar()) {
        if (gIPUTexture) Textures().destroy(gIPUTexture);
#ifdef __vita__
        gIPUTexture = s.Planar() ? Textures().createPlanes(s.Width(), s.Height())
                                 : Textures().createDynamic(s.Width(), s.Height());
#else
        gIPUTexture = Textures().createDynamic(s.Width(), s.Height());
#endif
        gIPUTexW = s.Width(), gIPUTexH = s.Height(), gIPUPlanar = s.Planar();
    }
#ifdef __vita__
    if (s.Planar()) {
        Textures().updatePlanes(gIPUTexture, s.Pixels());
    } else
#endif
    if (s.BytesPerPixel() == 4) {
        Textures().update(gIPUTexture, reinterpret_cast<const uint32_t*>(s.Pixels()));
    } else {
        // A1B5G5R5 -> RGBA8 with the GS's alpha (0x80 opaque)
        static std::vector<uint32_t> px;  // (kept: a new picture every other tick in a mission's movie)
        px.resize(size_t(s.Width()) * size_t(s.Height()));
        const uint16_t* in = reinterpret_cast<const uint16_t*>(s.Pixels());
        for (size_t i = 0; i < px.size(); ++i) {
            const uint32_t c = in[i];
            const uint32_t r = (c & 31) << 3, g = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3;
            px[i] = r | g << 8 | b << 16 | (c & 0x8000 ? 0x80u : 0u) << 24;
        }
        Textures().update(gIPUTexture, px.data());
    }
    gIPUFrameUploaded = s.CurrentFrame();
    gIPUOwner = stream;
}


bool gFullScreenVideo = false;  // TakeFullScreenVideo

}  // namespace

bool AnyControllerButton() {
    for (int c = 0; c < 4; ++c) {
        const uint8_t* b = Input::ControllerButtons(c);
        if (!b) continue;
        for (int k = 0; k < Input::kButtonsPerController; ++k)
            if (b[k]) return true;
    }
    return false;
}

#ifndef __vita__
static bool OpenMovie(fsw::media::Bink& movie, const std::filesystem::path& name) {
    // The two Xbox logos and six looping menu panels live in Shell.pak.
    if (auto* entry = ZeroFile::FindMemFile(name.filename().string().c_str()))
        return movie.open(name, {entry->data, entry->size});
    return movie.open(fsw::pc::filePath(name.string()));
}
#endif

bool PlayMovie(const char* gamePath) {
    // QoL (Android touch): a tap skips the movie (ui/touch_ui.h), no buttons over it
    struct TouchMovie {
        TouchMovie() { ui::touch::SetFullScreenMovie(true); }
        ~TouchMovie() { ui::touch::SetFullScreenMovie(false); }
    } touchMovie;
    // "lang:<logical path>": the current language package's own copy (LocationLanguageMovie), a PSS on any install
    const bool languageCopy = std::strncmp(gamePath, "lang:", 5) == 0;
    std::string ext = languageCopy ? std::filesystem::path(gamePath + 5).extension().string() : std::string();
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    const bool pc = languageCopy ? ext == ".bik" : fsw::pc::installed();
    const auto file = languageCopy ? MMI::GetBOLTPath() / (gamePath + 5)
#ifdef __vita__
                      : pc ? MMI::GetBOLTPath() / fsw::vita::ipuMoviePath(gamePath)
#else
                      : pc ? fsw::pc::filePath(gamePath)
#endif
                      : MMI::MakePlatformFilePath(gamePath);
    auto* mixer = MMI::AudioMixer();
#ifdef __vita__
    fsw::vita::AvcMovie movie;
    if (!movie.open(file)) {
        MMI::BootLog("PlayMovie(%s): cannot open AVC", gamePath);
        return false;
    }
    const double fps = double(movie.info.rate) / movie.info.scale;
    const size_t samples = movie.samples;
    int16_t pcm[4 * (fsw::audio::Mixer::kOutputRate / fsw::minTickRate)];
#else
    fsw::media::Bink bink;
    MMI::PssMovie movie;
    if (!(pc ? (languageCopy ? bink.open(file) : OpenMovie(bink, gamePath)) : movie.Open(file))) {
        MMI::BootLog("PlayMovie(%s): cannot open %s", gamePath, file.string().c_str());
        return false;
    }
    const double fps = pc ? bink.fps : movie.FrameRate();  // (from the opened stream: packed installs too)
    // FMVAudioStart 0x3fb2d0. All disc PSS streams have coincident first audio/video timestamps.
    // Decode before presentation, then feed one VBlank of stereo with each wait, including repeated pictures.
    std::vector<int16_t> pcm;
    if (pc) pcm = std::move(bink.pcm);
    else if (mixer && movie.Audio().channels == 2 && movie.Audio().rate == fsw::audio::Mixer::kOutputRate &&
             !movie.DecodeAudio(&pcm)) pcm.clear();
    const size_t samples = pcm.size() / 2;
#endif
    if (mixer && samples) {
        mixer->ClearPcm();
        mixer->SetPcmGain(MMI::gAudioVolumes.master, MMI::gAudioVolumes.master);
    }
    MMI::BootLog("PlayMovie(%s): %.3f fps, %zu stereo frames", gamePath, fps, samples);
    TextureId tex = 0;
    int tw = 0, th = 0;
    double clock = 0;           // seconds of movie shown
    size_t vblanks = 0, queued = 0;
    bool stop = false, released = !AnyControllerButton();
#ifdef __vita__
    uint64_t presentUs = 0, waitUs = 0;  // dev timing for the summary line
    unsigned late = 0;                    // pictures shown more than one VBlank after their movie time
    double lagMs = 0;                     // how far behind its movie time the last picture was shown
    const uint64_t startUs = sceKernelGetProcessTimeWide();
    uint64_t lastShownUs = 0;             // gaps between pictures shown: the longest, and those over 1.5 picture times
    double longestGapMs = 0;
    unsigned longGaps = 0;
#endif
    auto advance = [&](int64_t index) {
        clock = double(index + 1) / fps;
        // hold the picture until its time is over at the current tick rate
        const int rate = MMI::VBlankRate();
#ifdef __vita__
        // The 29.97 fps movies on the 60 / 30 Hz VBlank: one picture in about 1000 VBlanks is held one VBlank
        // longer. Ending each hold at the first VBlank at or after the picture's time put that repeat on the very
        // first picture (its time is 0.04 ms past two VBlanks: shown for 50 ms instead of 33). Up to 0.95 VBlank
        // early moves it about 16 s in (the logos have none); the sound still follows the VBlanks.
        const double early = 0.95 / rate;
#else
        const double early = 0;
#endif
        while (double(vblanks) / rate < clock - early) {
            // Keep one extra tick ready for the device callback between video frames.
            const size_t end = std::min((vblanks + 2) * size_t(fsw::audio::Mixer::kOutputRate) / size_t(rate), samples);
            if (mixer && queued < end) {
#ifdef __vita__
                if (!movie.readAudio(pcm, end - queued)) { stop = true; return; }
                mixer->QueuePcm(pcm, end - queued);
#else
                mixer->QueuePcm(pcm.data() + 2 * queued, end - queued);
#endif
                queued = end;
            }
            if (!MMI::WaitVSync()) { stop = true; return; }
            vblanks += 1;
            Input::Update();
            const bool any = AnyControllerButton();
            if (!any) released = true;
            else if (released) { stop = true; return; }  // mmivCheckForButton
        }
    };
    // `picture`: RGBA, on the Vita the decoder's planes
    auto showFrame = [&](int64_t index, int w, int h, const uint8_t* picture) {
        if (stop) return;
#ifdef __vita__
        const uint64_t t0 = sceKernelGetProcessTimeWide();
#endif
        if (!tex || tw != w || th != h) {
            if (tex) Textures().destroy(tex);
#ifdef __vita__
            tex = Textures().createPlanes(w, h);
#else
            tex = Textures().createDynamic(w, h);
#endif
            tw = w, th = h;
        }
#ifdef __vita__
        Textures().updatePlanes(tex, picture);
#else
        // IPU colour conversion output: RGBA8 with alpha 0x80 (the GS's opaque)
        std::vector<uint32_t> px(size_t(w) * size_t(h));
        std::memcpy(px.data(), picture, px.size() * 4);
        for (uint32_t& p : px) p = (p & 0x00ffffffu) | 0x80000000u;
        Textures().update(tex, px.data());
#endif
        Display& d = GetDisplay();
        d.BeginFrame();
        d.LoadImage(tex, 0, 0, 640, 448);
        d.EndFrame(FrameOutput::Direct);
#ifdef __vita__
        const uint64_t t1 = sceKernelGetProcessTimeWide();
        lagMs = double(t1 - startUs) / 1000.0 - double(index) * 1000.0 / fps;
        if (lastShownUs) {
            const double gap = double(t1 - lastShownUs) / 1000.0;
            longestGapMs = std::max(longestGapMs, gap);
            longGaps += gap > 1500.0 / fps;
        }
        lastShownUs = t1;
        late += lagMs > 1000.0 / MMI::VBlankRate();
        advance(index);
        presentUs += t1 - t0;
        waitUs += sceKernelGetProcessTimeWide() - t1;
#else
        advance(index);
#endif
    };
    bool ok = true;
#ifdef __vita__
    for (unsigned i = 0; i < movie.info.frames && !stop; ++i) {
        if (!movie.take()) { ok = false; break; }
        showFrame(i, movie.info.width, movie.info.height, movie.planes());
    }
#else
    if (pc) {
        while (!stop && bink.frame+1 < bink.frames) {
            if (!bink.next()) { ok = false; break; }
            showFrame(bink.frame,bink.width,bink.height,reinterpret_cast<const uint8_t*>(bink.pixels.data()));
        }
    }
    else ok = movie.DecodeVideo(showFrame);
#endif
    if (mixer && samples) mixer->ClearPcm();
    if (tex) Textures().destroy(tex);
#ifdef __vita__
    // every access unit went in and the decoder had no picture left: the movie's end, not a decode error
    if (!ok && movie.inputDone()) ok = true;
    if (const uint32_t n = movie.pictures) {
        const double wall = double(sceKernelGetProcessTimeWide() - startUs) / 1000.0;
        MMI::BootLog("PlayMovie(%s): %ux%u, %u of %u pictures in %.0f ms (%.1f fps, movie %.3f); ms per picture "
                     "decode %.2f copy %.2f wait %.2f upload+present %.2f vblank-wait %.2f; %u late, %.0f ms behind at the end; "
                     "longest gap %.1f ms, %u gaps over 1.5 picture times",
                     gamePath, unsigned(movie.info.width), unsigned(movie.info.height), n, unsigned(movie.info.frames),
                     wall, n * 1000.0 / wall, fps, movie.decodeUs / 1000.0 / n, movie.copyUs / 1000.0 / n,
                     movie.waitUs / 1000.0 / n, presentUs / 1000.0 / n, waitUs / 1000.0 / n, late, lagMs,
                     longestGapMs, longGaps);
    }
#endif
    MMI::BootLog("PlayMovie(%s): %s after %zu VBlanks", gamePath, stop ? "stopped" : ok ? "ended" : "decode failed", vblanks);
    return true;
}

void (*gStartFilm)() = nullptr;

namespace {
std::vector<uint32_t> gDecoders;  // CVideoManager's decoder list (names in the video table, no duplicates)
void CreateDecoder(uint32_t video) {  // CVideoManager::Create 0x1ec410 (FindDecoder first)
    if (std::find(gDecoders.begin(), gDecoders.end(), video) == gDecoders.end()) gDecoders.push_back(video);
}
void RemoveDecoder(uint32_t video) {  // CVideoManager::Remove 0x1ec5d0
    gDecoders.erase(std::remove(gDecoders.begin(), gDecoders.end(), video), gDecoders.end());
}
}  // namespace

int VideoDecoderCount() { return int(gDecoders.size()); }

CVideoPlayer::CVideoPlayer() = default;
CVideoPlayer::~CVideoPlayer() {
    ReleaseMovie();
    RemoveDecoder(m_video);  // ~CVideoObject -> Cleanup 0x1ed310
}

void CVideoPlayer::LogShown() {
    auto& s = m_shown;
    if (s.pictures > 1 && m_stream && m_index >= 0)
        MMI::BootLog("CVideoObject %s: %u new pictures (%u passed over), Updates between them 1:%u 2:%u 3:%u 4+:%u; "
                     "wall-clock gap mean %.1f max %.1f ms, %u over 1.5 picture times (%.1f ms)",
                     fsw::kVideoTable[m_index].name, s.pictures, s.dropped, s.cadence[0], s.cadence[1], s.cadence[2],
                     s.cadence[3], s.sumMs / (s.pictures - 1), s.maxMs, s.slow, 1500.0 / m_stream->Fps());
    s = {};
}

bool TakeFullScreenVideo() { return std::exchange(gFullScreenVideo, false); }

void CVideoPlayer::ReleaseMovie() {
    gFullScreenVideo = false;
    LogShown();
    StopAudio();
    m_movie.reset();
    if (m_texture) Textures().destroy(m_texture);
    m_texture = m_ticks = 0;
}

void CVideoPlayer::StopAudio() {
    if (m_handle >= 0) MMI::StopSample(m_handle);
    m_handle = -1;
    m_audio.reset();
}

bool HasUsVideoArchive() {
    const auto* lib = MMI::mmivideo_Ptr;
    return lib && !lib->groups.empty() && lib->groups[0].entry.numMembers == 19;
}

void CVideoPlayer::Load(uint32_t video, bool once) {
    ReleaseMovie();
    m_stream.reset();
    m_ended = true;
    m_panel = false;
    const char* name = InvertCRC(video);
    FSW_ASSET_TRACE("movie", video, 0, name);
    m_index = name ? fsw::FindVideo(name) : -1;
    // CVideoObject::Load 0x1ec8e8: a zero video changes nothing; otherwise +0xdc and CVideoManager::Create, which
    // only knows the table's names (the previous video's decoder is not removed here)
    if (video) m_video = video;
    if (m_index >= 0) CreateDecoder(video);
    if (m_index < 0) {
        if (video) MMI::BootLog("CVideoObject::Load: no video 0x%08x (%s)", video, name ? name : "?");
        return;
    }
    const fsw::VideoEntry& v = fsw::kVideoTable[m_index];
    if (v.audio >= 0) {
        CSoundEngine::Get()->mmiaStopAllBOLTSources();
        CSoundEngine::Get()->mmiaStopAllSounds();
    }
    // THQ, Pandemic, Mass Media: the films before the title, in this order
    if (m_index <= fsw::FindVideo("MMI.STREAM")) {
        const auto film = fsw::game::Options().startFilm;
        if (film == fsw::StartFilm::Off) return;
        if (film == fsw::StartFilm::New && gStartFilm) {
            if (m_index == 0) gStartFilm();
            return;
        }
    }
    // QoL (language packages): the current language's own copy of a full-screen movie (the PS2 Europe attract loop
    // per language), on any install and platform (the Vita's prepared data holds it converted under the same path)
    if (v.type == 0) {
        if (const std::string own = LocationLanguageMovie(v.file); !own.empty()) {
            PlayMovie(("lang:" + own).c_str());
            return;
        }
    }
    if (fsw::pc::installed()) {
#ifdef __vita__
        if (v.type == 0) {
            PlayMovie(v.name);
            return;
        }
        if (v.member < 0) {
            m_panel = true;
            m_v0 = fsw::VideoPanelV0(v);
            m_ended = false;
            return;
        }
        const auto& root = MMI::GetBOLTPath();
        const auto base = root / fsw::vita::ipuMoviePath(v.name);
        const auto index = v.panelReel() ? root / fsw::vita::panelInfo : std::filesystem::path(base.string() + ".avc");
        fsw::vita::Movie info;
        if (!std::ifstream(index, std::ios::binary).read(reinterpret_cast<char*>(&info), sizeof info) ||
            !info.valid() || info.frames > 72000) {
            MMI::BootLog("CVideoObject::Load: no prepared movie %s", v.name);
            return;
        }
        MMI::IPUSTREAM::FrameDecoder decoder;
        if (v.panelReel()) {
            auto reel = std::make_shared<fsw::vita::PanelReel>();
            if (!reel->open(root / fsw::vita::panelPath, info.width, info.height, info.frames)) return;
            decoder = [reel](int i, uint8_t* out) { return reel->decode(i, out); };
        } else {
            auto frames = std::make_shared<fsw::vita::AvcFrames>();
            frames->name = v.name;
            if (!frames->open(base, info.width, info.height, info.frames)) return;
            decoder = [frames](int i, uint8_t* out) { return frames->decode(i, out); };
            m_audio = std::make_unique<MMI::AudioSample>();
            m_audio->info.rate = fsw::audio::Mixer::kOutputRate;
            m_audio->info.flags = MMI::kAudioStream | MMI::kAudioStereo;
            m_audio->streamData = std::make_shared<std::filesystem::path>(base.string() + ".pcm");
            m_audio->openStream = [](const MMI::AudioSample& sample) -> std::unique_ptr<fsw::audio::StreamSource> {
                auto source = std::make_unique<fsw::vita::MoviePcm>(*static_cast<const std::filesystem::path*>(sample.streamData.get()));
                if (!source->valid()) return {};
                return source;
            };
        }
        auto stream = std::make_shared<MMI::IPUSTREAM>();
        if (!stream->OpenFrames(info.width, info.height, info.frames, float(info.rate) / info.scale,
                                std::move(decoder), !v.panelReel()))
            return;
        stream->SetLoop(!once);
        m_stream = stream;
        gIPU = stream;
        m_ended = false;
        MMI::BootLog("CVideoObject::Load: %s prepared %ux%u, %u pictures", v.name,
                     unsigned(info.width), unsigned(info.height), unsigned(info.frames));
#else
        std::string file = fsw::SeparateMovieName(v);
        if (fsw::pc::filePath("Movies/" + file + ".bik").empty()) {
            // The embedded Xbox streams already follow PAL panel order.
            file = std::string(file.starts_with("ATTRACT") ? "Attract/" : "Movies/") + v.name;
        } else file = "Movies/" + file + ".bik";
        if (v.type == 0) {
            PlayMovie(file.c_str());
            return;
        }
        auto bink = std::make_unique<fsw::media::Bink>();
        if (!OpenMovie(*bink, file)) {
            MMI::BootLog("CVideoObject::Load: no PC movie %s",file.c_str());
            return;
        }
        if (!bink->pcm.empty()) {
            auto data = std::make_shared<fsw::audio::SoundData>();
            data->rate = fsw::audio::Mixer::kOutputRate;
            data->channels.resize(2);
            for (size_t i = 0; i < bink->pcm.size(); ++i) data->channels[i%2].pcm.push_back(bink->pcm[i]);
            bink->pcm = {};
            m_audio = std::make_unique<MMI::AudioSample>();
            m_audio->info.rate = uint16_t(data->rate);
            m_audio->info.flags = MMI::kAudioStereo;
            m_audio->sound = std::move(data);
        }
        m_texture = Textures().createDynamic(bink->width,bink->height);
        m_movie = std::move(bink);
        m_once = once;
        m_ended = false;
#endif
        return;
    }
    if (v.type == 0) {
        PlayMovie(fsw::VideoPssPath(v, CSettings::Get()->language).c_str());
        return;
    }
    if (v.member < 0) {
        m_panel = true;
        m_v0 = fsw::VideoPanelV0(v);
        m_ended = false;
        return;
    }
    auto s = std::make_shared<MMI::IPUSTREAM>(CSettings::Get()->inShell ? 1 : 0);
    const int member = fsw::VideoStreamMember(v, HasUsVideoArchive());
    if (!MMI::mmivideo_Ptr || !s->Open(MMI::mmivideo_Ptr, MMI::BOLTId(0, uint32_t(member)))) {
        MMI::BootLog("CVideoObject::Load: %s: IPUStream member %d does not open", v.name, member);
        return;
    }
    s->SetLoop(!once);
#ifdef __vita__
    if (v.panelReel()) {
        auto reel = std::make_shared<fsw::vita::PanelReel>();
        if (reel->open(MMI::GetBOLTPath() / fsw::vita::panelPath, s->Width(), s->Height(), s->NumFrames())) {
            s->SetFrameDecoder([reel](int frame, uint8_t* output) {
                return reel->decode(frame, output);
            });
            MMI::BootLog("Prepared menu reel: %d pictures", s->NumFrames());
        }
    } else {
        // the stream's pictures from the launcher's AVC (vita/video/), decoded by the hardware; the stream keeps
        // its own clock, range and loop. Without the file (or on a mismatch) the IPU decoder plays it.
        auto frames = std::make_shared<fsw::vita::AvcFrames>();
        frames->name = v.name;
        if (frames->open(MMI::GetBOLTPath() / fsw::vita::ipuMoviePath(v.name), s->Width(), s->Height(),
                         s->NumFrames()) &&
            s->SetPlaneDecoder([frames](int frame, uint8_t* output) { return frames->decode(frame, output); }))
            MMI::BootLog("CVideoObject::Load: %s from the prepared AVC (%dx%d, %d pictures)",
                         v.name, s->Width(), s->Height(), s->NumFrames());
        else
            MMI::BootLog("CVideoObject::Load: %s has no prepared AVC, IPU decoding", v.name);
    }
#endif
    s->DecodeAhead();
    m_stream = s;
    gIPU = s;
    m_ended = false;
    if (v.audio >= 0) {
        auto track = std::make_unique<MMI::AudioSample>();
        track->lib = MMI::mmivideo_Ptr;
        if (MMI::CreateAudioStreamInfoForBOLTMember(track->lib, MMI::BOLTId(0, uint32_t(v.audio)),
                                                    24000, 4, &track->info))
            m_audio = std::move(track);
    }
}

void CVideoPlayer::Update(uint32_t) {
    int f;
    if (m_movie) {
        if (m_ended) return;
        auto& movie = *m_movie;
        int target = int(m_ticks++ * movie.fps / MMI::VBlankRate());
        if (target >= movie.frames) {
            if (m_once || !movie.rewind()) { m_ended = true; return; }
            m_ticks = 1;
            target = 0;
        }
        if (target == movie.frame) return;
        while (movie.frame < target) if (!movie.next()) { m_ended = true; return; }
        Textures().update(m_texture,movie.pixels.data());
        f = movie.frame;
    } else {
        if (!m_stream) return;
        // CVideoObject::Update: Play(0.02) per update in SLES-531.14 (0x1ecbe8), Play(1 / 60) in SLUS-211.45
        // (0x1eb8d8): one VBlank of the release's rate.
        float seconds = 1.0f / float(MMI::VBlankRate());
#ifdef __vita__
        // Match the desktop Bink clock. Start on picture zero and trigger its
        // sound only once when picture one spans several VBlanks.
        const bool preparedPc = fsw::pc::installed();
        if (preparedPc && !m_ticks++) seconds = 0;
#endif
        f = m_stream->Play(seconds);
        auto& shown = m_shown;
        ++shown.updates;
#ifdef __vita__
        if (preparedPc && f == 1 && f == shown.last) return;
#endif
        if (f >= 0 && f != shown.last && f < m_stream->NumFrames()) {
            const int64_t now = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            if (shown.last >= 0) {
                shown.dropped += f > shown.last + 1 ? unsigned(f - shown.last - 1) : 0;
                ++shown.cadence[std::min(shown.updates, 4u) - 1];
                const double ms = double(now - shown.lastUs) / 1000.0;
                shown.sumMs += ms;
                shown.maxMs = std::max(shown.maxMs, ms);
                shown.slow += ms > 1500.0 / m_stream->Fps();
            }
            ++shown.pictures;
            shown.last = f;
            shown.lastUs = now;
            shown.updates = 0;
        }
    }
    // CVideoObject::Update 0x1eccb8..0x1ecd08 restarts the sample whenever Play returns 1,
    // even on consecutive ticks. The Bink path above updates only on a new decoded frame.
    if (m_audio && f == 1) {
        if (m_handle >= 0) MMI::StopSample(m_handle);
        m_handle = MMI::PlaySampleWithFlagsVolumeRatePriChain(m_audio.get(), 0, m_audio->info.rate,
                                                              gfMMIAVolumeEffects, gfMMIAVolumeEffects, 100, nullptr);
        MMI::BootLog("CVideoObject::Update: %s audio handle %d", fsw::kVideoTable[m_index].name, m_handle);
    }
    // +0x1d is set when Play reports the range end, after the final picture's display time.
    if (m_stream && !m_stream->Loops() && (m_stream->Failed() || f == m_stream->NumFrames())) m_ended = true;
}

bool CVideoPlayer::Done() const {
    if (m_movie) return m_ended;
    if (m_panel) return false;
    return !m_stream || m_ended;
}

namespace {
// A full-screen movie covers the PS2's whole 4:3 picture. On a wider output the paused 3D view (drawn wide behind the
// menu) would show at the sides: black them out like the TV's picture edge, so the movie is pillar-boxed.
void BlackOutWideSides(fsw::render::DisplayList& list) {
    int w = 0, h = 0;
    ui::kbm::OutputSize(&w, &h);
    if (w <= 0 || h <= 0) return;
    const auto layout = fsw::render::ComputeFrameLayout(w, h);
    if (layout.hExtend <= 1.0f) return;
    // a column and a row past each edge: the output's need not fall on the frame's
    const float left = fsw::render::kFrameWidth * 0.5f * (1.0f - layout.hExtend) - 1.0f;
    fsw::render::DrawState state = fsw::render::Display::defaults();
    state.wide = true;
    fsw::render::Vertex quad[2];
    quad[0].x = left;
    quad[0].y = -1.0f;
    quad[1].x = fsw::render::kFrameWidth - left;
    quad[1].y = fsw::render::kFrameHeight + 1.0f;
    for (auto& v : quad) {
        v.r = v.g = v.b = 0;
        v.a = uint8_t(255 >> fsw::render::kZeroColourShift);
    }
    list.add(state, fsw::render::PrimType::Sprites, quad, 2);
}
}  // namespace

void CVideoPlayer::Submit(ui::Vec2 pos, float w, float h) {
    if (!ui::DrawList()) return;
    std::shared_ptr<MMI::IPUSTREAM> s = m_panel ? gIPU.lock() : m_stream;
    Material2D m;
    if (m_movie) {
        if (m_movie->frame < 0) return;
        m = VideoMaterial(m_texture,m_movie->width,m_movie->height);
    } else {
        if (!s || s->CurrentFrame() < 0) return;
        UploadIPU(s);
        m = VideoMaterial(gIPUTexture,gIPUTexW,gIPUTexH);
    }
    float v0 = 0, v1 = 1;
    if (m_panel) v0 = m_v0, v1 = m_v0 + 1.0f / 6.0f;
    else if (!m_movie && fsw::kVideoTable[m_index].panelReel()) v1 = 1.0f / 6.0f;  // FSW1 is the first of the six panels
    if (pos.x <= 0.0f && pos.y <= 0.0f && pos.x + w >= ui::kScreenW && pos.y + h >= ui::kScreenH) {
        BlackOutWideSides(*ui::DrawList());
        gFullScreenVideo = !m_panel;  // (the picture is opaque: the IPU's alpha 0x80, the PC movies' 0xff)
    }
    const ui::QuadCorner q[4] = {{pos.x, pos.y, 0, v0}, {pos.x, pos.y + h, 0, v1}, {pos.x + w, pos.y + h, 1, v1}, {pos.x + w, pos.y, 1, v0}};
    ui::DrawQuad(&m, q, 0xffffffffu);
}

void FreeVideoStreams() {
    gIPU.reset();
    gDecoders.clear();
}
