#pragma once
// "Campaigns/<name>.cam" (CamData::Load 0x6a84f0): a campaign's chapters and levels, their texts and briefings.
//
//   CamCampaign (its own CRC is taken with crcHeader 0), then `size` bytes: CamChapter[], CamLevel[], CamParam[],
//   CamFaction[], CamSlot[] (crcData), UI keys {CRC, 0}, voice keys {CRC, lip data offset, 0}, lip data (crcKeys)
//   at `language`: per language {CRC of its name, offset, size, CRC}; a language's texts: the UI keys', then the voices'
//   at `firstImages`: one DXT1 picture of imageWidth x imageHeight per level (the campaign menu); on PS2 its
//   256 colours and a byte per pixel as the GS takes them
//   per level at CamLevel::offset: its other imageCount - 1 pictures, the briefing's wave bank and sound bank
// The chapters before chapterCount - mpchapters are the single player's.
// "campaigns.ini": the .cam files the disc has, one name per line.
#include <string>
#include <string_view>
#include <vector>

#include "import/records.h"
#include "import/text.h"

namespace fswth::import {
struct CampaignFile {
    struct Language { uint32_t name; Bytes text; };  // name: CRC of "English", ...
    struct Briefing {
        std::vector<Bytes> images;  // the level's picture first
        Bytes waveBank, soundBank;  // empty: none
    };
    CamCampaign header{};
    std::vector<CamChapter> chapters;
    std::vector<CamLevel> levels;
    std::vector<CamParam> params;
    std::vector<CamFaction> factions;
    std::vector<CamSlot> slots;
    std::vector<uint32_t> uiKeys;
    struct VoiceKey { uint32_t key; Bytes lip; };
    std::vector<VoiceKey> voiceKeys;
    std::vector<Language> languages;
    std::vector<Briefing> briefings;  // per level
    size_t imageBytes = 0;  // of a picture

    // Checks every CRC. `file` must outlive the object.
    bool read(Bytes file, std::string* error = nullptr);
    // The same without the pictures and briefings (imageBytes and briefings stay empty): `front` is the file's first part.
    bool readFront(Bytes front, std::string* error = nullptr);
    // How long that part is; more than `front` has if there is too little of it to tell
    static uint64_t frontBytes(Bytes front);
    // A picture of this campaign: DXT1, or on PS2 256 colours and a byte per pixel. Which of them it is, only the pictures' CRC tells.
    static size_t pictureBytes(int width, int height, bool palette);
    // The texts in one language (English when the file lacks it): UI lines by key, voice lines in voiceKeys' order.
    bool texts(std::string_view language, UIText& ui, VOText& voice, std::string* error = nullptr) const;
    bool image(Bytes data, fsw::render::TextureImage& out) const;
};
// A char[N] of a record.
template <size_t N> std::string_view FixedString(const char (&s)[N]) {
    size_t n = 0;
    while (n < N && s[n]) ++n;
    return {s, n};
}
// A PS2 campaign's picture: `out` gets 0xAARRGGBB texels, row after row. False when `data` is no such picture.
bool PaletteImage(Bytes data, int width, int height, std::vector<uint32_t>& out);
std::vector<std::string> ReadCampaignList(Bytes file);
}  // namespace fswth::import
