#include "utility/zero_file.h"

#include <cctype>
#include <cstring>

#include "interface/crc.h"
#include "assets/trace.h"

namespace {
struct Table {
    std::vector<MemFileEntry> files;
    const void* tag;
};
std::vector<Table> gTables;  // newest last; searched newest first (AddMemFiles links new tables at the head)
}  // namespace

void ZeroFile::AddMemFiles(std::vector<MemFileEntry> table, const void* tag) { gTables.push_back({std::move(table), tag}); }

void ZeroFile::DelMemFiles(const void* tag) {
    for (size_t i = gTables.size(); i-- > 0;)
        if (gTables[i].tag == tag) gTables.erase(gTables.begin() + long(i));
}

void ZeroFile::ResetMemFiles() { gTables.clear(); }

std::vector<MemFileEntry> ZeroFile::MemoryFiles() {
    std::vector<MemFileEntry> entries;
    for (auto i = gTables.rbegin(); i != gTables.rend(); ++i)
        entries.insert(entries.end(), i->files.begin(), i->files.end());
    return entries;
}

const MemFileEntry* ZeroFile::FindMemFile(const char* name) {
    const uint32_t crc = CalcLowerCRC(name);
    for (size_t i = gTables.size(); i-- > 0;)
        for (const MemFileEntry& e : gTables[i].files)
            if (e.crc == crc) {
                FSW_ASSET_TRACE("memfile", crc, 1, name);
                return &e;
            }
    FSW_ASSET_TRACE("memfile", crc, 0, name);
    return nullptr;
}

ZeroFile::ZeroFile(const char* name, const char* /*mode*/) {
    if (!name || std::strpbrk(name, "\\/:")) return;
    if (const MemFileEntry* e = FindMemFile(name)) {
        m_data = e->data;
        m_size = e->size;
    }
}

int ZeroFile::Getc() {
    if (!m_data || m_pos >= m_size) return -1;
    return m_data[m_pos++];
}

char* ZeroFile::Gets(char* dst, int n) {
    int i = 0;
    char* r = dst;
    for (; i < n - 1; ++i) {
        const int c = Getc();
        if (c == -1) {
            r = nullptr;
            break;
        }
        dst[i] = char(c);
        if (c == '\n') break;
    }
    dst[i] = '\0';
    return r;
}

bool ZeroFile::FindToken(const char* token) {
    std::string word;
    auto scanWord = [&] {  // Scanf("%[^\t\r\n= ]"): no characters read -> the buffer keeps its old contents
        std::string w;
        while (m_pos < m_size) {
            const char c = char(m_data[m_pos]);
            if (c == '\t' || c == '\r' || c == '\n' || c == '=' || c == ' ') break;
            w += c;
            ++m_pos;
        }
        if (!w.empty()) word = w;
    };
    auto same = [&] {
        if (word.size() != std::strlen(token)) return false;
        for (size_t i = 0; i < word.size(); ++i)
            if (std::tolower(uint8_t(word[i])) != std::tolower(uint8_t(token[i]))) return false;
        return true;
    };
    if (!m_data) return false;
    scanWord();
    while (!Eof()) {
        if (same()) return true;
        SeekCur(1);
        scanWord();
    }
    return false;
}

void ZeroFile::SeekCur(long delta) {
    const long p = long(m_pos) + delta;
    m_pos = p < 0 ? 0 : size_t(p) > m_size ? m_size : size_t(p);
}
