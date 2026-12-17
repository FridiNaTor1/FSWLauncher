#include "xbox_manifest.h"
#include <cstdlib>
#include <iostream>

int main() {
    using namespace fsw::install;
    const char* folder = std::getenv("FSW_TEST_XBOX_INSTALL");
    if (!folder || !*folder) return 77;
    const auto& m = installedManifest(folder);
    for (const auto& r : kXboxReleases) {
        if (&r.manifest != &m) continue;
        auto report = verify(folder, {}, m);
        std::cout << m.disc.title << " " << describe(report) << '\n';
        return report.kind == VerifyReport::Kind::Ok ? 0 : 1;
    }
    return 2;
}
