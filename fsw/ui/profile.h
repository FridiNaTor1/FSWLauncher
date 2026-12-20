#pragma once
// The player profiles and their saves (C:/FSW/FSW/Main/ProfileManager.cpp, LIBRARIES/.../BitStream.cpp; SLES_531.14):
//   CProfile 0x165b50.. (0x50 bytes: name, difficulty, chapters done, options), CProfileManager 0x165d80..0x1680c0
//   (16 profiles, AddProfile 0x166588, DeleteProfile 0x1664a0, ReadProfileInfo 0x167198, WriteProfileInfo 0x167930,
//   Set / GetCurrentGameOptions, FindProfile), CBitStream 0x158948.. (MSB-first bit writer / reader),
//   GameState::SetGameOptions 0x168f68.
// The save folder (owner 2026-12-15: closer to the PC version than to the PS2 memory card, same on every platform;
// notes/SAVES.md): $XDG_DATA_HOME/FSWLauncher/saves (fsw::userDataDir; Vita ux0:data/FSW/saves, Android files/saves)
//   Profiles-Settings                      the profile list (names in order, current, save state, Iron Man unlock)
//   Profiles/<PROFILE>/Profile-Settings    the profile (CProfile: name, difficulty, chapters, bonuses, options)
//   Profiles/<PROFILE>/Solo-Ch<N> Save<k>(<point>)   checkpoints (PC CSettings::GetSaveFileName 0x101c5b10 names)
//   Profiles/<PROFILE>/Training-Lesson<n> Save<k>    training checkpoints (PC 0x101c5d00)
//   Profiles/<PROFILE>/Replay-<name>       named user replays (PC: any number of names, overwrite only the same name)
//   Backup/                                the old PS2-style folders after their conversion, profiles replaced by a
//                                          WarriorSpy download
// Both settings files are versioned little-endian records with a CRC (SaveFile below), byte-identical on every
// platform; checkpoint and replay files keep their own formats (snapshot text, the PAL card envelope).
// The PS2 layout (BESLES-53114/Profiles-Settings + one BESLES-53114XXXXXXXX directory per profile) is converted on
// the first read (MigrateLegacySaves) and still read when such folders are copied in later.
// The PS2 card checks around them (CheckForPS2Memcard, space, format, corrupt icons, the bad-file list) are cut: the
// folder is always there.
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The subtitles setting the program's constructors start with (CSettings, CProfile, GameState, CGameStateInfo,
// gOMSavedOptions*, the option blocks of PerMissionInit / ConfirmedLaunchMainMenu) and DefaultAudioMenu restores:
// 0 in the PAL review build, 1 in the PAL retail build (ApplyProgramDefaults, main/settings.h).
int DefaultSubtitles();

// CGameOptions: CSettings +0x1020..+0x1047 / CProfile +0x1c
struct CGameOptions {
    float sound = 1.0f, music = 1.0f, speech = 1.0f;  // +0x00 / +0x04 / +0x08
    int gamma = 250;       // +0x0c
    int rumble = 1;        // +0x10
    int cameraV = 0;       // +0x14
    int cameraH = 0;       // +0x18
    int subtitles = DefaultSubtitles();  // +0x1c
    int soundType = 1;     // +0x20
    int saveReplays = 0;   // +0x24
};
static_assert(sizeof(CGameOptions) == 0x28);

// CUIOnlineOptionsManager::Initialise 0x1e8958, Update 0x1e8970.
struct COnlineOptions {
    int voiceOverSpeakers = 0;  // +0x44
    int voiceMask = 0;          // +0x48
    int appearOnline = 1;       // +0x4c
};

struct CProfile {
    CProfile() { Init(); }
    void Init();
    char name[0x10] = {};     // +0x00
    int difficulty = 0;       // +0x10 TDifficulty: 0 easy, 1 hard, 2 Iron Man
    uint32_t chaptersDone = 0;  // +0x14 (0x7ff: all 11)
    uint32_t field18 = 0;     // +0x18 bonus mask (CBonusManager::UnlockBonus)
    CGameOptions options;     // +0x1c
    COnlineOptions online;    // +0x44
    // the 0x50 bytes as the PS2 stores them (little endian)
    void ToBytes(uint8_t out[0x50]) const;
    void FromBytes(const uint8_t in[0x50]);
};

class CBitStream {
public:
    explicit CBitStream(size_t bytes) : m_data(bytes, 0) {}
    size_t Position() const { return m_bit; }
    size_t Remaining() const { return m_data.size() * 8 - m_bit; }
    bool SeekBit(size_t bit) {
        if (bit > m_data.size() * 8) return false;
        m_bit = bit;
        return true;
    }
    void WriteBit(bool b);
    void WriteBits(uint32_t v, int bits);
    void WriteString(const char* s);  // 8-bit length + 8-bit characters
    void WriteBuffer(const uint8_t* p, uint32_t n);  // 32-bit length + 8-bit bytes
    bool ReadBit();
    uint32_t ReadBits(int bits);
    uint32_t Read32Bits() { return ReadBits(32); }
    void ReadString(char* out, unsigned max);
    void ReadBuffer(uint8_t* out, uint32_t max);
    std::vector<uint8_t>& Data() { return m_data; }

private:
    std::vector<uint8_t> m_data;
    size_t m_bit = 0;
};

enum class Checkpoint { Kilo, Oscar, Report, Training };

struct DeployPoint {
    std::string label;
    Checkpoint kind;
    unsigned slot;
};

struct CLoadSaveFile;

class CProfileManager {
public:
    static CProfileManager* Get();
    // Limits (owner 2026-12-15: 30 where the PC's is lower; PS2 / PC 16 profiles, CProfileManager 0x166998 /
    // AddProfile 0x10016c8e; notes/SAVES.md)
    static constexpr int kMax = 30;
    void RegisterData();
    int GetProfileCount() const { return m_count; }
    int GetCurrentProfileIdx() const { return m_current; }
    bool SetCurrentProfileIdx(int i);
    CProfile& Profile(int i) { return m_profiles[i]; }
    const char* GetCurrentProfile() const { return m_profiles[m_current].name; }
    int GetCurrentDifficulty() const { return m_profiles[m_current].difficulty; }
    void SetTrainingDone(int value) { m_saveState = value; }  // 0x165e68
    bool IsTrainingDone() const { return true; }  // 0x165e60 returns 1 in this build
    void UnlockEpilogueChapters();
    bool IsIronManUnlocked() const;               // the unlock bit (or cheat 8)
    void InitialiseNewProfile();
    char* NewName() { return m_newName; }
    int& NewDifficulty() { return m_newDifficulty; }
    int FindProfile(const char* name) const;  // -1 if none (strcasecmp)
    int AddProfile(const char* name, int difficulty, int chapter);
    bool DeleteProfile(int i);
    bool DeleteProfileFile();
    bool ReadProfileInfo(bool quiet);
    bool WriteProfileInfo(bool withMessages);
    void SetCurrentGameOptions(const CGameOptions& o);
    void SetCurrentGameOptions(const CGameOptions& o, const COnlineOptions& on);
    void GetCurrentGameOptions(CGameOptions* o, COnlineOptions* on) const;
    void SetDefaultsOnCorruptedProfile();
    static void Reset();  // tests: the state of a fresh boot
    // the save folder (default: fsw::userDataDir("FSWLauncher") / "saves"); tests point it elsewhere
    static void SetSaveRoot(const std::filesystem::path& p);
    static std::filesystem::path SaveRoot();
    // A profile's folder (Profiles/<name>, the name made safe for every file system)
    static std::filesystem::path ProfileDir(const char* name);
    // Convert PS2-layout folders in the save root (kept under Backup/); the number of profiles converted
    static int MigrateLegacySaves();
    // Cross-save (ui/cross_save.h): profile `i` with all its files as one bundle (empty if it has no folder);
    // `newest`: its newest file's time (Unix seconds)
    std::vector<uint8_t> PackProfile(int i, int64_t* newest = nullptr) const;
    // The profile a bundle holds (false: not a valid bundle)
    static bool PeekBundle(const std::vector<uint8_t>& bundle, CProfile* profile, size_t* files = nullptr);
    // Install a bundle: a local profile of the same name moves to Backup/ first; a new one is added (no room: -2).
    // Returns the profile's index, -1 on a bad bundle or a write failure (the local profile is then unchanged).
    int InstallProfile(const std::vector<uint8_t>& bundle);
    // The newest file of profile `name` (Unix seconds, 0 if none)
    static int64_t NewestFile(const char* name);
    std::string ReadCheckpoint(Checkpoint point, unsigned chapter = 1, unsigned slot = 0,
                               CLoadSaveFile* recording = nullptr) const;
    // Checkpoints per chapter (the deploy timeline: Kilo / Oscar and the reports) and training saves per lesson:
    // PS2 / PC clamp the save index to 0..10 (GetSaveFileName 0x176748, PC 0x1000ad35), 11 saves.
    static constexpr unsigned kMaxSaves = 30;
    static constexpr unsigned MaxTrainingSlot = kMaxSaves - 1;
    int LastTrainingSave(unsigned lesson) const;
    void DeleteTrainingSaves(unsigned lesson, int keepThrough = -1) const;
    std::vector<DeployPoint> DeployPoints(unsigned chapter) const;
    std::vector<std::string> ReportLabels(unsigned chapter) const;
    bool WriteReport(unsigned chapter, const std::string& label, const std::string& snapshot,
                     CLoadSaveFile* recording = nullptr) const;
    bool SaveFailedReplay(unsigned chapter, CLoadSaveFile& recording) const;
    bool WriteCheckpoint(Checkpoint point, const std::string& snapshot, unsigned chapter = 1,
                         unsigned slot = 0, CLoadSaveFile* recording = nullptr) const;

    bool corrupt = false;  // +0x190 (SetDefaultsOnCorruptedProfile)

private:
    CProfile m_profiles[kMax];   // +0x194
    int m_count = 0;             // +0x694
    int m_current = 0;           // +0x698 ("Login")
    int m_saveState = 0;         // +0x69c (5 once written)
    bool m_ironMan = false;      // +0x6a0
    char m_newName[0x13] = {};   // +0x6a1 (the name edit's buffer, MAX_TEXT_SIZE 16)
    int m_newDifficulty = 0;     // +0x6b4 ("NewDifficultyLevel")
};

// The save folder's own files (profile.cpp): versioned little-endian records, names safe on every file system.
namespace fsw::saves {
enum class Kind : uint16_t { List = 1, Profile = 2, Bundle = 3 };
inline constexpr uint32_t kMagic = 0x50575346;  // "FSWP"
inline constexpr size_t kHeaderSize = 16;
inline constexpr uint16_t kListVersion = 1, kProfileVersion = 1;
std::vector<uint8_t> Wrap(Kind kind, uint16_t version, const std::vector<uint8_t>& payload);
bool Unwrap(const std::vector<uint8_t>& bytes, Kind kind, std::vector<uint8_t>& payload, uint16_t* version = nullptr);
struct ProfileList {
    std::vector<std::string> names;  // in the menu's order
    int current = 0, saveState = 0;
    bool ironMan = false;
};
std::vector<uint8_t> ListRecord(const ProfileList& list);
bool ParseListRecord(const std::vector<uint8_t>& bytes, ProfileList& out);
std::vector<uint8_t> ProfileRecord(const CProfile& p);
bool ParseProfileRecord(const std::vector<uint8_t>& bytes, CProfile& out);
std::string EncodeName(std::string_view name);
std::string DecodeName(std::string_view name);
std::string ChapterSaveName(unsigned chapter, unsigned index, std::string_view point);
std::string TrainingSaveName(unsigned lesson, unsigned slot);
}

// GameState::SetGameOptions: the options -> the sound engine and CSettings
void SetGameOptions(const CGameOptions& o);
// CSettings +0x1020.. as a CGameOptions and back
CGameOptions SettingsGameOptions();
void SetSettingsGameOptions(const CGameOptions& o);

// FirstProfileSelected (gp-0x7a2c) / NoBackUpToTitle (gp-0x7a2b)
extern bool FirstProfileSelected, NoBackUpToTitle;

// Parsed card file. Keep the two payloads opaque until playback.
struct CLoadSaveFile {
    static constexpr size_t kReplayCapacity = 0x10000;  // GetReplayStream, raw bytes
    bool headerFlag = false;
    uint32_t missionCRC = 0, pakCRC = 0, trainingNo = 0;
    char profile[16] = {};
    uint32_t difficulty = 0, savePointId = 0, savePointNameCRC = 0;
    int32_t downloadableIndex = -1;
    bool hasSave = false;
    std::vector<uint8_t> save, replay;
    std::string replayStart;  // native snapshot restored before the first recorded input
    std::vector<uint8_t> EncodeReplay() const;  // empty on invalid input or overflow
};

// User replays are files in the selected profile's folder.
class CLoadSaveManager {
public:
    // The PC list holds 64 (CLoadSaveManager::AddToUserSaveList 0x1033f620); PAL kept one replay per profile
    // (SaveReplay 0x1cf828 removes every Replay- entry) in a list of four.
    static constexpr size_t kMaxUserReplays = 64;
    void UpdateUserSavedFileList(const char* profile);
    const std::vector<std::string>& UserReplays() const { return m_names; }
    // Named replays as on PC (CheckReplayName 0x101a5fe0, ReplayExists 0x1033f8d0): prompt only before replacing
    // the same name; Full when the profile already holds kMaxUserReplays others.
    enum class SaveResult { Failed, ConfirmOverwrite, Saved, Full };
    SaveResult SaveUserReplay(const char* profile, const std::string& name, const CLoadSaveFile& file,
                              bool overwrite = false);
    bool OpenUserReplay(const char* profile, int index, CLoadSaveFile& out) const;
    // A replay received in a trade (Signature::Validate in TradeCompleted).
    static bool DecodeUserReplay(const std::vector<uint8_t>& bytes, CLoadSaveFile& out);
    static constexpr size_t kReplayCapacity = 0x31000;
    bool DeleteUserSave(const char* profile, int index);

private:
    bool ScanReplays(const char* profile);
    std::filesystem::path UserFile(const char* profile, int index) const;
    std::filesystem::path m_dir;
    std::vector<std::string> m_names;
};
