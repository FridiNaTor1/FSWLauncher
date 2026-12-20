// MMI::MMIFILE and MMI::MakePlatformFilePath, ported from SLES_531.14; see mmifile.h.
#include "bolt/mmifile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "assets/vfs.h"

namespace MMI {

namespace {
std::filesystem::path& BOLTPath() {
    static std::filesystem::path path = ".";
    return path;
}
bool StartsWith(const char* s, const char* prefix) { return std::strncmp(s, prefix, std::strlen(prefix)) == 0; }
}  // namespace

void SetBOLTPath(const std::filesystem::path& dataDir) {
    BOLTPath() = dataDir;
    // A packed install (notes/ASSETS.md): its logical files replace the disc's files below dataDir.
    std::string error;
    if (!fsw::assets::Mount(dataDir, &error) && !error.empty())
        std::fprintf(stderr, "fsw: cannot read the asset packages in %s: %s\n", dataDir.string().c_str(), error.c_str());
}
const std::filesystem::path& GetBOLTPath() { return BOLTPath(); }

std::filesystem::path MakePlatformFilePath(const char* name) {
    if (!name) name = "";
    for (const char* device : {"host0:", "cdrom0:", "atfile:"}) {
        if (StartsWith(name, device)) {
            name += std::strlen(device);
            break;
        }
    }
    while (*name == '\\' || *name == '/') ++name;
    std::string rel;
    for (const char* p = name; *p; ++p) {
        char c = *p;
        if (c == '\\') c = '/';
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        rel += c;
    }
    if (rel.size() >= 2 && rel.compare(rel.size() - 2, 2, ";1") == 0) rel.resize(rel.size() - 2);
    std::filesystem::path out = BOLTPath();
    size_t start = 0;
    while (start <= rel.size()) {
        const size_t slash = rel.find('/', start);
        const std::string part = rel.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (!part.empty()) out /= part;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------

MMIFILE::MMIFILE(int /*bufferSize*/) { Close(); }

MMIFILE::~MMIFILE() { Close(); }

bool MMIFILE::Open(const char* name, const char* mode) {
    Close();
    if (!name || !mode || mode[0] != 'r') return false;
    return OpenNative(MakePlatformFilePath(name));
}

bool MMIFILE::OpenNative(const std::filesystem::path& path) {
    Close();
    m_file = std::make_unique<fsw::iso::ImageFile>();
    if (!m_file->open(path)) {
        m_file.reset();
        return false;
    }
    if (m_file->size() > uint64_t(INT32_MAX)) {  // the original's sizes and positions are 32-bit ints
        Close();
        return false;
    }
    m_name = path.string();
    m_size = int(m_file->size());
    m_pos = 0;
    m_open = true;
    return true;
}

bool MMIFILE::Open(BOLTLib* lib, uint32_t id, uint8_t* buffer, int bufferSize) {
    Close();
    if (!lib) return false;
    FreeBOLTMember(lib, id);
    if (GetBOLTMember(lib, id) != kBOLTStreamMember) return false;
    const BOLTMember* m = SetupMemberInfo(lib, id);
    if (!m || m->entry.size > uint32_t(INT32_MAX)) return false;
    if (bufferSize == 0) bufferSize = std::min<int>(kStreamBlockSize, int(m->entry.size));
    if (bufferSize <= 0 && m->entry.size > 0) return false;
    if (!buffer) {
        m_ownBuf.reset(new uint8_t[size_t(std::max(bufferSize, 1))]);
        buffer = m_ownBuf.get();
    }
    m_buf = buffer;
    m_bufSize = bufferSize;
    m_lib = lib;
    m_id = id;
    m_memberFlags = m->entry.flags;
    m_memberOffset = m->entry.offset;
    m_size = int(m->entry.size);
    m_stream.SetFile(&lib->file);
    if (!m_stream.FirstBlock(m_memberOffset)) {
        Close();
        return false;
    }
    char name[32];
    std::snprintf(name, sizeof name, "0x%04x:", unsigned(id));
    m_name = name + lib->name;
    m_open = true;
    return true;
}

bool MMIFILE::Close() {
    if (m_open && m_lib) FreeBOLTMember(m_lib, m_id);
    m_file.reset();
    m_name.clear();
    m_open = false;
    m_failed = false;
    m_size = -1;
    m_pos = 0;
    m_lib = nullptr;
    m_id = 0xffffffffu;
    m_memberFlags = 0;
    m_memberOffset = 0;
    m_stream.SetFile(nullptr);
    m_buf = nullptr;
    m_bufSize = 0;
    m_ownBuf.reset();
    m_bufPos = nullptr;
    m_bufLeft = 0;
    m_lastChunk = false;
    return true;
}

int MMIFILE::Read(void* dst, int size) {
    if (!m_open || size <= 0) return 0;
    uint8_t* out = static_cast<uint8_t*>(dst);
    int left = size;
    if (!m_lib) {  // plain file
        const int n = std::min(left, m_size - m_pos);
        if (n <= 0) return 0;
        if (out) {
            if (!m_file->read(uint64_t(m_pos), out, size_t(n))) {
                m_failed = true;
                return 0;
            }
        }
        m_pos += n;
        return n;
    }
    while (left > 0) {
        if (m_bufLeft == 0) {
            if (m_lastChunk) break;
            // Refill: the next chunk of min(buffer, rest) bytes, decompressed on its own (MMI::Decompress).
            const int chunk = std::min(m_bufSize, m_size - m_pos);
            m_bufLeft = chunk;
            if (chunk > 0 && !m_stream.Decompress(m_buf, size_t(chunk), m_memberFlags)) {
                m_bufLeft = 0;
                m_lastChunk = true;
                m_failed = true;
                break;
            }
            if (m_pos + chunk >= m_size) m_lastChunk = true;
            m_bufPos = m_buf;
        } else {
            const int n = std::min(left, m_bufLeft);
            if (out) {
                std::memcpy(out, m_bufPos, size_t(n));
                out += n;
            }
            left -= n;
            m_bufPos += n;
            m_pos += n;
            m_bufLeft -= n;
        }
    }
    return size - left;
}

bool MMIFILE::RestartMember() {
    // The original frees and reloads the member (MMI::GetBOLTMember seeks the stream back to its start).
    FreeBOLTMember(m_lib, m_id);
    if (GetBOLTMember(m_lib, m_id) != kBOLTStreamMember || !m_stream.FirstBlock(m_memberOffset)) {
        m_failed = true;
        return false;
    }
    m_bufLeft = 0;
    m_bufPos = m_buf;
    m_pos = 0;
    m_lastChunk = false;
    return true;
}

int MMIFILE::Seek(int offset, int whence) {
    if (!m_open) return -1;
    int target;
    if (whence == 1)
        target = m_pos + offset;
    else if (whence == 0)
        target = offset;
    else if (whence == 2) {
        if (m_size == -1) return -1;
        target = m_size + offset;
    } else
        return -1;
    if (m_size != -1 && m_size <= target) target = m_size - 1;
    if (target < 0) target = 0;
    if (target != m_pos) {
        if (!m_lib) {
            m_pos = target;
        } else {
            m_lastChunk = false;
            if (target < m_pos && !RestartMember()) return m_pos;
            if (target != 0) Read(nullptr, target - m_pos);
        }
    }
    return m_pos;
}

}  // namespace MMI
