// See writer.h.
#include "assets/writer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <zlib.h>

#include "platform/sha256.h"

namespace fsw::assets {
namespace {

// FastCDC gear table: 256 fixed pseudo-random words (splitmix64 from a constant seed), so every build cuts the same
// data at the same places.
const std::array<uint64_t, 256>& Gear() {
    static const std::array<uint64_t, 256> table = [] {
        std::array<uint64_t, 256> t{};
        uint64_t x = 0x46535741'53534554ull;  // "FSWASSET"
        for (auto& v : t) {
            x += 0x9e3779b97f4a7c15ull;
            uint64_t z = x;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            v = z ^ (z >> 31);
        }
        return t;
    }();
    return table;
}
// Normalised chunking: a harder mask before the average size, an easier one after it.
// The top bits of the rolling hash depend on the last 48..64 bytes.
constexpr uint64_t kMaskS = 0xffff000000000000ull;  // 16 bits
constexpr uint64_t kMaskL = 0xfff0000000000000ull;  // 12 bits

size_t CutPoint(const uint8_t* p, size_t n) {
    if (n <= kMinChunk) return n;
    const size_t limit = std::min<size_t>(n, kMaxChunk);
    const size_t normal = std::min<size_t>(limit, kAvgChunk);
    const auto& gear = Gear();
    uint64_t h = 0;
    size_t i = kMinChunk;
    for (; i < normal; ++i) {
        h = (h << 1) + gear[p[i]];
        if (!(h & kMaskS)) return i + 1;
    }
    for (; i < limit; ++i) {
        h = (h << 1) + gear[p[i]];
        if (!(h & kMaskL)) return i + 1;
    }
    return limit;
}

struct Key {
    uint8_t b[32];
    bool operator==(const Key& o) const { return std::memcmp(b, o.b, 32) == 0; }
};
struct KeyHash {
    size_t operator()(const Key& k) const {
        size_t v;
        std::memcpy(&v, k.b, sizeof v);
        return v;
    }
};
struct ChunkRef {  // one chunk of one source, pass 1
    Key key;
    uint64_t offset;
    uint32_t size;
    uint32_t group;
};
struct SourceChunks {
    std::vector<ChunkRef> chunks;
    uint8_t sha[32] = {};
    std::string error;
};
constexpr uint32_t kMulti = UINT32_MAX;
struct Unique {
    uint32_t size;
    uint32_t group;  // kMulti when shared
    uint32_t source;
    uint64_t offset;
    uint32_t package = 0, index = 0;
};

bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
std::FILE* OpenWrite(const fs::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(), L"wb");
#else
    return std::fopen(path.c_str(), "wb");
#endif
}
std::string SafeName(std::string s) {
    for (char& c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.')) c = '_';
    return s;
}
}  // namespace

std::vector<uint32_t> ChunkBoundaries(const uint8_t* data, size_t size) {
    std::vector<uint32_t> ends;
    size_t at = 0;
    while (at < size) {
        at += CutPoint(data + at, size - at);
        ends.push_back(uint32_t(at));
    }
    return ends;
}

Source FileSource(const fs::path& file, std::string logicalPath, std::string group) {
    Source s;
    s.path = std::move(logicalPath);
    s.group = std::move(group);
    std::error_code ec;
    s.size = fs::file_size(file, ec);
    struct Handle {
        std::FILE* f = nullptr;
        std::mutex m;
        ~Handle() { if (f) std::fclose(f); }
    };
    auto h = std::make_shared<Handle>();
#ifdef _WIN32
    h->f = _wfopen(file.c_str(), L"rb");
#else
    h->f = std::fopen(file.c_str(), "rb");
#endif
    s.read = [h](uint64_t offset, void* data, size_t size) {
        std::lock_guard lock(h->m);
        if (!h->f) return false;
#ifdef _WIN32
        if (_fseeki64(h->f, static_cast<__int64>(offset), SEEK_SET) != 0) return false;
#else
        if (fseeko(h->f, static_cast<off_t>(offset), SEEK_SET) != 0) return false;
#endif
        return std::fread(data, 1, size, h->f) == size;
    };
    return s;
}

Source BytesSource(std::vector<uint8_t> bytes, std::string logicalPath, std::string group) {
    Source s;
    s.path = std::move(logicalPath);
    s.group = std::move(group);
    s.size = bytes.size();
    auto data = std::make_shared<std::vector<uint8_t>>(std::move(bytes));
    s.read = [data](uint64_t offset, void* out, size_t size) {
        if (offset > data->size() || size > data->size() - offset) return false;
        std::memcpy(out, data->data() + offset, size);
        return true;
    };
    return s;
}

bool Write(const fs::path& dir, const std::string& indexName, const std::string& packagePrefix,
           const std::vector<Source>& sources, const WriteOptions& options, WriteStats* stats, std::string* error) {
    WriteStats st;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return Fail(error, "cannot create " + dir.string());

    // Groups: index 0 is the shared library.
    std::vector<std::string> groups{""};
    std::unordered_map<std::string, uint32_t> groupIds{{"", 0}};
    auto groupId = [&](const std::string& g) {
        auto [it, added] = groupIds.emplace(g, uint32_t(groups.size()));
        if (added) groups.push_back(g);
        return it->second;
    };
    for (const auto& s : sources) {
        if (!s.segmentGroups.empty() && s.segmentGroups.size() != s.segments.size())
            return Fail(error, "segment groups do not match the segments of " + s.path);
        groupId(s.group);
        for (const auto& g : s.segmentGroups) groupId(g);
        st.logicalBytes += s.size;
    }
    const uint64_t total = st.logicalBytes * 2;
    std::atomic<uint64_t> done{0};
    std::atomic<bool> cancelled{false};
    std::mutex progressMutex;
    auto progress = [&](uint64_t add, const std::string& what) {
        const uint64_t now = done += add;
        if (!options.progress) return true;
        std::lock_guard lock(progressMutex);
        if (!options.progress(now, total, what)) cancelled = true;
        return !cancelled.load();
    };

    // Pass 1: chunk and hash every source (several sources at once).
    std::vector<SourceChunks> pass1(sources.size());
    unsigned threads = options.threads ? options.threads : std::max(1u, std::thread::hardware_concurrency());
    {
        std::atomic<size_t> next{0};
        auto work = [&] {
            std::vector<uint8_t> buf;
            for (size_t i; (i = next++) < sources.size() && !cancelled;) {
                const auto& s = sources[i];
                auto& out = pass1[i];
                Sha256 whole;
                std::vector<uint64_t> segs = s.segments;
                std::vector<uint32_t> segGroups;
                for (const auto& g : s.segmentGroups) segGroups.push_back(groupIds.at(g));
                if (segs.empty() || segs.front() != 0) {
                    segs.insert(segs.begin(), 0);
                    if (!segGroups.empty()) segGroups.insert(segGroups.begin(), groupIds.at(s.group));
                }
                for (size_t k = 0; k < segs.size() && out.error.empty(); ++k) {
                    const uint64_t begin = segs[k], end = k + 1 < segs.size() ? segs[k + 1] : s.size;
                    if (begin > end || end > s.size) { out.error = "bad segment in " + s.path; break; }
                    const uint32_t group = segGroups.empty() ? groupIds.at(s.group) : segGroups[k];
                    for (uint64_t pos = begin; pos < end;) {
                        const size_t want = size_t(std::min<uint64_t>(end - pos, 8u << 20));
                        buf.resize(want);
                        if (!s.read(pos, buf.data(), want)) { out.error = "cannot read " + s.path; break; }
                        auto ends = ChunkBoundaries(buf.data(), want);
                        // The last chunk of a block that is not the segment's end is cut by the block, not the data:
                        // read it again at the start of the next block.
                        if (pos + want < end && ends.size() > 1) ends.pop_back();
                        size_t from = 0;
                        for (uint32_t e : ends) {
                            ChunkRef c;
                            Sha256 h;
                            h.update(buf.data() + from, e - from);
                            h.digest(c.key.b);
                            whole.update(buf.data() + from, e - from);
                            c.offset = pos + from;
                            c.size = uint32_t(e - from);
                            c.group = group;
                            out.chunks.push_back(c);
                            from = e;
                        }
                        pos += from;
                        if (!progress(from, s.path)) break;
                    }
                }
                whole.digest(out.sha);
            }
        };
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < std::min<size_t>(threads, sources.size()); ++t) pool.emplace_back(work);
        for (auto& t : pool) t.join();
    }
    if (cancelled) return Fail(error, "cancelled");
    for (const auto& p : pass1)
        if (!p.error.empty()) return Fail(error, p.error);

    // Deduplicate; a chunk used by two groups goes to the library.
    std::unordered_map<Key, uint32_t, KeyHash> byKey;
    std::vector<Unique> unique;
    for (uint32_t s = 0; s < sources.size(); ++s)
        for (const auto& c : pass1[s].chunks) {
            ++st.chunks;
            auto [it, added] = byKey.emplace(c.key, uint32_t(unique.size()));
            if (added) unique.push_back({c.size, c.group, s, c.offset});
            else if (unique[it->second].group != c.group) unique[it->second].group = kMulti;
        }
    // Packages: the library first, then one per group with chunks of its own.
    std::vector<std::string> packageNames{packagePrefix + "library"};
    std::vector<uint32_t> groupPackage(groups.size(), UINT32_MAX);
    groupPackage[0] = 0;
    std::vector<std::vector<uint32_t>> packageChunks(1);
    for (uint32_t u = 0; u < unique.size(); ++u) {
        auto& c = unique[u];
        uint32_t pkg = 0;
        if (c.group != kMulti && c.group != 0) {
            if (groupPackage[c.group] == UINT32_MAX) {
                groupPackage[c.group] = uint32_t(packageNames.size());
                packageNames.push_back(packagePrefix + SafeName(groups[c.group]));
                packageChunks.emplace_back();
            }
            pkg = groupPackage[c.group];
        }
        c.package = pkg;
        c.index = uint32_t(packageChunks[pkg].size());
        packageChunks[pkg].push_back(u);
        st.uniqueBytes += c.size;
    }
    st.uniqueChunks = unique.size();
    if (packageNames.size() > 0xffff) return Fail(error, "too many packages");

    // Pass 2: write each package's chunks (compressed in parallel batches).
    std::vector<fs::path> written;
    auto cleanup = [&] {
        for (const auto& p : written) fs::remove(p, ec);
    };
    for (size_t pkg = 0; pkg < packageNames.size(); ++pkg) {
        const fs::path part = dir / (packageNames[pkg] + kPackExtension + std::string(".part"));
        std::FILE* f = OpenWrite(part);
        if (!f) return cleanup(), Fail(error, "cannot write " + part.string());
        written.push_back(part);
        PackHeader ph{};
        std::memcpy(ph.magic, kPackMagic, 4);
        ph.version = kFormatVersion;
        ph.chunkCount = uint32_t(packageChunks[pkg].size());
        bool ok = std::fwrite(&ph, sizeof ph, 1, f) == 1;
        uint64_t at = sizeof ph;
        std::vector<ChunkRecord> table;
        table.reserve(packageChunks[pkg].size());
        const auto& list = packageChunks[pkg];
        for (size_t b = 0; ok && b < list.size();) {
            // A batch of up to 64 MB.
            size_t e = b;
            uint64_t bytes = 0;
            while (e < list.size() && (e == b || bytes + unique[list[e]].size <= (64u << 20))) bytes += unique[list[e++]].size;
            std::vector<std::vector<uint8_t>> raw(e - b), packed(e - b);
            for (size_t k = b; k < e && ok; ++k) {
                const auto& c = unique[list[k]];
                raw[k - b].resize(c.size);
                ok = sources[c.source].read(c.offset, raw[k - b].data(), c.size);
                if (!ok) Fail(error, "cannot read " + sources[c.source].path);
            }
            if (!ok) break;
            if (options.compress && (!options.compressPackage || options.compressPackage(packageNames[pkg]))) {
                std::atomic<size_t> next{0};
                auto work = [&] {
                    for (size_t k; (k = next++) < raw.size();) {
                        uLongf n = compressBound(uLong(raw[k].size()));
                        packed[k].resize(n);
                        if (compress2(packed[k].data(), &n, raw[k].data(), uLong(raw[k].size()), options.level) != Z_OK ||
                            n + raw[k].size() / 8 > raw[k].size())
                            packed[k].clear();
                        else
                            packed[k].resize(n);
                    }
                };
                std::vector<std::thread> pool;
                for (unsigned t = 0; t < std::min<size_t>(threads, raw.size()); ++t) pool.emplace_back(work);
                for (auto& t : pool) t.join();
            }
            for (size_t k = 0; k < raw.size() && ok; ++k) {
                const bool z = !packed[k].empty();
                const auto& data = z ? packed[k] : raw[k];
                ChunkRecord r{at, uint32_t(data.size()), uint32_t(raw[k].size()), z ? uint32_t(kZlib) : uint32_t(kStored), 0};
                ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
                at += data.size();
                st.storedBytes += data.size();
                table.push_back(r);
            }
            if (!progress(bytes, packageNames[pkg])) ok = false;
            b = e;
        }
        ph.tableOffset = at;
        ok = ok && (table.empty() || std::fwrite(table.data(), sizeof(ChunkRecord), table.size(), f) == table.size());
        ok = ok && std::fseek(f, 0, SEEK_SET) == 0 && std::fwrite(&ph, sizeof ph, 1, f) == 1;
        ok = std::fclose(f) == 0 && ok;
        if (!ok) {
            cleanup();
            if (cancelled) return Fail(error, "cancelled");
            return Fail(error, error && !error->empty() ? *error : "cannot write " + part.string());
        }
        st.packageBytes[packageNames[pkg]] = at + table.size() * sizeof(ChunkRecord);
    }

    // The index.
    std::string strings;
    auto addString = [&](const std::string& s) {
        const uint32_t off = uint32_t(strings.size());
        strings += s;
        strings += '\0';
        return off;
    };
    std::vector<IndexPackage> pkgs;
    for (const auto& n : packageNames) pkgs.push_back({addString(n)});
    std::vector<IndexFile> files;
    std::vector<IndexRef> refs;
    std::vector<IndexAsset> assets;
    for (uint32_t s = 0; s < sources.size(); ++s) {
        IndexFile f{};
        f.path = addString(sources[s].path);
        f.firstRef = uint32_t(refs.size());
        f.refCount = uint32_t(pass1[s].chunks.size());
        f.flags = sources[s].flags;
        f.size = sources[s].size;
        std::memcpy(f.sha256, pass1[s].sha, 32);
        for (const auto& c : pass1[s].chunks) {
            const auto& u = unique[byKey.at(c.key)];
            refs.push_back({uint16_t(u.package), 0, u.index});
        }
        files.push_back(f);
        if (sources[s].assetKind) {
            IndexAsset a{};
            a.kind = sources[s].assetKind;
            a.file = s;
            std::memcpy(a.key, sources[s].assetKey, 32);
            assets.push_back(a);
        }
    }
    IndexHeader h{};
    std::memcpy(h.magic, kIndexMagic, 4);
    h.version = kFormatVersion;
    h.packageCount = uint32_t(pkgs.size());
    h.fileCount = uint32_t(files.size());
    h.refCount = uint32_t(refs.size());
    h.assetCount = uint32_t(assets.size());
    h.stringBytes = uint32_t(strings.size());
    const fs::path indexPart = dir / (indexName + ".part");
    std::FILE* f = OpenWrite(indexPart);
    if (!f) return cleanup(), Fail(error, "cannot write " + indexPart.string());
    written.push_back(indexPart);
    bool ok = std::fwrite(&h, sizeof h, 1, f) == 1;
    auto put = [&](const void* data, size_t bytes) { ok = ok && (!bytes || std::fwrite(data, 1, bytes, f) == bytes); };
    put(pkgs.data(), pkgs.size() * sizeof(IndexPackage));
    put(files.data(), files.size() * sizeof(IndexFile));
    put(refs.data(), refs.size() * sizeof(IndexRef));
    put(assets.data(), assets.size() * sizeof(IndexAsset));
    put(strings.data(), strings.size());
    ok = std::fclose(f) == 0 && ok;
    if (!ok) return cleanup(), Fail(error, "cannot write " + indexPart.string());
    // Rename into place: packages first, the index last.
    for (const auto& p : written) {
        auto final = p;
        final.replace_extension();
        fs::rename(p, final, ec);
        if (ec) return cleanup(), Fail(error, "cannot rename " + p.string());
    }
    st.files = sources.size();
    if (stats) *stats = std::move(st);
    return true;
}

}  // namespace fsw::assets
