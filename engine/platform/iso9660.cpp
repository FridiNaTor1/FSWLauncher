// See iso9660.h.
#include "iso9660.h"

#include "assets/vfs.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <set>

#ifdef __vita__
#include <psp2/io/fcntl.h>
#endif

namespace fsw::iso {
namespace {
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
std::string trimRight(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
    return s;
}
bool fail(std::string* error, const std::string& what) {
    if (error) *error = what;
    return false;
}
// Limits that keep a damaged or hostile image from making the walk run away.
constexpr uint64_t kMaxDirectoryBytes = 16u << 20;
constexpr size_t kMaxEntries = 200000;
constexpr int kMaxDepth = 32;
}  // namespace

#ifdef __ANDROID__
int (*openDocument)(const char*) = nullptr;
bool isDocument(const std::filesystem::path& path) { return path.native().starts_with("content:"); }
#endif

ImageFile::ImageFile() = default;

#ifdef __vita__
namespace {
constexpr size_t kBlock = 64 * 1024;
}

void ImageFile::closeNative() {
    if (m_fd >= 0) sceIoClose(m_fd);
    m_fd = -1;
    m_blockSize = 0;
}

ImageFile::~ImageFile() { closeNative(); }

bool ImageFile::open(const std::filesystem::path& path, std::string* error) {
    closeNative();
    m_virtual.reset();
    if (auto file = assets::Open(path)) {
        m_size = file->size();
        m_virtual = std::move(file);
        return true;
    }
    m_fd = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0);
    if (m_fd < 0) return fail(error, "cannot open " + path.string());
    const SceOff end = sceIoLseek(m_fd, 0, SCE_SEEK_END);
    if (end < 0) {
        closeNative();
        return fail(error, "cannot read the size of " + path.string());
    }
    m_size = uint64_t(end);
    return true;
}

bool ImageFile::read(uint64_t offset, void* data, size_t size, bool readAhead) {
    if (m_virtual) return m_virtual->read(offset, data, size);
    if (m_fd < 0 || offset > m_size || size > m_size - offset) return false;
    auto* out = static_cast<uint8_t*>(data);
    while (size) {
        if (offset >= m_blockStart && offset < m_blockStart + m_blockSize) {
            const size_t n = std::min<uint64_t>(size, m_blockStart + m_blockSize - offset);
            std::memcpy(out, m_block.get() + (offset - m_blockStart), n);
            out += n;
            offset += n;
            size -= n;
            continue;
        }
        if (!readAhead || size >= kBlock) return sceIoPread(m_fd, out, size, SceOff(offset)) == int(size);
        const size_t want = size_t(std::min<uint64_t>(kBlock, m_size - offset));
        if (!m_block) m_block = std::make_unique<uint8_t[]>(kBlock);
        m_blockSize = 0;
        if (sceIoPread(m_fd, m_block.get(), want, SceOff(offset)) != int(want)) return false;
        m_blockStart = offset;
        m_blockSize = want;
    }
    return true;
}
#else
ImageFile::~ImageFile() {
    if (m_file) std::fclose(m_file);
}

bool ImageFile::open(const std::filesystem::path& path, std::string* error) {
    if (m_file) std::fclose(m_file), m_file = nullptr;
    m_virtual.reset();
    if (auto file = assets::Open(path)) {
        m_size = file->size();
        m_virtual = std::move(file);
        return true;
    }
#ifdef __ANDROID__
    if (isDocument(path)) {
        const int fd = openDocument ? openDocument(path.c_str()) : -1;
        m_file = fd < 0 ? nullptr : fdopen(fd, "rb");
        if (!m_file || fseeko(m_file, 0, SEEK_END) != 0) return fail(error, "cannot open the chosen file");
        m_size = uint64_t(ftello(m_file));
        return true;
    }
#endif
#ifdef _WIN32
    m_file = _wfopen(path.c_str(), L"rb");
#else
    m_file = std::fopen(path.c_str(), "rb");
#endif
    if (!m_file) return fail(error, "cannot open " + path.string());
    std::error_code ec;
    m_size = std::filesystem::file_size(path, ec);
    if (ec) {
        std::fclose(m_file), m_file = nullptr;
        return fail(error, "cannot read the size of " + path.string());
    }
    return true;
}

bool ImageFile::read(uint64_t offset, void* data, size_t size, bool /*readAhead*/) {
    if (m_virtual) return m_virtual->read(offset, data, size);
    if (!m_file || offset > m_size || size > m_size - offset) return false;
#ifdef _WIN32
    if (_fseeki64(m_file, static_cast<__int64>(offset), SEEK_SET) != 0) return false;
#else
    if (fseeko(m_file, static_cast<off_t>(offset), SEEK_SET) != 0) return false;
#endif
    return std::fread(data, 1, size, m_file) == size;
}
#endif

std::string normalizePath(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) out += c == '\\' ? '/' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    while (!out.empty() && out.front() == '/') out.erase(out.begin());
    if (auto semicolon = out.rfind(';'); semicolon != std::string::npos && out.find('/', semicolon) == std::string::npos)
        out.resize(semicolon);
    if (!out.empty() && out.back() == '.') out.pop_back();
    return out;
}

bool Volume::load(const Reader& read, std::string* error) {
    m_valid = false;
    m_entries.clear();
    std::array<uint8_t, kSector> pvd{};
    if (!read(16ull * kSector, pvd.data(), pvd.size())) return fail(error, "the image is too small for ISO 9660");
    if (std::memcmp(pvd.data(), "\x01" "CD001" "\x01", 7) != 0) return fail(error, "no ISO 9660 volume descriptor");
    if ((pvd[128] | pvd[129] << 8) != kSector) return fail(error, "unsupported logical block size");
    m_systemId = trimRight(std::string(reinterpret_cast<const char*>(pvd.data() + 8), 32));
    m_volumeId = trimRight(std::string(reinterpret_cast<const char*>(pvd.data() + 40), 32));
    m_blocks = le32(pvd.data() + 80);

    struct Pending {
        std::string prefix;
        Extent extent;
        int depth;
    };
    std::vector<Pending> stack;
    const uint8_t* root = pvd.data() + 156;
    stack.push_back({ "", { le32(root + 2), le32(root + 10) }, 0 });
    std::set<uint32_t> visited;
    // Depth-first in disc order: directories are collected per level and pushed in reverse.
    while (!stack.empty()) {
        Pending dir = std::move(stack.back());
        stack.pop_back();
        if (dir.depth > kMaxDepth) return fail(error, "directory tree too deep");
        if (!visited.insert(dir.extent.sector).second) return fail(error, "directory loop at sector " + std::to_string(dir.extent.sector));
        if (dir.extent.size == 0 || dir.extent.size > kMaxDirectoryBytes) return fail(error, "bad directory size");
        std::vector<uint8_t> data(dir.extent.size);
        if (!read(uint64_t(dir.extent.sector) * kSector, data.data(), data.size()))
            return fail(error, "cannot read directory " + (dir.prefix.empty() ? std::string("/") : dir.prefix));
        std::vector<Pending> children;
        Entry* continuing = nullptr;  // a multi-extent file still collecting extents
        for (size_t i = 0; i < data.size();) {
            const uint8_t length = data[i];
            if (length == 0) {  // records never cross a sector boundary: skip to the next sector
                i = (i / kSector + 1) * kSector;
                continue;
            }
            if (length < 34 || i + length > data.size()) return fail(error, "malformed directory record");
            const uint8_t* r = data.data() + i;
            i += length;
            const uint8_t nameLength = r[32];
            if (nameLength == 0 || 33u + nameLength > length) return fail(error, "malformed directory record name");
            if (nameLength == 1 && r[33] <= 1) continue;  // "." and ".."
            std::string name(reinterpret_cast<const char*>(r + 33), nameLength);
            if (auto semicolon = name.find(';'); semicolon != std::string::npos) name.resize(semicolon);
            if (!name.empty() && name.back() == '.') name.pop_back();
            if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\") != std::string::npos ||
                name.find('\0') != std::string::npos)
                return fail(error, "unsafe file name in directory " + dir.prefix);
            const bool isDirectory = (r[25] & 0x02) != 0;
            const bool moreExtents = (r[25] & 0x80) != 0;
            const Extent extent{ le32(r + 2), le32(r + 10) };
            const std::string path = dir.prefix.empty() ? name : dir.prefix + "/" + name;
            if (continuing && continuing->path == path && !isDirectory) {
                continuing->extents.push_back(extent);
                continuing->size += extent.size;
            } else {
                if (m_entries.size() >= kMaxEntries) return fail(error, "too many files");
                Entry entry;
                entry.path = path;
                entry.directory = isDirectory;
                entry.size = isDirectory ? 0 : extent.size;
                entry.extents.push_back(extent);
                m_entries.push_back(std::move(entry));
                if (isDirectory) children.push_back({ path, extent, dir.depth + 1 });
            }
            continuing = moreExtents && !isDirectory ? &m_entries.back() : nullptr;
        }
        for (auto it = children.rbegin(); it != children.rend(); ++it) stack.push_back(std::move(*it));
    }
    m_valid = true;
    return true;
}

const Entry* Volume::find(std::string_view path) const {
    const std::string wanted = normalizePath(path);
    for (const Entry& e : m_entries)
        if (normalizePath(e.path) == wanted) return &e;
    return nullptr;
}

bool Volume::readFile(const Reader& read, const Entry& entry, uint64_t offset, void* data, size_t size) {
    if (entry.directory || offset > entry.size || size > entry.size - offset) return false;
    auto* out = static_cast<uint8_t*>(data);
    uint64_t base = 0;
    for (const Extent& extent : entry.extents) {
        if (size == 0) break;
        if (offset < base + extent.size) {
            const uint64_t within = offset - base;
            const size_t take = static_cast<size_t>(std::min<uint64_t>(size, extent.size - within));
            if (!read(uint64_t(extent.sector) * kSector + within, out, take)) return false;
            out += take, offset += take, size -= take;
        }
        base += extent.size;
    }
    return size == 0;
}

bool Volume::readWhole(const Reader& read, const Entry& entry, std::string& out, uint64_t limit) {
    if (entry.directory || entry.size > limit) return false;
    out.assign(static_cast<size_t>(entry.size), '\0');
    return out.empty() || readFile(read, entry, 0, out.data(), out.size());
}

std::string bootFileFromSystemCnf(std::string_view text) {
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(at, end - at);
        at = end + 1;
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string key;
        for (char c : line.substr(0, eq))
            if (!std::isspace(static_cast<unsigned char>(c))) key += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (key != "BOOT2") continue;
        std::string_view value = line.substr(eq + 1);
        if (auto colon = value.find(':'); colon != std::string_view::npos) value.remove_prefix(colon + 1);
        while (!value.empty() && (value.front() == '\\' || value.front() == '/' || std::isspace(static_cast<unsigned char>(value.front()))))
            value.remove_prefix(1);
        if (auto semicolon = value.find(';'); semicolon != std::string_view::npos) value = value.substr(0, semicolon);
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
        std::string out;
        for (char c : value) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return out;
    }
    return {};
}
}  // namespace fsw::iso
