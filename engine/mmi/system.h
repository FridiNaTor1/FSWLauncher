#pragma once
// Bolt3d's start-up (MMI::, SLES_531.14), ported:
//   MMI::Bolt3DInit 0x3c3250       InitPS2System, then the renderer's stacks / meshes / shaders / material lists
//                                  (renderer task: not ported yet, logged), TimerInit, DISPLAY::Init (renderer
//                                  task), InputInit, RandomInit(0xdeadbeef)
//   MMI::InitPS2System 0x3f7180    PS2Initialized; ModuleQuickLoad (unless BOLTOptions & 8); VBlank handler;
//                                  InitInput; InitAudio (mmi/audio.h); InitBOLTRun; InitIPUQueue (movie task)
//   MMI::ModuleQuickLoad 0x3f6b60  reads MODULES.BLT whole, requires 11 members in group 0, member 0 -> SplashScreen
//   SplashScreen 0x3f7640          the 640 x 448 PSMCT16 loading picture straight into the GS frame buffer; it stays
//                                  on screen until the renderer draws its first frame (the language menu in PCSX2)
// Cut (no code): sceSifInitRpc / sceCdInit / IOP reboot with DNAS300.IMG / sceFs / IOP heap, the VIF / VU / GS / DMA
// resets, every IRX (ModuleQuickLoad's members 1..10 and the BOLTLoadIrx fallbacks), the Sulpha / ATMON / EyeToy
// options. The VBlank interrupt is the platform's frame clock (MMI::VSyncInterrupt, mmi/controller.h).
#include <cstdint>
#include <vector>

namespace MMI {

// Where SplashScreen's picture goes: the platform display (fsw runtime) or a test. PSMCT16 pixels (1-5-5-5 ABGR,
// little endian), `width` x `height`, row after row.
using DisplayImageSink = void (*)(const uint16_t* pixels, int width, int height);
void SetDisplayImageSink(DisplayImageSink sink);

// Log of the start-up chain: every ported step and every seam (step not ported yet) is reported through this.
using BootLogSink = void (*)(const char* line);
void SetBootLogSink(BootLogSink sink);
void BootLog(const char* format, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;

extern bool PS2Initialized;     // 0x711764
extern bool ModulesQuickLoaded; // 0x711778 (DAT_00711778): ModuleQuickLoad succeeded
extern const char* QuickLoadPath;  // 0x70fd54: cdrom0:\\modules.blt

bool Bolt3DInit(int width, int height, int depth, int a3, int a4, int a5, int a6, int a7);
bool InitPS2System();
bool ModuleQuickLoad();
void SplashScreen(const uint8_t* picture);  // 0x46000 * 2 bytes: two 640 x 224 halves
// The decoded MODULES.BLT member 0 (for tests / tools): false when the file is missing or not the expected layout.
bool ReadQuickLoadSplash(std::vector<uint8_t>* out);

inline constexpr int kSplashWidth = 640, kSplashHeight = 448;

// MMI::TimerInit 0x3ca520 / TimerGet / TimerToSeconds: the EE's COUNT register at gTimerFrequency 0x11940000
// (294,912,000 Hz). The port counts the platform's monotonic clock in the same ticks.
inline constexpr uint64_t gTimerFrequency = 0x11940000;
void TimerInit();
uint64_t TimerGet();
float TimerToSeconds(uint64_t ticks);
extern uint64_t gBOLTStartTime;
// MMI::WaitVSync 0x3db278 (waits for the GS's next field): here the platform's frame: events, input, present, the
// pacing at MMI::VBlankRate (50 PAL / 60 NTSC) and MMI::VSyncInterrupt. Game loops call it as the original's do.
// Returns false once the platform wants to quit (window closed, --frames reached): the loops then unwind.
using VSyncHook = bool (*)();
void SetVSyncHook(VSyncHook hook);
bool WaitVSync();
// Query the upcoming VBlank without advancing the platform clock.
inline bool (*presentationDue)() = nullptr;
inline bool WillPresent() { return !presentationDue || presentationDue(); }
void ResetSystem();  // tests

}  // namespace MMI
