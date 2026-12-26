#include "fswth/sound/speech_lengths.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <vector>

#include "engine/platform/fatal.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/xact.h"
#include "fswth/sound/CSoundBankXACT.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth::speech_lengths {

namespace {
struct Line {
    uint32_t cue;
    uint32_t ms;
};
std::vector<Line> s_Lines;  // by cue
enum { OWN, SESSION, KEPT } s_Whose = OWN;
bool s_bSome = false;
constexpr uint32_t SOME = 0;  // (no cue has this name) the host lacks ways to say something
// In place of a length, only in a replay: there is no such cue; there is, but its length is not known
constexpr uint32_t NONE = 0xffffffff, UNKNOWN = 0xfffffffe;
std::map<uint32_t, uint32_t> s_Asked;

void Put(std::string &out, uint32_t value) {
    for (int i = 0; i < 4; i++)
        out += static_cast<char>(value >> 8 * i);
}

uint32_t Word(const std::string &in, size_t at) {
    uint32_t value = 0;
    for (size_t i = 0; i < 4; i++)
        value |= static_cast<uint32_t>(static_cast<uint8_t>(in[at + i])) << 8 * i;
    return value;
}

const Line *Find(CRC cue) {
    const auto it = std::lower_bound(s_Lines.begin(), s_Lines.end(), static_cast<uint32_t>(cue.crc), [](const Line &line, uint32_t crc) { return line.cue < crc; });
    return it != s_Lines.end() && it->cue == static_cast<uint32_t>(cue.crc) ? &*it : nullptr;
}

uint32_t MouthOf(CRC line) {
    line.Append(".mouth");
    return static_cast<uint32_t>(line.crc);
}

bool Lacks() {
    return s_Whose == OWN ? LacksWordings() : s_bSome;
}

std::string Table(const std::map<uint32_t, uint32_t> &lines) {
    std::string table;
    for (const auto &[cue, ms] : lines) {
        Put(table, cue);
        Put(table, ms);
    }
    return table;
}

bool Read(const std::string &table) {
    std::vector<Line> lines;
    for (size_t at = 0; at + 8 <= table.size(); at += 8) {
        lines.push_back({Word(table, at), Word(table, at + 4)});
        if (lines.size() > 1 && lines[lines.size() - 2].cue >= lines.back().cue)
            return false;
    }
    if (table.size() % 8 != 0)
        return false;
    s_Lines = std::move(lines);
    return true;
}
}  // namespace

std::string Own() {
    std::map<uint32_t, uint32_t> lines;
    for (auto *pNode = CSoundEngine::Get()._kSoundBanks.first; pNode; pNode = pNode->next) {
        CSoundBank *const pBank = pNode->info;
        // CAIOrator and CCinemaPlayElement take their lines from these three.
        if (pBank->_crcName != CRC("speech") && pBank->_crcName != CRC("cinematic") && pBank->_crcName != CRC("common"))
            continue;
        IXACTSoundBank *const pXACT = static_cast<CSoundBankXACT *>(pBank)->_pXACTSoundBank;
        const auto lock = pXACT->pEngine->Lock();
        for (int i = 0; i < pBank->_nCues; i++) {
            const CSoundBank::CCueCRC &cue = pBank->_pCues[i];
            // As CSoundCueXACT::Prepare: one that picks its sound while it plays has no length.
            const CXACTSoundbankCue *const pCue = pBank->GetXACTCue(cue._lIndex);
            IXACTSoundBank::CueProperties properties;
            if (pCue && pCue->_lSoundIndex != 0xffff)
                pXACT->GetSoundCueProperties(cue._lIndex, properties);
            lines.try_emplace(static_cast<uint32_t>(cue._crcCue.crc), static_cast<uint32_t>(properties.dwLength));
        }
    }
    for (auto *pNode = GetVOTables().first; pNode; pNode = pNode->next)
        for (const VOLine &line : pNode->info->_Lines)
            if (const int frames = CountLipFrames(line.key); frames >= 0)
                lines.try_emplace(MouthOf(line.key), static_cast<uint32_t>(frames));
    // A scene's lines are loaded when it begins
    for (const auto &[line, frames] : CCinematicManager::Get().GetMouths())
        lines.try_emplace(MouthOf(line), static_cast<uint32_t>(frames));
    if (LacksWordings())
        lines[SOME] = 1;
    return Table(lines);
}

bool Use(const std::string &table) {
    if (!Read(table))
        return false;
    s_Whose = SESSION;
    s_bSome = Find(CRC(static_cast<int>(SOME))) != nullptr;
    return true;
}

void Forget() {
    s_Lines.clear();
    s_Asked.clear();
    s_Whose = OWN;
}

std::string Asked() {
    std::map<uint32_t, uint32_t> lines = s_Asked;
    if (Lacks())
        lines[SOME] = 1;
    return Table(lines);
}

void UseKept(const std::string &table) {
    if (!Read(table))
        return;
    s_Whose = KEPT;
    s_bSome = Find(CRC(static_cast<int>(SOME))) != nullptr;
}

void (*g_AfterLoading)() = nullptr;

CRC GetCue(const char *pszLine, VO_TABLE table) {
    return CRC(static_cast<int>(CalcLowerCRC(pszLine,
            CalcLowerCRC(table == VO_TABLE_MAIN ? "Speech::" : table == VO_TABLE_LEVEL ? "Cinematic::" : "Common::"))));
}

bool Exists(CRC cue) {
    const Line *const pLine = Find(cue);
    const bool bExists = pLine ? pLine->ms != NONE : s_Whose != SESSION && CSoundEngine::Get().CheckCueExistance(cue);
    s_Asked.try_emplace(static_cast<uint32_t>(cue.crc), bExists ? UNKNOWN : NONE);
    return bExists;
}

int Wording(CRC cue, CRC line, int variation) {
    if (variation < 1 || !Lacks())
        return variation;
    const int count = CountWordings(line);
    for (int i = 0; i < count; i++) {
        const int way = (variation - 1 + i) % count + 1;
        char number[16];
        std::snprintf(number, sizeof number, ".%d", way);
        if (Exists(CRC(static_cast<int>(CalcLowerCRC(number, cue.crc)))))
            return way;
    }
    return variation;
}

bool IsLacking(CRC cue, CRC line, int variation) {
    if (!Lacks())
        return false;
    if (variation > 0) {
        char number[16];
        std::snprintf(number, sizeof number, ".%d", Wording(cue, line, variation));
        cue.Append(number);
    }
    return !Exists(cue);
}

float Of(CRC cue, const CSoundController *pController) {
    // A cue's own length is whole milliseconds too (CSoundCueXACT::Prepare)
    const Line *const pLine = Find(cue);
    const uint32_t ms = pLine ? pLine->ms : s_Whose != SESSION && pController && pController->_fSoundLength >= 0.0f ?
            static_cast<uint32_t>(std::lround(pController->_fSoundLength * 1000.0f)) : UNKNOWN;
    if (ms >= UNKNOWN) {
        s_Asked.try_emplace(static_cast<uint32_t>(cue.crc), UNKNOWN);
        return -1.0f;
    }
    s_Asked[static_cast<uint32_t>(cue.crc)] = ms;
    return static_cast<float>(ms) * 0.001f;
}

int Mouth(CRC line) {
    const uint32_t name = MouthOf(line);
    const Line *const pLine = Find(CRC(static_cast<int>(name)));
    const int frames = pLine ? static_cast<int>(pLine->ms) : s_Whose != SESSION ? CountLipFrames(line) : -1;
    s_Asked.try_emplace(name, static_cast<uint32_t>(frames));  // -1 is NONE
    return frames;
}

static std::filesystem::path g_Shared;

static void TakeShared() {
    if (!std::filesystem::exists(g_Shared)) {  // whole or not at all: another program may wait for it
        std::filesystem::path part = g_Shared;
        part += ".part" + std::to_string(std::random_device()());
        std::ofstream(part, std::ios::binary) << Own();
        std::error_code error;
        std::filesystem::create_hard_link(part, g_Shared, error);  // of two that write at once the first one's stays
        if (error && !std::filesystem::exists(g_Shared)) std::filesystem::rename(part, g_Shared, error);
        else std::filesystem::remove(part, error);
    }
    std::stringstream table;
    table << std::ifstream(g_Shared, std::ios::binary).rdbuf();
    if (!Use(table.str()))
        fsw::fatal::quit((g_Shared.string() + " has no lengths of lines").c_str());
}

void Share(const std::filesystem::path &file) {
    g_Shared = file;
    g_AfterLoading = TakeShared;
}

}  // namespace fswth::speech_lengths
