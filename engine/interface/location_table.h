#pragma once
// Localised string tables (C:/FSW/LIBRARIES/SOURCE/INTERFACE, SLES_531.14 0x415900-0x415b24):
//   CLocationHash::SetupWithData 0x415900, Find 0x415940, CompareCB 0x415988, Clear 0x4159b0,
//   CLocationStringTable::SetupWithData 0x4159c8, Find 0x415a90, Clear 0x415b10.
// The table is the whole file (LANGUAGE/TEXT_*.LNG, or a level's override `<Language>.lng`), used in place:
//   u32 count, u32 searchCount, u32 stringBytes,
//   count x {u32 key, u32 offset}   key = CalcStrCRC of the string's name ("menu.Shell.Profile.SaveProfile"),
//                                    sorted ascending (bsearch over the first searchCount entries, unsigned compare),
//                                    offset = bytes from the start of the strings,
//   stringBytes of NUL-terminated 16-bit little-endian strings (UCS-2; offset 0 holds an empty string).
// SetupWithData requires count * 8 + stringBytes + 12 <= size and searchCount <= count. Find returns the string, an
// empty string for an unknown key, or "#UNINITIALIZED" when no table is set up. An entry whose offset is 0 counts as
// missing (Find tests the offset, as the original).
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

class CLocationHash {
public:
    struct Entry {
        uint32_t key;
        uint32_t offset;
    };
    bool SetupWithData(const uint8_t* entries, uint32_t count, uint32_t searchCount);
    // The entry's string offset, 0 when the key is not there.
    uint32_t Find(uint32_t key) const;
    void Clear();
    uint32_t Count() const { return m_count; }
    uint32_t SearchCount() const { return m_searchCount; }
    Entry EntryAt(uint32_t i) const;

protected:
    const uint8_t* m_entries = nullptr;  // +0
    uint32_t m_count = 0;                // +4
    uint32_t m_searchCount = 0;          // +8
};

class CLocationStringTable : public CLocationHash {
public:
    // `data` must stay valid while the table is set up (the original keeps the file's buffer).
    bool SetupWithData(const uint8_t* data, uint32_t size);
    // The string for `key`; `found` (optional) tells whether the key is there.
    const char16_t* Find(uint32_t key, bool* found = nullptr) const;
    void Clear();
    bool IsSetUp() const { return m_data != nullptr; }
    // The string at a string-area offset (tools).
    const char16_t* StringAt(uint32_t offset) const;
    // Bounds for readers that walk every entry, including unused strings.
    uint32_t StringAreaSize() const { return m_strings ? uint32_t(m_stringsEnd - m_strings) : 0; }
    uint32_t StringBytes() const { return uint32_t(m_end - m_strings); }

private:
    const uint8_t* m_data = nullptr;     // +0xc
    const uint8_t* m_strings = nullptr;  // +0x10
    const uint8_t* m_stringsEnd = nullptr;  // +0x14: strings + stringBytes
    const uint8_t* m_end = nullptr;      // +0x18: strings + size (the original's bound, not used by Find)
    // The strings are 16-bit aligned in the file but not necessarily in memory; Find copies when needed.
    mutable std::u16string m_scratch;
};

// UCS-2 -> UTF-8 (tools, logs).
std::string LocationToUtf8(const char16_t* s);
// UTF-8 -> UCS-2 (the port's own text tables); characters beyond U+FFFF and broken sequences become U+FFFD.
std::u16string LocationFromUtf8(std::string_view s);
