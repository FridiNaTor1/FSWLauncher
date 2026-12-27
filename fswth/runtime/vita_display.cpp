// display.h for the PS Vita (platform/gxm_gpu.h). Its screen has 60 refreshes a second, two for each step: there is one
// picture for a step, and a step that begins late gets none, so that the game keeps its speed.
#include <malloc.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/message_dialog.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include "fswth/libraries/graphic/graphicxb/gxm/programs.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/small_blocks.h"
#include "fswth/runtime/step_clock.h"
#include "platform/gxm_gpu.h"
#include "platform/vita_perfstats.h"
#include "platform/vita_platform.h"
#include "platform/vita_video.h"
#include "render/gpu.h"

namespace fswth::display {

namespace gxmgpu = fsw::gxmgpu;

static constexpr int WIDTH = fsw::gxm::Width, HEIGHT = fsw::gxm::Height;
static constexpr int STEPS = 30;
static Options g_Options;
static std::filesystem::path g_NextPicture;
static fsw::gxm::Display g_Display;
static bool g_Device;
static bool g_bInStep, g_bFresh;  // a step runs; it has a new picture
static bool g_bSkip;              // too late: this step's picture is left out
static int g_Skipped;             // so many one after the other
static unsigned g_Spare;          // so much of its time the game may lose for a picture, in microseconds
static bool g_bLeftOut;           // nothing is drawn for this step
bool g_bAtOnce;
static Count g_Count;
static FilmPicture g_pFilm;

// A line in the log every five seconds of a mission
static struct {
    uint64_t begin, sum, longest;
    unsigned steps, pictures;
    unsigned intervals[4];
    small_blocks::Count blocks;
} g_Perf;
static uint64_t g_LastMark, g_Parts[step_clock::COUNT];

bool Init(const Options &options) {
    g_Options = options;
    if (options.hidden && options.screenshot.empty())
        return true;
    const int rc = g_Display.init(false);
    g_Device = rc >= 0 && g_Display.setScanout(WIDTH, HEIGHT, true) >= 0 &&
               gxmgpu::init(g_Display, {"app0:programs.fswp", gxm_programs::KeyOf, gxm_programs::INPUTS});
    if (!g_Device)
        std::fprintf(stderr, "no display (0x%08x)\n", static_cast<unsigned>(rc));
    fsw::gpu::Get().SetFollowing(false);
    fsw::gpu::Get().SetReadsPicture(true);
    fsw::gpu::Get().SetJoinsLater(true);
    return g_Device;
}

void Shutdown() {
    if (g_Device)
        gxmgpu::shutdown();
    g_Device = false;
}

void ShowBox(const char *text) {
    Shutdown();
    if (g_Display.init(false) < 0)
        return;
    SceMsgDialogUserMessageParam message{};
    message.buttonType = SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    message.msg = reinterpret_cast<const SceChar8 *>(text);
    SceMsgDialogParam param;
    sceMsgDialogParamInit(&param);
    param.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &message;
    if (sceMsgDialogInit(&param) < 0)
        return;
    fsw::vita::keyboardActive = true;  // the display's flips update the common dialog
    while (sceMsgDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING)
        if (g_Display.begin(false) < 0 || g_Display.end() < 0)
            break;
    fsw::vita::keyboardActive = false;
    sceMsgDialogTerm();
}

// A program in the background sleeps on the Vita and goes on later; no event says so
void EnterBackground() {}

void TakePicture(const std::filesystem::path &file) {
    g_NextPicture = file;
}

// An uncompressed TGA: a PNG takes the console a second
static void WritePicture(std::filesystem::path file) {
    file.replace_extension(".tga");
    std::vector<uint8_t> pixels;
    int width = 0, height = 0;
    if (!gxmgpu::screenshot(pixels, width, height))
        return;
    const uint8_t head[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width), static_cast<uint8_t>(width >> 8),
            static_cast<uint8_t>(height), static_cast<uint8_t>(height >> 8), 24, 0x20};
    uint8_t *to = pixels.data();
    for (size_t i = 0; i < pixels.size(); i += 4, to += 3) {
        const uint8_t bgr[3] = {pixels[i + 2], pixels[i + 1], pixels[i]};
        std::copy_n(bgr, 3, to);
    }
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char *>(head), sizeof head);
    out.write(reinterpret_cast<const char *>(pixels.data()), to - pixels.data());
    if (!out)
        std::fprintf(stderr, "can't write %s\n", file.string().c_str());
}

static bool IsWanted(uint32_t frame) {
    return std::ranges::find(g_Options.screenshotFrames, frame) != g_Options.screenshotFrames.end();
}

void SetFilm(FilmPicture film) {
    g_pFilm = film;
}

static void Submit() {
    gxmgpu::submit();
    g_Count.pictures++;
    g_Perf.pictures++;
}

static void Draw() {
    if (g_pFilm) {
        // Its costliest pictures take the chip longer than a refresh: thirty a second, and evenly
        gxmgpu::settle();
        fsw::gpu::Get().Between([] { g_pFilm(1.0f, WIDTH, HEIGHT); });
    }
    Submit();
    const uint32_t frame = frame::Count();
    if (IsWanted(frame)) {
        std::filesystem::path file = g_Options.screenshot;
        file += "-" + std::to_string(frame) + ".tga";
        WritePicture(file);
    }
    if (!g_NextPicture.empty()) {
        WritePicture(g_NextPicture);
        g_NextPicture.clear();
    }
}

bool Present() {
    if (!g_Device)
        return false;
    if (g_bInStep && !g_bFresh && !g_bAtOnce)
        g_bFresh = true;
    else
        Draw();
    return false;
}

void SetRate(int, bool, bool) {}

void SetWindow(fsw::window::Mode, int, int) {}
void SetShape(double) {}
void ToPicture(float &, float &) {}
void ToWindow(float &, float &) {}

// One picture size, without the desktop's choices
void SetPicture(const Picture &) {}

int GetMaxSamples() {
    return 1;
}

bool HasSamples() {
    return false;
}

int SceneScale() {
    return 100;
}

bool SceneIsSharp() {
    return false;
}

std::vector<std::pair<int, int>> GetSizes(int) {
    return {};
}

void BeginStep() {
    g_bInStep = true;
    g_bFresh = false;
    const uint32_t frame = frame::Count();
    g_bLeftOut = ((g_bSkip && picture::g_Options.leaveOut && !frame::FixedStep()) || !g_Options.pictures.Has(frame)) &&
            !IsWanted(frame) && g_NextPicture.empty();
    g_LastMark = g_Perf.begin = sceKernelGetProcessTimeWide();
}

bool HasPicture() {
    return !g_bLeftOut;
}

bool IsLate() {
    constexpr unsigned REST = 3000;  // microseconds: about what is left to do for a picture whose draws are all recorded
    return g_Device && !g_bSkip && !g_pFilm && !frame::FixedStep() && !IsWanted(frame::Count()) && g_NextPicture.empty() &&
           fsw::vita::isDue(REST);
}

// The parts of a step, and how busy each thread was
static void ReportParts() {
    static constexpr const char *NAMES[] = {"input", "script", "camera", "occluders", "objects", "ai", "spawn", "groups", "havok",
            "physics", "effects", "hud", "sound", "scene", "draw", "over", "menus", "present"};
    static_assert(std::size(NAMES) == step_clock::COUNT);
    std::string line;
    char text[64];
    for (int i = 0; i < step_clock::COUNT; i++) {
        if (!g_Parts[i])
            continue;
        std::snprintf(text, sizeof text, " %s %.2f", NAMES[i], static_cast<double>(g_Parts[i]) / 1000.0 / g_Perf.steps);
        line += text;
        g_Parts[i] = 0;
    }
    line += "; threads";
    static uint64_t last;
    const uint64_t now = sceKernelGetProcessTimeWide();
    const unsigned slots = std::min(fsw::vita::perf::threadSlots.load(), fsw::vita::perf::maxThreads);
    for (unsigned i = 0; i < slots; i++) {
        auto &slot = fsw::vita::perf::threads[i];
        SceKernelThreadInfo info{};
        info.size = sizeof info;
        if (slot.id <= 0 || sceKernelGetThreadInfo(slot.id, &info) < 0)
            continue;
        const uint64_t run = info.runClocks;
        std::snprintf(text, sizeof text, " %s %.0f%%", slot.name,
                static_cast<double>(run - slot.lastRun) * 100.0 / static_cast<double>(now - last));
        slot.lastRun = run;
        line += text;
    }
    last = now;
    std::fprintf(stderr, "parts:%s\n", line.c_str());
}

static void Report() {
    const auto stats = gxmgpu::takeStats();
    unsigned intervals[4];
    for (int i = 0; i < 4; i++) {
        const unsigned now = fsw::vita::scanoutIntervals[i].load(std::memory_order_relaxed);
        intervals[i] = now - g_Perf.intervals[i];
        g_Perf.intervals[i] = now;
    }
    SceKernelFreeMemorySizeInfo free{};
    free.size = sizeof free;
    sceKernelGetFreeMemorySize(&free);
    const small_blocks::Count blocks = small_blocks::GetCount(), lastBlocks = std::exchange(g_Perf.blocks, blocks);
    const unsigned frames = std::max(stats.frames, 1u);
    std::fprintf(stderr,
            "perf %u: %u steps %u pictures, VBlanks %u %u %u %u; step %.1f ms, longest %.1f; record %.1f wait %.1f; "
            "a picture: %u draws %u scenes %u programs %u textures %u KiB; heap %u video %u free user %u cdram %u KiB; "
            "small blocks: %u, %u of malloc\n",
            frame::Count(), g_Perf.steps, g_Perf.pictures, intervals[0], intervals[1], intervals[2], intervals[3],
            static_cast<double>(g_Perf.sum) / 1000.0 / g_Perf.steps, static_cast<double>(g_Perf.longest) / 1000.0,
            static_cast<double>(stats.recordUs) / 1000.0 / frames, static_cast<double>(stats.waitUs) / 1000.0 / frames,
            stats.draws / frames, stats.scenes / frames, stats.programs / frames, stats.textures / frames,
            static_cast<unsigned>((stats.uniformBytes + stats.vertexBytes) / frames >> 10),
            static_cast<unsigned>(::mallinfo().uordblks) >> 10, static_cast<unsigned>(gxmgpu::videoBytes() >> 10),
            static_cast<unsigned>(free.size_user) >> 10, static_cast<unsigned>(free.size_cdram) >> 10,
            static_cast<unsigned>(blocks.taken + blocks.asked - lastBlocks.taken - lastBlocks.asked),
            static_cast<unsigned>(blocks.asked - lastBlocks.asked));
    static unsigned from;
    std::string shown;
    for (const unsigned to = fsw::vita::scanoutLogged.load(std::memory_order_acquire); from != to; from++)
        shown += fsw::vita::scanoutLog[from % 1024];
    std::fprintf(stderr, "shown after VBlanks: %s\n", shown.c_str());
    ReportParts();
    g_Perf.sum = g_Perf.longest = 0;
    g_Perf.steps = g_Perf.pictures = 0;
}

void EndStep() {
    g_bInStep = false;
    g_Count.steps++;
    const uint64_t took = sceKernelGetProcessTimeWide() - g_Perf.begin;
    g_Perf.sum += took;
    g_Perf.longest = std::max(g_Perf.longest, took);
    const bool bFixed = frame::FixedStep(), bWanted = IsWanted(frame::Count()) || !g_NextPicture.empty();
    if (g_Device && g_bFresh) {
        if (!g_bSkip || bFixed || bWanted) {
            Draw();
        } else {
            gxmgpu::settle();
            g_Count.empty++;
        }
    } else {
        g_Count.empty += g_bLeftOut;
    }
    if (++g_Perf.steps == 5 * STEPS && g_Device)
        Report();
    if (bFixed)
        return;
    fsw::vita::wait();
    // Too late for a picture. But every eighth step has one in any case, and every fourth as long as that takes no more
    // than a twentieth of the game's speed.
    constexpr unsigned STEP = 1000000 / STEPS;
    const unsigned lag = fsw::vita::lagUs(), over = lag - std::min(lag, STEP / 2);
    g_bSkip = fsw::vita::lateFrame(lag, STEPS) && g_Skipped < 7;
    g_Spare = std::min(g_Spare + STEP / 20, 2 * STEP);
    if (g_bSkip && picture::g_Options.leaveOut && g_Skipped >= 3 && over <= g_Spare) {
        fsw::vita::giveUp(over);
        g_Spare -= over;
        g_bSkip = false;
    }
    g_Skipped = g_bSkip ? g_Skipped + 1 : 0;
}

const Count &GetCount() {
    return g_Count;
}

void TargetSize(int &width, int &height) {
    width = WIDTH;
    height = HEIGHT;
}

}  // namespace fswth::display

void fswth::step_clock::Mark(Part part) {
    using namespace fswth::display;
    const uint64_t now = sceKernelGetProcessTimeWide();
    g_Parts[part] += now - g_LastMark;
    g_LastMark = now;
}
