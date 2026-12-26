#pragma once
// The text of a pak: three key tables in the system block, one set of texts per language in the temp files, joined at
// load time by position (the n-th line of the table gets the n-th zero-terminated UTF-16 string of the file).
//   CUITable     (fsw/utility/locationstrings.h)  {int count, ptr}, {CRC key, ptr}[count]          "<Language>.ui"
//   CVOTable     (fsw/objects/soldiers/chuman.h)  {VO_TABLE type, int count, int variations, ptr},
//                 VOLine {CRC key, lip data offset, ptr}[count], VOVariation {CRC key, int count}[variations],
//                 then the lip data the offsets count from                                          "<Language>.vo"
//   CMovieTable  (fsw/ui/video/videomanager.cpp)  {int sets, ptr}, SubtitleSet {CRC name, first line, count}[sets],
//                 SubtitleLine {int time in ms, ptr, bool top, bool clear}[]                         "<Language>.mov"
#include <bit>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "import/wld.h"

namespace fswth::import {
// The languages this build has files for, in TLanguage order of the ones that exist.
inline constexpr const char* kTextLanguages[] = {"English", "German", "French", "Italian"};

struct UIText {
    std::unordered_map<uint32_t, std::u16string> lines;  // by CalcStrCRC of the key ("ui.shell.options.heading")
    const std::u16string* find(uint32_t key) const;
    const std::u16string* find(std::string_view key) const;
};
// A line said in several ways: "<line>.1" .. "<line>.<count>". The PS2's discs have not all of them; their tables say which
// ones, bit 0 for .1, where the others' have the count. MarkVariations makes both one form, and this reads it.
struct VOVariations {
    int count;
    uint32_t have;  // 0: all
    explicit constexpr VOVariations(uint32_t stored = 0)
        : count(int(stored >> 31 ? stored >> 16 & 0x7fff : stored)), have(stored >> 31 ? stored & 0xffff : 0) {}
    // What this copy says when `n` is said
    constexpr int pick(int n) const {
        if (!have || (n <= 16 && have >> (n - 1) & 1)) return n;
        uint32_t left = have;
        for (int skip = (n - 1) % std::popcount(have); skip; --skip) left &= left - 1;
        return std::countr_zero(left) + 1;
    }
};
void MarkVariations(std::span<uint8_t> table);  // of the PS2: {CVOTable, lines, variations}
// The same for a scene, which has all its lines there, too: the others count from .1 on until one is missing.
void CountVariations(std::span<uint8_t> table);

struct VOText {
    struct Line {
        uint32_t key;
        Bytes lip;  // the line's lip data up to the next line's (views the pak)
        std::u16string text;
    };
    int type = 0;                      // VO_TABLE
    std::vector<Line> lines;           // sorted by key
    std::unordered_map<uint32_t, int> variations;  // event key -> VOVariations::count
    const Line* find(uint32_t key) const;
};
struct MovieText {
    struct Line {
        int time;  // milliseconds from the movie's start
        bool top, clear;
        std::u16string text;
    };
    struct Set { uint32_t movie; std::vector<Line> lines; };
    std::vector<Set> sets;
    const Set* find(uint32_t movie) const;
};
// The voice lines at the start of `table` ({CVOTable, lines, variations, lip data}; a pak's or a cinematic's), with the
// texts from `text`; no text: the lines stay empty, as CVOTable::Init does. The lip data runs to the end of `table`.
bool ReadVOTable(Bytes table, Bytes text, VOText& out, std::string* error = nullptr);
// `language` as in kTextLanguages; a language the pak lacks falls back to English, as LocationSetup 0x581ea0 does.
// False when a table is damaged or the file has fewer texts than the table has lines.
bool ReadUIText(const WldPak& pak, std::string_view language, UIText& out, std::string* error = nullptr);
bool ReadVOText(const WldPak& pak, std::string_view language, VOText& out, std::string* error = nullptr);
bool ReadMovieText(const WldPak& pak, std::string_view language, MovieText& out, std::string* error = nullptr);
// `count` zero-terminated UTF-16 strings; `used`: their length in the file.
bool SplitTexts(Bytes file, size_t count, std::vector<std::u16string>& out, std::string* error = nullptr, size_t* used = nullptr);
std::string ToUtf8(const std::u16string& text);
}  // namespace fswth::import
