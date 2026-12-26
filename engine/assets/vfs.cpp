// See vfs.h.
#include "assets/vfs.h"
#include "assets/fallback.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <mutex>
#include <set>

#ifdef FSW_ASSETS_ZLIB
#include <zlib.h>
#endif

namespace fsw::assets {
namespace {
std::FILE* OpenRead(const fs::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}
bool ReadAt(std::FILE* f, uint64_t offset, void* data, size_t size) {
#ifdef _WIN32
    if (_fseeki64(f, static_cast<__int64>(offset), SEEK_SET) != 0) return false;
#else
    if (fseeko(f, static_cast<off_t>(offset), SEEK_SET) != 0) return false;
#endif
    return std::fread(data, 1, size, f) == size;
}
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
bool Inflate(const uint8_t* src, size_t srcSize, uint8_t* dst, size_t dstSize) {
#ifdef FSW_ASSETS_ZLIB
    z_stream z{};
    if (inflateInit(&z) != Z_OK) return false;
    z.next_in = const_cast<uint8_t*>(src);
    z.avail_in = uInt(srcSize);
    z.next_out = dst;
    z.avail_out = uInt(dstSize);
    const int r = inflate(&z, Z_FINISH);
    const bool ok = r == Z_STREAM_END && z.avail_out == 0;
    inflateEnd(&z);
    return ok;
#else
    (void)src, (void)srcSize, (void)dst, (void)dstSize;
    return false;
#endif
}
std::string AssetKey(uint32_t kind, const uint8_t key[32]) {
    std::string k(36, '\0');
    std::memcpy(k.data(), &kind, 4);
    std::memcpy(k.data() + 4, key, 32);
    return k;
}
std::string ParentOf(const std::string& norm) {
    const auto slash = norm.rfind('/');
    return slash == std::string::npos ? std::string() : norm.substr(0, slash);
}
}  // namespace

std::string NormalizePath(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '\\') c = '/';
        if (c == '/' && (out.empty() || out.back() == '/')) continue;
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    while (!out.empty() && out.back() == '/') out.pop_back();
    return out;
}

// ---------------------------------------------------------------- Library
std::shared_ptr<Library> Library::Load(const fs::path& dir, const std::string& indexName, std::string* error) {
    auto lib = std::make_shared<Library>();
    lib->m_dir = dir;
    lib->m_indexPath = dir / indexName;
    std::FILE* f = OpenRead(lib->m_indexPath);
    if (!f) return Fail(error, "cannot open " + lib->m_indexPath.string()), nullptr;
    std::error_code ec;
    const uint64_t indexSize = fs::file_size(lib->m_indexPath, ec);
    std::vector<uint8_t> bytes(ec ? 0 : indexSize);
    const bool read = !bytes.empty() && ReadAt(f, 0, bytes.data(), bytes.size());
    std::fclose(f);
    if (!read || bytes.size() < sizeof(IndexHeader)) return Fail(error, "cannot read " + lib->m_indexPath.string()), nullptr;
    IndexHeader h;
    std::memcpy(&h, bytes.data(), sizeof h);
    if (std::memcmp(h.magic, kIndexMagic, 4) != 0) return Fail(error, "not an asset index"), nullptr;
    if (h.version != kFormatVersion)
        return Fail(error, "asset index version " + std::to_string(h.version) + ", this build reads " +
                               std::to_string(kFormatVersion)), nullptr;
    const uint64_t need = sizeof h + uint64_t(h.packageCount) * sizeof(IndexPackage) +
                          uint64_t(h.fileCount) * sizeof(IndexFile) + uint64_t(h.refCount) * sizeof(IndexRef) +
                          uint64_t(h.assetCount) * sizeof(IndexAsset) + h.stringBytes;
    if (need != bytes.size()) return Fail(error, "asset index size mismatch"), nullptr;
    const uint8_t* p = bytes.data() + sizeof h;
    const char* strings = reinterpret_cast<const char*>(bytes.data() + bytes.size() - h.stringBytes);
    auto str = [&](uint32_t off, std::string& out) {
        if (off >= h.stringBytes) return false;
        const void* end = std::memchr(strings + off, 0, h.stringBytes - off);
        if (!end) return false;
        out.assign(strings + off, static_cast<const char*>(end));
        return true;
    };
    lib->m_packages.resize(h.packageCount);
    for (auto& pkg : lib->m_packages) {
        IndexPackage ip;
        std::memcpy(&ip, p, sizeof ip);
        p += sizeof ip;
        std::string name;
        if (!str(ip.name, name) || name.empty() || name.find("..") != std::string::npos ||
            name.find_first_of("/\\:") != std::string::npos)
            return Fail(error, "bad package name in the asset index"), nullptr;
        pkg.path = dir / (name + kPackExtension);
        std::FILE* pf = OpenRead(pkg.path);
        if (!pf) return Fail(error, "cannot open " + pkg.path.string()), nullptr;
        PackHeader ph;
        bool ok = ReadAt(pf, 0, &ph, sizeof ph) && std::memcmp(ph.magic, kPackMagic, 4) == 0 && ph.version == kFormatVersion;
        const uint64_t packSize = fs::file_size(pkg.path, ec);
        ok = ok && !ec && ph.tableOffset <= packSize && uint64_t(ph.chunkCount) * sizeof(ChunkRecord) == packSize - ph.tableOffset;
        if (ok) {
            pkg.chunks.resize(ph.chunkCount);
            ok = ph.chunkCount == 0 || ReadAt(pf, ph.tableOffset, pkg.chunks.data(), pkg.chunks.size() * sizeof(ChunkRecord));
        }
        std::fclose(pf);
        if (!ok) return Fail(error, "bad package " + pkg.path.string()), nullptr;
        for (const auto& c : pkg.chunks)
            if (c.offset + c.storedSize > ph.tableOffset || c.codec > kZlib || (c.codec == kStored && c.storedSize != c.size))
                return Fail(error, "bad chunk in " + pkg.path.string()), nullptr;
    }
    std::vector<IndexFile> files(h.fileCount);
    std::memcpy(files.data(), p, files.size() * sizeof(IndexFile));
    p += files.size() * sizeof(IndexFile);
    lib->m_refs.resize(h.refCount);
    std::memcpy(lib->m_refs.data(), p, lib->m_refs.size() * sizeof(IndexRef));
    p += lib->m_refs.size() * sizeof(IndexRef);
    for (const auto& r : lib->m_refs)
        if (r.package >= lib->m_packages.size() || r.chunk >= lib->m_packages[r.package].chunks.size())
            return Fail(error, "asset index refers outside its packages"), nullptr;
    lib->m_files.resize(files.size());
    for (size_t i = 0; i < files.size(); ++i) {
        const auto& in = files[i];
        auto& e = lib->m_files[i];
        if (!str(in.path, e.info.path) || uint64_t(in.firstRef) + in.refCount > h.refCount)
            return Fail(error, "bad file record in the asset index"), nullptr;
        uint64_t total = 0;
        for (uint32_t r = 0; r < in.refCount; ++r) {
            const auto& ref = lib->m_refs[in.firstRef + r];
            total += lib->m_packages[ref.package].chunks[ref.chunk].size;
        }
        if (total != in.size) return Fail(error, "file size mismatch for " + e.info.path), nullptr;
        e.info.size = in.size;
        e.info.flags = in.flags;
        std::memcpy(e.info.sha256, in.sha256, 32);
        e.firstRef = in.firstRef;
        e.refCount = in.refCount;
        auto norm = NormalizePath(e.info.path);
        if (!lib->m_byPath.emplace(norm, uint32_t(i)).second) return Fail(error, "duplicate path " + e.info.path), nullptr;
        if (in.flags & kInternal) continue;
        // Register the file and its folders for list().
        std::string child = e.info.path;
        for (;;) {
            auto parent = ParentOf(child);
            auto name = child.substr(parent.empty() ? 0 : parent.size() + 1);
            auto& names = lib->m_dirs[NormalizePath(parent)];
            if (std::find(names.begin(), names.end(), name) != names.end()) break;
            names.push_back(name);
            if (parent.empty()) break;
            child = parent;
        }
    }
    for (uint32_t i = 0; i < h.assetCount; ++i) {
        IndexAsset a;
        std::memcpy(&a, p, sizeof a);
        p += sizeof a;
        if (a.file >= lib->m_files.size()) return Fail(error, "bad asset record"), nullptr;
        lib->m_assets[AssetKey(a.kind, a.key)] = a.file;
    }
    return lib;
}

std::optional<uint32_t> Library::find(std::string_view logicalPath) const {
    auto it = m_byPath.find(NormalizePath(logicalPath));
    if (it == m_byPath.end()) return std::nullopt;
    return it->second;
}

std::unique_ptr<File> Library::open(uint32_t index) const {
    if (index >= m_files.size()) return nullptr;
    return std::unique_ptr<File>(new File(shared_from_this(), index));
}

std::vector<std::string> Library::list(std::string_view dir) const {
    auto it = m_dirs.find(NormalizePath(dir));
    return it == m_dirs.end() ? std::vector<std::string>{} : it->second;
}

std::optional<uint32_t> Library::findAsset(uint32_t kind, const uint8_t key[32]) const {
    auto it = m_assets.find(AssetKey(kind, key));
    if (it == m_assets.end()) return std::nullopt;
    return it->second;
}

size_t Library::assetCount(uint32_t kind) const {
    size_t n = 0;
    for (const auto& [key, file] : m_assets) {
        uint32_t k;
        std::memcpy(&k, key.data(), 4);
        n += k == kind;
    }
    return n;
}

std::vector<Library::AssetEntry> Library::assetEntries() const {
    std::vector<AssetEntry> out;
    for (const auto& [key, file] : m_assets) {
        AssetEntry e;
        std::memcpy(&e.kind, key.data(), 4);
        std::memcpy(e.key, key.data() + 4, 32);
        e.file = file;
        out.push_back(e);
    }
    return out;
}

size_t Library::compressedChunks() const {
    size_t n = 0;
    for (const auto& p : m_packages)
        for (const auto& c : p.chunks) n += c.codec != 0;
    return n;
}

uint64_t Library::packageBytes() const {
    std::error_code ec;
    uint64_t total = fs::file_size(m_indexPath, ec);
    for (const auto& p : m_packages) total += fs::file_size(p.path, ec);
    return total;
}

// ---------------------------------------------------------------- File
File::File(std::shared_ptr<const Library> lib, uint32_t index) : m_lib(std::move(lib)), m_index(index) {
    const auto& e = m_lib->m_files[index];
    m_size = e.info.size;
    m_starts.resize(size_t(e.refCount) + 1);
    uint64_t at = 0;
    for (uint32_t r = 0; r < e.refCount; ++r) {
        m_starts[r] = at;
        const auto& ref = m_lib->m_refs[e.firstRef + r];
        at += m_lib->m_packages[ref.package].chunks[ref.chunk].size;
    }
    m_starts[e.refCount] = at;
    m_packages.assign(m_lib->m_packages.size(), nullptr);
}

File::~File() {
    for (auto* f : m_packages)
        if (f) std::fclose(f);
}

const std::string& File::path() const { return m_lib->m_files[m_index].info.path; }

std::FILE* File::package(uint16_t index) {
    if (!m_packages[index]) m_packages[index] = OpenRead(m_lib->m_packages[index].path);
    return m_packages[index];
}

const uint8_t* File::chunk(uint32_t ref) {
    if (m_cachedRef == ref) return m_cache.data();
    const auto& r = m_lib->m_refs[m_lib->m_files[m_index].firstRef + ref];
    const auto& c = m_lib->m_packages[r.package].chunks[r.chunk];
    std::FILE* f = package(r.package);
    if (!f) return nullptr;
    m_cachedRef = UINT32_MAX;
    m_cache.resize(c.size);
    if (c.codec == kStored) {
        if (!ReadAt(f, c.offset, m_cache.data(), c.size)) return nullptr;
    } else {
        m_scratch.resize(c.storedSize);
        if (!ReadAt(f, c.offset, m_scratch.data(), c.storedSize) ||
            !Inflate(m_scratch.data(), c.storedSize, m_cache.data(), c.size)) return nullptr;
    }
    m_cachedRef = ref;
    return m_cache.data();
}

bool File::read(uint64_t offset, void* data, size_t size) {
    if (offset > m_size || size > m_size - offset) return false;
    if (!size) return true;
    const auto& e = m_lib->m_files[m_index];
    auto* out = static_cast<uint8_t*>(data);
    uint32_t i = uint32_t(std::upper_bound(m_starts.begin(), m_starts.end(), offset) - m_starts.begin() - 1);
    while (size) {
        const auto& r = m_lib->m_refs[e.firstRef + i];
        const auto& pkg = m_lib->m_packages[r.package];
        const auto& c = pkg.chunks[r.chunk];
        const uint64_t inChunk = offset - m_starts[i];
        if (c.codec == kStored || (inChunk == 0 && size >= c.size)) {
            // A run of chunks that lie back to back in one package: stored ones are read straight into the
            // caller's buffer, whole compressed ones are read together and inflated into it.
            uint32_t j = i;
            uint64_t want = std::min<uint64_t>(size, c.size - inChunk);
            uint64_t stored = c.codec == kStored ? want : c.storedSize;
            while (want < size && j + 1 < e.refCount) {
                const auto& nr = m_lib->m_refs[e.firstRef + j + 1];
                if (nr.package != r.package) break;
                const auto& prev = pkg.chunks[m_lib->m_refs[e.firstRef + j].chunk];
                const auto& nc = pkg.chunks[nr.chunk];
                if (nc.codec != c.codec || nc.offset != prev.offset + prev.storedSize) break;
                if (c.codec != kStored && size - want < nc.size) break;  // partial compressed chunk: cache path
                const uint64_t take = std::min<uint64_t>(size - want, nc.size);
                want += take;
                stored += c.codec == kStored ? take : nc.storedSize;
                ++j;
            }
            std::FILE* f = package(r.package);
            if (!f) return false;
            if (c.codec == kStored) {
                if (!ReadAt(f, c.offset + inChunk, out, size_t(want))) return false;
            } else {
                m_scratch.resize(size_t(stored));
                if (!ReadAt(f, c.offset, m_scratch.data(), m_scratch.size())) return false;
                const uint8_t* src = m_scratch.data();
                uint8_t* dst = out;
                for (uint32_t k = i; k <= j; ++k) {
                    const auto& kc = pkg.chunks[m_lib->m_refs[e.firstRef + k].chunk];
                    if (!Inflate(src, kc.storedSize, dst, kc.size)) return false;
                    src += kc.storedSize;
                    dst += kc.size;
                }
            }
            out += want;
            offset += want;
            size -= size_t(want);
            i = j + 1;
            continue;
        }
        const uint8_t* bytes = chunk(i);
        if (!bytes) return false;
        const size_t take = size_t(std::min<uint64_t>(size, c.size - inChunk));
        std::memcpy(out, bytes + inChunk, take);
        out += take;
        offset += take;
        size -= take;
        ++i;
    }
    return true;
}

// ---------------------------------------------------------------- mount
namespace {
struct MountState {
    fs::path root;
    std::string rootKey;  // generic, lexically normal, with a trailing '/'
    std::vector<std::shared_ptr<const Library>> layers;  // overrides first
    std::map<uint32_t, size_t> assetKinds;                // asset overrides per kind
};
std::mutex gMountMutex;
std::shared_ptr<const MountState> gMount;

std::shared_ptr<const MountState> Current() {
    std::lock_guard lock(gMountMutex);
    return gMount;
}
std::string PathKey(const fs::path& p) {
    auto s = p.lexically_normal().generic_string();
#ifdef _WIN32
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
#endif
    return s;
}
std::optional<std::string> RelativeTo(const MountState& m, const fs::path& path) {
    if (path.is_relative() && !path.empty()) {
        auto s = path.generic_string();
        if (s.find("..") != std::string::npos) return std::nullopt;
        return s;
    }
    auto key = PathKey(path);
#ifdef _WIN32
    const auto original = path.lexically_normal().generic_string();
#else
    const auto& original = key;
#endif
    if (key.size() <= m.rootKey.size() || key.compare(0, m.rootKey.size(), m.rootKey) != 0) return std::nullopt;
    return original.substr(m.rootKey.size());
}
}  // namespace

std::atomic<bool> gOverridesEnabled{true};

void SetOverridesEnabled(bool enabled) { gOverridesEnabled = enabled; }

bool Mount(const fs::path& root, std::string* error) {
    Unmount();
    std::error_code ec;
    const fs::path dir = root / kFolder;
    // A plain install can have overrides alone (the base layer is then the folder itself).
    const bool hasIndex = fs::is_regular_file(dir / kIndexName, ec);
    const bool hasOverrides = gOverridesEnabled && fs::is_regular_file(dir / kOverrideIndexName, ec);
    if (!hasIndex && !hasOverrides) return false;
    auto state = std::make_shared<MountState>();
    state->root = root;
    state->rootKey = PathKey(fs::absolute(root, ec));
    if (state->rootKey.empty() || state->rootKey.back() != '/') state->rootKey += '/';
    if (hasOverrides) {
        // A damaged mod build must not take the game down with it: the base alone then (the error is reported).
        std::string overError;
        if (auto over = Library::Load(dir, kOverrideIndexName, &overError)) state->layers.push_back(std::move(over));
        else std::fprintf(stderr, "assets: %s: %s (the original assets are used)\n", (dir / kOverrideIndexName).string().c_str(), overError.c_str());
        if (!hasIndex && state->layers.empty()) {
            if (error) *error = overError;
            return false;
        }
    }
    if (hasIndex) {
        auto base = Library::Load(dir, kIndexName, error);
        if (!base) return false;
        state->layers.push_back(std::move(base));
    }
    for (const auto& lib : state->layers)
        for (uint32_t kind : {kTextureOverride, kSoundOverride, kMemFileOverride, kLanguageSoundOverride}) state->assetKinds[kind] += lib->assetCount(kind);
    // (the importers hash their sounds when either kind is there: HasAssets(kSoundOverride))
    state->assetKinds[kSoundOverride] += state->assetKinds[kLanguageSoundOverride];
    std::lock_guard lock(gMountMutex);
    gMount = std::move(state);
    return true;
}

void Unmount() {
    std::lock_guard lock(gMountMutex);
    gMount.reset();
}

bool Mounted() { return Current() != nullptr; }

std::optional<std::string> Relative(const fs::path& path) {
    auto m = Current();
    if (!m) return std::nullopt;
    std::error_code ec;
    return RelativeTo(*m, path.is_absolute() ? path : fs::absolute(path, ec));
}

std::unique_ptr<File> Open(const fs::path& path) {
    auto m = Current();
    if (!m) return nullptr;
    std::error_code ec;
    auto rel = RelativeTo(*m, path.is_absolute() ? path : fs::absolute(path, ec));
    if (!rel) return nullptr;
    for (const auto& lib : m->layers)
        if (auto i = lib->find(*rel); i && !(lib->info(*i).flags & kInternal)) return lib->open(*i);
    return nullptr;
}

bool IsFile(const fs::path& path) {
    if (auto m = Current()) {
        std::error_code ec;
        if (auto rel = RelativeTo(*m, path.is_absolute() ? path : fs::absolute(path, ec)))
            for (const auto& lib : m->layers)
                if (auto i = lib->find(*rel); i && !(lib->info(*i).flags & kInternal)) return true;
    }
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

std::optional<uint64_t> FileSize(const fs::path& path) {
    if (auto m = Current()) {
        std::error_code ec;
        if (auto rel = RelativeTo(*m, path.is_absolute() ? path : fs::absolute(path, ec)))
            for (const auto& lib : m->layers)
                if (auto i = lib->find(*rel); i && !(lib->info(*i).flags & kInternal)) return lib->info(*i).size;
    }
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return std::nullopt;
    const auto size = fs::file_size(path, ec);
    if (ec) return std::nullopt;
    return size;
}

std::vector<std::string> List(const fs::path& dir) {
    std::vector<std::string> names;
    std::set<std::string> seen;
    auto add = [&](const std::string& name) {
        if (seen.insert(NormalizePath(name)).second) names.push_back(name);
    };
    if (auto m = Current()) {
        std::error_code ec;
        const auto abs = dir.is_absolute() ? dir : fs::absolute(dir, ec);
        auto key = PathKey(abs);
        while (!key.empty() && key.back() == '/') key.pop_back();
        std::optional<std::string> rel;
        if (key + "/" == m->rootKey) rel = "";
        else rel = RelativeTo(*m, abs);
        if (rel)
            for (const auto& lib : m->layers)
                for (const auto& n : lib->list(*rel)) add(n);
    }
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) add(it->path().filename().string());
    return names;
}

std::vector<uint8_t> FindAsset(uint32_t kind, const uint8_t key[32]) {
    auto m = Current();
    if (m) {
        for (const auto& lib : m->layers) {
            auto i = lib->findAsset(kind, key);
            if (!i) continue;
            auto f = lib->open(*i);
            std::vector<uint8_t> out(f->size());
            if (!f->read(0, out.data(), out.size())) return {};
            return out;
        }
    }
    if (auto* lookup = ScopedAssetFallback::For(kind); lookup && gOverridesEnabled) return (*lookup)(key);
    return {};
}

bool HasAssets(uint32_t kind) {
    if (ScopedAssetFallback::For(kind) && gOverridesEnabled) return true;
    auto m = Current();
    if (!m) return false;
    auto it = m->assetKinds.find(kind);
    return it != m->assetKinds.end() && it->second > 0;
}

}  // namespace fsw::assets
