// The file calls of the whole program, its libraries' included, go through vita_open_files.h: cmake/vita_open_files.cmake
// links it with --wrap.
#include "platform/vita_open_files.h"

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>

#include <tuple>
#include <type_traits>

#include "platform/vita_perfstats.h"
#include "platform/vita_storage.h"

extern "C" {
SceUID __real_sceIoOpen(const char*, int, SceMode);
int __real_sceIoClose(SceUID);
SceSSize __real_sceIoRead(SceUID, void*, SceSize);
int __real_sceIoPread(SceUID, void*, SceSize, SceOff);
SceSSize __real_sceIoWrite(SceUID, const void*, SceSize);
SceOff __real_sceIoLseek(SceUID, SceOff, int);
int __real_sceIoGetstatByFd(SceUID, SceIoStat*);
SceUID __real_sceIoDopen(const char*);
int __real_sceIoDread(SceUID, SceIoDirent*);
int __real_sceIoDclose(SceUID);
}

namespace {

// Time and bytes for boot.log's perf2 line
template <class Call>
int counted(Call call) {
    using namespace fsw::vita::perf;
    if (!detailed) return call();
    const uint64_t start = sceKernelGetProcessTimeWide();
    const int n = call();
    ioUs.fetch_add(sceKernelGetProcessTimeWide() - start, std::memory_order_relaxed);
    ioCalls.fetch_add(1, std::memory_order_relaxed);
    if (n > 0) ioBytes.fetch_add(uint64_t(n), std::memory_order_relaxed);
    return n;
}

struct Console {
    // Not std::mutex: that one needs the thread library, whose constructor comes after the first files
    class Lock {
    public:
        void Make() {  // once for all the files that come after one another; nobody else has the file yet
            if (!m_made) m_made = sceKernelCreateLwMutex(&m_work, "file", 0, 0, nullptr) >= 0;
        }
        void lock() { sceKernelLockLwMutex(&m_work, 1, nullptr); }
        void unlock() { sceKernelUnlockLwMutex(&m_work, 1); }

    private:
        SceKernelLwMutexWork m_work{};
        bool m_made = false;
    };
    using Status = SceIoStat;
    using Entry = SceIoDirent;
    static constexpr int READ = SCE_O_RDONLY, WRITE = SCE_O_WRONLY, APPEND = SCE_O_APPEND, CREATE = SCE_O_CREAT | SCE_O_TRUNC | SCE_O_EXCL;
    static constexpr int HERE = SCE_SEEK_CUR;
    static constexpr int LOST = int(0x80010013);  // "no such device"

    static int Open(const char* path, int flags, int mode) { return __real_sceIoOpen(path, flags, SceMode(mode)); }
    static int Close(int handle) { return __real_sceIoClose(handle); }
    static int Read(int handle, void* to, unsigned size) {
        return counted([&] { return int(__real_sceIoRead(handle, to, size)); });
    }
    static int ReadAt(int handle, void* to, unsigned size, int64_t place) {
        return counted([&] { return __real_sceIoPread(handle, to, size, place); });
    }
    static int Write(int handle, const void* from, unsigned size) { return int(__real_sceIoWrite(handle, from, size)); }
    static int64_t Seek(int handle, int64_t by, int from) { return __real_sceIoLseek(handle, by, from); }
    static int Stat(int handle, SceIoStat* status) { return __real_sceIoGetstatByFd(handle, status); }
    static bool Same(const SceIoStat& a, const SceIoStat& b) {
        const auto time = [](const SceDateTime& t) { return std::tie(t.year, t.month, t.day, t.hour, t.minute, t.second, t.microsecond); };
        return a.st_size == b.st_size && time(a.st_mtime) == time(b.st_mtime);
    }
    static int OpenFolder(const char* path) { return __real_sceIoDopen(path); }
    static int ReadFolder(int handle, SceIoDirent* entry) { return __real_sceIoDread(handle, entry); }
    static int CloseFolder(int handle) { return __real_sceIoDclose(handle); }

    static void Lost() { fsw::vita::filesLost.fetch_add(1, std::memory_order_relaxed); }
    static void Again() {
        if (const uint64_t since = away.exchange(0)) fsw::vita::cardWaitMs = unsigned((sceKernelGetProcessTimeWide() - since) / 1000);
        fsw::vita::filesOpenedAgain.fetch_add(1, std::memory_order_relaxed);
    }
    // A file that was open a moment ago isn't there: the card may not be ready yet. Two seconds for it, once
    static bool Wait() {
        const uint64_t now = sceKernelGetProcessTimeWide();
        uint64_t since = 0;
        if (!away.compare_exchange_strong(since, now) && now - since > 2'000'000) return false;
        sceKernelDelayThread(10'000);
        return true;
    }
    static inline std::atomic<uint64_t> away{0};  // since then no file could be opened again
};

constinit fsw::vita::OpenFiles<Console> g_files;
static_assert(std::is_trivially_destructible_v<fsw::vita::OpenFiles<Console>>);

}  // namespace

extern "C" {
SceUID __wrap_sceIoOpen(const char* path, int flags, SceMode mode) { return g_files.Open(path, flags, int(mode)); }
int __wrap_sceIoClose(SceUID handle) { return g_files.Close(handle); }
SceSSize __wrap_sceIoRead(SceUID handle, void* to, SceSize size) { return g_files.Read(handle, to, size); }
int __wrap_sceIoPread(SceUID handle, void* to, SceSize size, SceOff place) { return g_files.ReadAt(handle, to, size, place); }
SceSSize __wrap_sceIoWrite(SceUID handle, const void* from, SceSize size) { return g_files.Write(handle, from, size); }
SceOff __wrap_sceIoLseek(SceUID handle, SceOff by, int from) { return g_files.Seek(handle, by, from); }
int __wrap_sceIoLseek32(SceUID handle, int by, int from) { return int(g_files.Seek(handle, by, from)); }
int __wrap_sceIoGetstatByFd(SceUID handle, SceIoStat* status) { return g_files.Stat(handle, status); }
SceUID __wrap_sceIoDopen(const char* path) { return g_files.OpenFolder(path); }
int __wrap_sceIoDread(SceUID handle, SceIoDirent* entry) { return g_files.ReadFolder(handle, entry); }
int __wrap_sceIoDclose(SceUID handle) { return g_files.CloseFolder(handle); }
}
