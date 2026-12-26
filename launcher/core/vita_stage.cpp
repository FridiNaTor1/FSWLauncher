#include "vita_stage.h"
#include "platform/sha256.h"
#include "platform/vita_pack.h"
#include <algorithm>
#include <fstream>

namespace fsw::vita {
namespace fs = std::filesystem;
using namespace install;

Stage::~Stage() {
    std::error_code ec;
    if (made) fs::remove_all(dir, ec);
}

Result Stage::open(const fs::path& output, const std::string& name, const fs::path& source,
                   const std::function<bool(const fs::path&)>& older) {
    if (output.empty() || !fs::is_directory(output))
        return {Status::IoError, "Choose an existing output folder."};
    root = output / "data";
    dest = root / name, backup = root / (name + ".previous"), dir = root / (name + ".partial");
    if (fs::is_symlink(root) || fs::is_symlink(dest))
        return {Status::Busy, "Choose an output folder without links to another installation."};
    upgrade = fs::exists(dest);
    if (upgrade && (!older(dest) || fs::equivalent(source, dest)))
        return {Status::Busy, "Choose another folder or move the existing data/" + name + " first."};
    if (upgrade && (fs::exists(backup) || fs::is_symlink(backup)))
        return {Status::Busy, "Move the previous backup data/" + name + ".previous before preparing again."};
    fs::create_directories(root);
    return {};
}

Result Stage::reserve(uint64_t bytes) const {
    if (fs::space(root).available >= bytes) return {};
    return {Status::NoSpace, "Insufficient space. Allow " + std::to_string((bytes + 1048575) >> 20) + " MiB for data and conversion."};
}

Result Stage::create() {
    if (!fs::create_directory(dir))
        return {Status::Busy, "A preparation folder already exists. Check data/" + dir.filename().string() + "."};
    made = true;
    return {};
}

Result Stage::copy(const std::string& path, uint64_t size, const std::string& expected,
                   const std::function<bool(uint64_t, char*, size_t)>& read, const std::function<bool(uint64_t)>& advance) {
    fs::create_directories((dir / path).parent_path());
    std::ofstream out(dir / path, std::ios::binary);
    std::vector<char> buffer(size_t(std::min<uint64_t>(size, 1 << 20)));
    Sha256 hash;
    for (uint64_t at = 0; at < size;) {
        if (!advance(0)) return {Status::Cancelled, "Preparation cancelled."};
        const auto n = size_t(std::min<uint64_t>(size - at, buffer.size()));
        if (!read(at, buffer.data(), n) || !out.write(buffer.data(), std::streamsize(n)))
            return {Status::IoError, "Cannot copy " + path};
        hash.update(buffer.data(), n);
        at += n;
        advance(n);
    }
    out.close();
    if (!out) return {Status::IoError, "Cannot finish " + path};
    const auto digest = hash.hex();
    if (digest != expected) return {Status::BadData, "Repair the source file " + path};
    hashes[path] = digest;
    return {};
}

Result Stage::publish(const std::string& listing, const std::function<bool(const std::string&)>& progress,
                      const std::vector<std::string>& keep, const std::string& secret) {
    for (const auto& entry : fs::recursive_directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        const auto name = entry.path().lexically_relative(dir).generic_string();
        if (hashes.contains(name)) continue;
        bool cancelled = false;
        const auto digest = hashFile(entry.path(), [&](uint64_t) { return !(cancelled = !progress(name)); });
        if (cancelled) return {Status::Cancelled, "Preparation cancelled."};
        if (digest.empty()) return {Status::IoError, "Conversion failed for " + name};
        hashes.emplace(name, digest);
    }
    std::string rows;
    for (const auto& [path, digest] : hashes) rows += digest + " " + path + "\n";
    std::ofstream index(dir / inventory, std::ios::binary);
    index << manifest(rows, listing);
    index.close();
    if (!index) return {Status::IoError, "Cannot write the Vita manifest."};
    if (!progress(inventory)) return {Status::Cancelled, "Preparation cancelled."};
    if (upgrade) {
        // A mounted card can also hold profiles and settings. Leave the
        // backup intact and carry them into the replacement off to the side.
        for (const auto& item : keep)
            if (fs::exists(dest / item))
                fs::copy(dest / item, dir / item, fs::copy_options::recursive | fs::copy_options::skip_symlinks);
        fs::rename(dest, backup);
    }
    std::error_code ec;
    fs::rename(dir, dest, ec);
    if (ec) {
        if (upgrade) fs::rename(backup, dest);
        return {Status::IoError, "Cannot publish the prepared folder: " + ec.message()};
    }
    made = false;
    // The device keys moved along; a copy left behind would be a second set of them.
    if (upgrade && !secret.empty()) fs::remove(backup / secret, ec);
    const auto name = "data/" + dest.filename().string();
    if (upgrade) return {Status::Ok, "Prepared " + name + ". The previous folder is in " + name + ".previous."};
    return {Status::Ok, "Prepared " + name + ". Copy the data folder to ux0:."};
}
}  // namespace fsw::vita
