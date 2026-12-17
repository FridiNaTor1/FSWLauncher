// Exercise the real folder path without writing to the supplied game folder.
#include "install.h"
#include "assets.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>

int main() {
    namespace fs = std::filesystem;
    using namespace fsw::install;
    const char* root = std::getenv("FSW_TEST_PC_INSTALL");
    if (!root || !*root) return 77;
    const auto& manifest = pcManifest();
    // (a game folder has no install marker, so verify() calls it not installed: the files' sizes are checked here)
    for (const auto& f : manifest.files) {
        std::error_code ec;
        if (fs::file_size(fs::path(root) / f.path, ec) != f.size || ec) return 1;
    }
    const auto dest = fs::temp_directory_path() /
        ("fsw-test-pc-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(dest)) return 2;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{dest};
    const auto stopped = fsw::install::install(root, dest, [](const Progress& p) { return p.fileIndex < 1; });
    if (stopped.status != Status::Cancelled || stopped.filesWritten != 1 || fs::exists(dest / kMarkerName) ||
        quickCheck(dest, installedManifest(dest)).kind != VerifyReport::Kind::Incomplete) return 3;
    const auto resumed = fsw::install::install(root, dest);
    if (resumed.status != Status::Ok || resumed.filesKept != 1 ||
        verify(dest, {}, installedManifest(dest)).kind != VerifyReport::Kind::Ok) return 4;
    fs::remove(dest / manifest.files.front().path);
    auto damaged = dest / manifest.files.back().path;
    {
        std::fstream io(damaged, std::ios::binary | std::ios::in | std::ios::out);
        int byte = io.get();
        io.seekp(0);
        io.put(char(byte ^ 1));
    }
    auto result = verify(dest, {}, manifest);
    if (result.kind != VerifyReport::Kind::Damaged || result.bad.size() != 2 ||
        result.bad.front().kind != FileState::Kind::Missing ||
        result.bad.back().kind != FileState::Kind::WrongHash) return 5;
    const auto repair = fsw::install::install(root, dest);
    if (repair.status != Status::Ok || repair.filesWritten != 2 ||
        verify(dest, {}, manifest).kind != VerifyReport::Kind::Ok) return 6;
    // Native packages (notes/ASSETS.md): pack, verify through the packages, notice damage, repair back to plain files.
    const auto packedResult = pack(dest);
    if (packedResult.status != Status::Ok || !packed(dest) || fs::exists(dest / manifest.files.front().path) ||
        quickCheck(dest, installedManifest(dest)).kind != VerifyReport::Kind::Ok ||
        verify(dest, {}, installedManifest(dest)).kind != VerifyReport::Kind::Ok) return 8;
    std::cout << packedResult.message << '\n';
    {
        std::fstream io(dest / "assets" / "library.fswp", std::ios::binary | std::ios::in | std::ios::out);
        io.seekg(4096);
        int byte = io.get();
        io.seekp(4096);
        io.put(char(byte ^ 1));
    }
    if (verify(dest, {}, manifest).kind != VerifyReport::Kind::Damaged) return 9;
    const auto unpacked = fsw::install::install(root, dest);
    if (unpacked.status != Status::Ok || packed(dest) || verify(dest, {}, manifest).kind != VerifyReport::Kind::Ok) return 10;
    // only the files with the damaged chunk come from the source again (unpackIntact); the rest from the packages
    std::cout << "repair of the packed install wrote " << unpacked.filesWritten << " of " << manifest.files.size() << " files\n";
    if (unpacked.filesWritten == 0 || unpacked.filesWritten * 2 > manifest.files.size()) return 13;
    // The install path ends with the pack step (installPacked): the repaired plain install comes back packed.
    if (installFormat(dest) != InstallFormat::Plain) return 11;
    std::string note;
    const auto installedPacked = installPacked(root, dest, {}, {}, pcManifest(), &note);
    if (installedPacked.status != Status::Ok || note.empty() || !packed(dest) ||
        installFormat(dest) != InstallFormat::Current || verify(dest, {}, manifest).kind != VerifyReport::Kind::Ok) return 12;
    std::cout << installedPacked.message << '\n';
    std::ofstream(dest / "keep.txt") << "keep";
    if (!uninstall(dest, nullptr, manifest) || !fs::exists(dest / "keep.txt") ||
        quickCheck(dest, manifest).kind != VerifyReport::Kind::NotInstalled) return 7;
    std::cout << "PC install, cancel, resume, verify, repair and uninstall passed\n";
}
