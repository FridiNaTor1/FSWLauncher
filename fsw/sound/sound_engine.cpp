// FSW's sound engine. See sound_engine.h.
#include "sound/sound_engine.h"
#include "dev_switch.h"
#include "sound/timing.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "bolt/mmifile.h"
#include "interface/crc.h"
#include "game/ai_voice.h"
#include "import/pc/audio.h"
#include "import/pc/files.h"
#include "main/fswfile.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "assets/trace.h"

namespace MMI {
BOLTLib* fswaudio_Ptr = nullptr;  // 0x531130
}

float gfMMIAVolumeEffects = 1.0f, gfMMIAVolumeMusic = 1.0f, gfMMIAVolumeSpeech = 1.0f, gfMMIAVolumeUI = 1.0f;

const SoundBankName kSoundBanks[11] = {
    {"Ambient", 1},  {"Animation", 6}, {"CinemaFX", 10}, {"Complex_ambient", 9}, {"Effects", 0}, {"Materials", 8},
    {"Menu", 3},     {"Music", 2},     {"Speech", 7},    {"Vehicles", 5},        {"Weapons", 4},
};

std::string MmaFileName(const char* bank) { return std::string("Bolt\\") + std::string(bank).substr(0, 7) + ".mma"; }

bool LoadMMABank(const char* bank, mma::Bank* out, std::string* error) {
    const std::string file = MmaFileName(bank);
    FSWFILE f;
    if (!f.Open(file.c_str(), "rb")) {
        if (error) *error = file + " missing";
        return false;
    }
    std::vector<uint8_t> data(size_t(f.GetFileSize()));
    const int got = f.Read(data.data(), int(data.size()));
    f.Close();
    if (got != int(data.size())) {
        if (error) *error = file + ": short read";
        return false;
    }
    std::string err;
    if (!out->Parse(data.data(), data.size(), &err)) {
        if (error) *error = file + ": " + err;
        return false;
    }
    return true;
}

namespace {
const char* const kFswAudioPath = "Bolt/fswaudio.blt";  // fswaudio_path 0x70de04
std::unique_ptr<CSoundEngine> sEngine;
std::unique_ptr<CInteractiveMusic> sMusic;
// Category pauses of mmiaUpdateBOLTSoundSource (cGpffff8318..831c): effects, interface, speech, music, all.
bool sPausedEffects = false, sPausedUI = false, sPausedSpeech = false, sPausedMusic = false, sPausedAll = false;
}  // namespace

CSoundEngine* CSoundEngine::Get() {
    if (!sEngine) sEngine = std::make_unique<CSoundEngine>();
    return sEngine.get();
}

void CSoundEngine::Destroy() {
    sMusic.reset();
    sEngine.reset();
    sPausedEffects = sPausedUI = sPausedSpeech = sPausedMusic = sPausedAll = false;
    gfMMIAVolumeEffects = gfMMIAVolumeMusic = gfMMIAVolumeSpeech = gfMMIAVolumeUI = 1.0f;
}

// FreeLevel 0x16dc58 clears both singleton pointers (0x71043c and 0x710448)
// and reloads the cue counters at 0x4fcee0. Keep the imported recordings,
// but rebuild the level's bank list, pools, listener and music state.
void CSoundEngine::ResetForLevel() {
    mmiaStopAllBOLTSources();
    mmiaStopAllSounds();
    sMusic.reset();
    // Controllers held by the outgoing level can outlive its source pool.
    for (auto& controller : m_controllers) controller->source = nullptr;
    CSoundEngine fresh;
    fresh.m_banks.swap(m_banks);
    for (auto& bank : fresh.m_banks) {
        bank.added = false;
        bank.crc = 0;
    }
    *this = std::move(fresh);
    sPausedEffects = sPausedUI = sPausedSpeech = sPausedMusic = sPausedAll = false;
}

// 0x163500
bool CSoundEngine::Setup() {
    ++m_lock;
    mmiaStopAllBOLTSources();
    m_bolt.clear();
    for (int i = 0; i < 80; ++i) m_bolt.push_back(std::make_unique<CBOLTSoundSource>());
    // the 16 2D then 80 3D CSoundSource objects into the free list (once: a controller may still point at one)
    if (m_freeSources.empty() && m_activeSources.empty()) {
        for (int i = 0; i < 16; ++i) m_freeSources.push_back(std::make_shared<CSoundSource>(false));
        for (int i = 0; i < 80; ++i) m_freeSources.push_back(std::make_shared<CSoundSource>(true));
    }
    UpdateCategories(0.0f, true);
    m_setUp = true;
    --m_lock;
    return true;
}

// 0x164510
bool CSoundEngine::LoadMMASoundBanks() {
    fsw::pc::levelAudio() = {};
    if (fsw::pc::installed()) return true;
    return LoadBanks(MMI::MakePlatformFilePath(kFswAudioPath));
}

bool CSoundEngine::UseImportedBanks(bool ps2Level) {
    if (!fsw::pc::installed()) return true;
    if (!ps2Level) {
        m_banks.clear();
        return true;
    }
    if (!fsw::pc::levelAudio().loadShared()) fsw::pc::levelAudio() = {};
    if (m_banks.empty()) return LoadBanks(fsw::pc::ps2Path(kFswAudioPath));
    for (BankEntry& e : m_banks) e.crc = 0, e.added = false;  // the level's AddSoundBank calls add them again
    return true;
}

bool CSoundEngine::LoadBanks(const std::filesystem::path& fswaudio) {
    if (!MMI::OpenBOLTLib(&MMI::fswaudio_Ptr, MMI::AudioBOLTProcs(), fswaudio.string())) {
        MMI::BootLog("CSoundEngine::LoadMMASoundBanks: %s missing", kFswAudioPath);
        return false;
    }
    m_banks.clear();
    int samples = 0;
    for (const SoundBankName& b : kSoundBanks) {
        BankEntry e;
        e.name = b.name;
        std::string err;
        // 0x1645c8..0x16462c stops at the first missing MMA. Do not
        // leave a partial list that UseImportedBanks would reuse.
        if (!LoadMMABank(b.name, &e.bank, &err)) {
            MMI::BootLog("CSoundEngine::LoadMMASoundBanks: %s", err.c_str());
            m_banks.clear();
            MMI::CloseBOLTLib(&MMI::fswaudio_Ptr);
            return false;
        }
        m_banks.push_back(std::move(e));
        // MMIAUDIO_group_lookup_tab: the bank's FSWAUDIO group, every member; AudioStream members carry the tag
        // 0xff000000 there and are not loaded (they stream when played).
        const uint32_t gid = uint32_t(b.group) << 16;
        const unsigned n = MMI::GetGroupIndex(MMI::fswaudio_Ptr, gid);
        for (unsigned m = 0; m < n; ++m) {
            const MMI::BOLTMember* mem = MMI::SetupMemberInfo(MMI::fswaudio_Ptr, gid | m);
            if (!mem || mem->entry.type == MMI::BOLT_AudioStream) continue;
            if (MMI::GetBOLTMember(MMI::fswaudio_Ptr, gid | m)) ++samples;
        }
    }
    MMI::BootLog("CSoundEngine::LoadMMASoundBanks: %zu banks, %d samples loaded (%zu KiB of ADPCM)", m_banks.size(),
                 samples, MMI::LoadedSampleBytes() >> 10);
    return true;
}

// 0x164720: the bank list the level's pak gives; a bank whose name is one of LoadMMASoundBanks' gets its cues.
bool CSoundEngine::AddSoundBank(uint32_t crc) {
    const char* name = InvertCRC(crc);
    for (BankEntry& e : m_banks) {
        if (e.crc == crc && e.added) return true;
        if (name && e.name == name) {
            e.crc = crc;
            e.added = true;
            return true;
        }
    }
    return true;
}

const mma::Bank* CSoundEngine::FindSoundBank(uint32_t crc) const {
    for (const BankEntry& e : m_banks)
        if (e.added && e.crc == crc) return &e.bank;
    return nullptr;
}

static uint32_t CueBankCRC(uint32_t cue) {
    const char* name = InvertCRC(cue);
    if (!name) return 0;
    char buf[128];
    std::snprintf(buf, sizeof buf, "%s", name);
    char* colon = std::strchr(buf, ':');
    if (!colon) return 0;
    *colon = 0;
    return CalcLowerCRC(buf);
}

const mma::Bank* CSoundEngine::mmiaFindSoundBank(uint32_t cue) const {
    const auto bank = CueBankCRC(cue);
    return bank ? FindSoundBank(bank) : nullptr;
}

bool CSoundEngine::CheckCueExistance(uint32_t cue) const {
    // 0x164e20 tests bank presence. CAIOrator takes a different timeout
    // if a known bank has no recording for an individual actor.
    if (!m_setUp) return false;
    if (fsw::sound::Timing(cue)) return true;
    const auto bank = CueBankCRC(cue);
    for (const auto& entry : kSoundBanks)
        if (bank == CalcLowerCRC(entry.name)) return true;
    return false;
}

float CSoundEngine::GetSourceLoad() const {
    int n = 0;
    for (const auto& s : m_activeSources)
        if (s->is3D) ++n;
    return float(n) / 80.0f;
}

// 0x165340. The PAL mixer (0x1600c0) clears the dirty bit without applying Doppler.
void CSoundSource::SetVelocity(const fsw::scene::Vec3& v) {
    if (velocity.x == v.x && velocity.y == v.y && velocity.z == v.z) return;
    velocity = v;
    dirtyBC = true;
}

void CSoundSource::Reset() {
    dirtyBC = true;
    velocity = {};
    position = {};
    volume = 1.0f;
    volumeChanged = false;
    inUse = false;
    waiting = 0;
    finished = false;
    notify = false;
    age = 0;
}

// Get3DSource 0x164c48 / Get2DSource 0x164d20 / ActivateSource 0x164948
std::shared_ptr<CSoundSource> CSoundEngine::GetSource(bool positional) {
    ++m_lock;
    for (auto it = m_freeSources.begin(); it != m_freeSources.end(); ++it) {
        if ((*it)->is3D != positional || (positional && (*it)->inUse)) continue;
        auto source = std::move(*it);
        m_freeSources.erase(it);
        source->Reset();
        source->inUse = true;
        m_activeSources.push_back(source);
        if (positional) source->waiting = 1;
        --m_lock;
        return source;
    }
    --m_lock;
    // Both PAL allocation fallbacks pass true to 0x165180, even Get2DSource (0x164d20).
    return std::make_shared<CSoundSource>(true);
}

std::shared_ptr<CSoundSource> CSoundEngine::Get3DSource() { return GetSource(true); }
std::shared_ptr<CSoundSource> CSoundEngine::Get2DSource() { return GetSource(false); }

// 0x164b70
std::shared_ptr<CSoundSource> CSoundEngine::GetTemp3DSource(const fsw::scene::Vec3& position) {
    auto source = Get3DSource();
    source->notify = true;
    source->position = position;
    return source;
}

// 0x164300, CSoundSource::Update 0x1655b8
void CSoundEngine::UpdateSources(float dt) {
    for (size_t i = 0; i < m_activeSources.size();) {
        auto& s = m_activeSources[i];
        bool keep;
        if (s->finished) keep = false;
        else if (s.use_count() > 1 || s->age == 0.0f) keep = true;
        else keep = s->notify && s->waiting == 0;
        if (keep) {
            s->age += dt;
            ++i;
            continue;
        }
        s->inUse = false;
        m_freeSources.push_back(std::move(s));
        m_activeSources.erase(m_activeSources.begin() + std::ptrdiff_t(i));
    }
}

void CSoundEngine::Play(uint32_t cue, float param, bool flag) { mmiaPlay(nullptr, nullptr, nullptr, cue, param, flag); }

std::shared_ptr<CSoundController> CSoundEngine::PlayControlled(uint32_t cue, float param, bool flag) {
    return InternalPlayControlled(nullptr, cue, param, flag);
}

std::shared_ptr<CSoundController> CSoundEngine::PlayControlledAt(uint32_t cue, float param,
                                                               const fsw::scene::Vec3& position) {
    if (cue == 0) return nullptr;
    return PlayControlledOn(GetTemp3DSource(position), cue, param, true);
}

std::shared_ptr<CSoundController> CSoundEngine::PlayOnReleased3DSource(uint32_t cue, float param,
                                                                       const fsw::scene::Vec3& position) {
    if (cue == 0) return nullptr;
    auto source = Get3DSource();
    source->position = position;
    return PlayControlledOn(source, cue, param, true);
}

void CSoundEngine::MoveSource(CSoundSource& source, const fsw::scene::Vec3& position) {
    source.position = position;
    for (const auto& c : m_controllers)
        if (c->source == &source && c->position) c->position = position;
}

bool CSoundEngine::PlayOn(const std::shared_ptr<CSoundSource>& source, uint32_t cue, float param, bool flag) {
    // (through a controller nobody holds: the port's 3D volume reads the position from the controller)
    // CSoundSource::Play 0x165400 returns mmiaPlay's result. A rejected
    // cue still creates the native controller, but gets no BOLT source.
    const auto c = PlayControlledOn(source, cue, param, flag);
    return c && c->bolt;
}

std::shared_ptr<CSoundController> CSoundEngine::PlayControlledOn(const std::shared_ptr<CSoundSource>& source,
                                                                uint32_t cue, float param, bool flag) {
    if (!source || cue == 0) return nullptr;
    std::optional<fsw::scene::Vec3> position;
    if (source->is3D) position = source->position;
    auto c = InternalPlayControlled(source.get(), cue, param, flag, position);
    // a source outside the pool lives as long as what plays on it (the pool keeps its own)
    if (c && !source->inUse) c->ownedSource = source;
    return c;
}

std::shared_ptr<CSoundController> CSoundEngine::PrepareControlledOn(const std::shared_ptr<CSoundSource>& source,
                                                                   uint32_t cue, float param, bool flag) {
    if (!source || cue == 0) return nullptr;
    auto c = std::make_shared<CSoundController>();
    m_controllers.push_back(c);
    c->source = source.get();
    c->crc = cue;
    c->param = param;
    c->flag = flag;
    if (source->is3D) c->position = source->position;
    if (!source->inUse) c->ownedSource = source;
    return c;
}

std::shared_ptr<CSoundController> CSoundEngine::PlayControlledMultichannel(uint32_t cue, float param, bool flag) {
    ++m_lock;
    auto c = InternalPlayControlled(nullptr, cue, param, flag);
    --m_lock;
    return c;
}

std::shared_ptr<CSoundController> CSoundEngine::InternalPlayControlled(CSoundSource* src, uint32_t cue, float param,
                                                                       bool flag,
                                                                       std::optional<fsw::scene::Vec3> position) {
    if (cue == 0) return nullptr;
    ++m_lock;
    auto c = std::make_shared<CSoundController>();
    m_controllers.push_back(c);
    c->source = src;
    c->crc = cue;
    c->param = param;
    c->flag = flag;
    c->position = position;
    mmiaPlay(c.get(), src, nullptr, cue, param, flag);
    --m_lock;
    return c;
}

bool CSoundEngine::mmiaPlay(CSoundController* c, CSoundSource* s, CBOLTSoundSource* b, uint32_t cue, float param,
                            bool flag) {
    const bool played = mmiaPlay2(c, s, b, cue, param, flag);
    // dev only: FSW_DEV_SOUNDS=1 logs every play request (VBlank, cue, bank, played, positioned)
    static const bool trace = [] { const char* e = fsw::DevSwitch("FSW_DEV_SOUNDS"); return e && *e == '1'; }();
    if (trace) {
        const auto* timing = fsw::sound::Timing(cue);
        MMI::BootLog("sound: v=%u cue=%08x %s played=%u 3d=%u", unsigned(MMI::BOLTVBlankCount), cue,
                     timing && timing->bank < std::size(kSoundBanks) ? kSoundBanks[timing->bank].name : "?",
                     unsigned(played), unsigned(c && c->position));
    }
    if (played) return true;
    if (s && s->notify) s->finished = true;
    return false;
}

namespace {
// What a PC or Xbox bank's sound is worth besides the bank's own volumes: only its slider (the PC's 0x102e4fa0 gives the
// category's volume to the voice, 0x102f6450 multiplies).
float CategorySlider(uint32_t cue, uint32_t f) {
    if (cue == 0x1710618b) return gfMMIAVolumeSpeech;  // (as in mmiaModifyVolumes)
    if (f & 8) return gfMMIAVolumeEffects;
    if (f & 0x10) return gfMMIAVolumeMusic;
    if (f & 0x20) return gfMMIAVolumeSpeech;
    return f & 0x40 ? gfMMIAVolumeUI : gfMMIAVolumeEffects;
}
// All of them together are so much quieter that a mission is as loud as it was with the PS2's mixture on top (-2.2 dB, measured
// over Chapter 3: notes/RE.md, "Loudness with the PC's and the Xbox's banks").
constexpr float kBankLevel = 0.776f;

// The game goes on with the PAL's volume, whatever the data: how long a loop fades after its stop, and so when it may start
// again, comes from it. Only what is heard is brought to the bank's level.
float BankScale(uint32_t cue, uint32_t f, float volume) {
    return volume > 0 ? kBankLevel * CategorySlider(cue, f) / volume : 0;
}
}  // namespace

// 0x1627d0
bool CSoundEngine::mmiaPlay2(CSoundController* ctrl, CSoundSource* src, CBOLTSoundSource* bss, uint32_t cue,
                             float param, bool flag) {
    struct Unlock {
        int& l;
        ~Unlock() { --l; }
    } unlock{++m_lock};
    if (!m_setUp || (!bss && !mmiaGoodToPlay(cue))) return false;
    const auto* record = fsw::sound::Timing(cue);
    FSW_ASSET_TRACE("cue", cue, record != nullptr);
    if (!record) return false;
    const auto count = record->variants.size();
    const unsigned variant = count > 1 ? mmiaGetSuitableCue(cue, int(count)) : 0;
    if (variant >= count) return false;
    const auto& selected = record->variants[variant];
    const auto& smp = selected.samples;
    if (smp.empty()) return false;
    int32_t atten = selected.attenuation;
    const uint32_t cueFlags = selected.flags;

    // Resolve only the recording and its local lip/subtitle index here. A missing
    // wave still occupies its slot for the same amount of simulation time.
    mma::Cue parsed;
    auto& audio = fsw::pc::levelAudio();
    const auto* local = audio.find(cue);
    const auto* program = audio.program(cue);
    unsigned index = variant;
    if (program) {
        if (variant < program->choices.entries.size()) index = program->choices.entries[variant].index;
        else index = ~0u;
    } else if (record->bank < m_banks.size()) {
        const auto& bank = m_banks[record->bank].bank;
        if (bank.ReadRecord(bank.Find(cue), &parsed) && parsed.crc == cue) local = &parsed;
    }
    const auto* recording = local && index < local->variants.size() ? &local->variants[index] : nullptr;
    // samples per track, and the first sample of each track (the samples are grouped by track)
    int perTrack[32] = {}, firstOf[32] = {};
    int tracks = 0;
    uint32_t lastTrack = 0xffffffff, trk = 0;
    for (size_t k = 0; k < smp.size(); ++k) {
        trk = smp[k].track;
        if (trk < 32) ++perTrack[trk];
        if (trk != lastTrack) {
            if (trk < 32) firstOf[trk] = int(k);
            ++tracks;
            lastTrack = trk;
        }
    }
    if (cueFlags & 2) atten += 600;
    if (atten < 0) atten = -atten;
    float vol = 1.0f - float(atten) * 0.0002f;
    float mod = std::clamp(mmiaModifyVolumes(cue, vol, cueFlags), 0.0f, 1.0f);
    vol = std::clamp(vol, 0.0f, 1.0f);
    int ntracks = 1;
    if (!(cueFlags & 1) || !src) mmiaGetTrackFromCRC(cue, m_tracks, &ntracks, tracks);
    else mmiaGetTrackFromParameter(src, m_tracks, &ntracks);
    CBOLTSoundSource* b = bss ? bss : mmiaGetNewBOLTSoundSource();
    if (!b) return false;
    int used = 0, pick = variant;
    std::array<fsw::xact::Playback::Selection, CBOLTSoundSource::kTracks> choices{};
    bool startedLoop = false;
    for (int i = 0; i < ntracks && i < CBOLTSoundSource::kTracks; ++i) {
        const int t = m_tracks[i].track;
        if (t == -1) continue;
        ++used;
        if (bss) {
            if (!(b->flags[i] & 0x40)) continue;
            b->flags[i] &= ~0x40u;
        }
        const uint32_t cnt = (t >= 0 && t < 32) ? uint32_t(perTrack[t]) : 0;
        ZeroRandom* r = (cueFlags & 0x20) ? CRandomManager::Get()->GetSkyRand() : CRandomManager::Get()->GetSoundRand();
        pick = int(r->GetRand(cnt));
        if (cnt == 1) pick = 0;
        choices[used - 1] = {unsigned(t), unsigned(pick)};
        const int idx = ((t >= 0 && t < 32) ? firstOf[t] : 0) + pick;
        if (idx < 0 || size_t(idx) >= smp.size()) continue;
        const auto& s = smp[size_t(idx)];
        if (!s.loops) {
            b->loops[i] = 0;
            b->loopsDone[i] = 0;
        } else if (b->loops[i] == 0) {
            startedLoop = true;
            b->loops[i] = int(s.loops);
            if (s.loops == 0xff) {
                b->flags[i] |= 8;
                b->loops[i] = 0xffff;
            }
            b->loopsDone[i] = 0;
        }
        b->flags[i] |= 1;
        b->track[i] = t;
        b->member[i] = ~0u;
        b->soundIndex[i] = ~0u;
        b->sflags[i] = s.loops ? mma::kLoop : 0;
        b->length[i] = s.seconds() + 0.25f;
        if (recording && !recording->samples.empty()) {
            if (program) {
                b->soundIndex[i] = recording->samples.front().soundIndex;
                FSW_ASSET_TRACE("wave", b->soundIndex[i], cue, "program");
            } else if (size_t(idx) < recording->samples.size()) {
                const auto& wave = recording->samples[size_t(idx)];
                b->member[i] = wave.member;
                FSW_ASSET_TRACE("wave", wave.member, cue);
                b->soundIndex[i] = wave.soundIndex;
                b->sflags[i] |= wave.flags & ~mma::kLoop;
            }
        }
        if (s.delay) {
            b->flags[i] |= 4;
            b->startDelay[i] = float(s.delay);
        }
        b->flags[i] &= ~0x10u;
        b->delay[i] = 0;
        if ((m_tracks[i].flags & 1) && (!s.loops || startedLoop)) {
            b->flags[i] |= 0x10;
            b->delay[i] = m_tracks[i].delay;
        }
        b->state[i] = 1;
    }
    b->baseVolume = vol;
    b->count = used;
    b->dist0 = recording ? float(recording->dist0) : 0;
    b->dist1 = recording ? float(recording->dist1) : 0;
    b->value = recording ? float(recording->value) / 4096 : 0;
    b->playback.reset();
    if (program && index < program->sounds.size()) {
        // The mixture of mmiaModifyVolumes (EffectsLevel and the record's attenuation) is the PS2's: a PC or Xbox bank brings its own.
        b->bankScale = BankScale(cue, cueFlags, mod);
        b->playback = std::make_unique<fsw::xact::Playback>();
        b->playback->start(program->sounds[index], std::span(choices).first(used));
    }
    b->param5 = param;
    b->variant = pick;
    b->param6 = flag;
    b->crc = cue;
    b->cueFlags = cueFlags;
    b->volume = mod;
    b->controller = ctrl;
    if (ctrl) {
        ctrl->soundIndex = b->soundIndex[0];
        ctrl->length = b->length[0];
        ctrl->bolt = b;
    }
    b->source = src;
    if (src) {
        src->volume = mod;
        src->waiting = 0;  // +0x80
    }
    if (cueFlags & 4) b->is3D = true;
    if (startedLoop) {
        // the original's stop timers for some looping cues
        if (cue == 0x700e8d9f) {
            if (trk == 0) b->stopTimer = 3.0f;
            else if (trk == 2) b->stopTimer = 5.0f;
            else if (trk == 6) b->stopTimer = 7.0f;
            else if (trk == 7) b->stopTimer = 10.2f;
        } else if (cue == 0x34810e60) {
            b->stopTimer = 5.0f;
        } else if (cue == 0x73465713) {
            b->stopTimer = 25.0f;
            b->flags[0] |= 0x100;
        } else if (cue == 0xdbce0f1f) {
            b->stopTimer = 80.0f;
            b->flags[0] |= 0x100;
        }
    }
    b->mmiaUpdateBOLTSoundSource(0.0f);
    return true;
}

// mmiaGoodToPlay's first list. 0xb80ccdc4 (Effects) is a broken record in the bank (its sample count reads 100000).
bool CSoundEngine::NeverPlays(uint32_t c) {
    static const uint32_t kNever[] = {0,          0x70eb33b,  0xa01abc2,  0x3dacae66, 0x5b9f113d, 0x740be1b8,
                                      0x835642f6, 0x951696be, 0xa131d973, 0xa2cd2833, 0xa83b339b, 0xaad87b35,
                                      0xb80ccdc4, 0xbbbd94ca, 0xdfb88069};
    for (uint32_t x : kNever)
        if (c == x) return true;
    return false;
}

// 0x161e90: cues that only play every second or fourth time (counters 0x4fcee0..0x4fceec), and some never.
bool CSoundEngine::mmiaGoodToPlay(uint32_t c) {
    static const uint32_t kQuarter[] = {
        0x90c727de, 0x56888063, 0x300a7318, 0x3bc9507,  0x1dcff5,   0x340d557,  0x3a5f9f4,  0xb277d35,  0x132f7b96,
        0x28762e54, 0x45fa5be1, 0x45b8e38b, 0x4fb4b369, 0x4d5c45b3, 0x4d75ac5d, 0x75d9d302, 0x602862fe,
        0x59d87bf0, 0x5e4ef3ff, 0x5f4855e4, 0x6dd8fbaf, 0x6e62edc2, 0x68da3bf0, 0x89e14ae4, 0x851fcd3e, 0x889cc1fc,
        0x8c089260, 0x8e9897e5, 0x78d6899b, 0x8140cfa4, 0xbd12e9c9, 0x966183cb, 0x9227ec3f, 0x91dd8759, 0x93e10cee,
        0xa73cc674, 0x9d699953, 0xb47210f4, 0xb0b50e3d, 0xb9fb5e52, 0xbcfde748, 0xec41cede, 0xe604ef04,
        0xe559f5a6, 0xe8c5ab88, 0xe9446522, 0xf98d5e65, 0xf220c19c, 0xf2648f3d, 0xfa6468c2, 0xfaa2455d, 0xcd6c3394,
        0xc48723db, 0xc19d59b0, 0xc90dcfb1, 0xca954328, 0xd0fc5283, 0xd17192fd, 0xdb0a5ba1};
    static const uint32_t kHalf[] = {
        0x3b0e9c02, 0x44b7ceb3, 0x50e82f55, 0x6271f6e3, 0x795150ce,
        0x79ddead5, 0xa9112324, 0xbb9f383c, 0xd230488d, 0xd987a924};
    if (NeverPlays(c)) return false;
    for (uint32_t x : kQuarter)
        if (c == x) return (m_goodCounter[3]++ & 3) == 0;
    if (c == 0x5668cc7f || c == 0x9a8a80a6) return (m_goodCounter[1]++ & 3) == 0;
    if (c == 0xb311e7bd) return (m_goodCounter[0]++ & 1) == 0;
    for (uint32_t x : kHalf)
        if (c == x) return (m_goodCounter[2]++ & 1) == 0;
    return true;
}

// 0x161550: which variant of a multi-variant cue.
uint32_t CSoundEngine::mmiaGetSuitableCue(uint32_t c, int count) {
    CRandomManager* rm = CRandomManager::Get();
    switch (c) {
    case 0xd319f4ec: case 0xd0a8ade2: case 0xd2c1586b: case 0xd5a3ea77: case 0xd612b379: case 0xd8e0ccae:
    case 0xda893927: case 0xdb5195a0: case 0xddeb8b3b: case 0xde5ad235: case 0xd7ca1ffe:
        // the interactive music: variant 1 below intensity 1000
        m_interactiveTrack = m_var[0] < 1000 ? 1 : 0;
        return m_interactiveTrack;
    case 0x9a8a80a6:
        if (rm->GetSoundRand()->GetRandFloat() < 0.8f) return 0;
        return rm->GetSoundRand()->GetRand(uint32_t(count - 1)) + 1;
    case 0xe6ce46a0:
        return 0;
    case 0xf28b06a2:
        return rm->GetSoundRand()->GetRandFloat() <= 0.66f ? 1 : 0;
    default:
        break;
    }
    struct Thr {
        uint32_t crc, below;
    };
    static const Thr kSky[] = {{0x2176dd96, 0xca}, {0x23716289, 0xae}, {0x48460a7b, 0xcc}, {0x114e583b, 0xde},
                               {0xb1368b8e, 0xc2}, {0x9b3276d9, 0xe6}, {0xa5300039, 0xf5}, {0xdab6c720, 0xc0}};
    for (const Thr& t : kSky) {
        if (c != t.crc) continue;
        if (rm->GetSkyRand()->GetRand(0x100) < t.below) return 0;
        return rm->GetSkyRand()->GetRand(uint32_t(count - 1)) + 1;
    }
    // The PAL prefix comes from the bank, even when the local importer
    // knows only the numeric cue ID.
    const auto* timing = fsw::sound::Timing(c);
    ZeroRandom* r = timing && std::strcmp(kSoundBanks[timing->bank].name, "Speech") == 0
                        ? rm->GetSkyRand() : rm->GetSoundRand();
    return r->GetRand(uint32_t(count));
}

// 0x161b80: the tracks a cue plays (most: track 0 only).
void CSoundEngine::mmiaGetTrackFromCRC(uint32_t c, BSSTrack* t, int* n, int tracks) {
    int count = 1;
    // mmiaPlay2 passes the persistent array at +0x38. Only overwrite the fields each branch sets.
    switch (c) {
    case 0xde5c9c81: case 0x34810e60:
        t[0].track = 0;
        t[0].flags = 0;
        t[1].flags = 0;
        t[1].track = 1;
        count = 2;
        break;
    case 0x913773a9: case 0x70946d48: case 0x9c745570:
        t[1].flags = 0;
        t[1].track = 3;
        count = 1;  // (as the original: the second entry is set, one track counted)
        break;
    case 0x2536fcb5:
        for (int i = 0; i < 6; ++i) t[i] = BSSTrack{i, 1, 0};
        t[0].delay = 0.1f;
        t[1].delay = 3.0f;
        t[2].delay = 14.5f;
        t[3].delay = 0;
        t[4].delay = 9.1f;
        t[5].delay = 7.8f;
        count = 6;
        break;
    case 0x700e8d9f: {
        const uint32_t r = CRandomManager::Get()->GetSoundRand()->GetRand(uint32_t(tracks));
        t[0].track = int(r);
        t[0].flags = 0;
        if (r == 1 || r == 3 || r == 4 || r == 5) t[0].track = 6;
        break;
    }
    case 0x91f6c453:
        t[0].track = int(CRandomManager::Get()->GetSoundRand()->GetRand(uint32_t(tracks)));
        t[1].flags = 0;
        break;
    default:
        t[0].track = 0;
        t[0].flags = 0;
        break;
    }
    *n = count;
}

// 0x161a40: tracks chosen by a source's parameter (SetParameter) against 0.08.
void CSoundEngine::mmiaGetTrackFromParameter(CSoundSource* s, BSSTrack* t, int* n) {
    const uint32_t p = s->paramCRC;
    const float v = s->paramValue;
    *n = 1;
    t[0].flags = 0;
    if (p == 0x7014d40f) {
        if (v >= 0.08f) {
            t[1].flags = 0;
            t[0].track = 0;
            t[1].track = 2;
            *n = 2;
            s->paramTrack = 1;
        } else {
            t[0].track = 1;
            s->paramTrack = 0;
        }
        return;
    }
    if (p == 0x71e1423 || p == 0x94e52f49) {
        t[0].track = v < 0.08f ? 1 : 0;
        s->paramTrack = v < 0.08f ? 0 : 1;
        return;
    }
    if (p == 0xb398b470) {
        t[0].track = v < 0.08f ? 0 : 1;
        s->paramTrack = v < 0.08f ? 0 : 1;
        return;
    }
    t[0].track = 0;
    s->paramTrack = 0;
}

namespace {
float EffectsLevel(float v, uint32_t f) {
    v *= 0.75f;
    if (f & 0x80) v *= 0.15f;
    else if (f & 0x100) v *= 0.25f;
    else if (f & 0x200) v *= 0.2f;
    else if (f & 0x400) v *= 0.65f;
    else if (f & 0x800) v *= 0.2f;
    else if (f & 0x1000) v *= 0.45f;
    else if (f & 0x2000) v *= 0.5f;
    return v * gfMMIAVolumeEffects;
}
}  // namespace

// 0x162618
float CSoundEngine::mmiaModifyVolumes(uint32_t c, float v, uint32_t f) const {
    if (c == 0x1710618b) return v * gfMMIAVolumeSpeech;
    if (f & 8) return EffectsLevel(v, f);
    if (f & 0x10) return v * gfMMIAVolumeMusic;
    if (f & 0x20) return v * gfMMIAVolumeSpeech;
    if (f & 0x40) return v * 0.9f * gfMMIAVolumeUI;
    return v * 0.75f * gfMMIAVolumeEffects;
}

bool CSoundEngine::mmiaHasInteractiveMusicChanged(uint32_t c) const {
    switch (c) {
    case 0xd7ca1ffe: case 0xd319f4ec: case 0xd0a8ade2: case 0xd2c1586b: case 0xd5a3ea77: case 0xd612b379:
    case 0xdb5195a0: case 0xd8e0ccae: case 0xda893927: case 0xddeb8b3b: case 0xde5ad235:
        return m_interactiveTrack != uint32_t(m_var[0] < 1000 ? 1 : 0);
    default:
        return false;
    }
}

bool CSoundEngine::mmiaHasParameterChangedTrack(CSoundSource* s) const {
    if (!s) return false;
    const uint32_t p = s->paramCRC;
    if (p != 0x7014d40f && p != 0x71e1423 && p != 0x94e52f49 && p != 0xb398b470) return false;
    return s->paramTrack != uint32_t(s->paramValue >= 0.08f ? 1 : 0);
}

CBOLTSoundSource* CSoundEngine::mmiaGetNewBOLTSoundSource() {
    for (auto& b : m_bolt) {
        if (b->active) continue;
        b->mmiaResetBOLTSoundSource(false);
        b->active = true;
        return b.get();
    }
    return nullptr;
}

// 0x163b30
void CSoundEngine::SetCategoryVolume(Category cat, float v) {
    const unsigned i = cat == kAll ? 4u : unsigned(cat);
    if (i > 4) return;
    ++m_lock;
    v = std::clamp(v, 0.0f, 1.0f);
    m_cat[i].target = v;
    m_cat[i].cur = v;
    m_cat[i].rate = 0;
    switch (cat) {
    case kSpeech: gfMMIAVolumeSpeech = v; break;
    case kMusic: gfMMIAVolumeMusic = v; break;
    case kEffects: gfMMIAVolumeEffects = v; break;
    case kUI: gfMMIAVolumeUI = v; break;
    case kAll: gfMMIAVolumeEffects = gfMMIAVolumeMusic = gfMMIAVolumeSpeech = gfMMIAVolumeUI = v; break;
    }
    for (auto& bp : m_bolt) {
        CBOLTSoundSource* b = bp.get();
        const uint32_t f = b->cueFlags;
        float vol = b->baseVolume;
        bool hit = true;
        if ((f & 0x10) && (cat == kMusic || cat == kAll)) vol *= gfMMIAVolumeMusic;
        else if ((f & 8) && (cat == kEffects || cat == kAll)) vol = EffectsLevel(vol, f);
        else if ((f & 0x20) && (cat == kSpeech || cat == kAll)) vol *= gfMMIAVolumeSpeech;
        else if ((f & 0x40) && (cat == kUI || cat == kAll)) vol = vol * 0.9f * gfMMIAVolumeUI;
        else hit = false;
        if (!hit) continue;
        vol = std::clamp(vol, 0.0f, 1.0f);
        b->volume = vol;
        if (b->playback) b->bankScale = BankScale(b->crc, f, vol);
        if (b->source) b->source->volume = vol;
        for (int k = 0; k < b->count; ++k)
            if (b->handle[k] >= 0) b->UpdateTrackVolume(k);
    }
    --m_lock;
}

float CSoundEngine::GetCategoryVolume(Category cat) const {
    const unsigned i = cat == kAll ? 4u : unsigned(cat);
    return i < 5 ? m_cat[i].target : 0.0f;
}

void CSoundEngine::Pause(Category cat) {
    ++m_lock;
    for (auto& bp : m_bolt) {
        CBOLTSoundSource* b = bp.get();
        bool hit = cat == kAll;
        if (hit) sPausedAll = true;
        if (cat == kEffects && (b->cueFlags & 8)) hit = sPausedEffects = true;
        if (cat == kUI && (b->cueFlags & 0x40)) hit = sPausedUI = true;
        if (cat == kSpeech && (b->cueFlags & 0x20)) hit = sPausedSpeech = true;
        if (cat == kMusic && (b->cueFlags & 0x10)) hit = sPausedMusic = true;
        if (hit && b->playback) b->playback->pause(true);
        if (hit)
            for (int k = 0; k < b->count; ++k)
                if (b->handle[k] >= 0) MMI::PauseSample(b->handle[k]);
    }
    --m_lock;
}

void CSoundEngine::Resume(Category cat) {
    ++m_lock;
    for (auto& bp : m_bolt) {
        CBOLTSoundSource* b = bp.get();
        bool hit = cat == kAll;
        if (hit) sPausedAll = false;
        if (cat == kEffects && (b->cueFlags & 8)) { sPausedEffects = false; hit = true; }
        if (cat == kUI && (b->cueFlags & 0x40)) { sPausedUI = false; hit = true; }
        if (cat == kSpeech && (b->cueFlags & 0x20)) { sPausedSpeech = false; hit = true; }
        if (cat == kMusic && (b->cueFlags & 0x10)) { sPausedMusic = false; hit = true; }
        if (hit && b->playback) b->playback->pause(false);
        if (hit)
            for (int k = 0; k < b->count; ++k)
                if (b->handle[k] >= 0) MMI::ResumeSample(b->handle[k]);
    }
    --m_lock;
}

bool CSoundEngine::SetVariable(int i, int v) {
    if (unsigned(i) >= 2) return false;
    m_var[i] = v;
    return true;
}

int CSoundEngine::CalcLogVolume(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    if (v <= 0.0f) return -10000;
    return std::max(-10000, int(std::log10(v) * 2000.0f));
}

// 0x1640b8: category fades (none are started by the ported code; SetCategoryVolume sets them at once).
void CSoundEngine::UpdateCategories(float dt, bool force) {
    for (Cat& c : m_cat) {
        if (c.rate == 0.0f && !force) continue;
        const float step = c.rate * dt;
        float v = c.cur + step;
        if ((step > 0.0f && v >= c.target) || (step < 0.0f && v <= c.target)) {
            v = c.target;
            c.rate = 0;
        }
        c.cur = v;
    }
}

void CSoundEngine::UpdateControllers(float) {
    // An active source also keeps its controller alive until every track has finished.
    m_controllers.erase(std::remove_if(m_controllers.begin(), m_controllers.end(),
                                       [&](const std::shared_ptr<CSoundController>& c) {
                                           return c.use_count() == 1 &&
                                                  std::none_of(m_bolt.begin(), m_bolt.end(), [&](const auto& b) {
                                                      return b->controller == c.get();
                                                  });
                                       }),
                        m_controllers.end());
}

void CSoundEngine::mmiaUpdateBOLTSoundSources(float dt) {
    for (auto& b : m_bolt)
        if (b->active && !b->mmiaUpdateBOLTSoundSource(dt)) b->mmiaResetBOLTSoundSource(false);
}

// 0x163f70. SetListener supplies the matrix. UpdateListener 0x163ff8
// only services loading progress (native frame loop), an unused timer
// and SetEnvironment (PAL no-op). UpdateNotifications 0x164508 is empty.
bool CSoundEngine::Update(float dt) {
    if (m_lock != 0) return false;
    UpdateCategories(dt, false);
    UpdateControllers(dt);
    UpdateSources(dt);
    mmiaUpdateBOLTSoundSources(dt);
    return true;
}

void CSoundEngine::mmiaStopAllSounds() {
    MMI::StopAllSamples();
    MMI::DrainStoppedSamples();
}

void CSoundEngine::mmiaStopAllBOLTSources() {
    for (auto& b : m_bolt) {
        if (!b->active) continue;
        for (int k = 0; k < b->count; ++k)
            if (b->flags[k] & 1) MMI::StopSample(b->handle[k]);
        b->mmiaResetBOLTSoundSource(false);
    }
}

void CSoundEngine::mmiaStopAllControllersBOLTSources(CSoundController* c) {
    for (auto& b : m_bolt) {
        if (!b->active || b->controller != c || c->crc != b->crc) continue;
        for (int k = 0; k < b->count; ++k)
            if (b->flags[k] & 1) MMI::StopSample(b->handle[k]);
        b->mmiaResetBOLTSoundSource(false);
    }
}

// ---------------------------------------------------------------------------------------------------------------
void CBOLTSoundSource::mmiaResetBOLTSoundSource(bool) {
    playback.reset();
    if (source && source->notify) source->finished = true;
    if (controller && controller->bolt == this) controller->bolt = nullptr;
    stopTimer = 0;
    active = false;
    is3D = false;
    volume = 0;
    controller = nullptr;
    source = nullptr;
    variant = 0;
    param5 = 0;
    param6 = false;
    dist0 = dist1 = value = 0;
    crc = 0;
    cueFlags = 0;
    for (int i = 0; i < kTracks; ++i) {
        flags[i] = 0;
        state[i] = 0;
        handle[i] = -1;
        streamInfo[i].sound.reset();
        sflags[i] = 0;
        length[i] = 0;
        track[i] = -1;
        loops[i] = 0;
        loopsDone[i] = 0;
        startDelay[i] = 0;
        delay[i] = 0;
        played[i] = 0;
    }
}

// mmiaSetVolume3D (0x160a20): full gain inside the near distance, then linear falloff and stereo pan.
std::array<float, 2> CBOLTSoundSource::StereoGains(const fsw::scene::Vec3& position,
                                                 const fsw::scene::Mat4& listener) const {
    const float near = (cueFlags & 0x20) && dist0 == 0.0f && dist1 == 0.0f ? 15.0f : dist0;
    const float falloff = (cueFlags & 0x20) && dist0 == 0.0f && dist1 == 0.0f ? 0.5f : value;
    const auto offset = position - listener.Translation();
    const float distance = std::sqrt(fsw::scene::Dot(offset, offset));
    const float range = near + near * 3.0f;
    float gain = 0.0f;
    if (distance <= near) {
        gain = volume;
    } else if (0.0f < range && distance <= range + 5.0f) {
        gain = std::clamp(volume * (1.0f - (distance - near) / range * falloff), 0.0f, volume);
    }
    // Mode 0 jumps to 0x161054 with equal gains. Downmixing after stereo clipping loses
    // volume for a source off to one side. Console Dolby mode 2 uses the native stereo mix
    // here, as in the Audio menu (no console encoder or angle tracking at 0x160ea4).
    if (CSettings::Get()->soundType == 0) return {gain, gain};
    const float pan = distance == 0.0f ? 0.0f : fsw::scene::Dot(listener.Row(2), offset * (1.0f / distance)) * 0.8f;
    return {std::clamp(gain - gain * pan, 0.0f, 1.0f), std::clamp(gain + gain * pan, 0.0f, 1.0f)};
}

void CBOLTSoundSource::UpdateTrackVolume(int trackIndex) {
    if (is3D && controller && controller->position) {
        const auto gains = StereoGains(*controller->position, CSoundEngine::Get()->m_listener);
        MMI::SetSampleAttenDirect(handle[trackIndex], int16_t(gains[0] * 16383.0f), int16_t(gains[1] * 16383.0f));
    } else {
        MMI::SetSampleVolume(handle[trackIndex], volume);
    }
}

// 0x1600c0: starts the tracks (after their delays), follows them, replays loops, fades, stops. False when every
// track has finished (the source is then free).
bool CBOLTSoundSource::mmiaUpdateBOLTSoundSource(float dt) {
    if (sPausedAll) return true;
    if ((cueFlags & 0x40) && sPausedUI) return true;
    if ((cueFlags & 8) && sPausedEffects) return true;
    if ((cueFlags & 0x20) && sPausedSpeech) return true;
    if ((cueFlags & 0x10) && sPausedMusic) return true;
    if (playback) {
        auto* engine = CSoundEngine::Get();
        std::array<float,2> gains{volume,volume};
        if (is3D && controller && controller->position)
            gains = StereoGains(*controller->position,engine->m_listener);
        // The PS2's mixture left room for the nearer side to be louder; a bank's sound is at its full volume already.
        for (float& gain : gains) gain = std::min(gain,volume) * bankScale;
        for (auto& layer : playback->tracks)
            layer.update(unsigned(std::lround(dt*1000)),gains);
    }
    int finished = 0;
    for (int i = 0; i < count; ++i) {
        if (state[i] == 1) {
            if (flags[i] & 4) {
                state[i] = 2;
                continue;
            }
            if (flags[i] & 0x80) {
                delay[i] -= dt;
                if (delay[i] <= 0.0f) flags[i] &= ~0x80u;
                continue;
            }
            if (flags[i] & 0x10) {
                delay[i] -= dt;
                if (delay[i] > 0.0f) continue;
                flags[i] &= ~0x10u;
            }
            const uint16_t sf = sflags[i];
            MMI::AudioSample* s = nullptr;
            if (member[i] == ~0u) {
                // Local event playback or an unavailable recording.
                state[i] = 2;
                continue;
            } else if (!(sf & mma::kStream)) {
                s = static_cast<MMI::AudioSample*>(MMI::GetBOLTMember(MMI::fswaudio_Ptr, member[i]));
            } else {
                const int rate = mma::StreamRate(uint8_t(sf));
                MMI::BOLTLib* lib = crc == 0xe6ce46a0 ? MMI::mmivideo_Ptr : MMI::fswaudio_Ptr;
                const uint32_t id = crc == 0xe6ce46a0 ? 0x30000 : member[i];
                MMI::AudioSample& info = streamInfo[i];
                info = MMI::AudioSample{};
                if (lib && MMI::CreateAudioStreamInfoForBOLTMember(lib, id, rate, sf & mma::kStereo, &info.info)) {
                    info.lib = lib;
                    s = &info;
                }
            }
            sample[i] = s;
            const int loopFlag = (sf & mma::kLoop) ? int(flags[i] & 8) : 0;
            if (s) {
                unsigned pri = 1;
                if (sf & mma::kStream) {
                    pri = 100;
                    if (!(cueFlags & 0x20)) pri = (cueFlags & 0x10) ? 50 : 10;
                }
                handle[i] = MMI::PlaySampleWithFlagsVolumeRatePriChain(s, loopFlag, s->info.rate, volume, volume, pri,
                                                                        nullptr);
                if (is3D && controller && controller->position) UpdateTrackVolume(i);
            }
            state[i] = 2;
            continue;
        }
        if (state[i] != 2) continue;
        played[i] += dt;
        if (is3D && controller && controller->position) UpdateTrackVolume(i);
        if (source) {
            if (!is3D && source->volumeChanged) {
                source->volumeChanged = false;
                MMI::SetSampleVolume(handle[i], volume);
            }
            source->dirty84 = false;
            source->dirtyBC = false;
        }
        if (flags[i] & 4) {
            startDelay[i] -= dt;
            if (startDelay[i] > 0.0f) continue;
            if (loops[i] != 0 && (sflags[i] & mma::kLoop)) {
                flags[i] &= ~4u;
                continue;
            }
            ++finished;
            continue;
        }
        if (stopTimer != 0.0f) {
            stopTimer -= dt;
            if (stopTimer <= 0.0f) {
                stopTimer = 0;
                const uint32_t mark = (flags[i] & 0x100) ? 0x20 : 2;
                for (int k = 0; k < count; ++k) flags[k] |= mark;
                return true;
            }
        }
        if (flags[i] & 0x20) {
            volume -= dt * 0.33f;
            if (volume < 0.0f) {
                volume = 0;
                flags[i] &= ~0x20u;
            }
            UpdateTrackVolume(i);
            if (!(flags[i] & 0x20)) {
                if (!(flags[i] & 0x40)) {
                    flags[i] |= 2;
                } else {
                    MMI::StopSample(handle[i]);
                    played[i] = length[i];
                }
            }
        }
        if (flags[i] & 2) {
            ++finished;
            MMI::StopSample(handle[i]);
            continue;
        }
        if (!(flags[i] & 8)) {
            // Source reuse and loop draws must not depend on mixer pacing,
            // voice stealing, or a local recording's sample rate.
            if (played[i] >= length[i] - 0.25f) {
                int& l = loops[i];
                if (l != 0 && (sflags[i] & mma::kLoop) && (l = l - 1) > 0) {
                    played[i] = 0;
                    ++loopsDone[i];
                    flags[i] |= 0xc0;
                    delay[i] = 0.5f;
                    CSoundEngine::Get()->mmiaPlay(controller, source, this, crc, param5, param6);
                    return true;
                }
                ++finished;
                continue;
            }
        } else {
            if (length[i] <= played[i]) {
                if (--loops[i] < 1) {
                    ++finished;
                    continue;
                }
                played[i] = 0;
                ++loopsDone[i];
            }
            if ((flags[i] & 0x40) && !(flags[i] & 0x20)) {
                flags[i] |= 0xc0;
                delay[i] = 0.5f;
                CSoundEngine::Get()->mmiaPlay(controller, source, this, crc, param5, param6);
                return true;
            }
        }
        if (!(flags[i] & 0x20)) {
            const bool changed = (cueFlags & 1) ? CSoundEngine::Get()->mmiaHasParameterChangedTrack(source) ||
                                                      CSoundEngine::Get()->mmiaHasInteractiveMusicChanged(crc)
                                                : CSoundEngine::Get()->mmiaHasInteractiveMusicChanged(crc);
            if (changed) flags[i] |= 0x60;
        }
    }
    if (count <= finished) {
        if (source && source->notify) source->finished = true;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
void CSoundController::Play() { CSoundEngine::Get()->mmiaPlay(this, source, nullptr, crc, param, flag); }

bool CSoundController::Stop(bool) {
    CSoundEngine::Get()->mmiaStopAllControllersBOLTSources(this);
    return true;
}

bool CSoundController::SetParameter(const char* name, float value) {
    if (!source) return false;
    source->paramCRC = CalcLowerCRC(name);
    source->paramValue = value;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
CInteractiveMusic* CInteractiveMusic::Get() {
    if (!sMusic) sMusic = std::make_unique<CInteractiveMusic>();
    return sMusic.get();
}

bool CInteractiveMusic::Init(uint32_t cue) {
    if (m_ctrl) return false;
    if (m_cue != cue) {
        m_cue = cue;
        m_intensity = -100;
    }
    return true;
}

bool CInteractiveMusic::Play(uint32_t cue) {
    if (m_ctrl && m_cue == cue) return true;
    if (m_cue == 0 && cue == 0) return false;
    Stop();
    if (cue != 0) m_cue = cue;
    m_intensity = -100;
    m_ctrl = CSoundEngine::Get()->PlayControlledMultichannel(m_cue, -1.0f, true);
    return Update(0.0f);
}

void CInteractiveMusic::Stop() {
    if (m_ctrl) {
        m_ctrl->Stop(true);
        m_ctrl.reset();
    }
}

// 0x15fcc0. The bucket weights stay at their loaded values (original multiplier 1.0).
bool CInteractiveMusic::Update(float) {
    if (m_ctrl) {
        const bool silent = CSoundEngine::Get()->GetCategoryVolume(CSoundEngine::kMusic) == 0.0f;
        if (silent && !m_paused) CSoundEngine::Get()->Pause(CSoundEngine::kMusic);
        if (!silent && m_paused) CSoundEngine::Get()->Resume(CSoundEngine::kMusic);
        m_paused = silent;
    }
    const int intensity = fsw::game::CAIVOManager::Get()->MusicIntensity();
    if (intensity < 0) return false;
    if (std::abs(m_intensity - intensity) >= 100) {
        m_intensity = intensity;
        return CSoundEngine::Get()->SetVariable(0, intensity);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
void AdjustSoundLevel(float v) {
    CSoundEngine::Get()->SetCategoryVolume(CSoundEngine::kEffects, v);
    CSoundEngine::Get()->SetCategoryVolume(CSoundEngine::kUI, v);
    CSettings::Get()->soundLevel = v;
}

void AdjustMusicLevel(float v) {
    CSoundEngine::Get()->SetCategoryVolume(CSoundEngine::kMusic, v);
    CSettings::Get()->musicLevel = v;
}

void AdjustSpeechLevel(float v) {
    CSoundEngine::Get()->SetCategoryVolume(CSoundEngine::kSpeech, v);
    CSettings::Get()->speechLevel = v;
}
