// The program's beginning and end on the PS Vita: the log, the check of the game's folder, clocks and sound. Between them
// is runtime/main.cpp. ux0:data/FSWTH holds what the launcher prepared (notes/th/VITA_SET.md), saves/, fswth.ini,
// boot.log and, for tests, options.txt with more of the options of main.cpp.
#include "fswth/runtime/vita_main.h"

#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <reent.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "engine/version.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/large_blocks.h"
#include "fswth/runtime/small_blocks.h"
#include "fswth/runtime/touch_buttons.h"
#include "mmi/controller.h"
#include "platform/fatal.h"
#include "platform/gxm_gpu.h"
#include "platform/log_writer.h"
#include "platform/vita_devices.h"
#include "platform/vita_perfstats.h"
#include "platform/vita_platform.h"
#include "render/workers.h"

extern "C" {
// Of some 320 MiB. In play up to 60 are in use, and a level's large pieces lie outside (large_blocks.h): up to 70 MiB while it
// loads, 47 in play. The rest is for GXM, the threads and the films.
unsigned int _newlib_heap_size_user = 128 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;
unsigned int _pthread_stack_default_user = 128 * 1024;  // of every other thread (the library's own choice is 32 KiB)
}

static constexpr char ROOT[] = "ux0:data/FSWTH";

// What stderr and stdout flush goes to a thread of its own: a write to the card takes about 10 ms.
static fsw::LogWriter *g_pLog;
static bool g_bTest;  // there is an options.txt: the log is shown by a debugger or an emulator as well

static void OpenLog() {
    std::error_code ec;
    std::filesystem::create_directories(ROOT, ec);
    for (const char *mode : {"w", "a"})  // emptied, and then only added to: so it goes on after a return (platform/vita_open_files.h)
        if (!std::freopen((std::string(ROOT) + "/boot.log").c_str(), mode, stderr))
            return;
    static int s_File;
    s_File = stderr->_file;
    g_pLog = new fsw::LogWriter([](const char *text, size_t length) {
        if (g_bTest)
            sceClibPrintf("%.*s", static_cast<int>(length), text);
        for (ssize_t n; length && (n = ::write(s_File, text, length)) > 0; length -= static_cast<size_t>(n))
            text += n;
    });
    const auto write = [](struct _reent *, void *, const char *text, _READ_WRITE_BUFSIZE_TYPE length) -> _READ_WRITE_RETURN_TYPE {
        g_pLog->Add(text, static_cast<size_t>(length));
        return length;
    };
    stderr->_write = stdout->_write = write;
    for (std::FILE *file : {stderr, stdout})
        std::setvbuf(file, nullptr, _IOLBF, 1024);
}

[[noreturn]] static void Leave(int result) {
    std::fflush(nullptr);
    if (g_pLog)
        g_pLog->DrainFor(std::chrono::seconds(5));  // (a card that doesn't answer any more keeps nobody here)
    sceKernelExitProcess(result);
    for (;;)
        ;
}

static bool HasGame() {
    std::ifstream manifest(std::string(ROOT) + "/vita.manifest");
    std::string line;
    return std::getline(manifest, line) && line.starts_with("FSWTH-VITA-1");
}

int main(int, char **) {
    std::ifstream more(std::string(ROOT) + "/options.txt");
    g_bTest = more.is_open();
    OpenLog();
    std::set_terminate([] {
        if (const std::exception_ptr e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::exception &error) {
                std::fprintf(stderr, "ended by %s\n", error.what());
            } catch (...) {
                std::fprintf(stderr, "ended by an exception\n");
            }
        }
        std::fflush(nullptr);
        if (g_pLog)
            g_pLog->Drain();
        std::abort();
    });
    std::fprintf(stderr, "fswth %s, PS Vita\n", fsw::VersionLabel().c_str());
    fsw::render::bindLane(0);
    fswth::small_blocks::Open();
    fswth::large_blocks::BeginLevel();
    fsw::vita::useAllNumbers();
    static const SceUID s_Thread = sceKernelGetThreadId();
    fsw::fatal::setBox([](const char *text) {
        if (sceKernelGetThreadId() == s_Thread)  // the display is this thread's
            fswth::display::ShowBox(text);
    });
    if (!HasGame()) {
        std::fprintf(stderr, "no game in %s\n", ROOT);
        fswth::display::ShowBox("The game data in ux0:data/FSWTH is missing or was prepared by another launcher.\n\n"
            "Open the FSW launcher on the PC, run Prepare for PlayStation Vita for Ten Hammers "
            "and copy the data to the Vita.");
        Leave(3);
    }
    std::vector<std::string> words = {"fswth", "--data", ROOT, "--user", std::string(ROOT) + "/saves", "--settings",
            std::string(ROOT) + "/fswth.ini"};
    for (std::string word; more >> word;) {
        if (word == "--emulator")
            fsw::gxmgpu::setEmulated(true);
        else
            words.push_back(word);
    }
    std::vector<char *> argv;
    for (std::string &word : words) {
        std::fprintf(stderr, "%s ", word.c_str());
        argv.push_back(word.data());
    }
    std::fprintf(stderr, "\n");
    argv.push_back(nullptr);
    MMI::SetVBlankRate(30);  // the steps' (platform/vita_platform.h)
    fsw::vita::padHook = fswth::touch_buttons::Read;
    fsw::vita::perf::registerThread("main");
    fsw::vita::start(fsw::vita::MixOpened);
    const int result = fswth::GameMain(static_cast<int>(words.size()), argv.data());
    fsw::vita::stop();
    std::fprintf(stderr, "end: %d\n", result);
    Leave(result);
}
