#include "platform/fatal.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <thread>
#include <utility>

#include "platform/error_box.h"
#include "platform/log.h"
#ifdef _WIN32
#include <windows.h>
#endif

namespace fsw::fatal {
namespace {
std::string sTitle;
void (*sWork)() = nullptr;
void (*sBox)(const char*) = nullptr;

void box(const char* message) {
    if (sBox) {
        std::exchange(sBox, nullptr)(message);
        return;
    }
#ifndef __vita__
    static std::atomic<bool> sShown{false};  // one is enough: the first says why
    if (sTitle.empty() || !window::hasScreen() || sShown.exchange(true)) return;
    // Nobody may be there to close it.
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::minutes(2));
        std::fflush(nullptr);
        std::_Exit(1);
    }).detach();
    window::errorBox(sTitle.c_str(), message);
#endif
}

[[noreturn]] void terminated() {
    std::string why = "an unknown error";
    if (const std::exception_ptr e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& error) {
            why = error.what();
        } catch (...) {
        }
    }
    say(("The game had to stop: " + why).c_str());
    std::fflush(nullptr);
    std::abort();
}

#ifdef _WIN32
LONG WINAPI crashed(EXCEPTION_POINTERS* info) {
    if (info->ExceptionRecord->ExceptionCode == 0x20474343) return EXCEPTION_CONTINUE_EXECUTION;  // thrown, nobody catches it: `terminated` is next
    const void* at = info->ExceptionRecord->ExceptionAddress;
    HMODULE module = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(at), &module))
        GetModuleFileNameA(module, name, sizeof name);
    const char* file = name;
    for (const char* c = name; *c; c++)
        if (*c == '\\' || *c == '/') file = c + 1;
    char text[MAX_PATH + 100];
    std::snprintf(text, sizeof text, "The game crashed: error %08lx in %s at %llx", info->ExceptionRecord->ExceptionCode, file,
                  static_cast<unsigned long long>(static_cast<const char*>(at) - reinterpret_cast<const char*>(module)));
    say(text);
    std::fflush(nullptr);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
}  // namespace

void showBoxes(const char* title) { sTitle = title; }

void setBox(void (*show)(const char* message)) { sBox = show; }

void say(const char* message) {
    log::line(message);
    box(message);
}

void beforeTheEnd(void (*work)()) { sWork = work; }

void quit(const char* message, int code) {
    say(message);
    if (sWork) sWork();
    std::fflush(nullptr);
    std::_Exit(code);
}

void watch() {
    std::set_terminate(terminated);
#ifdef _WIN32
    SetUnhandledExceptionFilter(crashed);
#endif
}
}  // namespace fsw::fatal
