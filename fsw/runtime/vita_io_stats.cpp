// File read counters for boot.log's perf2 line (linked with --wrap, see fsw/CMakeLists.txt).
#ifndef FSW_LEVEL_CYCLER  // (vita_benchmark.cpp counts the reads itself)
#include "platform/vita_perfstats.h"
#include <psp2/io/fcntl.h>

using namespace fsw::vita::perf;

extern "C" {
SceSSize __real_sceIoRead(SceUID, void*, SceSize);
SceSSize __wrap_sceIoRead(SceUID fd, void* data, SceSize size) {
    if (!detailed) return __real_sceIoRead(fd, data, size);
    const uint64_t start = sceKernelGetProcessTimeWide();
    const SceSSize n = __real_sceIoRead(fd, data, size);
    ioUs.fetch_add(sceKernelGetProcessTimeWide() - start, std::memory_order_relaxed);
    ioCalls.fetch_add(1, std::memory_order_relaxed);
    if (n > 0) ioBytes.fetch_add(uint64_t(n), std::memory_order_relaxed);
    return n;
}
int __real_sceIoPread(SceUID, void*, SceSize, SceOff);
int __wrap_sceIoPread(SceUID fd, void* data, SceSize size, SceOff offset) {
    if (!detailed) return __real_sceIoPread(fd, data, size, offset);
    const uint64_t start = sceKernelGetProcessTimeWide();
    const int n = __real_sceIoPread(fd, data, size, offset);
    ioUs.fetch_add(sceKernelGetProcessTimeWide() - start, std::memory_order_relaxed);
    ioCalls.fetch_add(1, std::memory_order_relaxed);
    if (n > 0) ioBytes.fetch_add(uint64_t(n), std::memory_order_relaxed);
    return n;
}
}
#endif
