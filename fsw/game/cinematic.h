#pragma once
// The cinematics (C:/FSW/FSW/Cinematics, SLES_531.14): the lesson's instructor lines are one-row cinematics.
//   CCinematicManager::CacheCinFiles 0x17db48: "Cinemati\common.CIN" (true: +0x8c table, +0x9c file, +0xa4 texts) or
//     the level's "Cinemati\<name>.CIN" ("training" -> "train", "Chapter" -> "chap", "Epilogue" -> "DL"; +0x94 / +0xa0
//     / +0xac). CIN: u32 version 1, u32 offset of a name list (u32 length + bytes, up to a 0 length), at +8 u32 count,
//     count x 32-byte entries {+0 name CRC (CalcStrCRC), +4 offset, +8 size of the CSV text, +0xc size of the
//     animation data after it, +0x10 / +0x14 / +0x18 / +0x1c the soldier / civilian animation lists (filled at load)}.
//   StartCinematic 0x17e520: (nothing playing: +0x51 bit 0) a " : n" name picks a random variant; the table is the
//     level's unless +0x69 (Setup 0x17f000 sets it, Lesson1::DoIntro clears it) and not param 7; CCinematic::Load
//     0x17a6b8 of the CSV, +0x64 = the CRC, CCinematic::Play 0x17b320, SetCineractiveMode 0x17e928 (+0x50). While one
//     plays: queued (param 8, AddToQueue 0x17e480) or, with +0x52, the playing one killed and this one first.
//   Update 0x17f118: CCinematic::Update 0x17b480; when it completes: cineractive mode off, the next queued one.
//   IsDone 0x17f090 (the playing CRC: +0x51 bit 0; a queued one: false; anything else: true).
//   CCinematic::Update (the elements of the next block: a row's col 4 "block.sub"; the block counter +0x34 advances
//     one per Update until it reaches the row's block, then +0x58 counts the sub delay): a speech row plays
//     "Speech::" + lower("VO_<actor>_<sound>") (CAIOrator::BuildCueName 0x2a0030 without a soldier) through
//     CSoundEngine::PlayControlled and waits its length (+0x2c, minus dt per Update; the subtitle with
//     CHUDSubtitleManager::AddSubtitle("Subtitles.Report", GetSubtitleText(sound index), length)); a "SOUND" row plays
//     its cue; when the time is out and no row is left: +0x50 |= 0x100 (done), MCinematicComplete.
// Chapter 1 uses embedded animation records, movement to world locators and civilian posture changes.
// MOVE_AID waits for the pickup. MOVE_DROP schedules a separate soldier action.
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "scene/anim.h"
#include "scene/scene_math.h"

class CSoundController;

namespace fsw::game {

class CAISoldier;
class CAITeam;
class CHuman;
class ZeroWorld;

struct CinEntry {
    uint32_t crc = 0;
    uint32_t offset = 0, size = 0, animSize = 0;
    std::vector<scene::Animation> animations;
    std::vector<scene::Animation> civilianAnimations;
    struct IdleRule { uint32_t key, base, enter, exit, flags; };
    struct TriggerRule { uint32_t key, from, to; };
    std::vector<IdleRule> soldierIdles, civilianIdles;
    std::vector<TriggerRule> soldierTriggers, civilianTriggers;
    bool QueueAnimation(CHuman& body, const char* name) const;
    std::string csv;  // the cinematic's text (without its trailing NUL)
};
struct CinFile {
    uint32_t version = 0;
    std::vector<std::string> names;  // the name list
    std::vector<CinEntry> entries;
};
// Parses a CIN file; false (and error) when it is not a version 1 file or an entry runs past the end.
bool ParseCin(const uint8_t* data, size_t size, CinFile* out, std::string* error = nullptr, bool pc = false);
// CCSVParser::InitFromBuffer: rows split at '\n' ('\r' dropped), columns at ','; an empty row stays (empty vector)
std::vector<std::vector<std::string>> ParseCsv(const std::string& text);
// CAIOrator::BuildCueName(null soldier): "Speech::" + lower("VO_<actor>_<sound>")
std::string SpeechCueName(const std::string& actor, const std::string& sound);

struct CinemaElement {  // CCinemaElement (0x390)
    enum class Control { None, Pause, NormalMode, CinemaMode, Trigger, Shake };
    Control control = Control::None;
    enum class Marker { None, Begin, End };
    Marker marker = Marker::None;  // +0x324 (col 5)
    std::optional<int> trackNode;  // +0x320 present, +0x31c root node (-1 clears the target)
    std::string sound;   // +0 (col 3)
    std::string anim;    // (col 2)
    std::string actor;   // +0x10c (col 1, lower case)
    uint32_t wildcard = 0;  // actor selector at +0x80
    bool useOtherActor = false;  // '&' at +0x38c
    int block = 0;       // +0x18c (col 4's integer part)
    float sub = 0;       // +400 (col 4's tenths)
    std::string cameraView, cameraReference, cameraFollow; // cols 6–8, for actor-relative shots
    std::optional<float> zoom, zoomTime, height, tilt;     // cols 9–12
    struct FixedCamera {
        scene::Vec3 position, lookAt;  // cols 7–9 and 11–13 after POS
        float rate = 1.0f, zoom = 0.0f, zoomTime = 0.0f;  // cols 14–16
    };
    std::optional<FixedCamera> fixedCamera;
    // a SHAKE row (CCinematic::Load 0x17a6b8: cols 2 and 3): +0x384 the level (-1: no shake), +0x388 the time
    float shake = -1.0f, shakeTime = 0.0f;
};

// StartCinematic 0x17e520 arguments 9 through 11 travel with the queued request.
struct CinemaPlayFlags {
    bool skipTeamLock = false;
    bool resetCamera = true;
    bool interruptible = false;
};

class CCinematicManager {
public:
    static CCinematicManager* Get();
    void Reset();
    bool Setup();  // 0x17f000
    // 0x17db48: the level's file (`level` the CSettings level name, e.g. "training1") or common.CIN
    bool CacheCinFiles(bool common, const char* level = nullptr);
    bool CacheCinData(bool common, const uint8_t* data, size_t size, bool pc = false);  // (tests: a CIN from memory)
    // invincibleCast: the last parameter of 0x17e520 (+0x68; every caller passes true but LessonBase::PlayCinema)
    bool StartCinematic(CAISoldier* actor, uint32_t crc, bool placeCast = false, bool cineractive = false,
                        CAISoldier* other = nullptr, float timeScale = 1.0f, bool p7 = false, bool queue = false,
                        bool invincibleCast = true, CinemaPlayFlags flags = {});
    void Update(float dt);
    bool IsPaused(uint32_t crc = 0) const { return m_paused && (!crc || current == crc); }
    void Continue() { m_resume = true; }  // 0x17f4a8
    // CCinematic::Kill 0x17d890 and the kill branch of Update 0x17b480: a killable scene (+0x52) returns its
    // cast to the kneeling idle (CAISoldier::SetStopPosture(2, false, true)) before it completes
    void Kill();
    bool IsDone(uint32_t crc) const;
    bool IsDone() const { return done; }
    bool ControlsCamera() const { return m_cameraChanged || cineractive; }
    bool Cineractive() const { return cineractive; }
    // A scene that has taken the HUD keeps the reactions of the player's teams locked until SetCineractiveMode 0x17e928
    // opens them at its end
    bool HoldsReactions(const CAITeam* team) const;
    const CAISoldier* CurrentActor() const { return done ? nullptr : m_actor; }  // +0x14
    uint32_t Current() const { return current; }
    int Block() const { return m_block; }  // +0x34
    std::vector<scene::Animation*> SoldierClips();
    // CSoldier::s_CustomAnims 0x7119c4: StartCinematic 0x17e520 loads the started entry's soldier animations
    // (CSoldier::LoadAnimations 0x10b668, only when the entry has animation data) and Update 0x17f118 frees them
    // (FreeAnimations 0x10b958) when that cinematic completes; null otherwise
    const std::vector<scene::Animation>* CustomAnims(bool civilian = false) const {
        if (done || !m_entry || !m_entry->animSize) return nullptr;
        return civilian ? &m_entry->civilianAnimations : &m_entry->animations;
    }
    const CinFile& Table(bool common) const { return common ? m_common : m_level; }
    void FreeCinFiles() { m_common = {}, m_level = {}; }  // FreeLevel: the level's memory goes

    bool cineractive = false;  // +0x50 byte (SetCineractiveMode)
    bool done = true;          // +0x51 bit 0 (the constructor sets it)
    bool killOnStart = false;  // +0x52
    // +0x3d: CCinematic::Play 0x17b320 sets it for a slowed (time scale < 1) scene about a downed actor;
    // CAIManager::Update 0x299ed0 skips the AI while it is set, Update 0x17f118 clears it at the end
    bool slowMotion = false;
    uint32_t current = 0;      // +0x64
    // +0x68: SetCineractiveMode makes the squad's role characters invincible for a cineractive scene (and mortal
    // again when it ends) unless the scene is slowed (+0x3d)
    bool invincibleCast = false;
    bool useCommon = true;     // +0x69
    // the last speech line played (for the logs and the tests): its cue and length
    std::string lastCue;
    float lastLength = 0;

private:
    bool Load(const std::string& csv, bool placeCast, ZeroWorld* world);
    void UpdateCinematic(float dt);
    void SetCineractiveMode(bool on);
    void ApplyCamera(const CinemaElement& element);
    void ResetCamera(bool restoreView);
    void Complete();
    CinFile m_common, m_level;
    std::vector<CinemaElement> m_elements;  // the rows still to play (+0x10 on)
    bool m_paused = false, m_resume = false;  // +0x3a, +0x3b
    bool m_killRequested = false;             // +0x3c
    size_t m_next = 0;
    float m_timeLeft = 0;  // +0x2c
    int m_block = 0;       // +0x34
    float m_subTime = 0;   // +0x58
    bool m_skipToEnd = false;   // +0x50 bit 9
    bool m_subWaiting = false;  // +0x54
    bool m_firstCameraTarget = true;
    bool m_resetCamera = false;   // Play +0x3f
    bool m_hasCamera = false;     // Load +0x40
    bool m_cameraChanged = false;
    bool m_cameraRetargeted = false;
    bool m_fixedCamera = false;
    float m_cameraHeight = 0.0f, m_cameraTilt = 0.0f;
    std::shared_ptr<CSoundController> m_ctrl;
    CAISoldier* m_actor = nullptr;
    CAISoldier* m_otherActor = nullptr;
    const CinEntry* m_entry = nullptr;
    struct Aid { CAISoldier* helper; CAISoldier* patient; };
    std::vector<Aid> m_aid;
    std::vector<CAISoldier*> m_blockActors;
    std::vector<std::pair<CAISoldier*, std::string>> m_arrivals;  // CinemaSoldier +4, movement suffix
    std::vector<CAISoldier*> m_blockSpeakers;
    std::vector<CAISoldier*> m_cast;  // +0x1c (AddToSoldierList)
    // CCinematic +0x24: the soldiers the loaded scene's rows name (Load 0x17a6b8 -> InsertSoldiersInCastList
    // 0x17b248); SetCineractiveMode 0x17e928 sets their +0x98 bits 34 and 16 to !on
    std::vector<CAISoldier*> m_namedCast;
    struct Queued {
        CAISoldier* actor;
        uint32_t crc;
        bool placeCast, cineractive;
        CAISoldier* other;
        float timeScale;
        bool p7;
        bool invincibleCast = true;
        CinemaPlayFlags flags;
    };
    std::vector<Queued> m_queue;  // +0x5c
};

}  // namespace fsw::game
