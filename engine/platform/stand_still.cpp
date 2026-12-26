#include "platform/stand_still.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include "dev_switch.h"
#include "platform/log.h"

#ifdef __linux__  // (Android too)
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace fsw::standstill {
#ifdef __linux__
namespace {
std::string line(long thread, const char* file) {
    char path[64], text[512];
    std::snprintf(path, sizeof path, "/proc/self/task/%ld/%s", thread, file);
    std::FILE* f = std::fopen(path, "r");
    if (!f) return {};
    const size_t n = std::fread(text, 1, sizeof text - 1, f);
    std::fclose(f);
    text[n] = 0;
    if (char* end = std::strchr(text, '\n')) *end = 0;
    return text;
}
struct State {
    std::string name;
    char how = '?';  // R runs or could run, S sleeps, D stuck in the kernel
    int core = -1;
};
State look(long thread) {
    State out;
    const std::string stat = line(thread, "stat");
    const size_t from = stat.find('('), to = stat.rfind(')');  // (the thread's name can hold anything)
    if (from == std::string::npos || to == std::string::npos || to + 2 >= stat.size()) return out;
    out.name = stat.substr(from + 1, to - from - 1);
    out.how = stat[to + 2];
    const char* at = stat.c_str() + to + 2;
    for (int field = 3; at && field < 39; ++field) at = (at = std::strchr(at, ' ')) ? at + 1 : nullptr;
    if (at) out.core = std::atoi(at);
    return out;
}
// "sleeps on core 5 in ioctl"
std::string state(long thread) {
    const State now = look(thread);
    std::string out = now.how == 'R' ? "runs or could run" : now.how == 'S' ? "sleeps" : now.how == 'D' ? "is stuck in the kernel" : std::string("state ") + now.how;
    out += " on core " + std::to_string(now.core);
    if (now.how == 'R') return out;
    const std::string call = line(thread, "syscall");
    const long number = std::strtol(call.c_str(), nullptr, 10);
    out += call.empty() ? ", call unknown" : number == SYS_futex ? " in futex (a lock or another thread)" : number == SYS_ioctl ? " in ioctl (a driver)"
           : ", call " + call.substr(0, call.find(' '));
    if (const std::string where = line(thread, "wchan"); where.size() > 1) out += ", " + where;
    return out;
}
// The program's other threads that don't sleep, "NAME R3" for each: who has the cores, or what is being waited for
std::string busy(long thread) {
    std::string out;
    int count = 0;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/proc/self/task", ec)) {
        const long other = std::atol(entry.path().filename().c_str());
        if (other == thread || other == long(syscall(SYS_gettid))) continue;
        const State now = look(other);
        if (now.how != 'S' && now.how != '?' && ++count <= 12) out += (out.empty() ? "" : ", ") + now.name + ' ' + now.how + std::to_string(now.core);
    }
    if (count > 12) out += " and " + std::to_string(count - 12) + " more";
    return out;
}
void watch(long thread, double limit) {
    int64_t of = 0, told = 0;  // the standstill told of last, and when
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        const int64_t since = mark.since.load(std::memory_order_acquire), time = now();
        if (!since || double(time - since) < limit * 1e6 || (since == of && double(time - told) < limit * 1e6)) continue;
        const char *place = mark.place.load(std::memory_order_acquire), *around = mark.around.load(std::memory_order_acquire);
        if (!place) continue;
        const std::string how = state(thread), others = busy(thread);
        if (mark.since.load(std::memory_order_acquire) != since) continue;  // gone on meanwhile
        of = since, told = time;
        log::print("standstill: %.1f ms at \"%s\"%s%s%s: %s%s%s", double(time - since) * 1e-6, place, around ? " (" : "", around ? around : "",
                   around ? ")" : "", how.c_str(), others.empty() ? "" : "; busy: ", others.c_str());
    }
}
}  // namespace
void start() {
    const char* limit = fsw::DevSwitch("FSW_DEV_STANDSTILL");
    if (!limit || watched) return;
    watched = true;
    const double ms = std::atof(limit);
    std::thread(watch, long(syscall(SYS_gettid)), ms > 0 ? ms : 8).detach();
}
#else
void start() {}
#endif
}  // namespace fsw::standstill
