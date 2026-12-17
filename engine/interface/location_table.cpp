// CLocationHash / CLocationStringTable. See location_table.h.
#include "interface/location_table.h"

#include <cstring>
#include "assets/trace.h"

static uint32_t Rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

bool CLocationHash::SetupWithData(const uint8_t* entries, uint32_t count, uint32_t searchCount) {
    if (m_entries == nullptr && entries != nullptr && count != 0) {
        m_searchCount = searchCount;
        m_entries = entries;
        m_count = count;
        return true;
    }
    return false;
}

CLocationHash::Entry CLocationHash::EntryAt(uint32_t i) const {
    return {Rd32(m_entries + i * 8), Rd32(m_entries + i * 8 + 4)};
}

uint32_t CLocationHash::Find(uint32_t key) const {
    if (!m_entries) return 0;
    // bsearch over searchCount entries of 8 bytes, CompareCB: unsigned key order
    uint32_t lo = 0, hi = m_searchCount;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        const uint32_t k = Rd32(m_entries + mid * 8);
        if (k == key) return Rd32(m_entries + mid * 8 + 4);
        if (key < k) hi = mid;
        else lo = mid + 1;
    }
    return 0;
}

void CLocationHash::Clear() {
    m_searchCount = 0;
    m_entries = nullptr;
    m_count = 0;
}

bool CLocationStringTable::SetupWithData(const uint8_t* data, uint32_t size) {
    if (m_data != nullptr) return false;
    if (data != nullptr && size >= 12) {
        m_data = data;
        const uint32_t count = Rd32(data);
        const uint64_t need = uint64_t(count) * 8 + Rd32(data + 8) + 12;
        if (need <= size && Rd32(data + 4) <= count) {
            if (CLocationHash::SetupWithData(data + 12, count, Rd32(data + 4))) {
                m_strings = data + 12 + size_t(count) * 8;
                m_stringsEnd = m_strings + Rd32(data + 8);
                m_end = m_strings + size;
                return true;
            }
        }
    }
    Clear();
    return false;
}

void CLocationStringTable::Clear() {
    m_end = nullptr;
    m_data = nullptr;
    m_strings = nullptr;
    m_stringsEnd = nullptr;
    CLocationHash::Clear();
}

const char16_t* CLocationStringTable::StringAt(uint32_t offset) const {
    const uint8_t* p = m_strings + offset;
    if (p >= m_stringsEnd) return u"";
    if ((reinterpret_cast<uintptr_t>(p) & 1) == 0) return reinterpret_cast<const char16_t*>(p);
    m_scratch.clear();
    for (; p + 1 < m_stringsEnd; p += 2) {
        const char16_t c = char16_t(p[0] | p[1] << 8);
        if (c == 0) break;
        m_scratch.push_back(c);
    }
    return m_scratch.c_str();
}

const char16_t* CLocationStringTable::Find(uint32_t key, bool* found) const {
    if (found) *found = false;
    if (m_data == nullptr) return u"#UNINITIALIZED";
    const uint32_t off = CLocationHash::Find(key);
    FSW_ASSET_TRACE("text", key, off != 0);
    if (off == 0) return u"";
    if (found) *found = true;
    return StringAt(off);
}

std::u16string LocationFromUtf8(std::string_view s) {
    std::u16string o;
    for (size_t i = 0; i < s.size();) {
        const auto b = uint8_t(s[i]);
        const int extra = b < 0x80 ? 0 : (b & 0xe0) == 0xc0 ? 1 : (b & 0xf0) == 0xe0 ? 2 : (b & 0xf8) == 0xf0 ? 3 : -1;
        uint32_t c = extra == 0 ? b : extra == 1 ? b & 0x1fu : extra == 2 ? b & 0x0fu : b & 0x07u;
        bool ok = extra >= 0 && i + size_t(extra) < s.size() + (extra == 0);
        for (int k = 1; ok && k <= extra; ++k) {
            const auto n = uint8_t(s[i + size_t(k)]);
            if ((n & 0xc0) != 0x80) ok = false;
            else c = c << 6 | (n & 0x3fu);
        }
        if (!ok) {
            o.push_back(u'\uFFFD');
            ++i;
            continue;
        }
        o.push_back(c > 0xffff ? u'\uFFFD' : char16_t(c));
        i += size_t(extra) + 1;
    }
    return o;
}

std::string LocationToUtf8(const char16_t* s) {
    std::string o;
    for (; s && *s; ++s) {
        const uint32_t c = *s;
        if (c < 0x80) {
            o.push_back(char(c));
        } else if (c < 0x800) {
            o.push_back(char(0xc0 | c >> 6));
            o.push_back(char(0x80 | (c & 0x3f)));
        } else {
            o.push_back(char(0xe0 | c >> 12));
            o.push_back(char(0x80 | (c >> 6 & 0x3f)));
            o.push_back(char(0x80 | (c & 0x3f)));
        }
    }
    return o;
}
