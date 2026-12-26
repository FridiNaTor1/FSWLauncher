#include "main/settings.h"

#include <cstdlib>
#include <cstring>
#include <cctype>

#include "interface/crc.h"
#include "import/pc/files.h"
#include "main/fswfile.h"
#include "ui/profile.h"

uint32_t CSettings::s_TrainingCRC = 0;
namespace {
CSettings* sSettings = nullptr;  // 0x710528

// _splitpath's file name and extension (after the last '/', '\' or ':'; the extension from the last '.').
void SplitName(const char* path, std::string* name, std::string* ext) {
    const char* base = path;
    for (const char* p = path; *p; ++p)
        if (*p == '/' || *p == '\\' || *p == ':') base = p + 1;
    const char* dot = std::strrchr(base, '.');
    *name = dot ? std::string(base, dot) : std::string(base);
    *ext = dot ? std::string(dot) : std::string();
}
bool EqualNoCase(const std::string& a, const char* b) {
    size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return i == a.size() && !b[i];
}
}  // namespace

namespace {
int gDefaultSubtitles = 0;
}  // namespace

int DefaultSubtitles() { return gDefaultSubtitles; }

bool ApplyProgramDefaults() {
    const MMI::BOLTHeader* h = fsw::pc::installed() ? nullptr : FSWBLTHeader();
    const int date = h ? h->year * 10000 + h->month * 100 + h->day : 0;
    const bool retail = date >= 50421;
    gDefaultSubtitles = retail ? 1 : 0;
    // (objects made before: the settings singleton and the profile slots not holding a profile)
    CSettings::Get()->subtitles = gDefaultSubtitles;
    CProfileManager* profiles = CProfileManager::Get();
    for (int i = profiles->GetProfileCount(); i < CProfileManager::kMax; ++i) profiles->Profile(i).options.subtitles = gDefaultSubtitles;
    return retail;
}

CSettings* CSettings::Get() {
    if (!sSettings) sSettings = new CSettings();
    return sSettings;
}

void CSettings::Destroy() {
    delete sSettings;
    sSettings = nullptr;
}

CSettings::CSettings() {
    s_TrainingCRC = CalcStrCRC("training1");
    // (+0x1018 = +0x101b = 1, the game options defaults, and CRCs of the level names computed for the debug name
    // database: not needed by the ported code yet)
    missionIndex = -1;
}

void CSettings::RestoreLevel(const char* path, int rebootReason) {
    std::strncpy(pakPath, path, sizeof pakPath - 1);
    std::string name, ext;
    SplitName(path, &name, &ext);
    saveType = ext == ".training" ? 3 : ext == ".save" ? 1 : ext == ".replay" ? 2 : 0;  // STR01772..STR01774
    missionIndex = -1;
    if (rebootReason == 0 && !EqualNoCase(name, "shell")) {
        name = "shell";
        saveType = 0;
    }
    if (saveType == 3) {
        // a training restart / the training menu's lesson: "<level>_<lesson>" (strtok on "_")
        const size_t us = name.find('_');
        if (us != std::string::npos) {
            missionIndex = std::atoi(name.c_str() + us + 1);
            name.resize(us);
        }
    }
    levelCRC = CalcStrCRC(name.c_str());
    inShell = CalcStrCRC("shell") == levelCRC;
}

GameState::GameState() {
    std::strcpy(profile, "default");
    std::strcpy(pakPath, "shell.pak");  // STR01320
}

bool GameState::RestoreReboot(const char* path, int rebootReason) {
    std::strncpy(pakPath, path, sizeof pakPath - 1);
    CSettings::Get()->RestoreLevel(pakPath, rebootReason);
    // GameState::Restore 0x168ed4. The deployment fade changes the mixer,
    // while the selected levels survive the reboot in CSettings.
    SetGameOptions(SettingsGameOptions());
    return true;
}

bool GameState::Restore(const char* data) {
    if (data) return false;  // a reboot's saved state (GAME_STATE_START_TOKEN + the 0xda8-byte block): not ported yet
    CSettings::Get()->RestoreLevel(pakPath, 0);
    return true;
}
