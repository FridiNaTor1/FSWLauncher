#pragma once
// FSW's sound engine (C:/FSW/FSW/Sound, SLES_531.14 0x15ee38..0x1658e8), ported on the MMI audio layer
// (engine/mmi/audio.h):
//   CSoundEngine::Get 0x1632c0 / CSoundEngine 0x163310 / Setup 0x163500 (80 CBOLTSoundSource, 16 2D + 80 3D
//     CSoundSource), LoadMMASoundBanks 0x164510 (Bolt/fswaudio.blt with its audio loaders, then each bank's .mma and
//     every AudioSample member of its FSWAUDIO group: MMIAUDIO_group_lookup_tab 0x4fc338), AddSoundBank 0x164720 /
//     FindSoundBank 0x1648b8 / mmiaFindSoundBank 0x1613a8 (the bank of a cue: InvertCRC's "Bank::" prefix),
//     Play 0x164df0 / PlayControlled* 0x164e40.. / InternalPlayControlled 0x164ed0 / mmiaPlay 0x162788 /
//     mmiaPlay2 0x1627d0 (the cue's record, a variant, a sample per track, a free CBOLTSoundSource),
//     mmiaGoodToPlay 0x161e90, mmiaGetSuitableCue 0x161550, mmiaGetTrackFromCRC 0x161b80,
//     mmiaGetTrackFromParameter 0x161a40, mmiaHasInteractiveMusicChanged 0x161438,
//     mmiaHasParameterChangedTrack 0x1619a8, mmiaModifyVolumes 0x162618 (category volumes),
//     SetCategoryVolume 0x163b30 / GetCategoryVolume 0x163f38 / UpdateCategories 0x1640b8 / CalcLogVolume 0x163490,
//     Pause 0x163850 / Resume 0x1639c0, SetVariable 0x163820, Update 0x163f70, UpdateControllers 0x1641c0,
//     mmiaUpdateBOLTSoundSources 0x160028, mmiaStopAllSounds 0x161288, mmiaStopAllBOLTSources 0x1611c0,
//     mmiaStopAllControllersBOLTSources 0x1610d8, CheckCueExistance 0x164e20
//   CBOLTSoundSource 0x15fe98 / mmiaResetBOLTSoundSource 0x15ff48 / mmiaUpdateBOLTSoundSource 0x1600c0
//   CSoundController 0x165778 (Play 0x165860, Stop 0x1658a8, Update 0x1658e0, SetParameter 0x165800)
//   CInteractiveMusic 0x15fb10.. (Init / Play / Stop / Update)
//   CUIFunctionHelper::AdjustSoundLevel 0x1c7d40 / AdjustMusicLevel 0x1c7db0 / AdjustSpeechLevel 0x1c7df8
// Positional voice uses SetListener 0x163768 and the stereo branch of CBOLTSoundSource::mmiaSetVolume3D 0x160a20.
// The notification list remains open.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "mmi/audio.h"
#include "sound/xact.h"
#include "scene/scene_math.h"
#include "import/ps2/mma.h"

namespace MMI {
extern BOLTLib* fswaudio_Ptr;  // 0x531130
extern BOLTLib* mmivideo_Ptr;  // 0x70f674 (fsw/main/boot.cpp)
}

// Category volumes (gfMMIAVolumeEffects / Music / Speech / UI, 0x5270b4..): 1.0 until SetCategoryVolume.
extern float gfMMIAVolumeEffects, gfMMIAVolumeMusic, gfMMIAVolumeSpeech, gfMMIAVolumeUI;

class CSoundController;

// What a CSoundSource gives the player (the fields CBOLTSoundSource and mmiaPlay2 touch) and the engine's pool
// (CSoundSource 0x165180 / Reset 0x165238 / Update 0x1655b8). A pooled source is shared between the engine's lists and
// its holders: the original's reference count is the shared_ptr's use count (the engine's list holds one).
struct CSoundSource {
    explicit CSoundSource(bool positional = false) : is3D(positional) { Reset(); }
    // Reset 0x165238 (ActivateSource): the fields it clears (the parameter +0x88.. stays)
    void Reset();
    fsw::scene::Vec3 position{};  // +0x50 (the local matrix' translation; GetTemp3DSource sets it)
    int waiting = 0;          // +0x80 Get3DSource sets 1, mmiaPlay2 clears it when a BOLT source takes the sound
    bool dirty84 = false;     // +0x84
    bool finished = false;    // +0x85 set when its sound ends (when +0x86)
    bool notify = false;      // +0x86
    bool inUse = false;       // +0x87 in the engine's active list (ActivateSource; UpdateSources clears it)
    uint32_t paramCRC = 0;    // +0x88 SetParameter's name
    float paramValue = 0;     // +0x8c
    uint32_t paramTrack = 0;  // +0x90
    bool dirtyBC = false;     // +0xbc
    fsw::scene::Vec3 velocity{};  // +0xc0
    void SetVelocity(const fsw::scene::Vec3& v);  // 0x165340
    bool volumeChanged = false;  // +0xcc
    float volume = 0;         // +0xd0
    bool is3D = false;        // +0xe5 (the constructor's flag: the pool's 3D sources)
    float age = 0;            // +0xe8 the time UpdateSources has kept it active
};

class CBOLTSoundSource {
public:
    static constexpr int kTracks = 6;
    std::unique_ptr<fsw::xact::Playback> playback;
    CBOLTSoundSource() { mmiaResetBOLTSoundSource(false); }
    void mmiaResetBOLTSoundSource(bool);
    bool mmiaUpdateBOLTSoundSource(float dt);
    std::array<float, 2> StereoGains(const fsw::scene::Vec3& position, const fsw::scene::Mat4& listener) const;
    void UpdateTrackVolume(int track);

    int count = 0;                    // +0x80 tracks in use
    bool active = false;              // +0x84
    float stopTimer = 0;              // +0x88
    float delay[kTracks] = {};        // +0x8c
    uint32_t flags[kTracks] = {};     // +0xa4: 1 set up, 2 finished, 4 start delay, 8 endless loop, 0x10 delayed,
                                      //        0x20 fading out, 0x40 restart, 0x80 replay wait, 0x100 fade on stop
    int state[kTracks] = {};          // +0xbc: 1 to start, 2 playing
    int track[kTracks] = {};          // +0xd4
    uint32_t cueFlags = 0;            // +0xec
    bool is3D = false;                // +0xf0
    CSoundController* controller = nullptr;  // +0xf4
    CSoundSource* source = nullptr;   // +0xf8
    int handle[kTracks] = {};         // +0xfc
    MMI::AudioSample* sample[kTracks] = {};  // +0x114
    MMI::AudioSample streamInfo[kTracks];    // +0x12c (0x1c each)
    uint16_t sflags[kTracks] = {};    // +0x1d4
    uint32_t member[kTracks] = {};    // +0x1e0
    float length[kTracks] = {};       // +0x1f8
    int loops[kTracks] = {};          // +0x210
    int loopsDone[kTracks] = {};      // +0x228
    uint32_t soundIndex[kTracks] = {};  // +0x240
    int variant = 0;                  // +0x258
    float param5 = 0;                 // +0x25c
    bool param6 = false;              // +0x260
    float dist0 = 0, dist1 = 0, value = 0;  // +0x264 / +0x268 / +0x26c
    float volume = 0;                 // +0x28c
    float baseVolume = 0;             // +0x290
    float bankScale = 1;              // from `volume` to what a PC or Xbox bank's sound is played at
    uint32_t crc = 0;                 // +0x294
    float startDelay[kTracks] = {};   // +0x29c
    float played[kTracks] = {};       // +0x2b4
};

class CSoundController {
public:
    void Play();
    bool Stop(bool);
    bool SetParameter(const char* name, float value);
    uint32_t soundIndex = 0;          // +0x0c
    float length = 0;                 // +0x10
    CBOLTSoundSource* bolt = nullptr; // +0x14
    uint32_t crc = 0;                 // +0x1c
    float param = 0;                  // +0x20
    bool flag = false;                // +0x24
    CSoundSource* source = nullptr;   // +0x34
    std::shared_ptr<CSoundSource> ownedSource;
    std::optional<fsw::scene::Vec3> position;
};

class CSoundEngine {
public:
    enum Category { kSpeech = 0, kMusic = 1, kEffects = 2, kUI = 3, kAll = 0xff };
    static CSoundEngine* Get();
    static void Destroy();  // tests / tools

    void ResetForLevel();
    bool Setup();
    bool IsSetUp() const { return m_setUp; }
    bool LoadMMASoundBanks();
    // A PC / Xbox install's level imported from a PS2 install (import/pc/files.h, notes/ASSETS.md section 6): true
    // loads its PS2 sound banks (PS2/BOLT/FSWAUDIO.BLT, once) for the level's AddSoundBank calls and drops the last
    // level's PC cues, so a cue plays from the install's own audio where that has it (the map zoom's) and from the
    // PS2 banks otherwise; false (any other level) drops the PS2 banks again. Nothing on a PS2 install.
    bool UseImportedBanks(bool ps2Level);
    bool AddSoundBank(uint32_t crc);
    const mma::Bank* FindSoundBank(uint32_t crc) const;
    const mma::Bank* mmiaFindSoundBank(uint32_t cue) const;
    bool CheckCueExistance(uint32_t cue) const;
    // GetSourceLoad 0x164af8: the active CSoundSources (the list +0x14c) with the 3D flag (+0xe5), over 80
    float GetSourceLoad() const;
    // The CSoundSource pool. Setup 0x163500 puts 16 2D then 80 3D sources into the free list (+0x158).
    // Get3DSource 0x164c48 / Get2DSource 0x164d20: the first free source of that kind, moved to the active list
    // (ActivateSource 0x164948: Reset, +0x87 set; a 3D one also gets +0x80 = 1) and returned with a reference for the
    // caller; with none free a new positional source that joins neither list (never counted, never reused).
    // GetTemp3DSource 0x164b70: Get3DSource at `position` with +0x86 set, the caller's reference released (the port:
    // a pooled one is returned without a holder; a new one is only kept alive by what it plays, see PlayControlledAt).
    // UpdateSources 0x164300 (Update, before the BOLT sources): each active source's Update 0x1655b8; one that returns
    // 0 leaves for the free list's tail (+0x87 cleared). Update keeps a source that a holder still references, a
    // source not yet updated (+0xe8 == 0) and a notified source (+0x86) whose sound a BOLT source took (+0x80 == 0)
    // until that sound ends (+0x85); it drops it at once when +0x85 is set.
    std::shared_ptr<CSoundSource> Get3DSource();
    std::shared_ptr<CSoundSource> Get2DSource();
    std::shared_ptr<CSoundSource> GetTemp3DSource(const fsw::scene::Vec3& position);
    void UpdateSources(float dt);
    // CSoundSource::PlayControlled 0x165498: the cue on `source` (its position for a 3D cue)
    std::shared_ptr<CSoundController> PlayControlledOn(const std::shared_ptr<CSoundSource>& source, uint32_t cue,
                                                      float param = -1.0f, bool flag = true);
    // CSoundSource::PrepareControlled: the controller of the cue on `source` without playing it (CSoundController::Play
    // starts it, after SetParameter)
    std::shared_ptr<CSoundController> PrepareControlledOn(const std::shared_ptr<CSoundSource>& source, uint32_t cue,
                                                          float param = -1.0f, bool flag = true);
    // CSoundSource::Play 0x165400: the cue on `source`, no controller handed out
    bool PlayOn(const std::shared_ptr<CSoundSource>& source, uint32_t cue, float param = -1.0f, bool flag = true);
    size_t ActiveSources() const { return m_activeSources.size(); }
    size_t FreeSources() const { return m_freeSources.size(); }

    void Play(uint32_t cue, float param = -1.0f, bool flag = true);
    std::shared_ptr<CSoundController> PlayControlled(uint32_t cue, float param = -1.0f, bool flag = true);
    // GetTemp3DSource(position) + CSoundSource::PlayControlled(cue, param, true): the effects, impacts and one-off
    // positional sounds
    std::shared_ptr<CSoundController> PlayControlledAt(uint32_t cue, float param, const fsw::scene::Vec3& position);
    // Get3DSource + (parent / position) + CSoundSource::Play + ZeroUnknown::Release: the one-off sounds of
    // CPlanecrash::MakeFlame 0x134758, CTechnical::StartLTurn 0x121f98, CCinematic::Update's SOUND rows and the chapter
    // scripts. Not notified (+0x86 clear): Update 0x1655b8 keeps the source for its first update only (the parent's
    // reference is no holder: the threshold is 2 for a parented source), so GetSourceLoad counts it for two ticks while
    // the sound plays on at the position the source had then (CBOLTSoundSource::mmiaSetVolume3D reads the source's
    // world position, which only Update refreshes).
    std::shared_ptr<CSoundController> PlayOnReleased3DSource(uint32_t cue, float param,
                                                            const fsw::scene::Vec3& position);
    // A held source's world position (the original's parented source follows its object in Update 0x1655b8; the port's
    // holders move it themselves): the source's own and that of what plays on it.
    void MoveSource(CSoundSource& source, const fsw::scene::Vec3& position);
    std::shared_ptr<CSoundController> PlayControlledMultichannel(uint32_t cue, float param = -1.0f, bool flag = true);
    bool mmiaPlay(CSoundController* c, CSoundSource* s, CBOLTSoundSource* b, uint32_t cue, float param, bool flag);
    bool mmiaPlay2(CSoundController* c, CSoundSource* s, CBOLTSoundSource* b, uint32_t cue, float param, bool flag);

    fsw::scene::Vec3 ListenerPosition() const { return m_listener.Translation(); }
    void SetListener(const fsw::scene::Mat4& world) { m_listener = world; }
    void SetCategoryVolume(Category cat, float vol);
    float GetCategoryVolume(Category cat) const;
    void Pause(Category cat);
    void Resume(Category cat);
    bool SetVariable(int i, int v);
    int Variable(int i) const { return m_var[i & 1]; }
    bool Update(float dt);
    void mmiaStopAllSounds();
    void mmiaStopAllBOLTSources();
    void mmiaStopAllControllersBOLTSources(CSoundController* c);
    bool mmiaHasInteractiveMusicChanged(uint32_t cue) const;
    bool mmiaHasParameterChangedTrack(CSoundSource* s) const;
    static int CalcLogVolume(float v);
    // The cues mmiaGoodToPlay refuses outright (the original never plays them).
    static bool NeverPlays(uint32_t cue);

    // For the debug tools: the loaded banks (name, bank) in the original's order.
    struct BankEntry {
        std::string name;
        uint32_t crc = 0;
        mma::Bank bank;
        bool added = false;
    };
    const std::vector<BankEntry>& Banks() const { return m_banks; }
    const std::vector<std::unique_ptr<CBOLTSoundSource>>& Sources() const { return m_bolt; }

private:
    friend class CPositionedAmbientSound;
    friend class CBOLTSoundSource;

    std::shared_ptr<CSoundController> InternalPlayControlled(CSoundSource* src, uint32_t cue, float param, bool flag,
                                                            std::optional<fsw::scene::Vec3> position = {});
    struct BSSTrack {
        int track = 0;
        uint32_t flags = 0;
        float delay = 0;
    };
    bool mmiaGoodToPlay(uint32_t cue);
    uint32_t mmiaGetSuitableCue(uint32_t cue, int count);
    void mmiaGetTrackFromCRC(uint32_t cue, BSSTrack* t, int* n, int tracks);
    void mmiaGetTrackFromParameter(CSoundSource* s, BSSTrack* t, int* n);
    float mmiaModifyVolumes(uint32_t cue, float vol, uint32_t flags) const;
    CBOLTSoundSource* mmiaGetNewBOLTSoundSource();
    void mmiaUpdateBOLTSoundSources(float dt);
    void UpdateCategories(float dt, bool force);
    void UpdateControllers(float dt);

    int m_var[2] = {0, 0};            // +0x28 / +0x2c (SetVariable): 0 interactive music intensity, 1 the shell's
    uint32_t m_interactiveTrack = 0xffffffff;  // +0x30
    BSSTrack m_tracks[6];             // +0x38
    struct Cat {
        float cur = 1.0f, target = 1.0f, rate = 0.0f;
    } m_cat[5];                       // +0xc8
    int m_lock = 0;                   // +0x124
    bool m_setUp = false;             // +0x120
    fsw::scene::Mat4 m_listener;      // +0x80
    std::vector<std::unique_ptr<CBOLTSoundSource>> m_bolt;  // +0x1c..
    std::vector<std::shared_ptr<CSoundSource>> m_activeSources;  // +0x144 count, +0x148 tail, +0x14c head
    std::vector<std::shared_ptr<CSoundSource>> m_freeSources;    // +0x150 count, +0x154 tail, +0x158 head
    std::shared_ptr<CSoundSource> GetSource(bool positional);
    std::vector<std::shared_ptr<CSoundController>> m_controllers;  // +0x15c..
    std::vector<BankEntry> m_banks;   // MMAPointers + the added CSoundBank list
    bool LoadBanks(const std::filesystem::path& fswaudio);
    uint32_t m_goodCounter[4] = {};   // 0x4fcee0 / e4 / e8 / ec
};

// CInteractiveMusic (0x15fb10..): one controlled music cue.
class CInteractiveMusic {
public:
    static CInteractiveMusic* Get();
    bool Init(uint32_t cue);
    bool Play(uint32_t cue);
    void Stop();
    bool Update(float dt);

private:
    uint32_t m_cue = 0;                          // +0x00
    std::shared_ptr<CSoundController> m_ctrl;    // +0x04
    int m_intensity = 0;                         // +0x08
    bool m_paused = false;                       // +0x0c
};

// CUIFunctionHelper's options handlers (the options menu, and the port's fsw.ini [audio]).
void AdjustSoundLevel(float v);   // effects + interface (CSettings +0x1020)
void AdjustMusicLevel(float v);   // music (+0x1024)
void AdjustSpeechLevel(float v);  // speech (+0x1028)

// The bank names of LoadMMASoundBanks (0x4fcef8) with their FSWAUDIO.BLT group (MMIAUDIO_group_lookup_tab).
struct SoundBankName {
    const char* name;
    int group;
};
extern const SoundBankName kSoundBanks[11];
std::string MmaFileName(const char* bank);  // "Bolt\\" + first 7 characters + ".mma"
// Reads and parses a bank's .mma (FSWFILE: FSW.BLT, else the plain file), as LoadMMASoundBanks does.
bool LoadMMABank(const char* bank, mma::Bank* out, std::string* error = nullptr);
