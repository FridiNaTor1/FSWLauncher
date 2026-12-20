// CProfile, CProfileManager, CBitStream (see profile.h).
#include "managers/cheat_code_manager.h"
#include "ui/profile.h"
#include "ui/audio_menu.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <chrono>
#include <ctime>
#include <fstream>

#include "interface/crc.h"
#include "main/settings.h"
#include "mmi/system.h"
#include "platform/fs_util.h"
#ifdef __vita__
#include "platform/vita_storage.h"
#endif
#include "sound/sound_engine.h"
#include "ui/shell.h"
#include "ui/ui_menu.h"

namespace fs = std::filesystem;

bool FirstProfileSelected = false, NoBackUpToTitle = false;

// ---- CProfile ----

// 0x165b50 (the options) + Init 0x165bc0 (name, difficulty, progress)
void CProfile::Init() {
    std::memset(name, 0, sizeof name);
    difficulty = 0;
    chaptersDone = 0;
    field18 = 0;
    online = {};
}

namespace {
void Put32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v), p[1] = uint8_t(v >> 8), p[2] = uint8_t(v >> 16), p[3] = uint8_t(v >> 24);
}
uint32_t Get32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint32_t FloatBits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
float BitsFloat(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
// CGameOptions as the 0x28 bytes it is in memory
void OptionsToBytes(const CGameOptions& o, uint8_t* p) {
    Put32(p + 0x00, FloatBits(o.sound));
    Put32(p + 0x04, FloatBits(o.music));
    Put32(p + 0x08, FloatBits(o.speech));
    const int v[7] = {o.gamma, o.rumble, o.cameraV, o.cameraH, o.subtitles, o.soundType, o.saveReplays};
    for (int i = 0; i < 7; ++i) Put32(p + 0x0c + 4 * i, uint32_t(v[i]));
}
void OptionsFromBytes(CGameOptions* o, const uint8_t* p) {
    o->sound = BitsFloat(Get32(p + 0x00));
    o->music = BitsFloat(Get32(p + 0x04));
    o->speech = BitsFloat(Get32(p + 0x08));
    int* v[7] = {&o->gamma, &o->rumble, &o->cameraV, &o->cameraH, &o->subtitles, &o->soundType, &o->saveReplays};
    for (int i = 0; i < 7; ++i) *v[i] = int(Get32(p + 0x0c + 4 * i));
}
}  // namespace

void CProfile::ToBytes(uint8_t out[0x50]) const {
    std::memset(out, 0, 0x50);
    std::memcpy(out, name, 0x10);
    Put32(out + 0x10, uint32_t(difficulty));
    Put32(out + 0x14, chaptersDone);
    Put32(out + 0x18, field18);
    OptionsToBytes(options, out + 0x1c);
    Put32(out + 0x44, uint32_t(online.voiceOverSpeakers));
    Put32(out + 0x48, uint32_t(online.voiceMask));
    Put32(out + 0x4c, uint32_t(online.appearOnline));
}

void CProfile::FromBytes(const uint8_t in[0x50]) {
    std::memcpy(name, in, 0x10);
    name[0xf] = 0;
    difficulty = int(Get32(in + 0x10));
    chaptersDone = Get32(in + 0x14);
    field18 = Get32(in + 0x18);
    OptionsFromBytes(&options, in + 0x1c);
    online = {int(Get32(in + 0x44)), int(Get32(in + 0x48)), int(Get32(in + 0x4c))};
}

// ---- CBitStream ----

void CBitStream::WriteBit(bool b) {
    if (m_bit / 8 >= m_data.size()) return;
    uint8_t& byte = m_data[m_bit / 8];
    const uint8_t mask = uint8_t(0x80u >> (m_bit & 7));
    byte = b ? byte | mask : byte & uint8_t(~mask);
    ++m_bit;
}

void CBitStream::WriteBits(uint32_t v, int bits) {
    for (int i = bits - 1; i >= 0; --i) WriteBit((v >> i) & 1);
}

// CalcBitSize(0xff) = 8 bits for the length and each character
void CBitStream::WriteString(const char* s) {
    WriteBits(uint32_t(std::strlen(s)), 8);
    for (; *s; ++s) WriteBits(uint8_t(*s), 8);
}

// CalcBitSize(0xffffffff) = 32 bits of length, then CalcBitSize(0xff) = 8 per byte
void CBitStream::WriteBuffer(const uint8_t* p, uint32_t n) {
    WriteBits(n, 32);
    for (uint32_t i = 0; i < n; ++i) WriteBits(p[i], 8);
}

bool CBitStream::ReadBit() {
    if (m_bit / 8 >= m_data.size()) return false;
    const bool b = (m_data[m_bit / 8] >> (7 - (m_bit & 7))) & 1;
    ++m_bit;
    return b;
}

uint32_t CBitStream::ReadBits(int bits) {
    uint32_t v = 0;
    for (int i = 0; i < bits; ++i) v = v << 1 | uint32_t(ReadBit());
    return v;
}

// 0x158ca0: the length, then at most max - 1 characters kept (the rest read and dropped)
void CBitStream::ReadString(char* out, unsigned max) {
    const unsigned n = ReadBits(8);
    unsigned k = 0;
    for (unsigned i = 0; i < n; ++i) {
        const char c = char(ReadBits(8));
        if (k + 1 < max) out[k++] = c;
    }
    if (max) out[k] = 0;
}

// 0x158bb8: the stored length, at most `max` bytes kept
void CBitStream::ReadBuffer(uint8_t* out, uint32_t max) {
    const uint32_t n = ReadBits(32);
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t b = uint8_t(ReadBits(8));
        if (i < max) out[i] = b;
    }
}

// ---- the options ----

CGameOptions SettingsGameOptions() {
    const CSettings* s = CSettings::Get();
    CGameOptions o;
    o.sound = s->soundLevel, o.music = s->musicLevel, o.speech = s->speechLevel;
    o.gamma = s->gamma, o.rumble = s->rumble, o.cameraV = s->cameraV, o.cameraH = s->cameraH;
    o.subtitles = s->subtitles, o.soundType = s->soundType, o.saveReplays = s->saveReplays;
    return o;
}

// Explicit launcher/PC settings take precedence. Older profiles still
// supply any fields the user has never saved to fsw.ini.
static CGameOptions withAudioSettings(CGameOptions o) {
    const auto& a = ui::AudioOptions();
    if (a.sound >= 0) o.sound = float(a.sound) / 100;
    if (a.music >= 0) o.music = float(a.music) / 100;
    if (a.speech >= 0) o.speech = float(a.speech) / 100;
    if (a.subtitles >= 0) o.subtitles = a.subtitles;
    if (a.soundType >= 0) o.soundType = a.soundType;
    return o;
}

void SetSettingsGameOptions(const CGameOptions& profile) {
    const auto o = withAudioSettings(profile);
    CSettings* s = CSettings::Get();
    s->soundLevel = o.sound, s->musicLevel = o.music, s->speechLevel = o.speech;
    s->gamma = o.gamma, s->rumble = o.rumble, s->cameraV = o.cameraV, s->cameraH = o.cameraH;
    s->subtitles = o.subtitles, s->soundType = o.soundType, s->saveReplays = o.saveReplays;
}

// GameState::SetGameOptions 0x168f68
void SetGameOptions(const CGameOptions& profile) {
    const auto o = withAudioSettings(profile);
    // ConfirmedLaunchMainMenu copies the profile block before applying it. Do
    // the same on a direct load, profile change or cancelled options edit.
    SetSettingsGameOptions(profile);
    AdjustSoundLevel(o.sound);
    AdjustMusicLevel(o.music);
    AdjustSpeechLevel(o.speech);
    AdjustSoundType(o.soundType);
    SetSubtitles(o.subtitles != 0);
    AdjustReplays(o.saveReplays);
    HUDSubtitleManager = CSettings::Get()->subtitles != 0;
    // AdjustGammaLevel(float(o.gamma)): an empty function in this build
}

// ---- CProfileManager ----

namespace {
fs::path gSaveRoot;
constexpr const char* kListFile = "Profiles-Settings";     // PC: next to FSW.dll (ReadProfileInfo 0x101b3c50)
constexpr const char* kProfileFile = "Profile-Settings";
constexpr const char* kProfilesDir = "Profiles";
constexpr const char* kBackupDir = "Backup";
constexpr const char* kLegacyGameDir = "BESLES-53114";       // PS2 SetGameDir
constexpr size_t kLegacySystemSize = 0x704;                  // Signature::GetSigSize(1) = 0, + 0x704

// GameSave: the memory card write -> a file of the save folder
bool GameSave(const fs::path& file, const void* data, size_t n) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    const fs::path tmp = file.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(static_cast<const char*>(data), std::streamsize(n));
        f.close();
        if (!f) {
            // (a full disk: no half-written file left next to the save)
            MMI::BootLog("profiles: cannot write %s", fsw::pathToUtf8(tmp).c_str());
            fs::remove(tmp, ec);
            return false;
        }
    }
#ifdef __vita__
    return fsw::vita::replace(tmp, file);
#else
    fs::rename(tmp, file, ec);
    if (ec) {
        MMI::BootLog("profiles: cannot write %s: %s", fsw::pathToUtf8(file).c_str(), ec.message().c_str());
        std::error_code ignored;
        fs::remove(tmp, ignored);
        return false;
    }
    return true;
#endif
}

bool GameLoad(const fs::path& file, void* data, size_t n) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    f.read(static_cast<char*>(data), std::streamsize(n));
    return size_t(f.gcount()) == n;
}

// A whole file of at most `limit` bytes.
bool ReadAll(const fs::path& file, std::vector<uint8_t>& out, size_t limit) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(file, ec))) return false;
    const auto size = fs::file_size(file, ec);
    if (ec || size > limit) return false;
    out.resize(size_t(size));
    return GameLoad(file, out.data(), out.size());
}

constexpr uint32_t kSaveMagic = 0x43575346;
constexpr size_t kSaveCapacity = CLoadSaveManager::kReplayCapacity;
constexpr char kReplayOrigin[] = "FSW-ReplayStart-1 ";
bool DecodeReplay(const std::vector<uint8_t>& bytes, CLoadSaveFile& out, bool checkpoint);

CProfileManager* gProfiles = nullptr;

// strcasecmp / strncasecmp (n < 0: the whole strings)
int CompareNoCase(const char* a, const char* b, long n = -1) {
    for (long i = 0; n < 0 || i < n; ++i) {
        const int ca = std::tolower(uint8_t(a[i])), cb = std::tolower(uint8_t(b[i]));
        if (ca != cb) return ca - cb;
        if (!ca) return 0;
    }
    return 0;
}
}  // namespace

// ---- the settings files: versioned, little endian, the same bytes on every platform ----
// 16-byte header: 'FSWP', u16 version, u16 kind, u32 payload bytes, u32 CalcCRC of the payload; then the payload.
// A newer version only appends fields, so an older build reads the fields it knows.
std::vector<uint8_t> fsw::saves::Wrap(Kind kind, uint16_t version, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out(kHeaderSize);
    Put32(out.data(), kMagic);
    out[4] = uint8_t(version), out[5] = uint8_t(version >> 8);
    out[6] = uint8_t(kind), out[7] = uint8_t(uint16_t(kind) >> 8);
    Put32(out.data() + 8, uint32_t(payload.size()));
    Put32(out.data() + 12, CalcCRC(payload.data(), payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

bool fsw::saves::Unwrap(const std::vector<uint8_t>& bytes, Kind kind, std::vector<uint8_t>& payload, uint16_t* version) {
    if (bytes.size() < kHeaderSize || Get32(bytes.data()) != kMagic) return false;
    const uint16_t v = uint16_t(bytes[4] | bytes[5] << 8), k = uint16_t(bytes[6] | bytes[7] << 8);
    const uint32_t n = Get32(bytes.data() + 8);
    if (v == 0 || k != uint16_t(kind) || n != bytes.size() - kHeaderSize ||
        CalcCRC(bytes.data() + kHeaderSize, n) != Get32(bytes.data() + 12)) return false;
    payload.assign(bytes.begin() + kHeaderSize, bytes.end());
    if (version) *version = v;
    return true;
}

std::vector<uint8_t> fsw::saves::ProfileRecord(const CProfile& p) {
    std::vector<uint8_t> payload(0x50);
    p.ToBytes(payload.data());
    return Wrap(Kind::Profile, kProfileVersion, payload);
}

bool fsw::saves::ParseProfileRecord(const std::vector<uint8_t>& bytes, CProfile& out) {
    std::vector<uint8_t> payload;
    if (!Unwrap(bytes, Kind::Profile, payload) || payload.size() < 0x50 || !payload[0] ||
        std::find(payload.begin(), payload.begin() + 0x10, 0) == payload.begin() + 0x10) return false;
    out.FromBytes(payload.data());
    return true;
}

std::vector<uint8_t> fsw::saves::ListRecord(const ProfileList& list) {
    std::vector<uint8_t> payload(4);
    Put32(payload.data(), uint32_t(list.names.size()));
    for (const auto& name : list.names) {
        payload.push_back(uint8_t(std::min<size_t>(name.size(), 0xf)));
        payload.insert(payload.end(), name.begin(), name.begin() + std::min<size_t>(name.size(), 0xf));
    }
    const size_t at = payload.size();
    payload.resize(at + 9);
    Put32(payload.data() + at, uint32_t(list.current));
    Put32(payload.data() + at + 4, uint32_t(list.saveState));
    payload[at + 8] = list.ironMan;
    return Wrap(Kind::List, kListVersion, payload);
}

bool fsw::saves::ParseListRecord(const std::vector<uint8_t>& bytes, ProfileList& out) {
    std::vector<uint8_t> payload;
    if (!Unwrap(bytes, Kind::List, payload) || payload.size() < 4) return false;
    ProfileList list;
    const uint32_t n = Get32(payload.data());
    size_t at = 4;
    for (uint32_t i = 0; i < n; ++i) {
        if (at >= payload.size() || payload[at] > 0xf || payload.size() - at - 1 < payload[at]) return false;
        list.names.emplace_back(reinterpret_cast<const char*>(payload.data() + at + 1), payload[at]);
        at += 1 + payload[at];
    }
    if (payload.size() - at < 9) return false;
    list.current = int(Get32(payload.data() + at));
    list.saveState = int(Get32(payload.data() + at + 4));
    list.ironMan = payload[at + 8] != 0;
    out = std::move(list);
    return true;
}

// File and folder names: letters, digits and a few marks stay; every other byte becomes %XX, as do a leading
// '.' or space, a trailing '.' or space and the Windows device names, so a name is the same folder on Linux,
// Windows (case-insensitive like the game's own name compare), Android and the Vita.
std::string fsw::saves::EncodeName(std::string_view name) {
    auto keep = [](unsigned char c) {
        return std::isalnum(c) || std::strchr(" -_()'!,+@&#=;[]{}.~", c) != nullptr;
    };
    std::string out;
    for (size_t i = 0; i < name.size(); ++i) {
        const unsigned char c = uint8_t(name[i]);
        const bool edge = (i == 0 && (c == '.' || c == ' ')) || (i + 1 == name.size() && (c == '.' || c == ' '));
        if (c && keep(c) && !edge) {
            out += char(c);
        } else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", c);
            out += hex;
        }
    }
    std::string stem = out.substr(0, out.find('.'));
    for (auto& c : stem) c = char(std::toupper(uint8_t(c)));
    static const char* reserved[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6",
                                     "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6",
                                     "LPT7", "LPT8", "LPT9"};
    for (const char* r : reserved)
        if (stem == r) {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", uint8_t(out[0]));
            return hex + out.substr(1);
        }
    return out;
}

std::string fsw::saves::DecodeName(std::string_view name) {
    std::string out;
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '%' && i + 2 < name.size() + 0 && std::isxdigit(uint8_t(name[i + 1])) &&
            std::isxdigit(uint8_t(name[i + 2]))) {
            out += char(std::stoi(std::string(name.substr(i + 1, 2)), nullptr, 16));
            i += 2;
        } else {
            out += name[i];
        }
    }
    return out;
}

// PC CSettings::GetSaveFileName 0x101c5b10 "Solo-%s %s Save%d(%s)" without the profile (the folder has it):
// Save1 is the mission start (Juliet), Save2 Kilo / Oscar, then the reports in the order reached.
std::string fsw::saves::ChapterSaveName(unsigned chapter, unsigned index, std::string_view point) {
    return "Solo-Ch" + std::to_string(chapter + 1) + " Save" + std::to_string(index + 1) + "(" +
           EncodeName(point) + ")";
}

// PC 0x101c5d00 "Training-Lesson%d Save%d"
std::string fsw::saves::TrainingSaveName(unsigned lesson, unsigned slot) {
    return "Training-Lesson" + std::to_string(lesson + 1) + " Save" + std::to_string(slot + 1);
}

namespace {
using namespace fsw::saves;

// The first file in `dir` whose name starts with `prefix` (empty if none)
fs::path FindPrefix(const fs::path& dir, const std::string& prefix) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = fsw::pathToUtf8(it->path().filename());
        std::error_code status;
        if (name.starts_with(prefix) && !name.ends_with(".tmp") && !name.ends_with(".fsw-prev") &&
            fs::is_regular_file(it->symlink_status(status)))
            return it->path();
    }
    return {};
}

std::string ReportPrefix(unsigned chapter, unsigned slot) {
    const auto name = ChapterSaveName(chapter, slot + 2, "");
    return name.substr(0, name.size() - 1);  // up to and including '('
}

// The report label inside a report snapshot ("FSW-Report-1 <label>\n...")
std::string ReportLabel(std::string_view data) {
    const auto end = data.find('\n');
    if (!data.starts_with("FSW-Report-1 ") || end == std::string::npos || end <= 13) return {};
    return std::string(data.substr(13, end - 13));
}

// A checkpoint file: the snapshot text, alone or in the card envelope with its recording
std::string ReadCheckpointFile(const fs::path& path, CLoadSaveFile* recording) {
    std::vector<uint8_t> bytes;
    if (path.empty() || !ReadAll(path, bytes, kSaveCapacity) || bytes.empty()) return {};
    if (bytes.size() >= 4 && Get32(bytes.data()) == kSaveMagic) {
        CLoadSaveFile file;
        if (!DecodeReplay(bytes, file, true) || file.save.empty() || file.save.size() > 65536) return {};
        std::string snapshot(file.save.begin(), file.save.end());
        if (recording) *recording = std::move(file);
        return snapshot;
    }
    if (bytes.size() > 65536) return {};
    return {bytes.begin(), bytes.end()};
}

bool IsReplayName(const std::string& name) {
    return name.find("Solo") == std::string::npos && name.find("Coop") == std::string::npos &&
           name.find("Training-") == std::string::npos && name.find("Replay-") != std::string::npos &&
           !name.ends_with(".tmp");
}
}  // namespace

fs::path CProfileManager::ProfileDir(const char* name) { return SaveRoot() / kProfilesDir / fsw::pathFromUtf8(EncodeName(name)); }

// The checkpoint's file in the current profile (Report: whichever label the slot holds; empty when missing)
static fs::path CheckpointPath(const char* profile, Checkpoint point, unsigned chapter, unsigned slot) {
    const auto dir = CProfileManager::ProfileDir(profile);
    switch (point) {
    case Checkpoint::Training: return dir / TrainingSaveName(chapter, slot);
    case Checkpoint::Report: return FindPrefix(dir, ReportPrefix(chapter, slot));
    case Checkpoint::Kilo: return dir / ChapterSaveName(chapter, 1, "Kilo");
    case Checkpoint::Oscar: break;
    }
    return dir / ChapterSaveName(chapter, 1, "Oscar");
}

std::string CProfileManager::ReadCheckpoint(Checkpoint point, unsigned chapter, unsigned slot,
                                            CLoadSaveFile* recording) const {
    if (recording) *recording = {};
    if (m_current < 0 || m_current >= m_count) return {};
    if (point == Checkpoint::Report && slot > kMaxSaves - 2) return {};
    return ReadCheckpointFile(CheckpointPath(GetCurrentProfile(), point, chapter, slot), recording);
}

int CProfileManager::LastTrainingSave(unsigned lesson) const {
    if (m_current < 0 || m_current >= m_count) return -1;
    const auto dir = ProfileDir(GetCurrentProfile());
    std::error_code ec;
    for (int slot = MaxTrainingSlot; slot >= 0; --slot)
        if (fs::is_regular_file(dir / TrainingSaveName(lesson, unsigned(slot)), ec)) return slot;
    return -1;
}

void CProfileManager::DeleteTrainingSaves(unsigned lesson, int keepThrough) const {
    if (m_current < 0 || m_current >= m_count) return;
    const auto dir = ProfileDir(GetCurrentProfile());
    std::error_code ec;
    for (int slot = MaxTrainingSlot; slot > keepThrough && slot >= 0; --slot)
        fs::remove(dir / TrainingSaveName(lesson, unsigned(slot)), ec);
}

std::vector<DeployPoint> CProfileManager::DeployPoints(unsigned chapter) const {
    const auto kind = chapter ? Checkpoint::Oscar : Checkpoint::Kilo;
    std::vector<DeployPoint> points;
    if (ReadCheckpoint(kind, chapter).starts_with(chapter ? "FSW-Oscar-1 " : "FSW-Kilo-1 "))
        points.push_back({chapter ? "Oscar" : "Kilo", kind, 0});
    unsigned slot = 0;
    for (const auto& label : ReportLabels(chapter))
        points.push_back({label, Checkpoint::Report, slot++});
    return points;
}

// Keep the mission's report names in the order reached on this profile.
std::vector<std::string> CProfileManager::ReportLabels(unsigned chapter) const {
    std::vector<std::string> labels;
    // Retail worlds can register more reports than the PAL timeline
    // reserves. Slots are consecutive, including across difficulty changes.
    for (unsigned i = 0; i + 1 < kMaxSaves; ++i) {
        auto label = ReportLabel(ReadCheckpoint(Checkpoint::Report, chapter, i));
        if (label.empty()) break;
        labels.push_back(std::move(label));
    }
    return labels;
}

// A new report takes the next slot; with every slot taken the last one is reused, as the PS2 / PC clamp of the
// save index does (GetSaveFileName 0x176748).
bool CProfileManager::WriteReport(unsigned chapter, const std::string& label, const std::string& snapshot,
                                  CLoadSaveFile* recording) const {
    if (label.empty() || label.find('\n') != std::string::npos || snapshot.empty()) return false;
    const auto names = ReportLabels(chapter);
    const auto slot = std::min<size_t>(size_t(std::find(names.begin(), names.end(), label) - names.begin()), kMaxSaves - 2);
    return WriteCheckpoint(Checkpoint::Report, "FSW-Report-1 " + label + "\n" + snapshot, chapter, unsigned(slot), recording);
}

// LoadLastReplay 0x1d0078, GetSaveFileName 0x176748/0x176818. The
// recording belongs to the starting save (Juliet at mission start).
// Preserve its snapshot and never replace a named Replay- file.
bool CProfileManager::SaveFailedReplay(unsigned chapter, CLoadSaveFile& recording) const {
    if (m_current < 0 || m_current >= m_count || recording.hasSave || recording.replay.empty()) return false;
    auto path = ProfileDir(GetCurrentProfile()) / ChapterSaveName(chapter, 0, "Juliet");
    if (!recording.replayStart.empty()) {
        for (const auto& point : DeployPoints(chapter)) {
            if (ReadCheckpoint(point.kind, chapter, point.slot) != recording.replayStart) continue;
            path = CheckpointPath(GetCurrentProfile(), point.kind, chapter, point.slot);
            recording.hasSave = true;
            recording.save.assign(recording.replayStart.begin(), recording.replayStart.end());
            break;
        }
        if (!recording.hasSave || path.empty()) return false;  // the starting save changed
    }
    auto bytes = recording.EncodeReplay();
    if (bytes.empty() || !GameSave(path, bytes.data(), bytes.size()) ||
        !GameLoad(path, bytes.data(), bytes.size()) || !DecodeReplay(bytes, recording, true) ||
        recording.replay.empty()) return false;
    recording.hasSave = false;
    recording.save.clear();
    return true;
}

bool CProfileManager::WriteCheckpoint(Checkpoint point, const std::string& data, unsigned chapter, unsigned slot,
                                      CLoadSaveFile* recording) const {
    if (m_current < 0 || m_current >= m_count || data.empty() || data.size() > 65536) return false;
    const auto dir = ProfileDir(GetCurrentProfile());
    fs::path path;
    std::string label;
    if (point == Checkpoint::Report) {
        // The report's name is part of the file name (PC "Save%d(%s)"): replace whatever the slot held.
        label = ReportLabel(data);
        if (label.empty() || slot > kMaxSaves - 2) return false;
        path = dir / ChapterSaveName(chapter, slot + 2, label);
    } else {
        if (point == Checkpoint::Training && slot > MaxTrainingSlot) return false;
        path = CheckpointPath(GetCurrentProfile(), point, chapter, slot);
    }
    // Keep the snapshot and recording in one atomic write. A later save
    // with recording disabled replaces both, even for a reused report slot.
    bool ok = false;
    if (recording && !recording->replay.empty()) {
        recording->hasSave = true;
        recording->save.assign(data.begin(), data.end());
        const auto bytes = recording->EncodeReplay();
        if (!bytes.empty()) ok = GameSave(path, bytes.data(), bytes.size());
        else ok = GameSave(path, data.data(), data.size());
    } else {
        ok = GameSave(path, data.data(), data.size());
    }
    if (ok && point == Checkpoint::Report) {
        const auto prefix = ReportPrefix(chapter, slot);
        std::vector<fs::path> stale;
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const auto name = fsw::pathToUtf8(it->path().filename());
            std::error_code same;
            if (name.starts_with(prefix) && !name.ends_with(".tmp") && !fs::equivalent(it->path(), path, same))
                stale.push_back(it->path());
        }
        for (const auto& old : stale) fs::remove(old, ec);
    }
    return ok;
}

void CProfileManager::SetSaveRoot(const fs::path& p) { gSaveRoot = p; }
fs::path CProfileManager::SaveRoot() {
    if (gSaveRoot.empty()) gSaveRoot = fsw::userDataDir("FSWLauncher") / "saves";
    return gSaveRoot;
}

CProfileManager* CProfileManager::Get() {
    if (!gProfiles) gProfiles = new CProfileManager();  // 0x166998: 16 profiles, newName "default"
    return gProfiles;
}

void CProfileManager::Reset() {
    delete gProfiles;
    gProfiles = nullptr;
    FirstProfileSelected = NoBackUpToTitle = false;
}

void CProfileManager::RegisterData() {
    DataRegistry()->UIRegisterInt("Login", &m_current);
    DataRegistry()->UIRegisterInt("NewDifficultyLevel", &m_newDifficulty);
}

// 0x166140. Completion of chapters 11 through 13 unlocks all three
// epilogues. The difficulty unlock lives in the system profile.
void CProfileManager::UnlockEpilogueChapters() {
    if (m_current < 0 || m_current >= m_count) return;
    UIMessageBox(CalcStrCRC("menu.Globals.Congrats"), CalcStrCRC("menu.Globals.Unlock"), 0x101, DoReturn);
    ProcessMenuAndWait(true);
    for (int chapter : {11, 12, 13}) m_profiles[m_current].chaptersDone |= 1u << (chapter - 1);
    m_ironMan = true;
    SaveProfileWithPrompt(CalcStrCRC("menu.InGame.UnlockBonus"));
}

bool CProfileManager::IsIronManUnlocked() const {
    return m_ironMan || CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::IronMan);
}

void CProfileManager::InitialiseNewProfile() {
    std::memset(m_newName, 0, 0x10);
    std::memcpy(m_newName, "default", 7);
    m_newDifficulty = 0;
}

int CProfileManager::FindProfile(const char* name) const {
    for (int i = 0; i < m_count; ++i)
        if (!CompareNoCase(name, m_profiles[i].name)) return i;
    return -1;
}

bool CProfileManager::SetCurrentProfileIdx(int i) {
    if (i >= m_count || i < 0) return false;
    m_current = i;
    SetGameOptions(m_profiles[i].options);
    // (CUIOnlineOptionsManager, CRulesManager +0x34, CSaveManager::Update: the online options and the mission saves)
    return true;
}

void CProfileManager::SetDefaultsOnCorruptedProfile() {
    m_ironMan = false;
    corrupt = true;
    m_count = 0;
    m_saveState = 0;
    m_current = 0;
}

int CProfileManager::AddProfile(const char* name, int difficulty, int chapter) {
    const int found = FindProfile(name);
    if (found >= 0) {
        m_current = found;
        return 0;
    }
    if (m_count == kMax) return 0;
    FirstProfileSelected = true;
    NoBackUpToTitle = true;
    UIMessageBox(CalcStrCRC("menu.Shell.Profile.SaveProfile"), CalcStrCRC("menu.warnings.WantSave"), 0x4c, DoYes, DoReturn);
    Yes = 0;
    ProcessMenuAndWait(true);
    const bool save = Yes != 0;  // (GetSpaceNeeded / ShortBy: the save folder never runs short)
    CProfile& p = m_profiles[m_count];
    p.Init();
    std::strncpy(p.name, name, 0x10);
    p.name[0xf] = 0;
    p.difficulty = difficulty;
    if (unsigned(chapter) - 1 < 0xe) p.chaptersDone |= 1u << ((chapter - 1) & 0x1f);
    m_current = m_count;
    ++m_count;
    if (!save) return 1;
    const bool ok = WriteProfileInfo(true);
    if (!ok) DeleteProfile(m_current);
    corrupt = false;
    return ok ? 1 : 0;  // (the original retries the write after the card checks)
}

bool CProfileManager::DeleteProfile(int i) {
    if (i >= m_count || m_count <= 0) return false;
    if (m_current == i) FirstProfileSelected = false;
    for (int k = i; k < m_count - 1; ++k) m_profiles[k] = m_profiles[k + 1];
    --m_count;
    if (i >= 0 && m_current >= i) SetCurrentProfileIdx(m_current - 1);
    return true;
}

// 0x167908: the current profile's save (its folder: the profile, its checkpoints and replays)
bool CProfileManager::DeleteProfileFile() {
    if (m_current < 0 || m_current >= m_count) return false;
    const auto dir = ProfileDir(m_profiles[m_current].name);
    std::error_code ec;
    const bool ok = fs::remove_all(dir, ec) > 0 && !ec;
    MMI::BootLog("profiles: delete %s: %s", fsw::pathToUtf8(dir.filename()).c_str(), ok ? "ok" : "failed");
    if (ok) {
        // the list without it (WriteProfileInfo rewrites it once the caller removed the entry)
        ProfileList list;
        for (int i = 0; i < m_count; ++i)
            if (i != m_current) list.names.emplace_back(m_profiles[i].name);
        list.saveState = m_saveState;
        list.ironMan = m_ironMan;
        const auto bytes = ListRecord(list);
        GameSave(SaveRoot() / kListFile, bytes.data(), bytes.size());
    }
    return ok;
}

bool CProfileManager::WriteProfileInfo(bool withMessages) {
    m_saveState = 5;
    if (withMessages) {
        // IsBox() < 2: no more than one box open
        UIMessageBox(CalcStrCRC("menu.Profile.SaveProfile"), CalcStrCRC("menu.Globals.DontTurnOffConsole"), 0x20);
        MMI_ProcessMenu(0x14);
    }
    ProfileList list;
    bool easyDone = false, hardDone = false;
    for (int i = 0; i < m_count; ++i) {
        const CProfile& p = m_profiles[i];
        list.names.emplace_back(p.name);
        if (p.difficulty == 0 && p.chaptersDone == 0x7ff) easyDone = true;
        if (p.difficulty == 1 && p.chaptersDone == 0x7ff) hardDone = true;
    }
    if (easyDone && hardDone) m_ironMan = true;
    list.current = m_current;
    list.saveState = m_saveState;
    list.ironMan = m_ironMan;
    const auto bytes = ListRecord(list);
    bool ok = GameSave(SaveRoot() / kListFile, bytes.data(), bytes.size());
    if (m_count > 0 && ok) {
        const auto record = ProfileRecord(m_profiles[m_current]);
        ok = GameSave(ProfileDir(m_profiles[m_current].name) / kProfileFile, record.data(), record.size());
    }
    // a listed profile needs its folder's record (a profile is only read with it): one added without being selected
    for (int i = 0; ok && i < m_count; ++i) {
        std::error_code ec;
        const auto path = ProfileDir(m_profiles[i].name) / kProfileFile;
        if (i == m_current || fs::exists(path, ec)) continue;
        const auto record = ProfileRecord(m_profiles[i]);
        ok = GameSave(path, record.data(), record.size());
    }
    MMI::BootLog("profiles: WriteProfileInfo: %d profiles, current %d: %s", m_count, m_current, ok ? "ok" : "failed");
    if (!withMessages) return ok;
    UIMessageBoxClose();
    if (ok) {
        UIMessageBox(CalcStrCRC("menu.General.SaveSuccess"), 0, 0x20);
        MMI_ProcessMenu(0x14);
        UIMessageBoxClose();
        return true;
    }
    // (the original offers Retry / Cancel and checks the card again; the save folder cannot be fixed from here)
    UIMessageBox(CalcStrCRC("menu.Error.SaveFail"), CalcStrCRC("menu.Error.SaveFailB"), 0x2c, DoRetry, DoReturn);
    ProcessMenuAndWait(true);
    UIMessageBoxClose();
    return false;
}

namespace {
bool HasLegacySaves(const fs::path& root) {
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = fsw::pathToUtf8(it->path().filename());
        std::error_code status;
        if (it->is_directory(status) && !CompareNoCase(name.c_str(), kLegacyGameDir, long(std::strlen(kLegacyGameDir))))
            return true;
    }
    return false;
}

// Every valid Profiles/<name>/Profile-Settings, by folder name; `bad` when a folder holds none or another name's
std::vector<CProfile> ReadProfileFolders(const fs::path& root, bool* bad) {
    std::vector<std::pair<std::string, CProfile>> found;
    std::error_code ec;
    for (fs::directory_iterator it(root / kProfilesDir, ec), end; !ec && it != end; it.increment(ec)) {
        const auto folder = fsw::pathToUtf8(it->path().filename());
        std::error_code status;
        if (folder.starts_with('.') || !it->is_directory(status)) continue;  // (a download being unpacked)
        std::vector<uint8_t> bytes;
        CProfile p;
        if (!ReadAll(it->path() / kProfileFile, bytes, 0x10000) || !ParseProfileRecord(bytes, p) ||
            CompareNoCase(EncodeName(p.name).c_str(), folder.c_str())) {
            if (bad) *bad = true;
            continue;
        }
        found.emplace_back(folder, p);
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<CProfile> out;
    for (auto& entry : found) out.push_back(entry.second);
    return out;
}

// The old PS2-layout checkpoint names (BESLES-53114XXXXXXXX/<file>) -> the new ones; empty: not converted
std::string LegacyFileName(const std::string& old, const fs::path& file) {
    unsigned a = 0, b = 0;
    char tail = 0;
    if (old == "Kilo.sav") return ChapterSaveName(0, 1, "Kilo");
    if (old == "Oscar.sav") return ChapterSaveName(1, 1, "Oscar");
    if (std::sscanf(old.c_str(), "Oscar-%u.sa%c", &a, &tail) == 2 && tail == 'v' && a >= 1)
        return ChapterSaveName(a - 1, 1, "Oscar");
    if (std::sscanf(old.c_str(), "Juliet-%u.sa%c", &a, &tail) == 2 && tail == 'v' && a >= 1)
        return ChapterSaveName(a - 1, 0, "Juliet");
    if (std::sscanf(old.c_str(), "Report-%u-%u.sa%c", &a, &b, &tail) == 3 && tail == 'v' && a >= 1) {
        const auto label = ReportLabel(ReadCheckpointFile(file, nullptr));
        if (label.empty() || b > CProfileManager::kMaxSaves - 2) return {};
        return ChapterSaveName(a - 1, b + 2, label);
    }
    if (std::sscanf(old.c_str(), "Training-Lesson%u Sv%u.sa%c", &a, &b, &tail) == 3 && tail == 'v' && a >= 1 && b >= 1 &&
        b - 1 <= CProfileManager::MaxTrainingSlot)
        return TrainingSaveName(a - 1, b - 1);
    if (old.starts_with("Replay-") && IsReplayName(old)) return EncodeName(old);
    return {};
}

// A folder name under Backup/ that does not exist yet
fs::path FreshBackup(const fs::path& root, const std::string& base) {
    std::error_code ec;
    for (int n = 1; n < 1000; ++n) {
        const auto path = root / kBackupDir / fsw::pathFromUtf8(n == 1 ? base : base + " " + std::to_string(n));
        if (!fs::exists(path, ec)) return path;
    }
    return {};
}
}  // namespace

// The PS2-layout folders (the save folder of builds before 2026-12-15, a Vita / phone backup copied in): every
// valid profile and its checkpoints and replays are written in the new layout (a profile that already exists in
// it is left alone), then the old folders move to Backup/PS2 saves (never deleted).
int CProfileManager::MigrateLegacySaves() {
    const fs::path root = SaveRoot();
    if (!HasLegacySaves(root)) return 0;
    std::error_code ec;
    ProfileList list;
    {
        std::vector<uint8_t> bytes;
        if (ReadAll(root / kListFile, bytes, 0x10000)) ParseListRecord(bytes, list);
    }
    std::vector<fs::path> dirs;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = fsw::pathToUtf8(it->path().filename());
        std::error_code status;
        if (it->is_directory(status) && !CompareNoCase(name.c_str(), kLegacyGameDir, long(std::strlen(kLegacyGameDir))))
            dirs.push_back(it->path());
    }
    std::sort(dirs.begin(), dirs.end());  // (the card's directory order: the old port sorted by name)
    int converted = 0;
    for (const fs::path& dp : dirs) {
        const std::string dn = fsw::pathToUtf8(dp.filename());
        if (dn.size() == std::strlen(kLegacyGameDir)) {
            // the system file: the Iron Man unlock bit (after the profile list, ReadProfileInfo 0x167198)
            CBitStream bs(kLegacySystemSize);
            if (GameLoad(dp / "Profiles-Settings", bs.Data().data(), kLegacySystemSize) &&
                bs.Read32Bits() == CalcCRC(bs.Data().data() + 4, kLegacySystemSize - 4) &&
                bs.Read32Bits() == 0x46535750u) {
                const uint32_t n = bs.Read32Bits();
                for (uint32_t i = 0; i < n && i < 16; ++i) {
                    char name[0x10];
                    bs.ReadString(name, 0x10);
                    bs.Read32Bits();
                    for (uint32_t bytes : {4u, 0x28u, 0xcu, 4u}) {
                        std::vector<uint8_t> skip(bytes);
                        bs.ReadBuffer(skip.data(), bytes);
                    }
                }
                bs.Read32Bits();
                bs.Read32Bits();
                if (n <= 16 && bs.ReadBit()) list.ironMan = true;
            }
            continue;
        }
        uint8_t file[0x54];
        CProfile p;
        if (dn.size() != 0x14 || !GameLoad(dp / dn, file, sizeof file) || Get32(file) != CalcCRC(file + 4, 0x50)) {
            MMI::BootLog("profiles: %s: no valid PS2-layout profile, kept in the backup", dn.c_str());
            continue;
        }
        p.FromBytes(file + 4);
        const auto target = ProfileDir(p.name);
        const bool listed = std::any_of(list.names.begin(), list.names.end(),
                                        [&](const std::string& n) { return !CompareNoCase(n.c_str(), p.name); });
        if (!p.name[0] || fs::exists(target, ec) || listed || list.names.size() >= size_t(kMax)) {
            MMI::BootLog("profiles: %s (%s) not converted: %s", dn.c_str(), p.name,
                         p.name[0] && list.names.size() < size_t(kMax) ? "the profile exists" : "no room");
            continue;
        }
        // stage in a hidden folder, then rename: a profile folder is either complete or absent
        const auto stage = root / kProfilesDir / fsw::pathFromUtf8("." + EncodeName(p.name) + ".convert");
        fs::remove_all(stage, ec);
        bool ok = true;
        const auto record = ProfileRecord(p);
        ok = GameSave(stage / kProfileFile, record.data(), record.size());
        for (fs::directory_iterator it(dp, ec), end; ok && !ec && it != end; it.increment(ec)) {
            std::error_code status;
            if (!fs::is_regular_file(it->symlink_status(status))) continue;
            const auto old = fsw::pathToUtf8(it->path().filename());
            const auto name = LegacyFileName(old, it->path());
            std::vector<uint8_t> bytes;
            if (name.empty()) continue;
            ok = ReadAll(it->path(), bytes, kSaveCapacity) && GameSave(stage / fsw::pathFromUtf8(name), bytes.data(), bytes.size());
        }
        if (ok) {
            fs::rename(stage, target, ec);
            ok = !ec;
        }
        if (!ok) {
            fs::remove_all(stage, ec);
            MMI::BootLog("profiles: %s (%s): conversion failed", dn.c_str(), p.name);
            return converted;  // (the old folders stay where they are; the next start tries again)
        }
        list.names.emplace_back(p.name);
        ++converted;
        MMI::BootLog("profiles: converted %s (%s) from the PS2 layout", dn.c_str(), p.name);
    }
    list.saveState = 5;
    const auto bytes = ListRecord(list);
    if (!GameSave(root / kListFile, bytes.data(), bytes.size())) return converted;
    const auto backup = FreshBackup(root, "PS2 saves");
    fs::create_directories(backup, ec);
    for (const fs::path& dp : dirs) {
        fs::rename(dp, backup / dp.filename(), ec);
        if (ec) MMI::BootLog("profiles: cannot move %s to the backup: %s", fsw::pathToUtf8(dp).c_str(), ec.message().c_str());
    }
    MMI::BootLog("profiles: %d PS2-layout profiles converted, old folders in %s", converted,
                 fsw::pathToUtf8(backup).c_str());
    return converted;
}

bool CProfileManager::ReadProfileInfo(bool quiet) {
    const fs::path root = SaveRoot();
    std::error_code ec;
    // CheckForDir(0): nothing saved yet -> nothing to read
    const bool legacy = HasLegacySaves(root);
    if (quiet || (!legacy && !fs::exists(root / kListFile, ec) && !fs::is_directory(root / kProfilesDir, ec))) {
        if (m_count > 0) SetGameOptions(m_profiles[m_current].options);
        return true;
    }
    if (m_count == 0) FirstProfileSelected = false;
    UIMessageBox(CalcStrCRC("menu.Warnings.Loading"), CalcStrCRC("menu.Globals.DontTurnOffConsole"), 0x20);
    MMI_ProcessMenu(0x14);
    UIMessageBoxClose();
    if (legacy) MigrateLegacySaves();
    bool bad = false;
    ProfileList list;
    std::vector<uint8_t> bytes;
    if (!ReadAll(root / kListFile, bytes, 0x10000) || !ParseListRecord(bytes, list)) {
        bad = true;
        SetDefaultsOnCorruptedProfile();
    } else {
        m_saveState = list.saveState;
        m_ironMan = list.ironMan;
    }
    // the profiles themselves: the list's order first, then any other profile folder (copied in) by name
    auto profiles = ReadProfileFolders(root, &bad);
    int found = 0;
    for (const auto& name : list.names)
        for (auto it = profiles.begin(); it != profiles.end(); ++it)
            if (!CompareNoCase(name.c_str(), it->name)) {
                if (found < kMax) m_profiles[found++] = *it;
                profiles.erase(it);
                break;
            }
    for (const auto& p : profiles) {
        if (found >= kMax) {
            bad = true;
            break;
        }
        m_profiles[found++] = p;
    }
    m_count = found;
    m_current = 0;  // (LAB_00167460: the profile files decide; the current one is reset)
    MMI::BootLog("profiles: ReadProfileInfo: %d profiles%s", found, bad ? " (bad files)" : "");
    if (!bad) {
        UIMessageBox(CalcStrCRC("menu.General.LoadSuccess"), 0, 0x20);
        MMI_ProcessMenu(0x14);
        UIMessageBoxClose();
        if (FirstProfileSelected && m_count > 0) SetGameOptions(m_profiles[m_current].options);
        corrupt = false;
        return true;
    }
    UIMessageBox(CalcStrCRC("menu.Error.LoadFail"), CalcStrCRC("menu.Error.LoadFailB"), 0x6c, DoRetry, DoReturn);
    ProcessMenuAndWait(true);
    UIMessageBoxClose();
    return true;
}

void CProfileManager::SetCurrentGameOptions(const CGameOptions& o, const COnlineOptions& on) {
    if (m_current >= 0 && m_current < kMax) m_profiles[m_current].online = on;
    SetCurrentGameOptions(o);
}

// SaveOptions (0x1c95a0) retains the active online settings. Ordinary
// options pages change only the game options in the selected profile.
void CProfileManager::SetCurrentGameOptions(const CGameOptions& o) {
    if (m_current >= 0 && m_current < kMax) m_profiles[m_current].options = o;
    if (WriteFlag) {
        extern void SaveProfileWithPrompt(uint32_t header);
        SaveProfileWithPrompt(CalcStrCRC("menu.Shell.Profile.SaveProfile"));
    }
    SetGameOptions(o);
}

void CProfileManager::GetCurrentGameOptions(CGameOptions* o, COnlineOptions* on) const {
    *o = m_profiles[m_current].options;
    *on = m_profiles[m_current].online;
}

// ---- cross-save bundles ----
// Kind 3, version 1: u8 name length, the profile name, u32 file count, then per file u16 name length, the file
// name as stored in the profile's folder, u32 size, the bytes. The first file is Profile-Settings. Only the
// profile's own files travel (its record, checkpoints and replays), never the device's settings (fsw.ini).
namespace {
constexpr uint16_t kBundleVersion = 1;
constexpr size_t kBundleFiles = 4096;

bool BundleFileName(const std::string& name) {
    if (name == kProfileFile) return true;
    if (name.empty() || name.size() > 0x200 || EncodeName(DecodeName(name)) != name || name.ends_with(".tmp") ||
        name.find('.') == 0)
        return false;
    return name.starts_with("Solo-") || name.starts_with("Training-") ||
           (name.starts_with("Replay-") && IsReplayName(DecodeName(name)));
}

int64_t UnixTime(fs::file_time_type t) {
    using namespace std::chrono;
    const auto sys = system_clock::now() + duration_cast<system_clock::duration>(t - fs::file_time_type::clock::now());
    return duration_cast<seconds>(sys.time_since_epoch()).count();
}

struct BundleFile {
    std::string name;
    std::vector<uint8_t> data;
};

bool ParseBundle(const std::vector<uint8_t>& bytes, CProfile& profile, std::vector<BundleFile>* files, size_t* count) {
    std::vector<uint8_t> p;
    if (!Unwrap(bytes, Kind::Bundle, p) || p.empty() || p[0] == 0 || p[0] > 0xf || p.size() < size_t(1 + p[0] + 4))
        return false;
    size_t at = 1 + p[0];
    const uint32_t n = Get32(p.data() + at);
    at += 4;
    if (n == 0 || n > kBundleFiles) return false;
    bool haveRecord = false;
    for (uint32_t i = 0; i < n; ++i) {
        if (p.size() - at < 2) return false;
        const size_t len = size_t(p[at] | p[at + 1] << 8);
        at += 2;
        if (p.size() - at < len + 4) return false;
        std::string name(reinterpret_cast<const char*>(p.data() + at), len);
        at += len;
        const uint32_t size = Get32(p.data() + at);
        at += 4;
        if (!BundleFileName(name) || size > kSaveCapacity || p.size() - at < size) return false;
        std::vector<uint8_t> data(p.begin() + long(at), p.begin() + long(at + size));
        at += size;
        if (name == kProfileFile) {
            if (i != 0 || !ParseProfileRecord(data, profile)) return false;
            haveRecord = true;
            if (EncodeName(profile.name) != EncodeName(std::string(reinterpret_cast<const char*>(p.data() + 1), p[0])))
                return false;
        } else if (!haveRecord) {
            return false;
        }
        if (files) files->push_back({std::move(name), std::move(data)});
    }
    if (count) *count = n;
    return haveRecord && at == p.size();
}
}  // namespace

int64_t CProfileManager::NewestFile(const char* name) {
    int64_t newest = 0;
    std::error_code ec;
    for (fs::directory_iterator it(ProfileDir(name), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code status;
        if (!fs::is_regular_file(it->symlink_status(status))) continue;
        const auto t = fs::last_write_time(it->path(), status);
        if (!status) newest = std::max(newest, UnixTime(t));
    }
    return newest;
}

std::vector<uint8_t> CProfileManager::PackProfile(int i, int64_t* newest) const {
    if (i < 0 || i >= m_count) return {};
    const CProfile& prof = m_profiles[i];
    const auto dir = ProfileDir(prof.name);
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code status;
        auto name = fsw::pathToUtf8(it->path().filename());
        if (fs::is_regular_file(it->symlink_status(status)) && name != kProfileFile && BundleFileName(name))
            names.push_back(std::move(name));
    }
    if (ec || names.size() + 1 > kBundleFiles) return {};
    std::sort(names.begin(), names.end());
    std::vector<uint8_t> p;
    const auto nameLen = std::strlen(prof.name);
    p.push_back(uint8_t(nameLen));
    p.insert(p.end(), prof.name, prof.name + nameLen);
    p.resize(p.size() + 4);
    Put32(p.data() + p.size() - 4, uint32_t(names.size() + 1));
    auto add = [&](const std::string& name, const std::vector<uint8_t>& data) {
        p.push_back(uint8_t(name.size()));
        p.push_back(uint8_t(name.size() >> 8));
        p.insert(p.end(), name.begin(), name.end());
        p.resize(p.size() + 4);
        Put32(p.data() + p.size() - 4, uint32_t(data.size()));
        p.insert(p.end(), data.begin(), data.end());
    };
    add(kProfileFile, ProfileRecord(prof));  // the record as it is now, saved or not
    for (const auto& name : names) {
        std::vector<uint8_t> data;
        if (!ReadAll(dir / fsw::pathFromUtf8(name), data, kSaveCapacity)) return {};
        add(name, data);
    }
    if (newest) *newest = NewestFile(prof.name);
    return Wrap(Kind::Bundle, kBundleVersion, p);
}

bool CProfileManager::PeekBundle(const std::vector<uint8_t>& bundle, CProfile* profile, size_t* files) {
    CProfile p;
    if (!ParseBundle(bundle, p, nullptr, files)) return false;
    if (profile) *profile = p;
    return true;
}

int CProfileManager::InstallProfile(const std::vector<uint8_t>& bundle) {
    CProfile prof;
    std::vector<BundleFile> files;
    if (!ParseBundle(bundle, prof, &files, nullptr)) return -1;
    int index = FindProfile(prof.name);
    if (index < 0 && m_count >= kMax) return -2;
    const fs::path root = SaveRoot();
    const auto target = ProfileDir(prof.name);
    const auto stage = root / kProfilesDir / fsw::pathFromUtf8("." + EncodeName(prof.name) + ".download");
    std::error_code ec;
    fs::remove_all(stage, ec);
    for (const auto& f : files)
        if (!GameSave(stage / fsw::pathFromUtf8(f.name), f.data.data(), f.data.size())) {
            fs::remove_all(stage, ec);
            return -1;
        }
    fs::path backup;
    // the local profile of that name (names match without case: its folder may be spelt differently)
    const fs::path local = index >= 0 ? ProfileDir(m_profiles[index].name) : target;
    if (fs::exists(local, ec)) {
        // the local profile is kept: Backup/<name> <date and time>
        char stamp[32];
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        std::strftime(stamp, sizeof stamp, " %Y-%m-%d %H%M%S", &tm);
        backup = FreshBackup(root, fsw::pathToUtf8(local.filename()) + stamp);
        fs::create_directories(backup.parent_path(), ec);
        fs::rename(local, backup, ec);
        if (ec) {
            MMI::BootLog("profiles: cannot back up %s: %s", prof.name, ec.message().c_str());
            fs::remove_all(stage, ec);
            return -1;
        }
        MMI::BootLog("profiles: %s backed up to %s", prof.name, fsw::pathToUtf8(backup).c_str());
    }
    fs::rename(stage, target, ec);
    if (ec) {
        MMI::BootLog("profiles: cannot install %s: %s", prof.name, ec.message().c_str());
        std::error_code ignored;
        fs::remove_all(stage, ignored);
        if (!backup.empty()) fs::rename(backup, local, ignored);  // the local profile back in place
        return -1;
    }
    if (index < 0) index = m_count++;
    m_profiles[index] = prof;
    m_current = index;
    WriteProfileInfo(false);
    MMI::BootLog("profiles: %s installed from a cross-save bundle (%zu files)", prof.name, files.size());
    return index;
}

// CSaveManager::Update 0x1abcc8 classifies by case-sensitive substring,
// in this order. CMemcardManager::UpdateUserSavedFileList 0x1ae778
// forwards type 3 to AddToUserSaveList 0x1ad520 with the full name.
// The names are the files' (decoded) names in the profile's folder.
bool CLoadSaveManager::ScanReplays(const char* profile) {
    m_names.clear();
    m_dir.clear();
    if (!profile || !*profile) return false;
    m_dir = CProfileManager::ProfileDir(profile);
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(m_dir, ec))) return false;
    for (fs::directory_iterator it(m_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code status;
        if (!fs::is_regular_file(it->symlink_status(status))) {
            if (status) return false;
            continue;
        }
        const auto file = fsw::pathToUtf8(it->path().filename());
        auto name = DecodeName(file);
        if (IsReplayName(name) && EncodeName(name) == file) m_names.push_back(std::move(name));
    }
    return !ec;
}

void CLoadSaveManager::UpdateUserSavedFileList(const char* profile) {
    if (!ScanReplays(profile)) m_names.clear();
    // Use the same deterministic order on every platform.
    std::sort(m_names.begin(), m_names.end());
    if (m_names.size() > kMaxUserReplays) m_names.resize(kMaxUserReplays);
}

// CheckReplayName 0x1cfb18 (PC 0x101a5fe0), ReplayExists 0x1ad8e0 (PC 0x1033f8d0) and SaveReplay 0x1cf828.
// Scan again on confirmation; only the same name (case-insensitive: one file on every system) is replaced.
CLoadSaveManager::SaveResult CLoadSaveManager::SaveUserReplay(
    const char* profile, const std::string& name, const CLoadSaveFile& file, bool overwrite) {
    if (!name.starts_with("Replay-") || !IsReplayName(name) || name.size() > 0x80 ||
        name.find_first_of("/\\:") != std::string::npos || name.find('\0') != std::string::npos)
        return SaveResult::Failed;
    CLoadSaveManager current;
    if (!current.ScanReplays(profile)) {
        // a profile that was never saved has no folder yet
        std::error_code ec;
        if (!profile || !*profile || fs::exists(CProfileManager::ProfileDir(profile), ec)) return SaveResult::Failed;
        current.m_dir = CProfileManager::ProfileDir(profile);
    }
    const auto same = std::find_if(current.m_names.begin(), current.m_names.end(),
                                   [&](const std::string& n) { return !CompareNoCase(n.c_str(), name.c_str()); });
    if (same == current.m_names.end() && current.m_names.size() >= kMaxUserReplays) return SaveResult::Full;
    if (!overwrite && same != current.m_names.end()) return SaveResult::ConfirmOverwrite;
    const auto data = file.EncodeReplay();
    if (data.empty()) return SaveResult::Failed;
    const auto path = current.m_dir / fsw::pathFromUtf8(EncodeName(same != current.m_names.end() ? *same : name));
    std::error_code ec;
    auto tmp = path;
    tmp += ".tmp";
    if (fs::symlink_status(tmp, ec).type() != fs::file_type::not_found) return SaveResult::Failed;
    const auto type = fs::symlink_status(path, ec).type();
    if (type != fs::file_type::not_found && type != fs::file_type::regular) return SaveResult::Failed;
    if (!GameSave(path, data.data(), data.size())) {
        fs::remove(tmp, ec);
        return SaveResult::Failed;
    }
    // a new spelling of the same name takes the new one
    if (same != current.m_names.end() && *same != name) {
        const auto renamed = current.m_dir / fsw::pathFromUtf8(EncodeName(name));
        fs::rename(path, renamed, ec);
    }
    UpdateUserSavedFileList(profile);
    return SaveResult::Saved;
}

// Only use a name from the displayed snapshot, even if the directory
// order changed while the confirmation was open.
fs::path CLoadSaveManager::UserFile(const char* profile, int index) const {
    if (!profile || !*profile || index < 0 || size_t(index) >= m_names.size() ||
        m_dir != CProfileManager::ProfileDir(profile)) return {};
    std::error_code ec;
    const auto file = m_dir / fsw::pathFromUtf8(EncodeName(m_names[index]));
    if (!fs::is_directory(fs::symlink_status(m_dir, ec)) ||
        !fs::is_regular_file(fs::symlink_status(file, ec))) return {};
    return file;
}

// DeleteUserSave 0x1ad790
bool CLoadSaveManager::DeleteUserSave(const char* profile, int index) {
    const auto file = UserFile(profile, index);
    std::error_code ec;
    if (file.empty() || !fs::remove(file, ec)) return false;
    m_names.erase(m_names.begin() + index);
    return true;
}

namespace {
constexpr size_t kFixedHeaderBytes = (16 + 7 * 32 + 8 + 2 + 7) / 8;
}  // namespace

// WriteToHeaderStream 0x1aba38 and Write 0x1aa488. The replay
// catalogue only exports files with the replay bit set.
std::vector<uint8_t> CLoadSaveFile::EncodeReplay() const {
    if (replay.empty() || replay.size() > kReplayCapacity) return {};
    const auto* end = std::find(profile, profile + sizeof profile, '\0');
    if (end == profile + sizeof profile || (!hasSave && !save.empty())) return {};
    CBitStream header(kFixedHeaderBytes + (end - profile));
    header.WriteBits(headerFlag, 16);
    header.WriteBits(missionCRC, 32);
    header.WriteBits(pakCRC, 32);
    header.WriteBits(trainingNo, 32);
    header.WriteString(profile);
    header.WriteBits(difficulty, 32);
    header.WriteBits(savePointId, 32);
    header.WriteBits(savePointNameCRC, 32);
    header.WriteBit(true);
    header.WriteBit(hasSave || !replayStart.empty());
    header.WriteBits(uint32_t(downloadableIndex), 32);

    const auto& data = header.Data();
    std::vector<uint8_t> file(12);
    Put32(file.data(), kSaveMagic);
    Put32(file.data() + 4, uint32_t(data.size()));
    Put32(file.data() + 8, CalcCRC(data.data(), data.size()));
    file.insert(file.end(), data.begin(), data.end());
    size_t total = data.size();
    auto append = [&](const std::vector<uint8_t>& stream) {
        if (stream.size() > kSaveCapacity) return false;
        // CBitStream starts zeroed and SeekByte advances to capacity.
        const size_t stored = stream.size() + (stream.size() + 999) / 1000 + 12;
        const size_t at = file.size();
        if (at + 12 + stored + 4 > kSaveCapacity) return false;
        file.resize(at + 12 + stored);
        Put32(file.data() + at, uint32_t(stream.size()));
        Put32(file.data() + at + 4, CalcCRC(stream.data(), stream.size()));
        Put32(file.data() + at + 8, uint32_t(stored));
        std::copy(stream.begin(), stream.end(), file.begin() + at + 12);
        total += stored;
        return true;
    };
    if (!replayStart.empty()) {
        // Native snapshots are text. Keep both ends of the recording in
        // the CRC-protected save stream, even when the same slot is reused.
        if (save.size() > 65536 || replayStart.size() > 65536 ||
            std::find(save.begin(), save.end(), 0) != save.end() || replayStart.find('\0') != std::string::npos) return {};
        auto snapshots = save;
        snapshots.push_back(0);
        snapshots.insert(snapshots.end(), kReplayOrigin, kReplayOrigin + sizeof(kReplayOrigin) - 1);
        snapshots.insert(snapshots.end(), replayStart.begin(), replayStart.end());
        if (!append(snapshots)) return {};
    } else if (hasSave && !append(save)) return {};
    if (!append(replay)) return {};
    file.resize(file.size() + 4);
    Put32(file.data() + file.size() - 4, uint32_t(total));
    return file;
}

// CLoadSaveFile::Open 0x1a9478, restricted to entries with a replay.
bool CLoadSaveManager::OpenUserReplay(const char* profile, int index, CLoadSaveFile& out) const {
    const auto file = UserFile(profile, index);
    if (file.empty()) return false;
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size < 12 || size > kSaveCapacity) return false;  // Write staging capacity
    std::vector<uint8_t> bytes(size);
    return GameLoad(file, bytes.data(), bytes.size()) && DecodeReplay(bytes, out, false);
}

bool CLoadSaveManager::DecodeUserReplay(const std::vector<uint8_t>& bytes, CLoadSaveFile& out) {
    return bytes.size() <= kReplayCapacity && DecodeReplay(bytes, out, false);
}

namespace {
bool DecodeReplay(const std::vector<uint8_t>& bytes, CLoadSaveFile& out, bool checkpoint) {
    const auto size = bytes.size();
    if (size < 12 || Get32(bytes.data()) != kSaveMagic) return false;
    const uint32_t length = Get32(bytes.data() + 4);
    const auto* header = bytes.data() + 12;
    // SetHeaderFromStream 0x1ab908: 16 + 7*32 + 8 + 2 bits plus
    // the string bytes. The length byte follows the first three words.
    if (length > size - 12 || length < kFixedHeaderBytes || length < kFixedHeaderBytes + header[14] ||
        CalcCRC(header, length) != Get32(bytes.data() + 8)) return false;
    CBitStream bits(length);
    std::copy_n(header, length, bits.Data().begin());
    CLoadSaveFile parsed;
    parsed.headerFlag = bits.ReadBits(16) != 0;
    parsed.missionCRC = bits.Read32Bits();
    parsed.pakCRC = bits.Read32Bits();
    parsed.trainingNo = bits.Read32Bits();
    bits.ReadString(parsed.profile, sizeof parsed.profile);
    parsed.difficulty = bits.Read32Bits();
    parsed.savePointId = bits.Read32Bits();
    parsed.savePointNameCRC = bits.Read32Bits();
    if (!bits.ReadBit()) return false;
    parsed.hasSave = bits.ReadBit();
    parsed.downloadableIndex = int32_t(bits.Read32Bits());

    size_t offset = 12 + length;
    auto readStream = [&](std::vector<uint8_t>& stream, size_t limit) {
        if (size - offset < 12) return false;
        const auto* p = bytes.data() + offset;
        const uint32_t raw = Get32(p), crc = Get32(p + 4), stored = Get32(p + 8);
        offset += 12;
        if (raw > limit || raw > stored || stored > size - offset || CalcCRC(p + 12, raw) != crc) return false;
        stream.assign(p + 12, p + 12 + raw);
        offset += stored;  // padding excluded from CRC
        return true;
    };
    if (parsed.hasSave && !readStream(parsed.save, kSaveCapacity)) return false;
    if (parsed.hasSave) {
        const auto split = std::find(parsed.save.begin(), parsed.save.end(), 0);
        if ((checkpoint || split == parsed.save.begin()) && parsed.save.end() - split >= std::ptrdiff_t(sizeof(kReplayOrigin)) &&
            std::equal(kReplayOrigin, kReplayOrigin + sizeof(kReplayOrigin) - 1, split + 1)) {
            parsed.replayStart.assign(split + sizeof(kReplayOrigin), parsed.save.end());
            if (parsed.replayStart.empty() || parsed.replayStart.size() > 65536 ||
                parsed.replayStart.find('\0') != std::string::npos) return false;
            parsed.save.erase(split, parsed.save.end());
            parsed.hasSave = !parsed.save.empty();
        }
    }
    // Open consumes the trailing total without comparing its value.
    if (!readStream(parsed.replay, CLoadSaveFile::kReplayCapacity) || parsed.replay.empty() ||
        size - offset < 4) {
        // Each stream has its own CRC. Preserve a good checkpoint even
        // when the optional recording was truncated or damaged.
        if (!checkpoint || !parsed.hasSave) return false;
        parsed.replay.clear();
    }
    out = std::move(parsed);
    return true;
}
}  // namespace
