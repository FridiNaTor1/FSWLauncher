#include "mmi/system.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <type_traits>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "mmi/audio.h"
#include "mmi/controller.h"

namespace MMI {

bool PS2Initialized = false;
bool ModulesQuickLoaded = false;
const char* QuickLoadPath = "cdrom0:\\modules.blt";
uint64_t gBOLTStartTime = 0;

namespace {
DisplayImageSink sDisplaySink = nullptr;
BootLogSink sBootLog = nullptr;
VSyncHook sVSyncHook = nullptr;
}  // namespace

void SetDisplayImageSink(DisplayImageSink sink) { sDisplaySink = sink; }
void SetBootLogSink(BootLogSink sink) { sBootLog = sink; }
void SetVSyncHook(VSyncHook hook) { sVSyncHook = hook; }

bool WaitVSync() {
    if (sVSyncHook) return sVSyncHook();
    VSyncInterrupt();
    return true;
}

void BootLog(const char* format, ...) {
    char line[512];
    va_list args;
    va_start(args, format);
#ifdef __vita__
    // VitaSDK newlib prints the z modifier literally and consumes no
    // argument, shifting every subsequent conversion. size_t is unsigned.
    static_assert(std::is_same_v<size_t, unsigned>);
    std::string adapted;
    if (std::strstr(format, "%zu")) {
        adapted = format;
        for (size_t i = 0; (i = adapted.find("%zu", i)) != std::string::npos; i += 2)
            adapted.erase(i + 1, 1);
    }
    std::vsnprintf(line, sizeof line, adapted.empty() ? format : adapted.c_str(), args);
#else
    std::vsnprintf(line, sizeof line, format, args);
#endif
    va_end(args);
    if (sBootLog) sBootLog(line);
}

void TimerInit() { gBOLTStartTime = TimerGet(); }  // 0x3ca520 (the frequency is the constant above)

uint64_t TimerGet() {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    // ticks = ns * 294.912 MHz / 1e9, without overflow for centuries of uptime
    const uint64_t n = uint64_t(ns);
    return (n / 1000000000ull) * gTimerFrequency + (n % 1000000000ull) * gTimerFrequency / 1000000000ull;
}

float TimerToSeconds(uint64_t ticks) { return float(double(ticks) / double(gTimerFrequency)); }

// 0x3c3250
bool Bolt3DInit(int width, int height, int depth, int a3, int a4, int a5, int a6, int a7) {
    InitPS2System();
    BootLog("seam: MMI::Bolt3DInit renderer state (transform / colour / texture / blend stacks, mesh lists, "
            "RegisterStandardShaders, gShadowMaterial, material lists, matrix / vector pools): renderer task");
    TimerInit();
    BootLog("seam: MMI::DISPLAY::Init(%d, %d, %d, %d, %d, %d, %d, 0x%x): renderer task (the platform display is open)",
            width, height, depth, a3, a4, a5, a6, a7);
    const bool ok = InputInit();
    if (ok) BootLog("seam: MMI::RandomInit(0xdeadbeef): the random generator joins with its first user");
    return ok;
}

// 0x3f7180
bool InitPS2System() {
    if (PS2Initialized) {
        BootLog("MMI::InitPS2System: called twice (the original hangs)");
        return false;
    }
    PS2Initialized = true;
    if ((BOLTOptions & 8) == 0) ModuleQuickLoad();
    // (IRX loading when ModuleQuickLoad failed: cut; the platform has no IOP)
    BootLog("MMI::InitPS2System: VBlank handler = the platform frame clock (MMI::VSyncInterrupt, %d Hz)", VBlankRate());
    InitInput();
    BootLog("MMI::InitInput: %d controllers (BOLTOptions 0x%x)", BOLTMaxControllers, BOLTOptions);
    InitAudio();
    BootLog("seam: MMI::InitBOLTRun / MMI::InitIPUQueue: movie task");
    return true;
}

bool ReadQuickLoadSplash(std::vector<uint8_t>* out) {
    const std::filesystem::path path = MakePlatformFilePath(QuickLoadPath);
    fsw::iso::ImageFile f;  // the installed file, or the logical file of a packed install
    if (!f.open(path)) return false;
    uint8_t head[16];
    if (!f.read(0, head, 16)) return false;
    uint32_t fileSize;
    std::memcpy(&fileSize, head + 0xc, 4);
    const uint32_t total = (fileSize + 0x7ff) & ~0x7ffu;
    if (total < 0x30) return false;
    std::vector<uint8_t> image(total, 0);
    std::memcpy(image.data(), head, 16);
    // The original reads whole sectors; the file may end before the last one is full.
    const uint64_t available = std::min<uint64_t>(total, f.size());
    if (available < fileSize || !f.read(16, image.data() + 16, size_t(available - 16))) return false;
    auto u16 = [&](size_t at) { return uint16_t(image[at] | image[at + 1] << 8); };
    auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, image.data() + at, 4); return v; };
    if (u16(0x12) != 11) return false;  // the original spins forever here
    const uint32_t dir = u32(0x18);
    if (dir + 16 > total) return false;
    const uint32_t size = u32(dir + 4), offset = u32(dir + 8);
    if (offset >= total || size != uint32_t(kSplashWidth * kSplashHeight * 2)) return false;
    out->assign(size, 0);
    return BOLTDecompress(image.data() + offset, total - offset, out->data(), size);
}

// 0x3f6b60 (member 0 only: the IRX members are IOP code)
bool ModuleQuickLoad() {
    if (!QuickLoadPath) return false;
    std::vector<uint8_t> splash;
    if (!ReadQuickLoadSplash(&splash)) {
        BootLog("MMI::ModuleQuickLoad: %s not readable", QuickLoadPath);
        return false;
    }
    SplashScreen(splash.data());
    BootLog("MMI::ModuleQuickLoad: %s: splash shown; IRX members 1..10 cut", QuickLoadPath);
    ModulesQuickLoaded = true;
    return true;
}

// 0x3f7640: GS reset, display + draw environment 640 x 448 PSMCT16 (PAL interlaced), the picture loaded into the
// frame buffer in two 640 x 224 transfers. Here: the platform display shows the same frame buffer.
void SplashScreen(const uint8_t* picture) {
    std::vector<uint16_t> frame(size_t(kSplashWidth) * kSplashHeight);
    std::memcpy(frame.data(), picture, frame.size() * 2);
    if (sDisplaySink) sDisplaySink(frame.data(), kSplashWidth, kSplashHeight);
}

void ResetSystem() {
    PS2Initialized = false;
    ModulesQuickLoaded = false;
    gBOLTStartTime = 0;
}

}  // namespace MMI
