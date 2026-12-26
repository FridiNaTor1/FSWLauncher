#include "import/campaign.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include "import/ps2/gs_memory.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
uint32_t Crc(Bytes b) { return CalcCRC(b.data(), b.size()); }
template <class T> bool Take(Bytes data, size_t& at, int32_t count, std::vector<T>& out) {
    if (count < 0 || !Fits(data, at, uint64_t(count) * sizeof(T))) return false;
    out.resize(size_t(count));
    if (count) std::memcpy(out.data(), data.data() + at, size_t(count) * sizeof(T));
    at += size_t(count) * sizeof(T);
    return true;
}
bool Range(int32_t first, int32_t count, size_t size) { return first >= 0 && count >= 0 && int64_t(first) + count <= int64_t(size); }
}  // namespace

uint64_t CampaignFile::frontBytes(Bytes front) {
    CamCampaign h;
    if (!ReadRecord(front, h) || h.size < 0 || h.language < 0 || h.lngCount < 0) return sizeof h;
    const uint64_t toc = uint64_t(h.language), count = uint64_t(h.lngCount);
    uint64_t end = std::max(sizeof h + uint64_t(h.size), toc + count * 16);
    if (end > front.size()) return end;
    for (uint64_t i = 0; i < count; ++i) end = std::max(end, uint64_t(U32(front, size_t(toc + i * 16) + 4)) + U32(front, size_t(toc + i * 16) + 8));
    return end;
}

size_t CampaignFile::pictureBytes(int width, int height, bool palette) {
    const size_t pixels = size_t(width) * size_t(height);
    return palette ? pixels + 1024 : pixels / 2;
}

bool CampaignFile::readFront(Bytes file, std::string* error) {
    *this = {};
    if (!ReadRecord(file, header)) return Fail(error, "too short for a campaign");
    CamCampaign zero = header;
    zero.crcHeader = 0;
    if (header.version != 11) return Fail(error, "campaign version " + std::to_string(header.version));
    if (CalcCRC(&zero, sizeof zero) != uint32_t(header.crcHeader)) return Fail(error, "the header's CRC is wrong");
    const Bytes data = header.size < 0 ? Bytes{} : Sub(file, sizeof header, size_t(header.size));
    size_t at = 0;
    if (!Take(data, at, header.chapterCount, chapters) || !Take(data, at, header.levelCount, levels) || !Take(data, at, header.paramCount, params) ||
        !Take(data, at, header.factionCount, factions) || !Take(data, at, header.slotCount, slots))
        return Fail(error, "the lists do not fit");
    if (Crc(data.first(at)) != uint32_t(header.crcData)) return Fail(error, "the lists' CRC is wrong");
    const Bytes keys = data.subspan(at);
    if (header.uiKeyCount < 0 || header.voKeyCount < 0 || header.voTagSize < 0 ||
        uint64_t(header.uiKeyCount) * 8 + uint64_t(header.voKeyCount) * 12 + uint64_t(header.voTagSize) != keys.size())
        return Fail(error, "the keys do not fit");
    if (Crc(keys) != uint32_t(header.crcKeys)) return Fail(error, "the keys' CRC is wrong");
    for (int i = 0; i < header.uiKeyCount; ++i) uiKeys.push_back(U32(keys, size_t(i) * 8));
    const Bytes voice = keys.subspan(size_t(header.uiKeyCount) * 8), lip = voice.subspan(size_t(header.voKeyCount) * 12);
    std::vector<uint32_t> starts;  // a line's lip data runs to the next line's
    for (int i = 0; i < header.voKeyCount; ++i) starts.push_back(U32(voice, size_t(i) * 12 + 4));
    std::sort(starts.begin(), starts.end());
    for (int i = 0; i < header.voKeyCount; ++i) {
        const uint32_t start = U32(voice, size_t(i) * 12 + 4);
        const auto next = std::upper_bound(starts.begin(), starts.end(), start);
        const size_t end = next == starts.end() ? lip.size() : *next;
        if (start > lip.size() || end > lip.size()) return Fail(error, "a voice line's lip data lies outside the file");
        voiceKeys.push_back({U32(voice, size_t(i) * 12), lip.subspan(start, end - start)});
    }

    if (header.mpchapters < 0 || header.mpchapters > header.chapterCount) return Fail(error, "the chapter count is wrong");
    for (const CamChapter& c : chapters)
        if (!Range(c.levels, c.levelCount, levels.size()) || !Range(c.params, c.paramCount, params.size())) return Fail(error, "a chapter's lists are wrong");
    for (const CamLevel& l : levels)
        if (!Range(l.factions, l.count, factions.size())) return Fail(error, "a level's factions are wrong");
    for (const CamFaction& f : factions)
        if (!Range(f.slots, f.count, slots.size())) return Fail(error, "a faction's slots are wrong");

    if (header.lngCount < 0 || header.language < 0 || !Fits(file, size_t(header.language), uint64_t(header.lngCount) * 16))
        return Fail(error, "the languages do not fit");
    const Bytes toc = file.subspan(size_t(header.language), size_t(header.lngCount) * 16);
    if (Crc(toc) != uint32_t(header.crcLngTOC)) return Fail(error, "the languages' CRC is wrong");
    for (size_t i = 0; i < toc.size(); i += 16) {
        const uint32_t offset = U32(toc, i + 4), size = U32(toc, i + 8);
        if (!Fits(file, offset, size)) return Fail(error, "the texts do not fit");
        languages.push_back({U32(toc, i), file.subspan(offset, size)});
        if (Crc(languages.back().text) != U32(toc, i + 12)) return Fail(error, "the CRC of the texts is wrong");
    }

    if (header.imageWidth < 0 || header.imageWidth > 4096 || header.imageHeight < 0 || header.imageHeight > 4096 || header.firstImages < 0)
        return Fail(error, "the picture size is wrong");
    return true;
}

bool CampaignFile::read(Bytes file, std::string* error) {
    if (!readFront(file, error)) return false;
    size_t image = pictureBytes(header.imageWidth, header.imageHeight, false);
    const auto pictures = [&] { return Sub(file, uint32_t(header.firstImages), image * levels.size()); };
    Bytes first = pictures();
    if (Crc(first) != uint32_t(header.crcImages)) image = pictureBytes(header.imageWidth, header.imageHeight, true), first = pictures();
    if (first.empty() && !levels.empty()) return Fail(error, "the pictures do not fit");
    if (Crc(first) != uint32_t(header.crcImages)) return Fail(error, "the pictures' CRC is wrong");
    imageBytes = image;
    for (size_t i = 0; i < levels.size(); ++i) {
        const CamLevel& l = levels[i];
        Briefing b;
        b.images.push_back(first.subspan(i * image, image));
        if (l.offset < 0 || l.size < 0 || l.imageCount < 1 || l.waveSize < 0 || l.soundSize < 0 || !Fits(file, size_t(l.offset), size_t(l.size)) ||
            uint64_t(l.imageCount - 1) * image + uint64_t(l.waveSize) + uint64_t(l.soundSize) > uint64_t(l.size))
            return Fail(error, "the briefing of level " + std::to_string(i) + " does not fit");
        const Bytes block = file.subspan(size_t(l.offset), size_t(l.size));
        if (Crc(block) != uint32_t(l.crc)) return Fail(error, "the CRC of level " + std::to_string(i) + "'s briefing is wrong");
        size_t p = 0;
        for (int k = 1; k < l.imageCount; ++k, p += image) b.images.push_back(block.subspan(p, image));
        b.waveBank = block.subspan(p, size_t(l.waveSize));
        b.soundBank = block.subspan(p + size_t(l.waveSize), size_t(l.soundSize));
        briefings.push_back(std::move(b));
    }
    return true;
}

bool CampaignFile::texts(std::string_view language, UIText& ui, VOText& voice, std::string* error) const {
    ui = {};
    voice = {};
    const Language* found = nullptr;
    for (const uint32_t name : {CalcLowerCRC(static_cast<const void*>(language.data()), language.size()), CalcLowerCRC("English")})
        for (const Language& l : languages)
            if (!found && l.name == name) found = &l;
    if (!found) return Fail(error, "the campaign has no texts");
    std::vector<std::u16string> lines;
    if (!SplitTexts(found->text, uiKeys.size() + voiceKeys.size(), lines, error)) return false;
    for (size_t i = 0; i < uiKeys.size(); ++i) ui.lines.emplace(uiKeys[i], std::move(lines[i]));
    for (size_t i = 0; i < voiceKeys.size(); ++i) voice.lines.push_back({voiceKeys[i].key, voiceKeys[i].lip, std::move(lines[uiKeys.size() + i])});
    return true;
}

bool CampaignFile::image(Bytes data, fsw::render::TextureImage& out) const {
    if (header.imageWidth < 1 || header.imageHeight < 1) return false;
    const uint32_t w = uint32_t(std::bit_width(uint32_t(header.imageWidth))) - 1, h = uint32_t(std::bit_width(uint32_t(header.imageHeight))) - 1;
    if (1 << w != header.imageWidth || 1 << h != header.imageHeight) return false;
    std::vector<uint32_t> texels;
    if (PaletteImage(data, header.imageWidth, header.imageHeight, texels)) {
        out = {};
        out.width = header.imageWidth, out.height = header.imageHeight;
        for (uint32_t& t : texels) t = 0x80000000u | (t & 0xff00) | (t >> 16 & 255) | (t & 255) << 16;
        out.levels.push_back(std::move(texels));
        return true;
    }
    return DecodeImage(data, 0x29 | kFormatDXT1 << 8 | 1u << 16 | w << 20 | h << 24, out, false);
}

bool PaletteImage(Bytes data, int width, int height, std::vector<uint32_t>& out) {
    if (width < 1 || height < 1 || data.size() != size_t(width) * size_t(height) + 1024) return false;
    const Bytes palette = data.first(1024), pixels = data.subspan(1024);
    const uint32_t w = uint32_t(width), h = uint32_t(height);
    fsw::gs::LocalMemory memory;
    if (w % 128 || h % 2 || !memory.upload(0, w / 128, fsw::gs::PSMCT32, 0, 0, width / 2, height / 2, pixels.data(), pixels.size())) return false;
    out.resize(pixels.size());
    for (uint32_t i = 0; i < out.size(); ++i) {
        // the GS keeps the second and the third eight of every 32 colours the other way round
        size_t n = memory.readPixel(fsw::gs::PSMT8, 0, w / 64, i % w, i / w);
        if ((n & 0x18) == 8 || (n & 0x18) == 0x10) n ^= 0x18;
        const uint32_t c = U32(palette, n * 4);
        out[i] = 0xff000000u | (c & 0xff00) | (c & 255) << 16 | (c >> 16 & 255);
    }
    return true;
}

std::vector<std::string> ReadCampaignList(Bytes file) {
    std::vector<std::string> out;
    std::string line;
    for (size_t i = 0; i <= file.size(); ++i) {
        const char c = i < file.size() ? char(file[i]) : '\n';
        if (c != '\n' && c != '\r') line += c;
        else if (!line.empty()) out.push_back(std::move(line)), line.clear();
    }
    return out;
}
}  // namespace fswth::import
