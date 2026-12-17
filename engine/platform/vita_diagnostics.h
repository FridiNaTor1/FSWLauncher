#pragma once
#include "platform/settings_ini.h"

namespace fsw::vita {
// Recorded input and isolated saves also work without trace diagnostics.
// Explicit GPU tests can stall the device and must never run on first boot.
struct Diagnostics {
    bool detailed, gpuTest;

    explicit Diagnostics(const ini::Document& settings) {
        auto on = [&](const char* section, const char* key) {
            const auto* value = settings.find(section, key);
            return value && *value == "1";
        };
        gpuTest = on("vita", "gpu_selftest");
        detailed = (settings.find("trace", "frames") && !on("trace", "perf_only")) ||
                   settings.find("trace", "cycle") || on("display", "gpu_timing") || gpuTest;
    }

    // Keep recorded routes aligned to their historical measurement windows.
    static constexpr unsigned windowTicks(bool route, unsigned hz) { return route ? 250 : 5 * hz; }
};
}
