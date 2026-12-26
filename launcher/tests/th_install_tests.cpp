// Ten Hammers' installs, up to the first files (a release is 2.5 GB): FSW_TEST_TH_INSTALL names the Xbox build's folder or
// an install of it, FSW_TEST_TH_COPIES a text file with "<release> <image, folder or installer>" lines (thReleases()'
// folders). The sources are only read.
#include "install.h"
#include "th_manifest.h"
#include "xbe_sections.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>

int main() {
    namespace fs = std::filesystem;
    using namespace fsw::install;
    int failures = 0;
#define CHECK(expr) do { if (!(expr)) std::cerr << __LINE__ << ": " #expr "\n", ++failures; } while (false)
    const auto root = fs::temp_directory_path() /
        ("fsw-test-th-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "empty");
    CHECK(checkDisc(root / "empty", thManifest()).kind == DiscCheck::Kind::OtherGame);
    CHECK(checkDisc(root / "nothing", thManifest()).kind != DiscCheck::Kind::Supported);
    // the default check (Full Spectrum Warrior) never takes a Ten Hammers folder
    CHECK(checkDisc(root / "empty").kind != DiscCheck::Kind::Supported);
    // no programs, debug symbols, downloader files or unlisted battle drills in the manifests; every list is another one
    std::set<std::string> ids;
    for (const auto& release : thReleases()) {
        CHECK(isTh(release.manifest) && ids.insert(manifestId(release.manifest)).second);
        std::set<std::string> names;
        for (const auto& f : release.manifest.files) {
            const std::string path = f.path;
            CHECK(!path.ends_with(".xbe") && !path.ends_with(".exe") && !path.ends_with(".zip") && !path.starts_with("media/"));
            CHECK(!path.starts_with("video/battledrill_2") && !path.empty() && f.size && std::string_view(f.sha256).size() == 64);
            CHECK(names.insert(path).second);
        }
    }
    CHECK(&thReleases()[0].manifest == &thManifest() && !ids.contains(thManifest().formerId));
    // folders with a release's names and sizes: which release it is, what is missing, another release asked for
    for (const auto& release : thReleases()) {
        if (release.platform == ThRelease::Platform::Pc) continue;  // (told apart by a bank's bytes)
        const auto folder = root / "sizes" / release.folder;
        for (const auto& f : release.manifest.files) {
            fs::create_directories((folder / f.path).parent_path());
            std::ofstream(folder / f.path).close();
            fs::resize_file(folder / f.path, f.size);
        }
        const auto check = checkDisc(folder, thManifest());
        CHECK(check.kind == DiscCheck::Kind::Supported && check.release == &release.manifest);
        CHECK(describe(check).find(release.manifest.disc.title) != std::string::npos);
        CHECK(checkDisc(folder, release.manifest).kind == DiscCheck::Kind::Supported);
        CHECK(checkDisc(folder, thReleases()[&release == &thReleases()[5] ? 6 : 5].manifest).kind != DiscCheck::Kind::Supported);
        fs::remove(folder / release.manifest.files[3].path);
        const auto less = checkDisc(folder, thManifest());
        CHECK(less.kind == DiscCheck::Kind::Incomplete && describe(less).find(release.manifest.files[3].path) != std::string::npos);
        // the marker names the release; an older list of it is still good, its extra files go with the install
        const auto ini = [&](const char* id) { std::ofstream(folder / kMarkerName) << "[install]\ngame = fswth\nmanifest = " << id << "\n"; };
        std::ofstream(folder / release.manifest.files[3].path).close();
        fs::resize_file(folder / release.manifest.files[3].path, release.manifest.files[3].size);
        ini(manifestId(release.manifest).c_str());
        CHECK(&installedThRelease(folder) == &release && &installedManifest(folder) == &release.manifest && holdsTh(folder));
        CHECK(quickCheck(folder, release.manifest).kind == VerifyReport::Kind::Ok);
        if (*release.manifest.formerId) {
            ini(release.manifest.formerId);
            std::ofstream(folder / release.manifest.formerFiles[0]) << "former";
            CHECK(&installedThRelease(folder) == &release && quickCheck(folder, release.manifest).kind == VerifyReport::Kind::Ok);
        }
        CHECK(uninstall(folder, nullptr, installedManifest(folder)) && !fs::exists(folder));
    }
    // the legal picture out of a program: header, table and name at an address, the data at its place in the file
    {
        std::string program(0x400, '\0');
        const auto put = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) program[at + i] = static_cast<char>(v >> 8 * i); };
        program.replace(0, 4, "XBEH");
        put(0x104, 0x10000), put(0x11c, 2), put(0x120, 0x10200);
        put(0x200 + 20, 0x10300), put(0x238 + 12, 0x380), put(0x238 + 16, 5), put(0x238 + 20, 0x10310);
        program.replace(0x300, 8, "picture2"), program.replace(0x310, 7, "picture"), program.replace(0x380, 5, "bytes");
        CHECK(xbeSection(program, "picture") == "bytes" && xbeSection(program, "other").empty());
        put(0x238 + 16, 0x1000);
        CHECK(xbeSection(program, "picture").empty());
        CHECK(xbeSection(program.substr(0, 0x230), "picture").empty() && xbeSection("", "picture").empty());
    }
    const char* source = std::getenv("FSW_TEST_TH_INSTALL");
    if (source && *source) {
        const auto check = checkDisc(source, thManifest());
        CHECK(check.kind == DiscCheck::Kind::Supported && describe(check).find("Ten Hammers") != std::string::npos);
        CHECK(checkDisc(source).kind != DiscCheck::Kind::Supported);
        const auto dest = root / "th";
        // the first file copied, then stopped
        const auto stopped = install(source, dest, [](const Progress& p) { return p.fileIndex < 1; }, thManifest());
        CHECK(stopped.status == Status::Cancelled && stopped.filesWritten == 1);
        const Manifest& own = check.dataManifest();
        CHECK(holdsTh(dest) && quickCheck(dest, own).kind == VerifyReport::Kind::Incomplete);
        CHECK(fs::exists(dest / own.files[0].path));
        // a Full Spectrum Warrior install in the folder is never touched
        std::ofstream(root / "empty" / kMarkerName) << "[install]\ngame = fsw\nmanifest = x\n";
        CHECK(install(source, root / "empty", {}, thManifest()).status == Status::IoError);
        CHECK(fs::exists(root / "empty" / kMarkerName));
        std::ofstream(dest / "keep.txt") << "keep";
        CHECK(uninstall(dest, nullptr, thManifest()) && fs::exists(dest / "keep.txt") && !holdsTh(dest));
        CHECK(quickCheck(dest, thManifest()).kind == VerifyReport::Kind::NotInstalled);
    }
    size_t copies = 0;
    if (const char* list = std::getenv("FSW_TEST_TH_COPIES"); list && *list) {
        std::ifstream in(list);
        for (std::string id, path; in >> id && std::getline(in >> std::ws, path); ++copies) {
            const auto release = std::ranges::find_if(thReleases(), [&](const auto& r) { return id == r.folder; });
            CHECK(release != thReleases().end());
            if (release == thReleases().end()) continue;
            const auto check = checkDisc(path, thManifest());
            if (check.kind != DiscCheck::Kind::Supported || check.release != &release->manifest) std::cerr << id << ": " << describe(check) << "\n", ++failures;
            const auto other = root / ("copy-" + id);
            const auto stopped = install(path, other, [](const Progress& p) { return p.fileIndex < 1; }, thManifest());
            CHECK(stopped.status == Status::Cancelled && stopped.filesWritten == 1);
            CHECK(&installedThRelease(other) == &*release && quickCheck(other, release->manifest).kind == VerifyReport::Kind::Incomplete);
            // the folder keeps its release
            if (release != thReleases().begin() && source && *source)
                CHECK(install(source, other, {}, thManifest()).status == Status::IoError);
            CHECK(uninstall(other, nullptr, installedManifest(other)) && !fs::exists(other));
        }
    }
    fs::remove_all(root);
    if (failures) return 1;
    std::cout << (source && *source ? "Ten Hammers folder check, cancel, refusal and uninstall passed\n"
                                    : "Ten Hammers source checks passed (FSW_TEST_TH_INSTALL not set: no real folder)\n");
    std::cout << copies << " copies checked\n";
    return 0;
}
