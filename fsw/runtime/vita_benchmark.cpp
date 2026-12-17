// Linked only into the Vita developer probe. Count actual submissions,
// including effects, extra material passes and the diagnostic panel.
#include "main/cycle.h"
#include "main/level.h"
#include "main/settings.h"
#include "interface/crc.h"
#include "mmi/controller.h"
#include "platform/frame_profile.h"
#include "platform/gxm_renderer.h"
#include "ui/ui_core.h"
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/fcntl.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
bool enabled;
struct Counters {
    unsigned draws = 0, vertices = 0, binds = 0, bytes = 0, peak = 0, capacity = 0;
    double scenes = 0, colour = 0, depth = 0, texels = 0, wait = 0;
} counts;
char lines[4][120];
constexpr unsigned interval = 20;
unsigned frames;
uint64_t start;
double cpu[fsw::profile::Count];
double submit;
char level[sizeof(CSettings::pakPath)];

void overlay() {
    using namespace ui;
    auto face = FontSysGetFont(CalcStrCRC("OCRAEXT14"));
    if (!face.font) face = FontSysGetFont(CalcStrCRC("OCRAEXT12"));
    if (!face.font || !lines[0][0]) return;
    const QuadCorner panel[] = {{8, 18, 0, 0}, {8, 97, 0, 0}, {625, 97, 0, 0}, {625, 18, 0, 0}};
    DrawQuad(nullptr, panel, 0xd0000000);
    float y = 22;
    for (auto& line : lines) {
        DrawText(face, .68f, .89f, 0, 44, y, line, std::strlen(line), 0xffffffff);
        y += 18;
    }
}
}

extern "C" {
int __real_sceDisplayWaitVblankStart();
int __wrap_sceDisplayWaitVblankStart() {
    return enabled ? 0 : __real_sceDisplayWaitVblankStart();
}
int __real_sceGxmDraw(SceGxmContext*, SceGxmPrimitiveType, SceGxmIndexFormat, const void*, unsigned);
int __wrap_sceGxmDraw(SceGxmContext* ctx, SceGxmPrimitiveType prim, SceGxmIndexFormat fmt, const void* data, unsigned n) {
    ++counts.draws;
    counts.vertices += n;
    return __real_sceGxmDraw(ctx, prim, fmt, data, n);
}
// File access profile for load times: one boot.log line per opened file
// with the reads, bytes and seeks on all files since the previous open.
struct Io {
    unsigned reads = 0, small = 0, seeks = 0;
    unsigned long long bytes = 0, us = 0;
} io;
void ioLine(const char* next) {
    std::fprintf(stderr, "io %u reads (%u under 4 KiB) %llu bytes %llu us %u seeks; open %s\n", io.reads, io.small,
                 io.bytes, io.us, io.seeks, next);
    io = {};
}
SceUID __real_sceIoOpen(const char*, int, SceMode);
SceUID __wrap_sceIoOpen(const char* file, int flags, SceMode mode) {
    if (file && std::strstr(file, "boot.log") == nullptr) ioLine(file);
    return __real_sceIoOpen(file, flags, mode);
}
SceSSize __real_sceIoRead(SceUID, void*, SceSize);
SceSSize __wrap_sceIoRead(SceUID fd, void* data, SceSize size) {
    const uint64_t start = sceKernelGetProcessTimeWide();
    const SceSSize n = __real_sceIoRead(fd, data, size);
    io.us += sceKernelGetProcessTimeWide() - start;
    ++io.reads;
    io.small += size < 4096;
    if (n > 0) io.bytes += unsigned(n);
    return n;
}
int __real_sceIoPread(SceUID, void*, SceSize, SceOff);
int __wrap_sceIoPread(SceUID fd, void* data, SceSize size, SceOff offset) {
    const uint64_t start = sceKernelGetProcessTimeWide();
    const int n = __real_sceIoPread(fd, data, size, offset);
    io.us += sceKernelGetProcessTimeWide() - start;
    ++io.reads;
    io.small += size < 4096;
    if (n > 0) io.bytes += unsigned(n);
    return n;
}
SceOff __real_sceIoLseek(SceUID, SceOff, int);
SceOff __wrap_sceIoLseek(SceUID fd, SceOff offset, int whence) {
    ++io.seeks;
    return __real_sceIoLseek(fd, offset, whence);
}
int __real_sceGxmSetFragmentTexture(SceGxmContext*, unsigned, const SceGxmTexture*);
int __wrap_sceGxmSetFragmentTexture(SceGxmContext* ctx, unsigned unit, const SceGxmTexture* tex) {
    ++counts.binds;
    return __real_sceGxmSetFragmentTexture(ctx, unit, tex);
}
}

namespace fsw::cycle {
void Benchmark() {
    enabled = true;
    uncapped = true;
    panel = overlay;
}

void Presented(uint64_t before, unsigned streamBytes, unsigned ringBytes, const gxm::Renderer& renderer) {
    using namespace profile;
    const uint64_t end = sceKernelGetProcessTimeWide();
    const char* current = CSettings::Get()->pakPath;
    if (!start || std::strcmp(level, current)) {
        std::snprintf(level, sizeof level, "%s", current);
        frames = 0;
        start = end;
        counts = {};
        submit = 0;
        std::fill_n(cpu, Count, 0.);
    } else {
        submit += (end - before) * .001;
        for (int i = 0; i < Count; ++i) cpu[i] += ms[i];
        counts.bytes += streamBytes;
        counts.peak = std::max(counts.peak, streamBytes);
        counts.capacity = std::max(counts.capacity, ringBytes);
        counts.scenes += renderer.scenes.scenes;
        counts.colour += double(renderer.scenes.colourBytes);
        counts.depth += double(renderer.scenes.depthBytes);
        counts.texels += double(renderer.texels);
        counts.wait += renderer.finishWaitUs * .001;
        ++frames;
    }
    std::fill_n(ms, Count, 0.);
    if (frames != interval) return;
    auto mean = [](double total) { return total / interval; };
    const auto fps = 1.e6 * interval / std::max<uint64_t>(1, end - start);
    std::snprintf(lines[0], sizeof lines[0], "%.1f FPS  %.1f draws  %.0f vertices  %.1f binds",
                  fps, mean(counts.draws), mean(counts.vertices), mean(counts.binds));
    std::snprintf(lines[1], sizeof lines[1], "ms  Tick %.2f  Script %.2f  AI %.2f  Soldier %.2f",
                  mean(cpu[Tick]), mean(cpu[Script]), mean(cpu[Decisions]), mean(cpu[Soldier]));
    std::snprintf(lines[2], sizeof lines[2], "List %.2f  Poses %.2f  Cull %.2f  Light %.2f  Shadows %.2f",
                  mean(cpu[List]), mean(cpu[Poses]), mean(cpu[Cull]), mean(cpu[Lighting]), mean(cpu[Shadows]));
    std::snprintf(lines[3], sizeof lines[3], "FX %.2f  Audio %.2f  Video %.2f  GXM %.2f",
                  mean(cpu[Particles]), mean(cpu[Audio]), mean(cpu[Video]), mean(submit));
    std::fprintf(stderr, "bench %s %u %u %.3f %.2f %.2f %.2f", level, unsigned(MMI::BOLTVBlankCount),
                 interval, fps, mean(counts.draws), mean(counts.vertices), mean(counts.binds));
    for (auto t : cpu) std::fprintf(stderr, " %.4f", mean(t));
    // Then scenes, colour and depth surface bytes, full-screen texels and GPU wait (ms) per frame.
    std::fprintf(stderr, " %.4f %.1f %u %u %.2f %.0f %.0f %.0f %.3f\n", mean(submit), mean(counts.bytes), counts.peak,
                 counts.capacity, mean(counts.scenes), mean(counts.colour), mean(counts.depth), mean(counts.texels),
                 mean(counts.wait));
    frames = 0;
    counts = {};
    std::fill_n(cpu, Count, 0.);
    submit = 0;
    start = end;
}
}
