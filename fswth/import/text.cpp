#include "import/text.h"

#include <algorithm>
#include <cstring>

#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
// The language's file, else the English one.
const WldPak::File* LanguageFile(const WldPak& pak, std::string_view language, const char* extension) {
    if (const auto* f = pak.findFile(std::string(language) + extension)) return f;
    return pak.findFile(std::string("English") + extension);
}
bool Split(const WldPak::File* file, size_t count, std::vector<std::u16string>& out, std::string* error) {
    out.clear();
    if (!count) return true;
    if (!file) return Fail(error, "the pak has no text file for its text table");
    return SplitTexts(file->data, count, out, error);
}
}  // namespace

bool SplitTexts(Bytes file, size_t count, std::vector<std::u16string>& out, std::string* error, size_t* used) {
    out.clear();
    size_t at = 0;
    while (out.size() < count) {
        std::u16string s;
        for (;; at += 2) {
            if (!Fits(file, at, 2)) return Fail(error, "the text file ends after " + std::to_string(out.size()) + " texts");
            const uint16_t c = U16(file, at);
            if (!c) break;
            s.push_back(char16_t(c));
        }
        at += 2;
        out.push_back(std::move(s));
    }
    if (used) *used = at;
    return true;
}

const std::u16string* UIText::find(uint32_t key) const {
    const auto it = lines.find(key);
    return it == lines.end() ? nullptr : &it->second;
}
const std::u16string* UIText::find(std::string_view key) const { return find(CalcLowerCRC(static_cast<const void*>(key.data()), key.size())); }

const VOText::Line* VOText::find(uint32_t key) const {
    const auto it = std::lower_bound(lines.begin(), lines.end(), key, [](const Line& l, uint32_t k) { return l.key < k; });
    return it != lines.end() && it->key == key ? &*it : nullptr;
}
const MovieText::Set* MovieText::find(uint32_t movie) const {
    for (const auto& s : sets)
        if (s.movie == movie) return &s;
    return nullptr;
}

bool ReadUIText(const WldPak& pak, std::string_view language, UIText& out, std::string* error) {
    out = {};
    const uint32_t at = pak.uiTable();
    if (!at) return true;
    const uint32_t count = U32(pak.sys(), at);
    const Bytes table = pak.at(at + 8, size_t(count) * 8);
    if (table.size() != size_t(count) * 8) return Fail(error, "the UI text table is damaged");
    std::vector<std::u16string> texts;
    if (!Split(LanguageFile(pak, language, ".ui"), count, texts, error)) return false;
    out.lines.reserve(count);
    for (uint32_t i = 0; i < count; ++i) out.lines.emplace(U32(table, size_t(i) * 8), std::move(texts[i]));
    return true;
}

namespace {
template <class F> void Variations(std::span<uint8_t> table, F stored) {
    const uint32_t lines = U32(table, 4), variations = U32(table, 8);
    if (!Fits(table, 16, uint64_t(lines) * 12 + uint64_t(variations) * 8)) return;
    for (uint32_t i = 0; i < variations; ++i) {
        uint8_t* at = &table[16 + size_t(lines) * 12 + size_t(i) * 8 + 4];
        const uint32_t v = stored(U32({at, 4}, 0) & 0xffff);
        std::memcpy(at, &v, 4);
    }
}
}  // namespace
void MarkVariations(std::span<uint8_t> table) {
    Variations(table, [](uint32_t have) { return 1u << 31 | uint32_t(std::bit_width(have)) << 16 | have; });
}
void CountVariations(std::span<uint8_t> table) {
    Variations(table, [](uint32_t have) { return uint32_t(std::countr_one(have)); });
}

bool ReadVOTable(Bytes block, Bytes text, VOText& out, std::string* error) {
    out = {};
    const uint32_t count = U32(block, 4), variations = U32(block, 8);
    const uint64_t size = uint64_t(count) * 12 + uint64_t(variations) * 8;
    if (!Fits(block, 0, 16 + size)) return Fail(error, "the voice line table is damaged");
    out.type = I32(block, 0);
    const Bytes table = block.subspan(16, size_t(size)), lip = block.subspan(16 + size_t(size));
    std::vector<std::u16string> texts(text.empty() ? count : 0);
    if (!text.empty() && !SplitTexts(text, count, texts, error)) return false;
    // The lip data has no end of its own: a line's runs to the next line's in offset order.
    std::vector<uint32_t> starts;
    starts.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t start = U32(table, size_t(i) * 12 + 4);
        starts.push_back(start == ~0u ? uint32_t(lip.size()) : start);  // ~0: a line of the PS2's without any
    }
    std::vector<uint32_t> sorted = starts;
    std::sort(sorted.begin(), sorted.end());
    out.lines.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto next = std::upper_bound(sorted.begin(), sorted.end(), starts[i]);
        const uint64_t end = next == sorted.end() ? lip.size() : *next;
        if (starts[i] > lip.size() || end > lip.size()) return Fail(error, "a voice line's lip data lies outside its block");
        out.lines.push_back({U32(table, size_t(i) * 12), lip.subspan(starts[i], size_t(end - starts[i])), std::move(texts[i])});
        if (i && out.lines[i - 1].key >= out.lines[i].key) return Fail(error, "the voice line table is not sorted");
    }
    for (uint32_t i = 0; i < variations; ++i) {
        const size_t e = size_t(count) * 12 + size_t(i) * 8;
        out.variations.emplace(U32(table, e), VOVariations(U32(table, e + 4)).count);
    }
    return true;
}

bool ReadVOText(const WldPak& pak, std::string_view language, VOText& out, std::string* error) {
    out = {};
    const uint32_t at = pak.voTable();
    if (!at) return true;
    const Bytes head = pak.at(at, 16);
    if (head.empty()) return Fail(error, "the voice line table is damaged");
    const auto* file = LanguageFile(pak, language, ".vo");
    if (U32(head, 4) && !file) return Fail(error, "the pak has no text file for its text table");
    // The UI table, which the exporter writes after the lip data, ends the block.
    const uint64_t size = 16 + uint64_t(U32(head, 4)) * 12 + uint64_t(U32(head, 8)) * 8;
    const uint64_t end = pak.uiTable() > at + size ? pak.uiTable() : at + size;
    const Bytes block = pak.at(at, end - at);
    if (block.empty()) return Fail(error, "the voice line table is damaged");
    return ReadVOTable(block, file ? file->data : Bytes{}, out, error);
}

bool ReadMovieText(const WldPak& pak, std::string_view language, MovieText& out, std::string* error) {
    out = {};
    const uint32_t at = pak.movieTable();
    if (!at) return true;
    const uint32_t count = U32(pak.sys(), at);
    const Bytes sets = pak.at(at + 8, size_t(count) * 12);
    if (sets.size() != size_t(count) * 12) return Fail(error, "the subtitle table is damaged");
    uint64_t total = 0;
    for (uint32_t i = 0; i < count; ++i) total += U32(sets, size_t(i) * 12 + 8);
    const Bytes lines = pak.at(uint32_t(at + 8 + size_t(count) * 12), size_t(total) * 12);
    if (lines.size() != total * 12) return Fail(error, "the subtitle table is damaged");
    std::vector<std::u16string> texts;
    if (!Split(LanguageFile(pak, language, ".mov"), size_t(total), texts, error)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        MovieText::Set set{U32(sets, size_t(i) * 12), {}};
        const uint64_t first = U32(sets, size_t(i) * 12 + 4), n = U32(sets, size_t(i) * 12 + 8);
        if (first + n > total) return Fail(error, "a movie's subtitles lie outside the table");
        for (uint64_t k = first; k < first + n; ++k) {
            const size_t e = size_t(k) * 12;
            set.lines.push_back({I32(lines, e), lines[e + 8] != 0, lines[e + 9] != 0, texts[size_t(k)]});
        }
        out.sets.push_back(std::move(set));
    }
    return true;
}

std::string ToUtf8(const std::u16string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        uint32_t c = text[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < text.size() && text[i + 1] >= 0xdc00 && text[i + 1] < 0xe000)
            c = 0x10000 + ((c - 0xd800) << 10) + (text[++i] - 0xdc00u);
        if (c < 0x80) out += char(c);
        else if (c < 0x800) out += {char(0xc0 | c >> 6), char(0x80 | (c & 63))};
        else if (c < 0x10000) out += {char(0xe0 | c >> 12), char(0x80 | (c >> 6 & 63)), char(0x80 | (c & 63))};
        else out += {char(0xf0 | c >> 18), char(0x80 | (c >> 12 & 63)), char(0x80 | (c >> 6 & 63)), char(0x80 | (c & 63))};
    }
    return out;
}
}  // namespace fswth::import
