#include "vita.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include "platform/sha256.h"
#include <fstream>
#ifndef __ANDROID__
#include "http.h"
#endif

namespace fsw::vita {
namespace fs = std::filesystem;
using namespace install;
namespace {
constexpr size_t limit = 128 << 20;
struct Download {
    std::string bytes;
    ProgressFn report;
    bool cancelled = false;
};
#ifndef __ANDROID__
// HTTPS only (http.h: the system's libcurl or the curl program; WinHTTP on Windows), at most 128 MiB.
bool get(const std::string& url, Download& d) {
    std::atomic<bool> stop{false};
    try {
        net::get({.url = url, .body = &d.bytes, .maxBody = limit, .httpsOnly = true,
                  .progress = [&](uint64_t done, uint64_t total) {
                      if (d.report && !d.report({Progress::Phase::Copying, done, std::max(done, total), 0, 1, "FSW.vpk"}))
                          d.cancelled = true, stop = true;
                  },
                  .cancel = &stop});
        return true;
    } catch (const std::exception&) {
        return false;
    }
}
#endif
}

Result vpk(const fs::path& output, const fs::path& local, const std::string& url,
           std::string expected, const ProgressFn& report) try {
    if (output.empty() || !fs::is_directory(output)) return {Status::IoError, "Select an output folder."};
    const auto dest = output / "FSW.vpk";
    if (fs::exists(dest) || fs::is_symlink(dest)) return {Status::Busy, "Move the existing FSW.vpk first."};
    Download d{{}, report};
    if (local.empty()) {
#ifndef __ANDROID__
        if (!url.starts_with("https://github.com/") || !url.ends_with(".vpk"))
            return {Status::BadData, "Choose a GitHub HTTPS release asset ending in .vpk in Settings."};
        if (expected.empty()) {
            Download checksum{{}, report};
            if (!get(url + ".sha256", checksum) || checksum.bytes.size() > 1024)
                return checksum.cancelled ? Result{Status::Cancelled, "Download cancelled."}
                                          : Result{Status::IoError, "No release checksum available. Use a local VPK."};
            expected = checksum.bytes.substr(0, checksum.bytes.find_first_of(" \t\r\n"));
            if (expected.empty()) return {Status::BadData, "Missing release checksum."};
        }
        if (!get(url, d))
            return d.cancelled ? Result{Status::Cancelled, "Download cancelled."}
                               : Result{Status::IoError, "Release unavailable. Use a local VPK."};
#else
        (void)url;
        return {Status::IoError, "Download this file on a computer. Use a local VPK."};
#endif
    } else {
        auto n = fs::file_size(local);
        if (n > limit) return {Status::BadData, "VPK exceeds 128 MiB."};
        d.bytes.resize(n);
        if (!std::ifstream(local, std::ios::binary).read(d.bytes.data(), n))
            return {Status::IoError, "Cannot read the selected VPK."};
    }
    const auto digest = sha256Hex(d.bytes.data(), d.bytes.size());
    if (!expected.empty() && digest != expected) return {Status::BadData, "VPK SHA-256 mismatch."};
    if (!d.bytes.starts_with("PK\003\004") || d.bytes.find("eboot.bin") == std::string::npos ||
        d.bytes.find("sce_sys/param.sfo") == std::string::npos)
        return {Status::BadData, "This file does not look like a Vita application."};
    const auto stage = output / "FSW.vpk.partial";
    if (!fs::create_directory(stage)) return {Status::Busy, "A VPK transfer is already in progress."};
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{stage};
    auto temp = stage / "FSW.vpk";
    std::ofstream out(temp, std::ios::binary);
    out.write(d.bytes.data(), d.bytes.size());
    out.close();
    if (!out || hashFile(temp) != digest) return {Status::IoError, "VPK write verification failed."};
    if (report && !report({Progress::Phase::Finishing, d.bytes.size(), d.bytes.size(), 0, 1, "FSW.vpk"}))
        return {Status::Cancelled, "Transfer cancelled."};
    fs::rename(temp, dest);
    return {Status::Ok, "Saved FSW.vpk. SHA-256 " + digest};
} catch (const std::exception& e) {
    return {Status::IoError, e.what()};
}
}
