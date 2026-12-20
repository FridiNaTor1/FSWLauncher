// See zip.h. The format: PKWARE's APPNOTE.TXT (end of central directory, central directory, local headers).
#include "zip.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

#include <zlib.h>

#include "platform/fs_util.h"

namespace fsw::zip {
namespace fs = std::filesystem;
namespace {
uint16_t le16(const unsigned char* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t le32(const unsigned char* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }

struct Entry {
    std::string name;
    uint16_t method = 0;
    uint32_t crc = 0, packed = 0, size = 0, offset = 0;
};

bool fail(std::string* error, const std::string& what) {
    if (error) *error = what;
    return false;
}

// "a/b.dll" -> dest/a/b.dll; empty when the name would leave dest.
fs::path safePath(const fs::path& dest, std::string name) {
    for (char& c : name)
        if (c == '\\') c = '/';
    if (name.empty() || name[0] == '/' || name.find(':') != std::string::npos) return {};
    fs::path out = dest;
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find('/', start);
        if (end == std::string::npos) end = name.size();
        const std::string part = name.substr(start, end - start);
        if (part == "..") return {};
        if (!part.empty() && part != ".") out /= pathFromUtf8(part);
        start = end + 1;
    }
    return out;
}
}  // namespace

bool unpack(const fs::path& archive, const fs::path& dest, std::string* error, const std::atomic<bool>* cancel) {
    std::ifstream in(archive, std::ios::binary);
    if (!in) return fail(error, "Cannot open " + pathToUtf8(archive));
    in.seekg(0, std::ios::end);
    const uint64_t fileSize = uint64_t(in.tellg());
    // the end of central directory record: the last 22 bytes, or up to 64 KiB earlier with a comment
    const uint64_t tail = std::min<uint64_t>(fileSize, 22 + 65535);
    std::vector<unsigned char> end(tail);
    in.seekg(std::streamoff(fileSize - tail));
    if (!in.read(reinterpret_cast<char*>(end.data()), std::streamsize(tail))) return fail(error, "The archive is damaged");
    size_t eocd = std::string::npos;
    for (size_t i = tail >= 22 ? tail - 22 + 1 : 0; i-- > 0;)
        if (le32(&end[i]) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return fail(error, "The archive is damaged (no end record)");
    const uint16_t count = le16(&end[eocd + 10]);
    const uint32_t dirSize = le32(&end[eocd + 12]), dirOffset = le32(&end[eocd + 16]);
    if (count == 0xFFFF || dirOffset == 0xFFFFFFFF || uint64_t(dirOffset) + dirSize > fileSize)
        return fail(error, "The archive is damaged or uses ZIP64");
    std::vector<unsigned char> dir(dirSize);
    in.seekg(dirOffset);
    if (!in.read(reinterpret_cast<char*>(dir.data()), std::streamsize(dirSize))) return fail(error, "The archive is damaged");
    std::vector<Entry> entries;
    for (size_t p = 0, n = 0; n < count; ++n) {
        if (p + 46 > dir.size() || le32(&dir[p]) != 0x02014b50) return fail(error, "The archive is damaged (central directory)");
        Entry e;
        const uint16_t flags = le16(&dir[p + 8]);
        e.method = le16(&dir[p + 10]);
        e.crc = le32(&dir[p + 16]);
        e.packed = le32(&dir[p + 20]);
        e.size = le32(&dir[p + 24]);
        const uint16_t nameLen = le16(&dir[p + 28]), extraLen = le16(&dir[p + 30]), commentLen = le16(&dir[p + 32]);
        e.offset = le32(&dir[p + 42]);
        if (p + 46 + nameLen > dir.size()) return fail(error, "The archive is damaged (central directory)");
        e.name.assign(reinterpret_cast<const char*>(&dir[p + 46]), nameLen);
        if (flags & 1) return fail(error, "The archive is encrypted");
        if (e.packed == 0xFFFFFFFF || e.size == 0xFFFFFFFF || e.offset == 0xFFFFFFFF) return fail(error, "The archive uses ZIP64");
        if (e.method != 0 && e.method != 8) return fail(error, "Unsupported compression in " + e.name);
        entries.push_back(std::move(e));
        p += 46 + nameLen + extraLen + commentLen;
    }
    std::error_code ec;
    fs::create_directories(dest, ec);
    if (ec) return fail(error, "Cannot create " + pathToUtf8(dest));
    std::vector<unsigned char> inBuf(1 << 16), outBuf(1 << 16);
    for (const Entry& e : entries) {
        if (cancel && cancel->load()) return fail(error, "Cancelled");
        const fs::path target = safePath(dest, e.name);
        if (target.empty()) return fail(error, "Refused an unsafe name in the archive: " + e.name);
        if (!e.name.empty() && (e.name.back() == '/' || e.name.back() == '\\')) {
            fs::create_directories(target, ec);
            if (ec) return fail(error, "Cannot create " + pathToUtf8(target));
            continue;
        }
        unsigned char local[30];
        in.seekg(e.offset);
        if (!in.read(reinterpret_cast<char*>(local), 30) || le32(local) != 0x04034b50) return fail(error, "The archive is damaged (" + e.name + ")");
        const uint64_t data = uint64_t(e.offset) + 30 + le16(local + 26) + le16(local + 28);
        if (data + e.packed > fileSize) return fail(error, "The archive is damaged (" + e.name + ")");
        in.seekg(std::streamoff(data));
        fs::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) return fail(error, "Cannot write " + pathToUtf8(target));
        uLong crc = crc32(0, nullptr, 0);
        uint64_t written = 0, left = e.packed;
        z_stream z{};
        const bool deflated = e.method == 8;
        if (deflated && inflateInit2(&z, -MAX_WBITS) != Z_OK) return fail(error, "Cannot unpack " + e.name);
        std::unique_ptr<z_stream, int (*)(z_stream*)> zEnd(deflated ? &z : nullptr, inflateEnd);
        bool streamEnd = !deflated;
        while (left > 0) {
            const size_t chunk = size_t(std::min<uint64_t>(left, inBuf.size()));
            if (!in.read(reinterpret_cast<char*>(inBuf.data()), std::streamsize(chunk))) return fail(error, "The archive is damaged (" + e.name + ")");
            left -= chunk;
            if (!deflated) {
                crc = crc32(crc, inBuf.data(), uInt(chunk));
                out.write(reinterpret_cast<const char*>(inBuf.data()), std::streamsize(chunk));
                written += chunk;
                continue;
            }
            z.next_in = inBuf.data();
            z.avail_in = uInt(chunk);
            while (z.avail_in > 0 && !streamEnd) {
                z.next_out = outBuf.data();
                z.avail_out = uInt(outBuf.size());
                const int r = inflate(&z, Z_NO_FLUSH);
                if (r != Z_OK && r != Z_STREAM_END) return fail(error, "The archive is damaged (" + e.name + ")");
                const size_t got = outBuf.size() - z.avail_out;
                crc = crc32(crc, outBuf.data(), uInt(got));
                out.write(reinterpret_cast<const char*>(outBuf.data()), std::streamsize(got));
                written += got;
                if (written > e.size) return fail(error, "The archive is damaged (" + e.name + ")");
                streamEnd = r == Z_STREAM_END;
            }
        }
        // (the last output of a deflate stream can need no more input)
        while (deflated && !streamEnd) {
            z.next_out = outBuf.data();
            z.avail_out = uInt(outBuf.size());
            const int r = inflate(&z, Z_FINISH);
            const size_t got = outBuf.size() - z.avail_out;
            crc = crc32(crc, outBuf.data(), uInt(got));
            out.write(reinterpret_cast<const char*>(outBuf.data()), std::streamsize(got));
            written += got;
            if (r == Z_STREAM_END) streamEnd = true;
            else if (got == 0) return fail(error, "The archive is damaged (" + e.name + ")");
        }
        out.close();
        if (!out) return fail(error, "Cannot write " + pathToUtf8(target) + " (is the disk full?)");
        if (written != e.size || uint32_t(crc) != e.crc) return fail(error, "The archive is damaged (" + e.name + ": CRC-32 mismatch)");
    }
    return true;
}
}  // namespace fsw::zip
