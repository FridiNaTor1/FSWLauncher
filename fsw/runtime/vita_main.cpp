#include "audio/mixer.h"
#include "audio/output.h"
#include "bolt/mmifile.h"
#include "dev_switch.h"
#include "main/boot.h"
#include "main/cycle.h"
#include "main/mission_handler.h"
#include "effects/marks.h"
#include "game/dev_protection.h"
#include "game/draw_poses.h"
#include "game/hud_cmd.h"
#include "game/pc_options.h"
#include "game/ragdoll.h"
#include "main/location.h"
#include "main/sharp_fonts.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "platform/tick_rate.h"
#include "mmi/system.h"
#include "platform/settings_ini.h"
#ifndef __vita__
#include "prepared/level.h"
#endif
#include "platform/vita_platform.h"
#include "network/warriorspy.h"
#include "network/way.h"
#include "scene/scene.h"
#include "network/sign_in.h"
#include "ui/display_menu.h"
#include "ui/map_pictures.h"
#include "ui/online_menu.h"
#include "platform/vita_controls.h"  // (also the host trace: the scripted touches)
#include "ui/vita_touch.h"
#ifdef __vita__
#include "platform/vita_pack.h"
#include "prepared/gxm_cache.h"
#include "import/pc/files.h"
#include "platform/vita_formats.h"
#include "import/pc/handheld.h"
#include "render/workers.h"
#include "render/mesh_batch.h"
#include "platform/vita_storage.h"
#include "platform/vita_video.h"
#include "platform/vita_submission.h"
#include "platform/prompt_atlas.h"
#include "import/ps2/gs_memory.h"
#include "platform/gxm_renderer.h"
#include "platform/gxm_dual.h"
#include "scene/rigid_layout.h"
#include "platform/gxm_resources.h"
#include "zero/input.h"
#include "network/voice.h"
#include "network/net_platform.h"
#include "platform/vita_voice.h"
#include "interface/crc.h"
#include <psp2/apputil.h>
#include <psp2/ime_dialog.h>
#include <psp2/message_dialog.h>
#include <psp2/sysmodule.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <malloc.h>
#include <algorithm>
#include <atomic>
#include <fstream>
#include <utility>
#include <psp2/power.h>
#include "platform/vita_perfstats.h"
#include "platform/vita_diagnostics.h"
#include "platform/log_writer.h"
#include <unistd.h>
#include "platform/vita_parts.h"
#include "runtime/vita_movie_check.h"
#include "intro/reel.h"
#include "runtime/start_film.h"
#include "ui/ui_video.h"
static fsw::gxm::Renderer* renderer;
#ifdef FSW_LEVEL_CYCLER
// a mission with the HUD taking input (the desktop's missionHud)
static bool MissionHudInput() {
    const auto* hud = fsw::game::CHUDCmd::Get();
    return g_IsInShell == 0 && hud->state && (hud->flags & 1) && !MissionHandler::IsPaused();
}
#endif
static bool renderFailed;
static bool pipeline = true;
static bool worldPipeline = true;
static bool recording, earlyView;
static unsigned missedOpaque, missedFinishing, missedLate, missedOther, missedQueued;
using fsw::vita::WorldStage;
using fsw::vita::worldStage;
static bool logSync;  // [vita] log_sync: boot.log written line by line
// stderr still formats and buffers the lines. What it flushes goes to a thread of its own: a write to the card takes
// about 10 ms, which a mission's tick does not have.
static fsw::LogWriter* logWriter;
// Until all of it is written, but a card that doesn't answer any more keeps nobody here.
static void drainLog() {
    std::fflush(stderr);
    logWriter->DrainFor(std::chrono::seconds(5));
}
static void openLog() {
    static int file;
    file = stderr->_file;
    logWriter = new fsw::LogWriter([](const char* text, size_t length) {
        for (ssize_t n; length && (n = ::write(file, text, length)) > 0; length -= size_t(n)) text += n;
    });
    stderr->_write = [](struct _reent*, void*, const char* text,
                        _READ_WRITE_BUFSIZE_TYPE length) -> _READ_WRITE_RETURN_TYPE {
        logWriter->Add(text, size_t(length));
        if (logSync) logWriter->Drain();
        return length;
    };
    std::atexit(drainLog);
}
// At each tick's end, so that after a crash the file goes up to the tick before it. Loads have no ticks: there the log
// sink flushes, but seldom, because the card is busy with the level.
static void logFlush(bool frameEnd = false) {
    static uint64_t last, lastFrame;
    const uint64_t now = sceKernelGetProcessTimeWide();
    constexpr unsigned interval = 100000;
    if (frameEnd) lastFrame = now;
    else if (!logSync && (now - last < interval || now - lastFrame < interval)) return;
    last = now;
    std::fflush(stderr);
}
static unsigned presentFrom, lastPresent;
static bool (*worldQueued)();  // a posted view still waits for the world builder
static uint64_t serial;
// Presentation follows the simulation, never the reverse: every tick runs
// on the platform's tick schedule, and a tick presents only when the
// schedule is kept (the tick started at most half a tick late) and the
// recorder has reached the last world passes. A frame still goes out
// after a tenth of a second of ticks if the recorder is free.
static bool paced(unsigned tick) {
    static unsigned decided = ~0u;
    static bool result;
    if (tick != decided) {
        static unsigned previousLag;
        const unsigned prior = tick == decided + 1 ? previousLag : 0;
        decided = tick;
        const unsigned skipped = tick - lastPresent;
        const unsigned most = unsigned(MMI::VBlankRate()) / 10;
        using fsw::vita::ViewStart;
        const unsigned lag = fsw::vita::lagUs();
        previousLag = lag;
        const auto stage = worldStage.load(std::memory_order_acquire);
        const auto start = fsw::vita::viewStart(stage, recording,
                                                fsw::vita::parts::deferWorld, lag, prior, skipped, MMI::VBlankRate(),
                                                fsw::vita::aheadWorld, worldQueued && worldQueued());
        // Deferred views check the notification in Renderer::prepare,
        // after building the list, on either submission path.
        earlyView = start == ViewStart::Early;
        result = (!recording && skipped >= most) ||
                 (start != ViewStart::Skip && !fsw::vita::lateFrame(lag, MMI::VBlankRate()) &&
                  (start != ViewStart::CheckRing || !renderer || renderer->idle()));
        if (!result && fsw::vita::perf::detailed) {
            if (fsw::vita::lateFrame(lag, MMI::VBlankRate())) ++missedLate;
            else if (worldQueued && worldQueued()) ++missedQueued;
            else if (stage == WorldStage::Opaque) ++missedOpaque;
            else if (fsw::vita::finishingWorld(stage) || stage == WorldStage::Built) ++missedFinishing;
            else ++missedOther;
        }
    }
    return result;
}
// Keep the shell and its movies on their existing cadence.
static int missionCap() {
    return g_IsInShell ? 0 : ui::DisplayOptions().fps;
}
// last: a trace's final tick, which always presents (its capture)
static bool due(unsigned tick, bool last = false) {
    // Sample lag on the intervening tick too. Early views need the
    // previous sample to tell whether the simulation is catching up.
    return fsw::cycle::uncapped || !serial || last ||
           (paced(tick) && fsw::vita::due(tick, lastPresent, missionCap(), MMI::VBlankRate()));
}
#endif
static void closeLog() {
#ifdef __vita__
    drainLog();
#else
    std::fclose(stderr);
#endif
}
#include "ui/audio_menu.h"
#include "ui/profile.h"
#include "ui/shell.h"
#include "platform/open_url.h"
#include "ui/discord_menu.h"
#include "ui/ui_kbm.h"
#include <cstdio>
#include <cstdlib>
#ifdef __vita__
extern "C" int setenv(const char*, const char*, int);  // newlib (POSIX; hidden by the strict -std=c++20)
#endif
#include <iterator>
#include <exception>

#include "managers/random_manager.h"
#include "platform/frame_profile.h"
#include "ui/ui_menu.h"
#include "zero/zero_time.h"
#include <charconv>
#ifdef __vita__
#include "main/level.h"
#include "ui/ui_core.h"
#include <cstring>
#endif

#ifdef __vita__
namespace {
fsw::render::TextureId splash = 0;
uint64_t splashSerial = 0;

// SplashScreen's picture: the PSMCT16 frame-buffer image goes through the renderer core as a host -> local transfer
// into a frame of its own (Display::LoadImage), which the display shows until the next EndFrame. SplashScreen writes
// the display buffer itself, so the frame is shown as it is (no RGBREMAP pass).
void displayImage(const uint16_t* pixels, int width, int height) {
    using namespace fsw::render;
    std::vector<uint32_t> texels(size_t(width) * size_t(height));
    const fsw::gs::Texa texa{0, 0x80, false};  // the display shows RGB; alpha only matters for blending (none here)
    for (size_t i = 0; i < texels.size(); ++i) texels[i] = fsw::gs::expand16(pixels[i], texa) | 0x80000000u;
    const TextureImage* img = Textures().get(splash);
    if (!img || img->width != width || img->height != height) {
        Textures().destroy(splash);
        splash = Textures().createDynamic(width, height);
    }
    Textures().update(splash, texels.data());
    Display& d = GetDisplay();
    d.BeginFrame();
    d.LoadImage(splash, 0, 0, width, height);
    d.EndFrame(FrameOutput::Direct);
    splashSerial = d.shownSerial();
}

// The inventory alone selects the graphics reader. Files left over from
// another export never do.
void selectStreams(bool streams) {
    fsw::prepared::gxmFormat = streams ? fsw::prepared::GxmFormat::Level : fsw::prepared::GxmFormat::Separate;
}

bool checkPack(const std::filesystem::path& root) {
    std::ifstream manifest(root / fsw::vita::inventory, std::ios::binary);
    if (!manifest) return false;
    // Presence and version only: the launcher hashes every file after Prepare / copy ([vita] full_check=1 for a
    // full on-device check).
    bool streams = false;
    const bool ok = fsw::vita::verify(manifest, [&](const std::string& name, const std::string&) {
        std::error_code ec;
        return std::filesystem::is_regular_file(root / name, ec);
    }, fsw::vita::PackUse::Playback, &streams);
    selectStreams(streams);
    return ok;
}

// A pack this build cannot use: say so on screen (a silent exit looked
// like a crash) and return to LiveArea when the player closes the box.
// A pack from a PC / Xbox install made before the PC levels had their GXM caches (vita/pc, launcher/core/vita_pc.cpp):
// those levels would decode their textures on the handheld and run out of memory. Older packs also lack
// the shared reel and in-game movie tracks. Keep existing PS2 packs compatible.
bool pcCachesMissing(const std::filesystem::path& root) {
    const auto shell = fsw::pc::filePath("Chapters/Shell.pak");
    if (shell.empty()) return false;
    std::error_code ec;
    const auto cache = shell.filename().replace_extension(extension(fsw::prepared::gxmFormat));
    return !std::filesystem::is_regular_file(root / fsw::vita::panelInfo, ec) ||
           !std::filesystem::is_regular_file(root / "vita/pc" / cache, ec);
}

void showPackError(const std::filesystem::path& root, bool russian) {
    std::string header;
    std::ifstream manifest(root / fsw::vita::inventory, std::ios::binary);
    const bool old = (manifest && std::getline(manifest, header) && header.starts_with("FSW-VITA-") &&
                      !header.starts_with(std::string(fsw::vita::version) + " ")) || pcCachesMissing(root);
    static std::string text;
    if (russian) {
        text = old ? "Данные игры в ux0:data/FSW подготовлены старой версией лаунчера."
                   : "В ux0:data/FSW нет данных игры или они неполны.";
        text += "\n\nВ лаунчере FSW на ПК заново подготовьте файлы для Vita и скопируйте их на устройство.";
    } else text = old ? "The game data in ux0:data/FSW was prepared by an older launcher.\n\n"
                 "Open the FSW launcher on the PC, run Prepare for PlayStation Vita again "
                 "and copy the new data to the Vita."
               : "The game data in ux0:data/FSW is missing or incomplete.\n\n"
                 "Open the FSW launcher on the PC, run Prepare for PlayStation Vita "
                 "and copy the data to the Vita.";
    fsw::gxm::Display display;
    if (display.init() < 0) return;
    SceMsgDialogUserMessageParam message{};
    message.buttonType = SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    message.msg = reinterpret_cast<const SceChar8*>(text.c_str());
    SceMsgDialogParam param;
    sceMsgDialogParamInit(&param);
    param.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &message;
    if (sceMsgDialogInit(&param) < 0) return;
    fsw::vita::keyboardActive = true;  // the display's flips update the common dialog
    while (sceMsgDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
        if (display.begin(false) < 0 || display.end() < 0) break;
    }
    fsw::vita::keyboardActive = false;
    sceMsgDialogTerm();
}

bool checkPackFull(const std::filesystem::path& root) {
    std::ifstream manifest(root / fsw::vita::inventory, std::ios::binary);
    if (!manifest) return false;
    std::vector<char> buffer(64 * 1024);
    bool streams = false;
    const bool ok = fsw::vita::verify(manifest, [&](const std::string& name) -> std::string {
        std::ifstream source(root / name, std::ios::binary);
        if (!source) return {};
        fsw::Sha256 hash;
        while (source.read(buffer.data(), buffer.size()) || source.gcount())
            hash.update(buffer.data(), source.gcount());
        return source.eof() && !source.bad() ? hash.hex() : std::string{};
    }, fsw::vita::PackUse::Playback, &streams);
    selectStreams(streams);
    return ok;
}
}

extern "C" {
// The third mission of a sitting once found no gap for its largest table in 144 MiB. Beside those 144 MiB the user pool
// had 186 MiB free at the start and never under 149 MiB in a mission, so the heap can have 32 more. The rest is for GXM,
// the threads, films and a level's file while it is read (fsw::FileBytes, up to 45 MiB for a moment).
unsigned int _newlib_heap_size_user = 176 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;
unsigned int _pthread_stack_default_user = 128 * 1024;  // of every other thread (32 KiB are too few for Opus)
}

#endif

namespace {
fsw::input::Replay route;
unsigned limit;
fsw::vita::TouchScript touchScript;  // a trace's scripted touches ([trace] touch)
#ifdef __vita__
// A profile has 16 bytes including the terminator. The PAL editor
// remains available after cancellation or if the system dialog is busy.
struct ProfileKeyboard {
    SceWChar16 initial[16]{}, result[16]{};
    bool inEditor = false, startHeld = false;
    uint16_t held[fsw::input::kPorts]{};
    bool loaded = false;

    void open(const char* name) {
        static const SceWChar16 title[] = {'P','r','o','f','i','l','e',' ','n','a','m','e',0};
        for (unsigned i = 0; i < 16; ++i) initial[i] = static_cast<unsigned char>(name[i]);
        initial[15] = result[0] = 0;
        if (!loaded) loaded = sceSysmoduleLoadModule(SCE_SYSMODULE_IME) >= 0;
        SceImeDialogParam param;
        sceImeDialogParamInit(&param);
        param.type = SCE_IME_TYPE_BASIC_LATIN;
        param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
        param.maxTextLength = 15;
        param.title = title;
        param.initialText = initial;
        param.inputTextBuffer = result;
        int rc = sceImeDialogInit(&param);
        std::fprintf(stderr, "Profile keyboard open %08x\n", unsigned(rc));
        fsw::vita::keyboardActive = rc >= 0;
    }
    void update(fsw::input::InputFrame& input) {
        using namespace fsw::vita;
        const bool start = input.pad[0].buttons & fsw::input::kStart;
        const bool pressed = start && !startHeld;
        startHeld = start;
        const bool editing = MenuManager()->GetCurrentMenuCRC() == CalcStrCRC("NewProfileMenu");
        auto* field = editing ? dynamic_cast<CUITextEditControl*>(MenuManager()->FindControl(CalcStrCRC("NameEditText"))) : nullptr;
        if (field && field->text && !keyboardActive && ((!limit && !inEditor) || pressed)) open(field->text);
        inEditor = editing;
        if (keyboardActive && sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_FINISHED) {
            SceImeDialogResult info{};
            bool accept = sceImeDialogGetResult(&info) >= 0 && info.result == SCE_COMMON_DIALOG_RESULT_OK &&
                          info.button == SCE_IME_DIALOG_BUTTON_ENTER;
            sceImeDialogTerm();
            keyboardActive = false;
            for (int i = 0; i < fsw::input::kPorts; ++i) held[i] = input.pad[i].buttons;
            std::fprintf(stderr, "Profile keyboard accepted %d\n", int(accept));
            if (accept && field && field->text) {
                char name[16]{};
                unsigned n = 0;
                for (auto ch : result) {
                    if (!ch || n == 15) break;
                    if (ch >= 32 && ch <= 126 && (n || ch != ' ')) name[n++] = char(ch);
                }
                if (n) {
                    std::copy_n(name, n + 1, field->text);
                    field->edited = true;
                    field->Accept();
                }
            }
        }
        // Suppress only buttons held when the dialog closed. A resting
        // finger on the rear panel must not block subsequent face presses.
        for (int i = 0; i < fsw::input::kPorts; ++i) {
            auto& pad = input.pad[i];
            if (keyboardActive) {
                bool connected = pad.connected;
                pad = {};
                pad.connected = connected;
            } else if (held[i]) {
                held[i] &= pad.buttons;
                pad.buttons &= ~held[i];
                fsw::input::SetPressuresFromButtons(pad);
            }
        }
    }
    void close() {
        if (fsw::vita::keyboardActive) {
            sceImeDialogAbort();
            sceImeDialogTerm();
            fsw::vita::keyboardActive = false;
        }
        if (loaded) sceSysmoduleUnloadModule(SCE_SYSMODULE_IME);
    }
} keyboard;
unsigned audioFrom;
bool device;
#endif
uint32_t digest = 2166136261u;
void trace() {
    const auto* rand = CRandomManager::Get();
    const uint32_t menu = MenuManager()->GetCurrentMenuCRC();
    const uint32_t tick = MMI::BOLTVBlankCount;
    const uint32_t ms = ZeroTime::GetTimeMs();
    // Hash fixed-width values, independent of pointer size and object padding.
    for (uint32_t v : {tick, ms, menu, rand->HashState()}) {
        for (int shift = 0; shift < 32; shift += 8)
            digest = (digest ^ uint8_t(v >> shift)) * 16777619u;
    }
#ifdef __vita__
    // Sample before RunLevel frees the scene. The heap arena includes
    // idle pages, while the kernel reports unreserved pool space.
    if (tick == limit) {
        SceKernelFreeMemorySizeInfo memory{};
        memory.size = sizeof memory;
        const int status = sceKernelGetFreeMemorySize(&memory);
        const auto heap = mallinfo();
        std::fprintf(stderr, "Vita frame %u heap used %u arena %u, free status %d user %d cdram %d phy %d\n",
                     unsigned(tick), unsigned(heap.uordblks), unsigned(heap.arena), status, memory.size_user, memory.size_cdram,
                     memory.size_phycont);
    }
#endif
    if (tick % 100 == 0 || tick == limit)
        std::fprintf(stderr, "campaign_trace %u %u %08x %08x %08x\n", unsigned(tick), unsigned(ms),
                     unsigned(menu), unsigned(rand->HashState()), unsigned(digest));
}

#ifdef __vita__
// Keep recorded routes aligned to their historical 250-tick windows.
// Normal play writes just the summary every five seconds. Select + R
// runs a separate short window while the overlay is visible.
bool overlayOn;
struct PerfWindow {
    unsigned interval = 250;
    uint64_t start = 0, present = 0, gpuWait = 0;
    unsigned frames = 0, ticks = 0;
    double ms[fsw::profile::Count]{};
    double inclusive = 0;
    double tickMax = 0;  // the longest single tick: a one-off stall (menu load) versus a steady cost
    double scenes = 0, colour = 0, depth = 0, texels = 0, draws = 0, discards = 0, gpuFrame = 0, gpuEffects = 0, gpuDisplay = 0;
    // Returns true at the end of a window. The caller then reads the means and calls reset().
    bool tick() {
        if (!start) start = sceKernelGetProcessTimeWide();
        inclusive += fsw::profile::tickMs;
        if (!fsw::profile::enabled) return ++ticks >= interval;
        for (int i = 0; i < fsw::profile::Count; ++i) ms[i] += fsw::profile::ms[i];
        tickMax = std::max(tickMax, fsw::profile::ms[fsw::profile::Tick] + fsw::profile::ms[fsw::profile::List]);
        return ++ticks >= interval;
    }
    void presented(uint64_t us, const auto& r, size_t drawCount) {
        ++frames;
        if (!fsw::profile::enabled) return;
        present += us;
        gpuWait += r.finishWaitUs;
        scenes += r.scenes.scenes;
        colour += double(r.scenes.colourBytes);
        depth += double(r.scenes.depthBytes);
        texels += double(r.texels);
        draws += double(drawCount);
        discards += double(r.discardDraws);
        gpuFrame += r.scenes.frameUs * 1e-3;
        gpuEffects += r.scenes.effectUs * 1e-3;
        gpuDisplay += r.scenes.displayUs * 1e-3;
    }
    double fps(uint64_t now) const { return frames * 1e6 / double(std::max<uint64_t>(1, now - start)); }
    double perFrame(double v) const { return frames ? v / frames : 0.0; }
    void reset(uint64_t now) {
        const unsigned keep = interval;
        *this = {};
        interval = keep;
        start = now;
    }
};
PerfWindow window, screen{50};

// perf2: what the perf line leaves out (owner's real-Vita tests). Frame-to-frame time of presented frames as
// percentiles, CPU time of each of our threads (runClocks), the main thread's wait on its render helpers,
// memory, the clocks read back, port refills and file reads, each over the same 250-tick window.
struct Perf2Window {
    static constexpr unsigned kFrames = 512;
    float frameMs[kFrames]{};
    unsigned frames = 0;
    uint64_t lastPresent = 0, start = 0, helperWait = 0, ioUs = 0, ioBytes = 0, ioCalls = 0;
    unsigned empty = 0, submitted = 0;
    void presented(uint64_t now) {
        if (lastPresent && frames < kFrames) frameMs[frames++] = float(double(now - lastPresent) / 1000.0);
        lastPresent = now;
    }
    float percentile(float* sorted, unsigned n, double p) const {
        return n ? sorted[std::min<unsigned>(n - 1, unsigned(p * double(n - 1) + 0.5))] : 0.f;
    }
    void report(uint64_t now, unsigned ticks) {
        namespace perf = fsw::vita::perf;
        const double wall = double(std::max<uint64_t>(1, now - start));
        float sorted[kFrames];
        std::copy_n(frameMs, frames, sorted);
        std::sort(sorted, sorted + frames);
        char threads[320] = "";
        size_t used = 0;
        const unsigned slots = std::min(perf::threadSlots.load(std::memory_order_relaxed), perf::maxThreads);
        for (unsigned i = 0; i < slots && used < sizeof threads; ++i) {
            auto& slot = perf::threads[i];
            const int id = slot.id.load(std::memory_order_acquire);
            if (id <= 0) continue;
            SceKernelThreadInfo info{};
            info.size = sizeof info;
            if (sceKernelGetThreadInfo(id, &info) < 0) continue;
            const uint64_t run = info.runClocks;
            const double busy = start && slot.lastRun ? double(run - slot.lastRun) * 100.0 / wall : 0.0;
            slot.lastRun = run;
            used += size_t(std::snprintf(threads + used, sizeof threads - used, "%s%s %.0f%% cpu%d", used ? ", " : "",
                                         slot.name, busy, int(info.lastExecutedCpuId)));
        }
        const uint64_t waitNow = perf::helperWaitUs.load(std::memory_order_relaxed);
        const uint64_t ioUsNow = perf::ioUs.load(std::memory_order_relaxed);
        const uint64_t ioBytesNow = perf::ioBytes.load(std::memory_order_relaxed);
        const uint64_t ioCallsNow = perf::ioCalls.load(std::memory_order_relaxed);
        const auto audio = fsw::vita::audioCounts();
        SceKernelFreeMemorySizeInfo memory{};
        memory.size = sizeof memory;
        sceKernelGetFreeMemorySize(&memory);
        const auto heap = mallinfo();
        const double t = std::max(1u, ticks);
        std::fprintf(stderr, "perf2: frame ms p50 %.1f p95 %.1f p99 %.1f max %.1f (%u frames); threads %s; "
                             "helper-wait %.2f ms/tick; heap %u KiB, free user %d cdram %d phycont %d KiB; "
                             "clock cpu %d gpu %d bus %d xbar %d MHz; audio empty +%u submitted +%u; "
                             "io %.2f ms/tick %.1f KiB/s %u calls\n",
                     percentile(sorted, frames, .5), percentile(sorted, frames, .95), percentile(sorted, frames, .99),
                     frames ? sorted[frames - 1] : 0.f, frames, used ? threads : "-",
                     start ? double(waitNow - helperWait) / 1000.0 / t : 0.0, unsigned(heap.uordblks / 1024),
                     memory.size_user / 1024, memory.size_cdram / 1024, memory.size_phycont / 1024,
                     scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetBusClockFrequency(),
                     scePowerGetGpuXbarClockFrequency(), start && audio.empty >= empty ? audio.empty - empty : 0u,
                     start && audio.submitted >= submitted ? audio.submitted - submitted : 0u,
                     start ? double(ioUsNow - ioUs) / 1000.0 / t : 0.0,
                     start ? double(ioBytesNow - ioBytes) / 1024.0 * 1e6 / wall : 0.0,
                     start ? unsigned(ioCallsNow - ioCalls) : 0u);
        // the mission's list split into its parts, ms per drawn frame and per undrawn tick
        namespace parts = fsw::vita::parts;
        if (parts::renders[0] + parts::renders[1]) {
            if (const double n = parts::renders[1]) {
                std::fprintf(stderr, "mission per drawn frame: visible %.0f of %.0f, triangles %.0f\n",
                             parts::visible / n, parts::objects / n, parts::triangles / n);
                parts::triangles = parts::visible = parts::objects = 0;
            }
            char line[1024];
            size_t at = 0;
            for (int drawn = 1; drawn >= 0; --drawn) {
                const unsigned n = parts::renders[drawn];
                at += size_t(std::snprintf(line + at, sizeof line - at, "%s%u %s:", drawn ? "" : "; ", n,
                                           drawn ? "drawn" : "undrawn"));
                for (int i = 0; i < parts::Count && at < sizeof line; ++i) {
                    uint64_t us = parts::us[drawn][i];
                    if (i == parts::Overlay) us -= std::min(us, parts::us[drawn][parts::EndFrame]);
                    if (n && us) at += size_t(std::snprintf(line + at, sizeof line - at, " %s %.2f", parts::names[i],
                                                            double(us) / 1000.0 / n));
                }
            }
            std::fprintf(stderr, "list parts ms: %s\n", line);
            at = 0;
            for (int i = 0; i < parts::TickCount && at < sizeof line; ++i)
                if (parts::tickUs[i])
                    at += size_t(std::snprintf(line + at, sizeof line - at, " %s %.2f", parts::tickNames[i],
                                               double(parts::tickUs[i]) / 1000.0 / t));
            std::fprintf(stderr, "tick parts ms/tick:%s\n", at ? line : " -");
            std::fill_n(parts::tickUs, parts::TickCount, uint64_t(0));
            std::fill_n(&parts::us[0][0], 2 * parts::Count, uint64_t(0));
            parts::renders[0] = parts::renders[1] = 0;
        }
        frames = 0;
        start = now;
        helperWait = waitNow;
        ioUs = ioUsNow;
        ioBytes = ioBytesNow;
        ioCalls = ioCallsNow;
        empty = audio.empty;
        submitted = audio.submitted;
    }
} perf2;
// GPU self-test ([vita] gpu_selftest): the frame replays still due.
struct SelfTest {
    bool menu = false, mission = false, finalFrame = false;
    unsigned missionFrames = 0;
} selfTest;

void selfTestFrames(const fsw::render::DisplayList& list, fsw::gxm::Output out) {
    if (!selfTest.menu && !selfTest.mission) return;
    const auto draws = list.draws().size();
    if (selfTest.menu && g_IsInShell && draws >= 10) {
        selfTest.menu = false;
        renderer->measureFrame(list, out, "menu");
    }
    // After 250 mission presentations, when the camera has settled.
    if (selfTest.mission && !g_IsInShell && draws >= 100 && ++selfTest.missionFrames >= 250) {
        selfTest.mission = false;
        renderer->measureFrame(list, out, "mission");
        std::fprintf(stderr, "gpu selftest: done (set [vita] gpu_selftest=1 in fsw.ini to run it again)\n");
    }
}
// Only the main thread consumes completions and touches the perf windows.
// The worker owns the entire list, including the pose, HUD and effects, and
// resolves frozen world buckets and uploads resources before recording.
// Store access on the producer is fenced until the worker finishes.
struct RecordedFrame {
    fsw::render::DisplayList list;
    fsw::gxm::Output output;
    uint64_t start, posted, end, built, prepared;
    uint64_t partsUs[fsw::vita::parts::Count]{}, triangles = 0;
    double shadows = 0;
    bool world = false;
    unsigned tick;
    bool ok;
    std::atomic<bool> finished{false};  // set by the pipeline when recorded or dropped

    // The next frame can overwrite the renderer's counters before
    // the main thread collects this one.
    size_t draws;
    unsigned discardDraws;
    uint64_t finishWaitUs, texels;
    fsw::gxm::SceneStats scenes;

    void build() {
        namespace parts = fsw::vita::parts;
        // A queued view starts when the builder takes it.
        const uint64_t now = sceKernelGetProcessTimeWide();
        if (world && now > posted) start += now - posted, posted = now;
        built = posted;
        if (world) {
            if (fsw::vita::perf::detailed) parts::drawing = true;
            list.finishWorld();
            worldStage.store(WorldStage::Built, std::memory_order_release);
            built = sceKernelGetProcessTimeWide();
        }
    }

    void prepare() {
        namespace parts = fsw::vita::parts;
        // The producer fences both stores for every async list. Even
        // a small view can bring in several MiB of new geometry.
        ok = renderer->prepare(list);
        prepared = sceKernelGetProcessTimeWide();
        if (world) {
            if (ok) worldStage.store(WorldStage::Prepared, std::memory_order_release);
            if (fsw::vita::perf::detailed) {
                for (int i = 0; i < parts::Count; ++i)
                    partsUs[i] = std::exchange(parts::us[1][i], 0);
                triangles = std::exchange(parts::triangles, 0);
            }
            if (fsw::profile::enabled) shadows = std::exchange(fsw::profile::ms[fsw::profile::Shadows], 0.);
        }
        if (!ok) list.clear();
    }

    void record() {
        ok = renderer->record(list, output, true);
        end = sceKernelGetProcessTimeWide();
        draws = list.draws().size();
        discardDraws = renderer->discardDraws;
        finishWaitUs = renderer->finishWaitUs;
        texels = renderer->texels;
        scenes = renderer->scenes;
        // Keep the bank pinned until the last lighting read. A world
        // that retires earlier takes its own copy in Batches::retire.
        list.clear();
    }
};

struct Submission {
    RecordedFrame first, next, third;
    fsw::vita::NextView handoff;
    bool paired = false;
    uint64_t worldUs = 0, prepareUs = 0, recordUs = 0;
    unsigned completed = 0;

    static void drain();
    static void joinWorld();
    static void trim();

    fsw::vita::WorldPipeline<RecordedFrame> split;

    static void record(RecordedFrame& job) {
        job.build();
        job.prepare();
        if (job.ok) job.record();
    }

    void launchWorld(fsw::render::Display& display, fsw::gxm::Output output, unsigned tick) {
        auto& job = split.available(first, next, fsw::vita::aheadWorld ? &third : nullptr);
        display.takeShown(job.list);
        job.output = output;
        job.tick = tick;
        job.world = true;
        job.start = job.posted = sceKernelGetProcessTimeWide();
        // (ahead: the builder publishes Opaque when it takes the view)
        if (!fsw::vita::aheadWorld) worldStage.store(WorldStage::Opaque, std::memory_order_relaxed);
        recording = true;
        split.start(job);
        fsw::vita::joinWorld = joinWorld;
        fsw::render::acquireStores = drain;
    }

    void launch(fsw::gxm::Output video, unsigned frameTick, uint64_t before) {
        first.output = video;
        first.start = before;
        first.tick = frameTick;
        first.posted = sceKernelGetProcessTimeWide();
        worldStage.store(WorldStage::Building, std::memory_order_relaxed);
        recording = true;
        first.world = first.list.hasWorld();
        handoff.reset();
        fsw::render::helpers()[0].start([](void* p) {
            auto& job = *static_cast<Submission*>(p);
            record(job.first);
            if (job.handoff.take() && job.first.ok) {
                job.next.start = job.next.posted = sceKernelGetProcessTimeWide();
                record(job.next);
            }
        }, this);
        fsw::render::acquireStores = drain;
    }

    void account(const RecordedFrame& job) {
        if (job.world) {
            namespace parts = fsw::vita::parts;
            if (fsw::vita::perf::detailed) {
                for (int i = 0; i < parts::Count; ++i) parts::us[1][i] += job.partsUs[i];
                parts::triangles += job.triangles;
            }
            if (fsw::profile::enabled) fsw::profile::ms[fsw::profile::Shadows] += job.shadows;
        }
        if (!job.ok) {
            std::fprintf(stderr, "GXM submission failed at %u\n", job.tick);
            renderFailed = true;
            return;
        }
        ++completed;
        worldUs += job.built - job.posted;
        prepareUs += (job.posted - job.start) + (job.prepared - job.built);
        recordUs += job.end - job.prepared;
        const auto presentUs = job.end - job.start - (job.built - job.posted);
        window.presented(presentUs, job, job.draws);
        if (fsw::vita::perf::detailed) perf2.presented(job.end);
        if (overlayOn) screen.presented(presentUs, job, job.draws);
    }

    void collect(bool wait, bool keepRecorder = false) {
        if (!recording) return;
        if (split.active()) {
            split.collect(wait, [this](const RecordedFrame& job) { account(job); }, keepRecorder);
            recording = split.active();
            if (!recording) {
                fsw::render::acquireStores = nullptr;
                fsw::vita::joinWorld = nullptr;
            }
            return;
        }
        auto& worker = fsw::render::helpers()[0];
        if (wait) worker.wait();
        else if (!worker.poll()) return;
        recording = false;
        fsw::render::acquireStores = nullptr;
        account(first);
        if (paired) {
            if (first.ok) account(next);
            else next.list.clear();
            paired = false;
        }
    }
} submission;

static const bool worldQueuedSet = (worldQueued = [] { return submission.split.queued(); }, true);

void Submission::drain() {
    fsw::vita::perf::Span::Timer timer(fsw::vita::perf::liveStore);
    submission.collect(true);
}
void Submission::joinWorld() {
    fsw::vita::perf::Span::Timer timer(fsw::vita::perf::liveJoin);
    submission.collect(true, true);
}

void Submission::trim() {
    submission.collect(true);
    for (auto* job : {&submission.first, &submission.next, &submission.third}) job->list.trim();
    if (renderer) renderer->releaseDestroyed();
}
static const bool trimSet = (fsw::render::trimRecorder = Submission::trim, true);

char overlayLines[4][96];

void perfOverlay() {
    using namespace ui;
    auto face = FontSysGetFont(CalcStrCRC("OCRAEXT14"));
    if (!face.font) face = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
    if (!face.font || !overlayLines[0][0]) return;
    const QuadCorner panel[] = {{8, 18, 0, 0}, {8, 97, 0, 0}, {625, 97, 0, 0}, {625, 18, 0, 0}};
    DrawQuad(nullptr, panel, 0xd0000000);
    float y = 22;
    for (auto& line : overlayLines) {
        DrawText(face, .68f, .89f, 0, 44, y, line, std::strlen(line), 0xffffffff);
        y += 18;
    }
}

double profileTotal[fsw::profile::Count];  // the scopes since boot, for the trace summary

void reportPerf() {
    using namespace fsw::profile;
    const bool detailed = fsw::vita::perf::detailed;
    window.interval = fsw::vita::Diagnostics::windowTicks(limit != 0, MMI::VBlankRate());
    const bool logDue = window.tick(), screenDue = overlayOn && screen.tick();
    tickMs = 0;
    // A one-off shell stall gets its own line, so the log shows where it falls (the LaunchMenu / load lines around it).
    const double stall = fsw::profile::ms[Tick] + fsw::profile::ms[List];
    if (detailed && stall >= 8 && g_IsInShell && !fsw::cycle::uncapped)
        MMI::BootLog("slow tick: %.1f ms (tick %.1f, list %.1f, video %.1f)", stall, fsw::profile::ms[Tick],
                     fsw::profile::ms[List], fsw::profile::ms[Video]);
    if (enabled) {
        for (int i = 0; i < Count; ++i) {
            if (limit) profileTotal[i] += fsw::profile::ms[i];
            fsw::profile::ms[i] = 0;
        }
    } else fsw::profile::ms[Tick] = 0;
    if (!logDue && !screenDue) return;
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (logDue) {
        const auto& w = window;
        const double t = w.ticks;
        unsigned intervals[4];
        for (unsigned i = 0; i < 4; ++i)
            intervals[i] = fsw::vita::scanoutIntervals[i].exchange(0, std::memory_order_relaxed);
        const double scale = submission.completed ? 0.001 / submission.completed : 0;
        if (!detailed) {
            std::fprintf(stderr, "perf: %.1f fps, %.1f ticks/s, inclusive tick %.2f ms; %u async frames, "
                                 "ms/frame world %.2f prepare %.2f record %.2f; VBlanks 1/2/3/4+ %u %u %u %u; level %s\n",
                         w.fps(now), t * 1e6 / double(std::max<uint64_t>(1, now - w.start)), w.inclusive / t,
                         submission.completed, submission.worldUs * scale, submission.prepareUs * scale,
                         submission.recordUs * scale, intervals[0], intervals[1], intervals[2], intervals[3],
                         g_IsInShell ? "shell" : "mission");
        } else {
            std::fprintf(stderr, "perf: %.1f fps, %.1f ticks/s, ms/tick tick %.2f script %.2f decisions %.2f soldier %.2f list %.2f "
                             "poses %.2f cull %.2f light %.2f shadows %.2f particles %.2f audio %.2f video %.2f, longest tick %.1f; "
                             "ms/frame present %.2f gpu-wait %.2f; per frame scenes %.1f colour %.1f MB depth %.1f MB "
                             "fx-texels %.2f M draws %.0f discard %.0f; gpu-timed ms frame %.2f effects %.2f display %.2f; inclusive tick %.2f ms; level %s\n",
                             w.fps(now), t * 1e6 / double(std::max<uint64_t>(1, now - w.start)),
                             w.ms[0] / t, w.ms[1] / t, w.ms[2] / t, w.ms[3] / t, w.ms[4] / t, w.ms[5] / t, w.ms[6] / t,
                             w.ms[7] / t, w.ms[8] / t, w.ms[9] / t, w.ms[10] / t, w.ms[11] / t, w.tickMax,
                             w.perFrame(w.present / 1000.0), w.perFrame(w.gpuWait / 1000.0), w.perFrame(w.scenes),
                             w.perFrame(w.colour) / 1048576, w.perFrame(w.depth) / 1048576, w.perFrame(w.texels) / 1e6,
                             w.perFrame(w.draws), w.perFrame(w.discards), w.perFrame(w.gpuFrame), w.perFrame(w.gpuEffects), w.perFrame(w.gpuDisplay),
                             w.inclusive / t, g_IsInShell ? "shell" : "mission");
            perf2.report(now, window.ticks);
            std::fprintf(stderr, "overlap: skipped opaque/finishing/late/other/queued %u/%u/%u/%u/%u, count/total ms",
                         missedOpaque, missedFinishing, missedLate, missedOther, missedQueued);
            missedOpaque = missedFinishing = missedLate = missedOther = missedQueued = 0;
            fsw::vita::perf::liveJoin.report("join");
            fsw::vita::perf::liveStore.report("live-store");
            fsw::vita::perf::builderStore.report("build-store");
            fsw::vita::perf::uniformCopy.report("copy");
            std::fputc('\n', stderr);
            if (intervals[0] || intervals[1] || intervals[2] || intervals[3])
                std::fprintf(stderr, "locked scanout VBlanks 1/2/3/4+: %u %u %u %u\n",
                             intervals[0], intervals[1], intervals[2], intervals[3]);
            if (submission.completed) {
                std::fprintf(stderr, "async GXM: %u frames, ms/frame prepare %.2f record %.2f world %.2f\n",
                             submission.completed, submission.prepareUs * scale, submission.recordUs * scale,
                             submission.worldUs * scale);
            }
        }
        submission.worldUs = 0;
        submission.prepareUs = submission.recordUs = submission.completed = 0;
        window.reset(now);
    }
    if (screenDue) {
        const auto& w = screen;
        const double t = w.ticks;
        std::snprintf(overlayLines[0], sizeof overlayLines[0], "%.1f fps  present %.1f ms  gpu wait %.1f ms  draws %.0f",
                      w.fps(now), w.perFrame(w.present / 1000.0), w.perFrame(w.gpuWait / 1000.0), w.perFrame(w.draws));
        std::snprintf(overlayLines[1], sizeof overlayLines[1], "ms/tick  tick %.1f  script %.1f  AI %.1f  soldier %.1f",
                      w.ms[Tick] / t, w.ms[Script] / t, w.ms[Decisions] / t, w.ms[Soldier] / t);
        std::snprintf(overlayLines[2], sizeof overlayLines[2], "list %.1f  poses %.1f  shadows %.1f  audio %.1f  video %.1f",
                      w.ms[List] / t, w.ms[Poses] / t, w.ms[Shadows] / t, w.ms[Audio] / t, w.ms[Video] / t);
        if (w.gpuFrame + w.gpuEffects + w.gpuDisplay > 0)
            std::snprintf(overlayLines[3], sizeof overlayLines[3], "scenes %.1f  GPU ms frame %.1f  fx %.1f  display %.1f",
                          w.perFrame(w.scenes), w.perFrame(w.gpuFrame), w.perFrame(w.gpuEffects),
                          w.perFrame(w.gpuDisplay));
        else
            std::snprintf(overlayLines[3], sizeof overlayLines[3], "scenes %.1f  colour %.1f MB  depth %.1f MB  fx %.1f M",
                          w.perFrame(w.scenes), w.perFrame(w.colour) / 1048576, w.perFrame(w.depth) / 1048576,
                          w.perFrame(w.texels) / 1e6);
        screen.reset(now);
    }
}

// Select + R toggles the overlay. The pair is hidden from the game while held.
void overlayToggle(fsw::input::InputFrame& in) {
    static bool held;
    constexpr uint16_t combo = fsw::input::kSelect | fsw::input::kR1;
    auto& pad = in.pad[0];
    const bool down = (pad.buttons & combo) == combo;
    if (down && !held && !fsw::cycle::uncapped) {
        // The world worker also reads the profile switch. Finish its
        // scopes before changing it, and discard a stale overlay window.
        submission.collect(true);
        overlayOn = !overlayOn;
        fsw::profile::enabled = overlayOn || fsw::vita::perf::detailed;
        screen.reset(sceKernelGetProcessTimeWide());
        overlayLines[0][0] = 0;
        fsw::cycle::panel = overlayOn ? perfOverlay : nullptr;
    }
    held = down || (held && (pad.buttons & combo));
    if (held) {
        pad.buttons &= ~combo;
        fsw::input::SetPressuresFromButtons(pad);
    }
}

// The audio port owns Render until stop() joins it. Only the game
// thread opens streams and calls Feed. Like the desktop callback this
// can run before InitAudio has published its mixer.
void mixAudio(int16_t* pcm, int frames) {
    if (auto* mixer = MMI::AudioMixer()) {
        mixer->Render(pcm, frames);
        static fsw::audio::Output output;
        const int settings = ui::AudioOptions().output.load();
        output.process(pcm, frames, settings & 3, settings & 8, settings & 4);
    } else {
        std::fill_n(pcm, frames * 2, int16_t{});
    }
    fsw::vita::voice::mix(pcm, frames);
}
#endif

bool frame() {
#ifdef __vita__
    if (device) {
        fsw::vita::resumeIfNeeded();
        ui::TickOnline();
    }
#endif
    fsw::input::InputFrame in;
    if (limit) {
        in = route.at(MMI::BOLTVBlankCount);
        in.pad[0].connected = true;
    }
#ifdef __vita__
    else if (fsw::cycle::shell) {
        in.pad[0].connected = true;
#ifdef FSW_LEVEL_CYCLER
        if (!fsw::cycle::MenuWarmup() && !fsw::cycle::scriptedMenus &&
            !(fsw::cycle::scriptedOrders && MissionHudInput()) &&
            MMI::BOLTVBlankCount % 8 == 2)
            in.pad[0].buttons = fsw::input::kCross;
#endif
    } else {
        in = fsw::vita::poll();
        overlayToggle(in);
    }
#endif
    {
        // QoL: the touch panels' GPS / REPORT icons and the rear Facing tap (ui/vita_touch.h); the clock is the
        // ticks' own, so a trace maps its scripted touches the same on every run
        static uint32_t touchMs = 0;
        touchMs += 1000u / unsigned(std::max(1, MMI::VBlankRate()));
#ifdef __vita__
        if (!limit && !fsw::cycle::shell) ui::vitatouch::Frame(in, fsw::vita::touches(), touchMs);
#endif
        if (limit && !touchScript.entries.empty())
            ui::vitatouch::Frame(in, touchScript.at(MMI::BOLTVBlankCount), touchMs);
    }
#ifdef __vita__
    // Owner 2026-12-15: profile names use the game's own on-screen keyboard, not the system IME.
    (void)keyboard;
#endif
    // the Vita prompts: L / R, Start / Select and the touch zones for L2 / R2 / L3 / R3
    ui::kbm::SetFrame(in, 960, 544, 960, 544, fsw::input::ControllerFamily::Vita);
    for (int i = 0; i < fsw::input::kPorts; ++i) {
        auto& pad = MMI::sPs2pads[i * 4];
        pad.ready = in.pad[i].connected;
        pad.curId = 7;
        pad.type = 4;
        fsw::input::BuildPs2PadData(in.pad[i], pad.data);
    }
    MMI::VSyncInterrupt();
    MMI::DoBackgroundChores();

    // Without a working device, advance voice reports on the tick
    // clock. This is also the host trace and headless test path.
#ifdef __vita__
    if (!fsw::vita::playing())
#endif
    {
        if (auto* mixer = MMI::AudioMixer()) {
            fsw::profile::Scope timer(fsw::profile::Audio);
            int16_t pcm[fsw::maxTickMs * (fsw::audio::Mixer::kOutputRate / 1000) * 2];
            mixer->Render(pcm, MMI::VBlankStepMs() * 48);
        }
    }
    // the sharp fonts at the picture's height (its Resolution); their cache uploads, replaced atlases freed
    fsw::sharpfonts::SetOutputHeight(ui::DisplayOptions().internalHeight);
    fsw::sharpfonts::Flush();
#ifdef __vita__
    submission.collect(limit && MMI::BOLTVBlankCount >= limit);
    if (renderFailed) return false;
    auto& display = fsw::render::GetDisplay();
    if (splash && display.shownSerial() != splashSerial) {
        fsw::render::Textures().destroy(splash);
        splash = 0;
    }
    static unsigned presentations = 0;
    const auto& video = ui::DisplayOptions();
    if (due(MMI::BOLTVBlankCount, limit && MMI::BOLTVBlankCount >= limit) && (!limit || (presentFrom && MMI::BOLTVBlankCount >= presentFrom)) &&
        display.shownSerial() != serial) {
        serial = display.shownSerial();
        lastPresent = MMI::BOLTVBlankCount;
        ++presentations;
#ifdef FSW_LEVEL_CYCLER
        const uint64_t before = fsw::cycle::uncapped ? sceKernelGetProcessTimeWide() : 0;
#endif
        const fsw::gxm::Output output{video.brightness, video.tone, video.ps2Picture != 0, video.internalHeight,
                                      missionCap() != 0 && !fsw::cycle::uncapped};
        const bool async = pipeline && !g_IsInShell && !fsw::cycle::uncapped && !selfTest.mission &&
                           (display.shown().hasWorld() || display.shown().uniformCount() != 0) &&
                           !fsw::render::ReserveHelpers::active() &&
                           fsw::render::threadCount() > 1 && (!limit || MMI::BOLTVBlankCount < limit);
        const bool split = async && display.shown().hasWorld() && MMI::VBlankRate() == 30 &&
                           fsw::render::threadCount() >= 3;
        // Offer the second list only after the previous worker has
        // published its final stage. Then Building cannot be overwritten
        // with a stale Prepared. All store accesses still join both.
        const bool queue = async && !split && !submission.split.active() && earlyView && recording &&
                           !submission.paired && submission.first.world && display.shown().hasWorld() &&
                           worldStage.load(std::memory_order_acquire) == WorldStage::Prepared;
        if (queue) {
            auto& next = submission.next;
            display.takeShown(next.list);
            next.tick = lastPresent;
            next.output = output;
            next.world = true;
            worldStage.store(WorldStage::Building, std::memory_order_relaxed);
            submission.paired = submission.handoff.offer();
        }
        if (split && fsw::vita::aheadWorld) {
            // Queue behind the running build; join only if a view still waits for it.
            // A picture that launch() records (a mission's first) uses the list the
            // pipeline would hand out now: finish it first.
            submission.collect(!submission.split.active());
            if (submission.split.queued() || submission.split.inFlight() >= 3) submission.collect(true, true);
            if (renderFailed) return false;
        } else if (!queue || !submission.paired) {
            submission.collect(true, split);
            if (renderFailed) return false;
        }
        const uint64_t presentStart = sceKernelGetProcessTimeWide();
        if (split) {
            submission.launchWorld(display, output, lastPresent);
        } else if (async) {
            if (!submission.paired) {
                if (queue) std::swap(submission.first.list, submission.next.list);
                else display.takeShown(submission.first.list);
                submission.launch(output, lastPresent, presentStart);
            }
        } else {
            if (display.shown().hasWorld()) display.finishWorld();
            worldStage.store(WorldStage::Building, std::memory_order_relaxed);
            if (!renderer->present(display.shown(), output)) {
                std::fprintf(stderr, "GXM submission failed at %u\n", unsigned(MMI::BOLTVBlankCount));
                renderFailed = true;
                return false;
            }
#ifdef FSW_LEVEL_CYCLER
            if (fsw::cycle::uncapped) fsw::cycle::Presented(before, renderer->streamBytes, renderer->ringBytes, *renderer);
#endif
            const uint64_t presentUs = sceKernelGetProcessTimeWide() - presentStart;
            selfTestFrames(display.shown(), output);
            window.presented(presentUs, *renderer, display.shown().draws().size());
            if (fsw::vita::perf::detailed) perf2.presented(presentStart + presentUs);
            if (overlayOn) screen.presented(presentUs, *renderer, display.shown().draws().size());
        }
    }
    if (!fsw::cycle::uncapped) reportPerf();
    if (presentFrom && MMI::BOLTVBlankCount == limit) {
        std::fprintf(stderr, "Vita output %d lines, %d fps cap, %u presentations from %u through %u\n",
                     video.internalHeight, video.fps, presentations, presentFrom, lastPresent);
        std::fprintf(stderr, "Presented %u draws at %u\n", unsigned(display.shown().draws().size()), limit);
    }
#ifdef FSW_LEVEL_CYCLER
    if (fsw::cycle::shell && !fsw::cycle::uncapped) fsw::cycle::Observe();
#endif
#endif
#ifdef __vita__
    if (limit && fsw::vita::perf::detailed) trace();
#else
    if (limit) trace();
#endif
#ifdef __vita__
    if (!device && audioFrom && MMI::BOLTVBlankCount >= audioFrom) {
        fsw::vita::start(mixAudio);
        device = true;
    }
    logFlush(true);
    if (device) fsw::vita::wait();
    // The final trace presentation is synchronous. Replay it with the
    // scene still live, after collecting the normal timing and audio.
    if (selfTest.finalFrame && lastPresent == limit) {
        if (device) {
            fsw::vita::stop();
            device = false;
        }
        renderer->measureFrame(display.shown(), {video.brightness, video.tone, video.ps2Picture != 0,
                                                 video.internalHeight}, "trace");
    }
#endif
    return !limit || MMI::BOLTVBlankCount < limit;
}
}

static int run(int argc, char** argv) {
#ifdef __vita__
    (void)argc;
    (void)argv;
    MMI::SetBOLTPath(fsw::vita::root);
    const auto& root = MMI::GetBOLTPath();
#else
    if (argc != 3) return 2;
    MMI::SetBOLTPath(argv[1]);
    const std::filesystem::path root(argv[2]);
#endif
    for (const char* mode : {"w", "a"})  // emptied, and then only added to: so it goes on after a return (platform/vita_open_files.h)
        if (!std::freopen((root / "boot.log").c_str(), mode, stderr)) return 1;
#ifdef __vita__
    // Buffered: an unbuffered stderr wrote each boot.log line in several memory card writes. Flushed at each tick's
    // end (logFlush), on exit and in the terminate handler. [vita] log_sync = 1 waits for the card at every line (a
    // hard crash then keeps the last lines too).
    static char logBuffer[64 * 1024];
    std::setvbuf(stderr, logBuffer, _IOFBF, sizeof logBuffer);
    openLog();
#else
    std::setvbuf(stderr, nullptr, _IONBF, 0);
#endif
    std::set_terminate([] {
        // the exception's reason (std::bad_alloc on the handheld: the heap is the limit) and the heap at that point
        const char* reason = "no exception";
        if (auto current = std::current_exception()) {
            try {
                std::rethrow_exception(current);
            } catch (const std::exception& e) {
                reason = e.what();
            } catch (...) {
                reason = "unknown exception";
            }
        }
#ifdef __vita__
        const auto heap = mallinfo();
        std::fprintf(stderr, "terminate at VBlank %u: %s (heap used %u arena %u)\n", unsigned(MMI::BOLTVBlankCount),
                     reason, unsigned(heap.uordblks), unsigned(heap.arena));
#else
        std::fprintf(stderr, "terminate at VBlank %u: %s\n", unsigned(MMI::BOLTVBlankCount), reason);
#endif
        closeLog();
        std::abort();
    });
    CProfileManager::SetSaveRoot(root / "saves");
#ifdef __vita__
    // Seconds since start on every boot log line: load phases on hardware.
    MMI::SetBootLogSink([](const char* line) {
        std::fprintf(stderr, "[%.3f] %s\n", sceKernelGetProcessTimeWide() * 1e-6, line);
        logFlush();
    });
    // Co-op voice chat's microphone and loudspeaker (open mic: no push-to-talk key on the handheld).
    fsw::coop::voiceDevice = {fsw::vita::voice::openCapture, fsw::vita::voice::closeCapture,
                              fsw::vita::voice::readCapture, fsw::vita::voice::play, nullptr, nullptr};
#else
    MMI::SetBootLogSink([](const char* line) { std::fprintf(stderr, "%s\n", line); });
#endif
    MMI::SetVSyncHook(frame);
#ifdef __vita__
    MMI::presentationDue = [] {
        const unsigned tick = MMI::BOLTVBlankCount + 1;
        // The final trace frame bypasses pacing and always joins first.
        submission.collect(limit && tick >= limit);
        if (renderFailed) return false;
        fsw::vita::parts::deferWorld = pipeline && worldPipeline && !g_IsInShell && !fsw::cycle::uncapped &&
                                      !selfTest.mission && fsw::render::threadCount() > 1;
        return (!limit || (presentFrom && tick >= presentFrom)) && due(tick, limit && tick >= limit);
    };
#endif
    std::string ini;
    const bool iniRead = fsw::readWholeFile(root / "fsw.ini", ini) != fsw::FileRead::Failed;
    if (!iniRead) std::fprintf(stderr, "fsw.ini can't be read: standard settings\n");
    const auto settings = [&] {
        auto file = fsw::ini::parse(ini);
        if (!fsw::DevSwitches())  // [trace] is this program's way to the development switches
            std::erase_if(file.sections, [](const auto& s) { return fsw::ini::keyForm(s.name) == "trace"; });
        return file;
    }();
    ui::AudioOptions().load(settings);
#ifndef __vita__
    if (const auto* value = settings.find("game", "prepared")) fsw::prepared::enabled = *value != "0";
#endif
#ifdef __vita__
    if (const auto* value = settings.find("vita", "log_sync"); value && *value == "1") {
        logSync = true;
        std::fflush(stderr);
    }
#endif
#ifdef __vita__
    const auto* scripts = settings.find("trace", "scripts");
    fsw::vita::parts::traceScripts = logSync || (scripts && *scripts == "1");
    const fsw::vita::Diagnostics diagnostics(settings);
    fsw::vita::perf::detailed = diagnostics.detailed;
    fsw::profile::enabled = diagnostics.detailed;
    const auto* threads = settings.find("display", "threads");
    fsw::render::vitaThreads = fsw::render::threadLimit(threads ? *threads : "", fsw::render::vitaCores, fsw::render::vitaCores);
    fsw::render::bindLane(0);
#endif
    if (const auto* code = settings.find("game", "language"))
        if (int language = LanguageFromCode(*code)) SetPresetLanguage(language);
    // dev: the recorded routes' PS2 language menu (desktop fsw.ini [developer] language_menu, notes/ROUTES.md)
    if (const auto* menu = settings.find("developer", "language_menu")) SetLanguageMenu(*menu == "1");
#ifdef __vita__
    int systemLanguage = 0;
    // The system language (Settings > Language), English when the game does not have it (PickLanguage).
    {
        SceAppUtilInitParam init{};
        SceAppUtilBootParam boot{};
        sceAppUtilInit(&init, &boot);  // (already initialised is fine)
        int lang = -1;
        if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang) >= 0) {
            static const char* const kLocales[] = {"ja", "en", "fr", "es", "de", "it", "nl", "pt", "ru", "ko",
                                                   "zh", "zh", "fi", "sv", "da", "no", "pl", "pt", "en", "tr"};
            if (lang >= 0 && lang < int(std::size(kLocales))) systemLanguage = LanguageFromLocale(kLocales[lang]);
            SetSystemLanguage(systemLanguage);
        }
    }
    // The Online menu's Open Link (ui/discord_menu.h): the system web browser
    ui::discord::SetLinkOpener(fsw::platform::openUrl);
#endif
#ifdef FSW_WARRIORSPY_DEV_SERVER  // development builds only (network/warriorspy.h): a local WarriorSpy server
    if (const auto* server = settings.find("warriorspy", "host"); server && !server->empty()) fsw::warriorspy::host = *server;
    if (const auto* key = settings.find("warriorspy", "key")) fsw::warriorspy::serverKey = *key;
#endif
    if (const auto* value = settings.find("warriorspy", "ping_routers")) fsw::warriorspy::pingRouters = *value != "0";
    if (const auto* value = settings.find("trace", "frames")) {
        const auto end = value->data() + value->size();
        auto parsed = std::from_chars(value->data(), end, limit);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !limit || !route.open(root / "input.route")) {
            std::fprintf(stderr, "Invalid trace frame count or input.route\n");
            return 2;
        }
        CProfileManager::SetSaveRoot(root / "trace-saves");
        // the route's `Mission` / `Wait` anchors as on the desktop (main.cpp missionTick / scriptCallback): the
        // Vita's longer loads would otherwise leave the presses behind the mission
        fsw::cycle::devTick = [](int tick) {
            if (tick >= 0) return;
            const int32_t shift = route.MissionStarted(MMI::BOLTVBlankCount);
            touchScript.shift = shift;
            std::fprintf(stderr, "mission: loaded at VBlank %u (route moved by %d)\n", unsigned(MMI::BOLTVBlankCount), int(shift));
        };
        fsw::cycle::devScript = [](const char* name) {
            if (!route.waitingFor(name)) return;
            const int32_t shift = route.Reached(name, MMI::BOLTVBlankCount);
            std::fprintf(stderr, "route: %s at VBlank %u (route moved by %d)\n", name, unsigned(MMI::BOLTVBlankCount), int(shift));
        };
        if (const auto* touches = settings.find("trace", "touch"); touches && !touchScript.parse(*touches)) {
            std::fprintf(stderr, "Invalid trace touch script\n");
            return 2;
        }
        // dev only: straight into a mission as FSW_DEV_DEPLOY on the desktop (notes/ROUTES.md), e.g. deploy = E3
        if (const auto* deploy = settings.find("trace", "deploy")) SetDevDeploy(*deploy);
        // Replay the desktop's paths in the same mission on Vita and vita-trace.
        if (const auto* orders = settings.find("trace", "orders"); orders && !orders->empty()) {
            if (setenv("FSW_DEV_ORDERS", orders->c_str(), 1) != 0) {
                std::fprintf(stderr, "Unable to set trace orders\n");
                return 2;
            }
        }
        // the desktop's FSW_DEV_TEAMORDERS (dev_orders.h: grenades, fire, moves) for measured firefight routes
        if (const auto* orders = settings.find("trace", "teamorders"); orders && !orders->empty()) {
            if (setenv("FSW_DEV_TEAMORDERS", std::string(*orders).c_str(), 1) != 0) {
                std::fprintf(stderr, "Unable to set trace team orders\n");
                return 2;
            }
        }
        // the desktop's [developer] soldiers_cant_die: with it, scripted orders can play a whole mission
        if (const auto* value = settings.find("trace", "soldiers_cant_die")) fsw::game::soldiersCantDie = *value == "1";
        // the desktop's FSW_DEV_CONFIRM_SAVES: save points answer their question themselves
        if (const auto* value = settings.find("trace", "confirm_saves")) setenv("FSW_DEV_CONFIRM_SAVES", std::string(*value).c_str(), 1);
        // the desktop's FSW_DEV_EFFECTS / FSW_DEV_CAMERA (effects_level.h, mission_handler.cpp DevCamera) for picture
        // comparisons of the same effects from the same view
        for (const auto& [key, name] : {std::pair{"effects", "FSW_DEV_EFFECTS"}, std::pair{"camera", "FSW_DEV_CAMERA"}}) {
            const auto* value = settings.find("trace", key);
            if (value && !value->empty() && setenv(name, std::string(*value).c_str(), 1) != 0) {
                std::fprintf(stderr, "Unable to set trace %s\n", key);
                return 2;
            }
        }
        // Benchmark the existing PC detail levels with the same trace on
        // both platforms. Keep normal Vita play at the original LODs.
        const auto detail = fsw::game::ReadOptions(settings);
        auto& options = fsw::game::Options();
        options.environmentHigh = detail.environmentHigh;
        options.characterDetail = detail.characterDetail;
        // a trace may pick the HUD panels' aspect ([graphics] hud_aspect; play keeps the whole width)
        if (settings.find("graphics", "hud_aspect")) options.hudAspect = detail.hudAspect;
        std::fprintf(stderr, "trace detail: environment %s, character %s\n",
                     options.environmentHigh ? "high" : "low", fsw::game::CharacterDetailName(options.characterDetail));
    }
#ifdef __vita__
#ifdef FSW_LEVEL_CYCLER
    if (const auto* sequence = settings.find("trace", "cycle")) {
        if (limit || !fsw::cycle::Start(*sequence)) return 2;
        CProfileManager::SetSaveRoot(root / "cycle-saves");
        // the desktop's FSW_DEV_TEAMORDERS (scripted team orders for the crossplay checks; no spaces before ';')
        // and FSW_WARRIORSPY_RELAY (the session through the server's relay, no punching)
        if (const auto* orders = settings.find("trace", "teamorders"))
            setenv("FSW_DEV_TEAMORDERS", std::string(*orders).c_str(), 1);
        if (const auto* relay = settings.find("trace", "relay")) setenv("FSW_WARRIORSPY_RELAY", std::string(*relay).c_str(), 1);
        // a real WarriorSpy account for the online cycler: an uploaded "nick password" file, deleted once read
        if (const auto* account = settings.find("trace", "account"); account && !account->empty()) {
            setenv("FSW_DEV_ACCOUNT", std::string(*account).c_str(), 1);
            setenv("FSW_DEV_ACCOUNT_REMOVE", "1", 1);
        }
    }
#endif
    fsw::vita::recoverSaves(CProfileManager::SaveRoot());
    std::fprintf(stderr, "boot: checking pack\n");
    const auto* fullCheck = settings.find("vita", "full_check");
    fsw::prepared::checkBytes = fullCheck && *fullCheck == "1";
    if (!(fullCheck && *fullCheck == "1" ? checkPackFull(root) : checkPack(root)) || pcCachesMissing(root)) {
        std::fprintf(stderr, "Missing, incompatible or corrupt Vita pack (this build reads %s)\n", fsw::vita::version);
        closeLog();
        const auto* code = settings.find("game", "language");
        const int preset = code ? LanguageFromCode(*code) : 0;
        showPackError(root, (preset ? preset : systemLanguage) == kLanguageRussian);
        return 2;
    }
    // development: the in-game movies' prepared AVC against the archive's IPU frames (vita_movie_check.h)
    if (const auto* movies = settings.find("vita", "movie_check"); movies && *movies == "1")
        fsw::vita::checkMovies(root);
    auto& video = ui::DisplayOptions();
    auto readVideo = [&](const char* key, int& setting, int low, int high) {
        if (auto* value = settings.find("display", key)) {
            int v;
            auto end = value->data() + value->size();
            auto result = std::from_chars(value->data(), end, v);
            if (result.ec == std::errc{} && result.ptr == end && v >= low && v <= high) setting = v;
        }
    };
    readVideo("brightness", video.brightness, 50, 150);
    video.tone = ui::ToneFromSettings(settings.find("display", "colours"), settings.find("display", "ps2_colours"));
    readVideo("ps2_picture", video.ps2Picture, 0, 1);
    readVideo("sharp_fonts", video.sharpFonts, 0, 1);
    fsw::sharpfonts::SetSharp(video.sharpFonts != 0);
    if (const auto* v = settings.find("graphics", "original_menu_art"))  // ui/our_art.h (the desktop's ReadOptions)
        fsw::game::Options().originalMenuArt = *v == "1";
    if (!fsw::maps::SetFile("app0:maps.pack")) MMI::BootLog("maps.pack: missing or damaged");
    {
        // the PC extras page and the field of view (the desktop's ReadOptions; the rest of [graphics] is desktop only)
        const auto read = fsw::game::ReadOptions(settings);
        auto& o = fsw::game::Options();
        o.stressedVoices = read.stressedVoices, o.lastingBulletHoles = read.lastingBulletHoles;
        o.visibleFlies = read.visibleFlies, o.burningBuildings = read.burningBuildings;
        o.fasterAiAwareness = read.fasterAiAwareness, o.bodyLimit = read.bodyLimit, o.fieldOfView = read.fieldOfView;
        o.pcArt = read.pcArt, o.startFilm = read.startFilm;
    }
    video.internalHeight = 544;
    video.fps = fsw::vita::defaultCap;
    readVideo("internal_height", video.internalHeight, 368, 544);
    video.internalHeight = fsw::vita::resolution(video.ps2Picture ? 544 : video.internalHeight).height;
    readVideo("fps", video.fps, 0, 50);
    video.fps = fsw::vita::frameCap(video.fps);
    ui::kbm::SetAtlasLoader(fsw::prompts::atlas);
    // Options > Touch controls (ui/vita_touch.h); the old zone order (touch_order) has no meaning any more
    if (const auto* v = settings.find("controls", "touch_icons")) fsw::vita::touchOptions.icons = *v != "0";
    if (const auto* v = settings.find("controls", "rear_facing")) fsw::vita::touchOptions.rearFacing = *v != "0";
    const auto fill = [](fsw::ini::Document& doc) {
        ui::AudioOptions().save(doc);
        const auto& v = ui::DisplayOptions();
        doc.set("display", "internal_height", std::to_string(v.internalHeight));
        doc.set("display", "fps", std::to_string(v.fps));
        doc.set("display", "brightness", std::to_string(v.brightness));
        doc.set("display", "colours", ui::ToneName(v.tone));
        doc.set("display", "ps2_picture", std::to_string(v.ps2Picture));
        doc.set("display", "sharp_fonts", std::to_string(v.sharpFonts));
        doc.set("graphics", "original_menu_art", fsw::game::Options().originalMenuArt ? "1" : "0");
        {
            const auto o = fsw::game::SavedOptions();  // (the player's own gameplay values during a co-op session)
            doc.set("graphics", "field_of_view", std::to_string(o.fieldOfView));
            doc.set("extras", "stressed_voices", o.stressedVoices ? "1" : "0");
            doc.set("extras", "lasting_bullet_holes", o.lastingBulletHoles ? "1" : "0");
            doc.set("extras", "visible_flies", o.visibleFlies ? "1" : "0");
            doc.set("extras", "burning_buildings", o.burningBuildings ? "1" : "0");
            doc.set("extras", "faster_ai_awareness", o.fasterAiAwareness ? "1" : "0");
            doc.set("extras", "body_limit", o.bodyLimit ? "1" : "0");
            doc.set("extras", "pc_art", fsw::game::PcArtName(o.pcArt));
            doc.set("extras", "start_film", fsw::StartFilmName(o.startFilm));
        }
        doc.erase("controls", "touch_order");
        doc.set("controls", "touch_icons", fsw::vita::touchOptions.icons ? "1" : "0");
        doc.set("controls", "rear_facing", fsw::vita::touchOptions.rearFacing ? "1" : "0");
    };
    fsw::ini::Unread unread;
    if (!iniRead) fill(unread.emplace());
    video.apply = [settings, root, fill, unread]() mutable {
        fsw::sharpfonts::SetSharp(ui::DisplayOptions().sharpFonts != 0);
        bool saved;
        if (unread) {
            saved = fsw::ini::save(root / "fsw.ini", unread, fill, {});
        } else {  // (as it was at the start)
            auto doc = settings;
            fill(doc);
            saved = fsw::ini::writeFileAtomic(root / "fsw.ini", fsw::ini::serialize(doc, {}));
        }
        if (!saved) std::fprintf(stderr, "Could not save fsw.ini\n");
        UIOptionsSaved(saved);
    };
    // (recorded routes count the VBlanks of the logo films)
    if (!limit && !fsw::cycle::shell) {
        if (fsw::game::Options().startFilm == fsw::StartFilm::New) fsw::intro::PrepareReel();
        gStartFilm = [] {
            submission.collect(true);
            serial = fsw::render::GetDisplay().shownSerial();
            PlayStartFilm(renderer->screen());
        };
    }
    fsw::gxm::Renderer graphics;
    // half_bloom: on by default (owner 2026-12-16: the half-size PC bloom mask is not visibly different and saves
    // about 5 ms of GPU time per native frame); half_bloom = 0 gives the full-size mask
    int separable = 1, halfBloom = 1;
    readVideo("half_bloom", halfBloom, 0, 1);
    readVideo("fx_separable", separable, 0, 1);
    if (const auto* value = settings.find("trace", "present_from")) {
        auto end = value->data() + value->size();
        auto parsed = std::from_chars(value->data(), end, presentFrom);
        if (parsed.ec != std::errc{} || parsed.ptr != end || presentFrom > limit) return 2;
    }
    if (const auto* value = settings.find("vita", "pc_palette"))
        fsw::gxm::compactPalette = *value != "0";
    if (const auto* value = settings.find("vita", "pc_sky"))
        fsw::gxm::shortPcSky = *value != "0";
    if (const auto* value = settings.find("vita", "pc_direct_uv"))
        fsw::gxm::directPcUv = *value != "0";
    if (const auto* value = settings.find("vita", "pc_lightmaps"))
        fsw::gxm::mergePcLightmaps = *value != "0";
    if (const auto* value = settings.find("vita", "xbox_occlusion"))
        fsw::pc::handheld::xboxOcclusion = *value != "0";
    if (const auto* value = settings.find("vita", "pc_body_materials"))
        fsw::pc::handheld::bodyMaterials = *value != "0";
    if (const auto* value = settings.find("vita", "pc_particle_mips"))
        fsw::vita::pcParticleMips = *value != "0";
    if (const auto* value = settings.find("vita", "pc_shadows"))
        fsw::pc::handheld::preparedShadows = *value != "0";
    const auto* look = settings.find("vita", "pc_look");
    fsw::pc::handheld::enabled = !look || *look != "pc";
    fsw::gxm::gsClouds = fsw::pc::handheld::enabled && fsw::gxm::shortPcSky && fsw::gxm::directPcUv;
    // The largest PC mip chains can exhaust CDRAM during Chapter 1.
    // Keep all levels on the card and leave room for scene buffers.
    fsw::vita::pcTextureLimit = 1024;
    if (const auto* value = settings.find("vita", "pc_texture_limit")) {
        if (*value == "256") fsw::vita::pcTextureLimit = 256;
        if (*value == "512") fsw::vita::pcTextureLimit = 512;
        if (*value == "0") fsw::vita::pcTextureLimit = 0;
    }
    // [vita] parameter_buffer_mb: GXM's parameter buffer (16 = the SDK default, for an A/B on the console)
    if (const auto* value = settings.find("vita", "parameter_buffer_mb")) {
        unsigned mb = 0;
        auto end = value->data() + value->size();
        auto parsed = std::from_chars(value->data(), end, mb);
        if (parsed.ec == std::errc{} && parsed.ptr == end && mb >= 16 && mb <= 128)
            fsw::gxm::parameterBufferBytes = mb << 20;
    }
    std::fprintf(stderr, "boot: pack ok, starting GXM\n");
    if ((!limit || presentFrom) && !graphics.init()) {
        std::fprintf(stderr, "GXM initialization failed\n");
        return 1;
    }
    int halfVertical = 1;
    if (const auto* value = settings.find("vita", "half_bloom_vertical")) halfVertical = *value != "0";
    const auto* compact = settings.find("vita", "compact_bloom");
    graphics.setSeparableEffects(separable != 0, halfBloom != 0, halfVertical != 0, !compact || *compact != "0");
    if (const auto* swizzle = settings.find("vita", "swizzle_textures")) fsw::gxm::swizzleTextures = *swizzle != "0";
    int generalProgram = 0;
    readVideo("general_program", generalProgram, 0, 1);
    graphics.setGeneralProgram(generalProgram != 0);
    int generalMesh = 0;
    readVideo("general_mesh_program", generalMesh, 0, 1);
    graphics.setGeneralMeshProgram(generalMesh != 0);
    int scissorClip = 1;
    readVideo("scissor_clip", scissorClip, 0, 1);
    graphics.setScissorClip(scissorClip != 0);
    int halfPrograms = 0;
    readVideo("half_programs", halfPrograms, 0, 1);
    graphics.setHalfPrograms(halfPrograms != 0);
    int fastPrograms = 1;
    readVideo("fast_programs", fastPrograms, 0, 1);
    graphics.setFastPrograms(fastPrograms != 0);
    if (const auto* value = settings.find("vita", "stage_freeze")) fsw::scene::stageFreeze = *value != "0";
    if (const auto* value = settings.find("vita", "freeze_ahead")) fsw::vita::aheadWorld = *value != "0";
    if (const auto* value = settings.find("vita", "clip_heat")) fsw::gxm::clipHeat = *value != "0";
    if (const auto* value = settings.find("vita", "cull_faint_particles")) fsw::gxm::cullFaintParticles = *value != "0";
    if (const auto* value = settings.find("vita", "slim_programs"))
        fsw::gxm::slimPrograms = unsigned(std::strtoul(value->c_str(), nullptr, 0)) & fsw::gxm::SlimAll;
    const auto* tiles = settings.find("vita", "clip_cinematic_tiles");
    fsw::render::clipCinematicTiles = !tiles || *tiles != "0";
    const auto* clip = settings.find("vita", "clip_rigid_meshes");
    fsw::render::clipRigidMeshes = !clip || *clip != "0";
    const auto* occlude = settings.find("vita", "occlude_rigid_meshes");
    fsw::scene::occludeRigidMeshes = fsw::render::clipRigidMeshes && (!occlude || *occlude != "0");
    if (const auto* value = settings.find("vita", "repeat_meshes")) fsw::render::repeatMeshes = *value != "0";
    if (const auto* value = settings.find("vita", "two_sided_volumes"))
        graphics.setTwoSidedVolumes(*value == "0" ? 0 : *value == "2" ? 2 : 1);
    if (const auto* value = settings.find("vita", "clip_fog_depth")) fsw::gxm::clipFogDepth = *value != "0";
    int indexedShadows = 1;
    readVideo("indexed_shadows", indexedShadows, 0, 1);
    fsw::scene::indexedShadowVolumes = indexedShadows != 0;
    const auto* extrusion = settings.find("vita", "gpu_extrusion");
    fsw::pc::handheld::gpuExtrusion = indexedShadows && fsw::pc::handheld::enabled &&
        fsw::pc::handheld::preparedShadows && (!extrusion || *extrusion != "0") && graphics.initVolumeProgram();
    int displayScaling = 0;
    readVideo("display_scaling", displayScaling, 0, 1);
    graphics.setDisplayScaling(displayScaling != 0);
    int gpuTiming = 0;
    readVideo("gpu_timing", gpuTiming, 0, 1);
    graphics.setGpuTiming(gpuTiming != 0);
    int overlay = 0;
    readVideo("perf_overlay", overlay, 0, 1);
    if (overlay && !fsw::cycle::uncapped) {
        overlayOn = true;
        fsw::profile::enabled = true;
        fsw::cycle::panel = perfOverlay;
    }
    std::fprintf(stderr, "boot: GXM ready, separable effects %d, GPU timing %d, general program %d, general mesh program %d, "
                 "scissor clip %d, half programs %d, display scaling %d, swizzled textures %d\n", separable, gpuTiming, generalProgram,
                 generalMesh, scissorClip, halfPrograms, displayScaling,
                 int(fsw::gxm::swizzleTextures));
    renderer = &graphics;
    if (const auto* value = settings.find("vita", "pipeline")) pipeline = *value != "0";
    if (const auto* value = settings.find("vita", "world_pipeline")) worldPipeline = *value != "0";
    if (const auto* value = settings.find("vita", "defer_from")) fsw::vita::parts::deferFrom = std::atoi(value->c_str());
    if (!limit || presentFrom)
        fsw::render::Textures().setUploader([](fsw::render::TextureId id) {
            submission.collect(true);
            return !renderFailed && renderer->uploadTexture(id);
        });
    const bool runTest = diagnostics.gpuTest && (!limit || presentFrom);
    if (const auto* replay = settings.find("trace", "gpu_replay"))
        selfTest.finalFrame = presentFrom && *replay == "1";
    if (runTest && graphics.selfTest()) {
        selfTest.menu = selfTest.mission = true;
        std::fprintf(stderr, "gpu selftest: the menu and mission frame replays follow when they are first shown\n");
    }
    if (!limit || presentFrom) MMI::SetDisplayImageSink(displayImage);
    if (const auto* value = settings.find("vita", "fourth_core")) fsw::vita::fourthCore = *value != "0";
    fsw::vita::traceRate = limit ? route.vblankRate() : 0;
    MMI::SetVBlankRate(fsw::vita::levelRate(true, false, fsw::vita::traceRate));
    std::fprintf(stderr, "simulation: %d Hz VBlank\n", MMI::VBlankRate());
    if (!limit && !fsw::cycle::shell) {
        fsw::vita::start(mixAudio);
        device = true;
        fsw::warriorspy::SignIn::get().begin(root / fsw::warriorspy::accountsFile);
    } else if (const auto* value = settings.find("trace", "audio_from"); value && !fsw::cycle::shell) {
        const auto end = value->data() + value->size();
        auto result = std::from_chars(value->data(), end, audioFrom);
        if (result.ec != std::errc{} || result.ptr != end || !audioFrom || audioFrom > limit) return 2;
    }
#else
    if (!limit) {
        std::fprintf(stderr, "Set [trace] frames in fsw.ini\n");
        return 2;
    }
    // The host trace must advance the same clock as the handheld.
    MMI::SetVBlankRate(route.vblankRate());
    // Skipped presents as on the console: draw about one tick in n, unevenly, or none with 0.
    static unsigned drawEvery;
    if (const auto* value = settings.find("trace", "draw_every")) {
        std::from_chars(value->data(), value->data() + value->size(), drawEvery);
        MMI::presentationDue = [] { return drawEvery && ((MMI::BOLTVBlankCount + 1) * 2654435761u >> 16) % drawEvery == 0; };
    }
#endif
    const auto* upkeep = settings.find("vita", "undrawn_upkeep");
    fsw::scene::undrawnUpkeep = !upkeep || *upkeep != "0";
    const auto* occlusion = settings.find("vita", "occlusion_buffer");
    fsw::scene::occlusionBuffer = !occlusion || *occlusion != "0";
    const auto* inView = settings.find("vita", "pose_in_view");
    fsw::scene::poseInView = !inView || *inView != "0";
    const auto* poses = settings.find("vita", "poses_ahead");
    fsw::game::DrawPoses::ahead = !poses || *poses != "0";
    const auto* falls = settings.find("vita", "long_falls");
    fsw::game::CRagdoll::longFalls = !falls || *falls != "0";
    const auto* shells = settings.find("vita", "shell_updates_per_ray");
    fsw::effects::ShellCase::updatesPerRay = shells ? std::atoi(shells->c_str()) : 8;
    // Sound streams and cold effects are read off the game thread. The host's trace asks for it with 1.
    const auto* reader = settings.find("vita", "audio_reader");
#ifdef __vita__
    MMI::AudioReaderThread = !reader || *reader != "0";
#else
    MMI::AudioReaderThread = reader && *reader == "1";
#endif
    PreConstructorInit();
    SetGameOptions(SettingsGameOptions());
    const auto result = FswMain();
#ifdef __vita__
    submission.collect(true);
    keyboard.close();
    if (device) fsw::vita::stop();
    fsw::warriorspy::SignIn::get().end();
    fsw::warriorspy::net::stop();
    if (renderFailed) return 1;
    if (presentFrom) sceKernelDelayThread(2000000); // Keep the final frame visible for capture.
#endif
    if (limit && fsw::profile::enabled) {
        std::fprintf(stderr, "profile ms");
#ifdef __vita__
        for (int i = 0; i < fsw::profile::Count; ++i) std::fprintf(stderr, " %.3f", profileTotal[i] + fsw::profile::ms[i]);
#else
        for (double ms : fsw::profile::ms) std::fprintf(stderr, " %.3f", ms);
#endif
        std::fprintf(stderr, "\n");
    }
    std::fprintf(stderr, "stopped at VBlank %u\n", unsigned(MMI::BOLTVBlankCount));
#ifndef __vita__
    closeLog();
#endif
#ifdef FSW_LEVEL_CYCLER
    if (fsw::cycle::shell) return fsw::cycle::Complete() ? 0 : 1;
#endif
    return result.reachedSeam || (limit && MMI::BOLTVBlankCount != limit) ? 1 : 0;
}

int main(int argc, char** argv) {
    const int result = run(argc, argv);
#ifdef __vita__
    // Without the destructors of globals: the mixer's would wait for the sound's reader as long as the card doesn't answer.
    if (logWriter) drainLog();
    sceKernelExitProcess(result);
#endif
    return result;
}
