// Tests for FSW's sound code (fsw/sound, fsw/managers/random_manager): the .mma bank reader and mmiaPlay2's cue search
// on a synthetic bank, the random generators, the category volumes and the options' levels. `sound_tests --data`
// loads the install in FSW_TEST_INSTALL as the boot does (exit 77 = skipped when not set): every bank parses, every
// sample and stream a cue names decodes, the effects fit in SPU memory, and a menu sound and the shell music play
// through CSoundEngine and the native driver.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "bolt/mmifile.h"
#include "effects/birds.h"
#include "game/ai.h"
#include "game/ai_voice.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/objects.h"
#include "game/orator.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/pakview.h"
#include "main/wld.h"
#include "main/settings.h"
#include "ui/shell.h"
#include "ui/ui_video.h"
#include "managers/random_manager.h"
#include "media/vag.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "import/ps2/mma.h"
#include "sound/ps2_world_music.h"
#include "sound/timing.h"
#include "sound/sound_engine.h"

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

namespace {

// A bank with `n` one-variant cues (CRC 0x1000 * (i + 1), one sample each) and a two-variant cue 0x7fff0000.
std::vector<uint8_t> MakeBank(int n) {
    std::vector<uint32_t> dir, data;
    std::vector<std::pair<uint32_t, std::vector<uint32_t>>> recs;
    for (int i = 0; i < n; ++i) {
        const uint32_t crc = 0x1000u * uint32_t(i + 1);
        recs.push_back({crc, {crc, 1, uint32_t(-400), 0, 5, 6, 0x800, 0x40, 1, 0x01030000u + uint32_t(i),
                              0x00020100u | 0xff, 0x2000u << 8 | 0x0b}});
    }
    // two variants: counts 1 and 2; members / infos / flags lists hold variant 0's then variant 1's
    recs.push_back({0x7fff0000u,
                    {0x7fff0000u, 2, uint32_t(-100), 0, 0, 0, 0, 0x10, uint32_t(-200), 0, 0, 0, 0, 0x10, 1, 2,
                     0x20001, 0x20002, 0x20003, 0x000, 0x100, 0x200, 0x1015, 0x1015, 0x1015}});
    const uint32_t count = uint32_t(recs.size());
    const uint32_t dataOffset = 12 + count * 8;
    uint32_t off = 0;
    for (auto& r : recs) {
        dir.push_back(r.first);
        dir.push_back(off);
        data.insert(data.end(), r.second.begin(), r.second.end());
        off += uint32_t(r.second.size() * 4);
    }
    std::vector<uint32_t> w = {0x31414d4d, count, dataOffset};  // "MMA1"
    w.insert(w.end(), dir.begin(), dir.end());
    w.insert(w.end(), data.begin(), data.end());
    std::vector<uint8_t> b(w.size() * 4);
    std::memcpy(b.data(), w.data(), b.size());
    return b;
}

void testIncompleteBanks() {
    namespace fs = std::filesystem;
    const auto oldPath = MMI::GetBOLTPath();
    const auto dir = fs::temp_directory_path() /
                     ("fsw_sound_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(dir)) {
        CHECK(false);
        return;
    }
    fs::create_directory(dir / "BOLT");
    MMI::SetBOLTPath(dir);
    ResetFSWFileSystem();
    const uint8_t header[MMI::kBOLTHeaderSize] = {'B', 'O', 'L', 'T', MMI::kBOLTVersion};
    std::ofstream(dir / "BOLT" / "FSWAUDIO.BLT", std::ios::binary)
        .write(reinterpret_cast<const char*>(header), sizeof header);
    const auto bank = MakeBank(1);
    const auto writeBank = [&](const char* name) {
        std::ofstream(MMI::MakePlatformFilePath(MmaFileName(name).c_str()), std::ios::binary)
            .write(reinterpret_cast<const char*>(bank.data()), std::streamsize(bank.size()));
    };
    writeBank("Ambient");
    auto* engine = CSoundEngine::Get();
    CHECK(!engine->LoadMMASoundBanks());
    CHECK(engine->Banks().empty() && !MMI::fswaudio_Ptr);
    for (const auto& entry : kSoundBanks) writeBank(entry.name);
    CHECK(engine->LoadMMASoundBanks() && engine->Banks().size() == 11);
    CSoundEngine::Destroy();
    MMI::CloseBOLTLib(&MMI::fswaudio_Ptr);
    ResetFSWFileSystem();
    MMI::SetBOLTPath(oldPath);
    fs::remove_all(dir);
}

void testBank() {
    for (int n : {1, 2, 3, 7, 16, 40, 100, 255}) {
        const std::vector<uint8_t> b = MakeBank(n);
        mma::Bank bank;
        CHECK(bank.Parse(b.data(), b.size()));
        CHECK(bank.Count() == uint32_t(n + 1));
        int found = 0;
        for (int i = 0; i < n; ++i) {
            const long r = bank.Find(0x1000u * uint32_t(i + 1));
            found += r >= 0 && bank.Word(size_t(r)) == 0x1000u * uint32_t(i + 1);
        }
        CHECK(found == n);
        CHECK(bank.Find(0x7fff0000u) >= 0);
        CHECK(bank.Find(0x1001) == -1);
        CHECK(bank.Find(0xffffffffu) == -1);
        CHECK(bank.Find(0) == -1);
    }
    const std::vector<uint8_t> b = MakeBank(3);
    mma::Bank bank;
    CHECK(bank.Parse(b.data(), b.size()));
    mma::Cue c;
    CHECK(bank.ReadCue(1, &c));
    CHECK(c.crc == 0x2000 && c.variants.size() == 1);
    CHECK(c.variants[0].atten == -400 && c.variants[0].flags == 0x40 && c.variants[0].dist0 == 5 &&
          c.variants[0].dist1 == 6 && c.variants[0].value == 0x800);
    CHECK(c.variants[0].samples.size() == 1);
    const mma::Sample& s = c.variants[0].samples[0];
    CHECK(s.member == 0x030001 && s.priority == 1 && s.loops == 0xff && s.track == 1 && s.soundIndex == 2);
    CHECK(s.flags == 0x0b && std::fabs(s.length - 2.0f) < 1e-6f);
    CHECK(mma::StreamRate(s.flags) == 12000);
    CHECK(bank.ReadCue(3, &c));
    CHECK(c.crc == 0x7fff0000u && c.variants.size() == 2);
    CHECK(c.variants[0].samples.size() == 1 && c.variants[1].samples.size() == 2);
    CHECK(c.variants[0].samples[0].member == 0x20001 && c.variants[1].samples[1].member == 0x20003);
    CHECK(c.variants[1].samples[1].track == 2 && c.variants[1].atten == -200);
    // a record cut short is refused; so is a file that is not a bank
    mma::Bank cut;
    CHECK(cut.Parse(b.data(), b.size() - 8));
    CHECK(!cut.ReadCue(3, &c));
    CHECK(!cut.Parse(b.data() + 4, b.size() - 4));
    CHECK(mma::StreamRate(0x10) == 24000 && mma::StreamRate(0x20) == 48000 && mma::StreamRate(0x18) == 12000 &&
          mma::StreamRate(0) == 12000);
    CHECK(MmaFileName("Complex_ambient") == "Bolt\\Complex.mma");
    CHECK(MmaFileName("Menu") == "Bolt\\Menu.mma");
}

void testRandom() {
    ZeroRandom r;
    CHECK(r.GetRand() == 0x3c6ef35fu);
    CHECK(r.GetRand() == 0x3c6ef35fu * 0x19660du + 0x3c6ef35fu);
    ZeroRandom a(1234);
    for (int i = 0; i < 1000; ++i) {
        const uint32_t v = a.GetRand(7);
        CHECK(v < 7);
        if (v >= 7) break;
    }
    ZeroRandom z;
    CHECK(z.GetRand(0x400) == uint32_t((uint64_t(0x3c6ef35fu) * 0x400) >> 32));
    CHECK(CRandomManager::Get()->GetSoundRand() != CRandomManager::Get()->GetSkyRand());
    CHECK(CRandomManager::Get()->GetSoundRand()->Seed() == 0);
    CRandomManager::Destroy();
}

// No sound bank or mixer. The PAL selection, queue wait and slot lifetime
// must survive missing recordings and a paused category.
void testSilentTiming() {
    auto* engine = CSoundEngine::Get();
    engine->Setup();
    auto* random = CRandomManager::Get();
    ZeroRandom expected(0x81cf8b52);
    random->GetSkyRand()->SetSeed(expected.Seed());
    constexpr unsigned ticks[] = {7195, 5593, 3616, 5545};
    const float duration = float(ticks[expected.GetRand(4)]) / 4096;
    expected.GetRand(1);
    const auto ctrl = engine->PlayControlled(0x5946923a);
    CHECK(ctrl && ctrl->bolt && ctrl->length == duration + 0.25f);
    CHECK(random->GetSkyRand()->Seed() == expected.Seed());
    CHECK(random->GetSoundRand()->Seed() == 0);
    engine->Pause(CSoundEngine::kSpeech);
    engine->Update(duration);
    engine->Resume(CSoundEngine::kSpeech);
    engine->Update(duration - 1.f / 4096);
    CHECK(ctrl && ctrl->bolt);
    engine->Update(1.f / 4096);
    CHECK(ctrl && !ctrl->bolt);
    CSoundEngine::Destroy();
    CRandomManager::Destroy();
}

void testCueCounters() {
    auto* engine = CSoundEngine::Get();
    const auto play = [engine](uint32_t cue) { return engine->mmiaPlay(nullptr, nullptr, nullptr, cue, -1, false); };
    for (int level = 0; level < 2; ++level) {
        engine->Setup();
        // PAL 0x161e90. Each group shares its own phase across different cues.
        CHECK(play(0xb311e7bd));
        CHECK(play(0x5668cc7f));
        CHECK(!play(0x9a8a80a6));
        CHECK(play(0x90c727de));
        CHECK(!play(0x56888063));
        CHECK(play(0x50e82f55));
        CHECK(!play(0x3b0e9c02));
        CHECK(play(0xa9112324));
        CHECK(!play(0x6271f6e3));
        CHECK(play(0x3b0e9c02));
        engine->ResetForLevel();
    }
    CSoundEngine::Destroy();
    CRandomManager::Destroy();
}

void testSharedTrackSelection() {
    auto* engine = CSoundEngine::Get();
    engine->Setup();
    auto source = engine->Get3DSource();
    source->paramCRC = 0x7014d40f;
    CHECK(engine->mmiaPlay(nullptr, source.get(), nullptr, 0x913773a9, -1, false));
    for (uint32_t cue : {0x913773a9u, 0x70946d48u, 0x9c745570u}) {
        const auto c = engine->PlayControlled(cue);
        CHECK(c && c->bolt && c->bolt->count == 1 && c->bolt->track[0] == 1);
    }
    CHECK(engine->mmiaPlay(nullptr, nullptr, nullptr, 0x2536fcb5, -1, false));
    const auto delayed = engine->PlayControlled(0x91f6c453);
    CHECK(delayed && delayed->bolt && delayed->bolt->delay[0] == 0.1f && (delayed->bolt->flags[0] & 0x10));
    const auto ordinary = engine->PlayControlled(0x5946923a);
    CHECK(ordinary && ordinary->bolt && ordinary->bolt->delay[0] == 0);
    CSoundEngine::Destroy();
    CRandomManager::Destroy();
}

void testLevelAudioState() {
    auto* engine = CSoundEngine::Get();
    engine->Setup();
    auto oldSource = engine->Get3DSource();
    CHECK(oldSource && engine->ActiveSources() == 1);
    const auto oldController = engine->PrepareControlledOn(oldSource, 0x913773a9, -1, false);
    fsw::scene::Mat4 listener;
    listener.m[3][0] = 42;
    engine->SetListener(listener);
    engine->SetVariable(0, 10000);
    engine->SetVariable(1, 10000);
    CHECK(CInteractiveMusic::Get()->Init(0xd7ca1ffe));
    CHECK(engine->mmiaPlay(nullptr, nullptr, nullptr, 0x2536fcb5, -1, false));
    engine->ResetForLevel();
    engine->Setup();
    CHECK(engine->ActiveSources() == 0 && engine->FreeSources() == 96);
    CHECK(oldController && !oldController->source);
    CHECK(engine->Variable(0) == 0 && engine->Variable(1) == 0);
    CHECK(engine->ListenerPosition().x == 0);
    const auto c = engine->PlayControlled(0x91f6c453);
    CHECK(c && c->bolt && !(c->bolt->flags[0] & 0x10));
    CHECK(!CInteractiveMusic::Get()->Play(0));
    for (const auto& b : engine->Sources()) CHECK(!b->active || b->crc != 0xd7ca1ffe);
    CSoundEngine::Destroy();
    CRandomManager::Destroy();
}

void testVolumes() {
    CSoundEngine* e = CSoundEngine::Get();
    e->Setup();
    CHECK(e->GetCategoryVolume(CSoundEngine::kMusic) == 1.0f);
    AdjustMusicLevel(0.25f);
    CHECK(gfMMIAVolumeMusic == 0.25f && CSettings::Get()->musicLevel == 0.25f);
    CHECK(e->GetCategoryVolume(CSoundEngine::kMusic) == 0.25f);
    AdjustSoundLevel(0.5f);
    CHECK(gfMMIAVolumeEffects == 0.5f && gfMMIAVolumeUI == 0.5f && CSettings::Get()->soundLevel == 0.5f);
    AdjustSpeechLevel(2.0f);  // clamped by SetCategoryVolume
    CHECK(gfMMIAVolumeSpeech == 1.0f);
    CHECK(CSoundEngine::CalcLogVolume(1.0f) == 0 && CSoundEngine::CalcLogVolume(0.0f) == -10000 &&
          CSoundEngine::CalcLogVolume(0.1f) == -2000);
    CHECK(CSoundEngine::NeverPlays(0xb80ccdc4u) && !CSoundEngine::NeverPlays(0x520454e7u));
    // a cue no bank has does not play
    e->Play(CalcStrCRC("Menu::no_such_cue"));
    int active = 0;
    for (const auto& b : e->Sources()) active += b->active;
    CHECK(active == 0);
    CSoundEngine::Destroy();
    CSettings::Destroy();
}

// The CSoundSource pool (Setup 0x163500, Get3DSource 0x164c48, GetTemp3DSource 0x164b70, UpdateSources 0x164300,
// CSoundSource::Update 0x1655b8) and GetSourceLoad 0x164af8
void testSourcePool() {
    CSoundSource moving(true);
    moving.dirtyBC = false;
    moving.SetVelocity({});
    CHECK(!moving.dirtyBC);
    moving.SetVelocity({1, 2, 3});
    CHECK(moving.dirtyBC && moving.velocity.x == 1 && moving.velocity.y == 2 && moving.velocity.z == 3);
    moving.dirtyBC = false;
    moving.SetVelocity({1, 2, 3});
    CHECK(!moving.dirtyBC);
    moving.SetVelocity({1, 2, -3});
    CHECK(moving.dirtyBC && moving.velocity.z == -3);
    moving.Reset();
    CHECK(moving.dirtyBC && moving.velocity.x == 0 && moving.velocity.y == 0 && moving.velocity.z == 0);

    CSoundEngine* e = CSoundEngine::Get();
    e->Setup();
    CHECK(e->FreeSources() == 96 && e->ActiveSources() == 0 && e->GetSourceLoad() == 0.0f);
    auto held = e->Get3DSource();  // a soldier's +0x638
    CHECK(held->inUse && held->waiting == 1 && e->GetSourceLoad() == 1.0f / 80.0f);
    auto flat = e->Get2DSource();  // 2D: active, not counted
    CHECK(!flat->is3D && e->ActiveSources() == 2 && e->GetSourceLoad() == 1.0f / 80.0f);
    flat.reset();
    e->Update(0.02f);  // first update: everything stays
    CHECK(e->ActiveSources() == 2);
    e->Update(0.02f);  // the released 2D source (no notify) goes back
    CHECK(e->ActiveSources() == 1 && e->GetSourceLoad() == 1.0f / 80.0f);
    for (int i = 0; i < 5; ++i) e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 1.0f / 80.0f && held->age > 0.13f);  // the holder keeps it
    // a temporary source whose sound no BOLT source took (+0x80 still 1): one update, then free
    e->GetTemp3DSource({1, 2, 3});
    CHECK(e->GetSourceLoad() == 2.0f / 80.0f);
    e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 2.0f / 80.0f);
    e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 1.0f / 80.0f);
    // a playing temporary source (+0x80 cleared by mmiaPlay2) stays until its sound ends (+0x85)
    CSoundSource* playing = e->GetTemp3DSource({0, 0, 0}).get();
    playing->waiting = 0;
    for (int i = 0; i < 4; ++i) e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 2.0f / 80.0f && playing->inUse);
    playing->finished = true;
    e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 1.0f / 80.0f && !playing->inUse);
    held.reset();
    e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 0.0f && e->FreeSources() == 96);
    // the 80 3D sources are the most it counts; an 81st is a new source outside the pool
    std::vector<std::shared_ptr<CSoundSource>> all;
    for (int i = 0; i < 40; ++i) all.push_back(e->Get3DSource());
    flat = e->Get2DSource();
    CHECK(fsw::effects::Birds::CanVocalize());
    all.push_back(e->Get3DSource());
    CHECK(!fsw::effects::Birds::CanVocalize());
    flat.reset();
    e->Update(0.02f);
    e->Update(0.02f);
    for (int i = 41; i < 81; ++i) all.push_back(e->Get3DSource());
    CHECK(e->GetSourceLoad() == 1.0f && !all.back()->inUse && e->ActiveSources() == 80);
    CHECK(all.back()->volume == 1.0f && all.back()->dirtyBC && all.back()->waiting == 0);
    // Get2DSource also constructs a positional source when all 16 flat slots are held.
    for (int i = 0; i < 16; ++i) {
        all.push_back(e->Get2DSource());
        CHECK(!all.back()->is3D && all.back()->inUse);
    }
    auto overflow = e->Get2DSource();
    CHECK(overflow->is3D && !overflow->inUse && overflow->volume == 1.0f && overflow->dirtyBC);
    CHECK(e->ActiveSources() == 96 && e->FreeSources() == 0 && e->GetSourceLoad() == 1.0f);
    all.clear();
    e->Update(0.02f);
    e->Update(0.02f);
    CHECK(e->ActiveSources() == 0 && e->FreeSources() == 96);
    const auto refused = e->GetTemp3DSource({});
    CHECK(!e->PlayOn(refused, 0x070eb33b));
    CHECK(refused->finished);
    CHECK(e->PlayOn(e->Get3DSource(), 0x5946923a));
    CSoundEngine::Destroy();
    CSettings::Destroy();
}

// Get3DSource + Play + Release (PlayOnReleased3DSource: CPlanecrash::MakeFlame, the chapter scripts, CCinematic's SOUND
// rows): counted for its first update only; a held source's position moves what plays on it (MoveSource);
// PrepareControlledOn hands out the controller without playing
void testReleasedAndMovedSources() {
    CSoundEngine* e = CSoundEngine::Get();
    e->Setup();
    auto c = e->PlayOnReleased3DSource(0x12345678u, -1.0f, {4, 5, 6});
    CHECK(c && c->source && c->source->is3D && c->source->notify == false && e->GetSourceLoad() == 1.0f / 80.0f);
    CHECK(c->position && c->position->x == 4.0f && c->position->z == 6.0f && !c->ownedSource);
    e->Update(0.02f);  // the first update keeps it
    CHECK(e->GetSourceLoad() == 1.0f / 80.0f);
    e->Update(0.02f);  // nobody holds it and it is not notified: free again
    CHECK(e->GetSourceLoad() == 0.0f);
    auto held = e->Get3DSource();
    held->position = {1, 0, 0};
    auto loop = e->PrepareControlledOn(held, 0x12345678u);
    CHECK(loop && loop->source == held.get() && !loop->bolt && loop->position && loop->position->x == 1.0f);
    CHECK(loop->SetParameter("tank_speed", 0.5f) && held->paramValue == 0.5f);
    e->MoveSource(*held, {7, 8, 9});
    CHECK(held->position.y == 8.0f && loop->position->y == 8.0f);
    for (int i = 0; i < 3; ++i) e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 1.0f / 80.0f);
    held.reset();
    loop.reset();
    e->Update(0.02f);
    CHECK(e->GetSourceLoad() == 0.0f);
    CSoundEngine::Destroy();
    CSettings::Destroy();
}

void testPositionalSpeech() {
    CBOLTSoundSource source;
    source.cueFlags = 0x24;
    source.volume = 0.8f;
    fsw::scene::Mat4 listener;
    listener.m[2][0] = 1.0f;
    listener.m[2][2] = 0.0f;
    listener.m[3][0] = 5.0f;

    const auto center = source.StereoGains({5.0f, 0.0f, 0.0f}, listener);
    CHECK(center[0] == 0.8f && center[1] == 0.8f);
    const auto right = source.StereoGains({25.0f, 0.0f, 0.0f}, listener);
    const auto left = source.StereoGains({-15.0f, 0.0f, 0.0f}, listener);
    CHECK(std::fabs(right[0] - 0.1533333f) < 1e-6f && right[1] == 1.0f);
    CHECK(left[0] == right[1] && left[1] == right[0]);
    // PAL mode zero skips the pan completely, including its per-channel clamp.
    auto* settings = CSettings::Get();
    const int previous = settings->soundType;
    settings->soundType = 0;
    const auto mono = source.StereoGains({25.0f, 0.0f, 0.0f}, listener);
    CHECK(std::fabs(mono[0] - 0.7666667f) < 1e-6f && mono[0] == mono[1]);
    CHECK(source.StereoGains({-15.0f, 0.0f, 0.0f}, listener) == mono);
    settings->soundType = previous;
    const auto distant = source.StereoGains({5.0f, 0.0f, 70.0f}, listener);
    CHECK(distant[0] == 0.0f && distant[1] == 0.0f);
}

double Rms(const std::vector<int16_t>& s) {
    double a = 0;
    for (int16_t v : s) a += double(v) * v;
    return s.empty() ? 0 : std::sqrt(a / double(s.size()));
}

// One VBlank of the original's loop: the sound engine's update, the housekeeping, 960 frames of output.
double Frame(std::vector<int16_t>& out) {
    CSoundEngine::Get()->Update(0.02f);
    MMI::BOLTVBlankCount = MMI::BOLTVBlankCount + 1;
    MMI::AudioHousekeeping();
    out.assign(960 * 2, 0);
    MMI::AudioMixer()->Render(out.data(), 960);
    return Rms(out);
}

void testOratorInterruption(CSoundEngine& sound) {
    using namespace fsw::game;
    CHuman body;
    CAISoldier speaker;
    speaker.body = &body;
    speaker.name = CalcStrCRC("Devereux");

    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t saved = sky->Seed();
    sky->SetSeed(0x81cf8b52u);
    CAIOrator orator(&speaker);
    const std::string cue = CAIOrator::ChooseStressedCue("SelectAR", &speaker);
    orator.AddOration(cue, 5.0f);
    const auto first = orator.ctrl;
    CHECK(first && first->bolt && orator.timeLeft > 0.0f);

    // Advance the logic timer while leaving the audio source active.
    orator.Update(orator.timeLeft);
    CHECK(!orator.Busy(5.0f) && first && first->bolt);
    orator.AddOration(cue, 5.0f);
    CHECK(first && !first->bolt);
    CHECK(orator.ctrl && orator.ctrl != first && orator.ctrl->bolt);

    sound.mmiaStopAllBOLTSources();
    sky->SetSeed(saved);
}

void testRadioPlayback(CSoundEngine& sound) {
    using namespace fsw::game;
    CHuman viewedBody, remoteBody;
    CAISoldier viewed, speaker, teammate;
    CAITeam local, remote;
    viewed.body = &viewedBody;
    speaker.body = teammate.body = &remoteBody;
    viewed.actorFlags = speaker.actorFlags = teammate.actorFlags = 0;
    speaker.name = CalcStrCRC("Devereux");
    local.AddSoldier(viewed, true);
    remote.AddSoldier(speaker, true);
    remote.AddSoldier(teammate, false);
    CHUDCmd* hud = CHUDCmd::Get();
    hud->viewed = &viewed;
    remoteBody.curPos.x = 30.0f;
    remote.Idle(0.02f);
    CHECK(!remote.radioDistant);
    remoteBody.curPos.x = 31.0f;
    remote.Idle(0.02f);
    CHECK(remote.radioDistant);
    hud->viewed = nullptr;

    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t saved = sky->Seed();
    sky->SetSeed(0x81cf8b52u);  // captured after the subscriber roll and before PlaySound
    CAIOrator orator(&speaker);
    CAIOrator::Oration line;
    line.cue = CAIOrator::ChooseStressedCue("SelectAR", &speaker);
    line.priority = 5;
    line.radio = true;
    CHECK(CalcLowerCRC(CAIOrator::BuildCueName(&speaker, line.cue, true).c_str()) == 0x5946923au);
    static std::vector<std::string> playbackLog, requestLog;
    requestLog.clear();
    playbackLog.clear();
    MMI::SetBootLogSink([](const char* entry) {
        if (std::strncmp(entry, "oration request: ", 17) == 0) requestLog.emplace_back(entry);
        if (std::strncmp(entry, "oration: ", 9) == 0) playbackLog.emplace_back(entry);
    });
    const uint32_t savedVblank = MMI::BOLTVBlankCount;
    MMI::BOLTVBlankCount = 100;
    orator.AddOration(line);
    char dispatch[128];
    std::snprintf(dispatch, sizeof dispatch, "oration request: v=100 cue=5946923a speaker=%08x radio=1 available=1",
                  speaker.name);
    CHECK(requestLog == std::vector<std::string>{dispatch});
    CHECK(orator.ctrl && !orator.ctrl->bolt && orator.ctrl->soundIndex == 4330);
    CHECK(playbackLog.empty());

    CAIVOManager* voice = CAIVOManager::Get();
    const auto active = [&](uint32_t cue) -> const CBOLTSoundSource* {
        for (const auto& source : sound.Sources())
            if (source->active && source->crc == cue) return source.get();
        return nullptr;
    };
    std::vector<int16_t> samples;
    for (int tick = 0; tick < 24; ++tick) {
        MMI::BOLTVBlankCount = uint32_t(101 + tick);
        voice->Update(0.02f);
        Frame(samples);
    }
    CHECK(active(0x5946923au) == nullptr);
    CHECK(playbackLog.empty());
    MMI::BOLTVBlankCount = 125;
    voice->Update(0.02f);
    const auto* speech = active(0x5946923au);
    CHECK(speech && speech->soundIndex[0] == 4318 && speech->controller && !speech->controller->position);
    CHECK(speech && speech->source && speech->source->inUse && !speech->source->is3D &&
          orator.ctrl && speech->source == orator.ctrl->source);
    bool signedOff = false;
    for (int tick = 0; tick < 160; ++tick) {
        Frame(samples);
        voice->Update(0.02f);
        signedOff |= active(0x043f3decu) != nullptr;
    }
    CHECK(!signedOff && active(0x5946923au) == nullptr);
    char expected[128];
    std::snprintf(expected, sizeof expected, "oration: v=125 cue=5946923a speaker=%08x sound=4318",
                  speaker.name);
    CHECK(playbackLog == std::vector<std::string>{expected});
    MMI::SetBootLogSink(nullptr);
    MMI::BOLTVBlankCount = savedVblank;
    voice->Reset();
    sky->SetSeed(saved);
}

void testFirearmAudio(CSoundEngine& sound) {
    constexpr uint32_t rifleCue = 0x23017d74u;
    constexpr uint32_t sawCue = 0x8a692e9fu;
    constexpr uint32_t sawTail = 0x8f2b30e4u;
    using namespace fsw::game;
    ZeroWorld world;
    CSoldier soldier;
    CAISoldier actor;
    CWeapon weapon;
    soldier.world = &world;
    soldier.node = world.NewObject();
    soldier.physicsActive = true;
    soldier.aiSoldier = &actor;
    soldier.weapons[0] = &weapon;
    soldier.idleReq = IDLE_STD_SIGHT_RPG;
    soldier.queue.emplace_back();
    soldier.queue.front().mode = HumanAnim::IDLE;
    soldier.queue.front().idle = IDLE_STD_SIGHT_RPG;
    weapon.owner = &soldier;
    weapon.node = world.NewObject();
    weapon.muzzle = world.NewObject();
    weapon.clip = 30;
    weapon.clipSize = 30;
    weapon.typeCrc = 0x2b2b4a49u;
    weapon.fireInterval = 60.0f / 900.0f;
    const auto count = [&sound](uint32_t cue) {
        int playing = 0;
        for (const auto& source : sound.Sources())
            if (source->active && source->crc == cue && source->controller && source->controller->position)
                ++playing;
        return playing;
    };
    CSettings& settings = *CSettings::Get();
    const int previousMission = settings.missionIndex;
    settings.missionIndex = 1;

    const fsw::scene::Vec3 aim{10, 0, 0};
    CHECK(soldier.FireWorldBurst(aim, 3, 0, 0, false));
    CHECK(count(rifleCue) == 1 && weapon.clip == 29);
    CHECK(soldier.FireWorldBurst(aim, 3, 0, 0, false));
    CHECK(count(rifleCue) == 1 && weapon.clip == 28);
    soldier.DeActivate();
    soldier.Activate();

    weapon.typeCrc = 0xab99537cu;
    CHECK(soldier.FireWorldBurst(aim, 12, 0.4f, 0, false));
    CHECK(count(sawCue) == 1 && weapon.clip == 27);
    for (int tick = 0; tick < 47; ++tick) soldier.Update(0.02f);
    CHECK(count(sawCue) == 1 && weapon.clip == 16 && count(sawTail) == 0);
    soldier.Update(0.02f);
    CHECK(count(sawCue) == 0 && count(sawTail) == 1);
    soldier.DeActivate();
    CHECK(count(sawTail) == 1);

    sound.mmiaStopAllBOLTSources();
    soldier.Activate();
    weapon.typeCrc = 0xe1ff9411u;
    CHECK(soldier.FireWorldBurst(aim, 12, 0.4f, 0, false));
    CHECK(count(sawCue) == 1);
    soldier.DeActivate();
    CHECK(count(sawCue) == 0 && count(sawTail) == 1);

    sound.mmiaStopAllBOLTSources();
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject();
    world.Attach(world.NewObject(CalcStrID("cannon")), vehicle.node);
    LevelData level;
    LevelVehicle config{};
    config.weaponType = 0x124b3899;
    level.weapons = {{config.weaponType, 0, 750}};
    vehicle.BindBehaviors(level, config);
    const auto cues = CVehicle::EffectSound(config.weaponType, true);
    vehicle.PointFire(aim, true);
    for (int i = 0; i < 10; ++i) vehicle.Update(.02f);
    CHECK(count(cues.loop) == 1 && !count(cues.tail));
    vehicle.PointFire(aim, false);
    vehicle.Update(.02f);
    CHECK(count(cues.loop) == 1 && !count(cues.tail));
    for (int i = 0; i < 100; ++i) vehicle.Update(.02f);
    CHECK(!count(cues.loop) && count(cues.tail) == 1);
    vehicle.StopEffect();
    CHECK(count(cues.tail) == 1);
    sound.mmiaStopAllBOLTSources();
    vehicle.PointFire(aim, true);
    for (int i = 0; i < 10; ++i) vehicle.Update(.02f);
    CHECK(count(cues.loop) == 1);
    vehicle.StopEffect();
    CHECK(!count(cues.loop) && count(cues.tail) == 1);

    settings.missionIndex = previousMission;
    sound.mmiaStopAllBOLTSources();
}

void testLesson1CinematicSpeech(CSoundEngine& sound) {
    using namespace fsw::game;
    auto* cinema = CCinematicManager::Get();
    auto* orators = CAIOratorManager::Get();
    auto* ai = CAIManager::Get();
    auto* sky = CRandomManager::Get()->GetSkyRand();
    const uint32_t savedSeed = sky->Seed();
    const int savedMission = CSettings::Get()->missionIndex;
    sky->SetSeed(0);
    CSettings::Get()->missionIndex = 1;
    CAISoldier* speaker = ai->NewSoldier(CalcStrCRC("Devereux"), nullptr, 3, 0);
    ai->AddUSSoldier(speaker, kTeam0);
    cinema->Reset();
    cinema->useCommon = false;
    CHECK(cinema->CacheCinFiles(false, "training1"));
    CHECK(cinema->StartCinematic(speaker, CalcStrCRC("I_LessonOne_MiddleRoad")));
    for (int tick = 0; tick < 10; ++tick) {
        cinema->Update(0.02f);
        CHECK(!orators->Find(speaker));
    }
    cinema->Update(0.02f);
    const auto* orator = orators->Find(speaker);
    CHECK(orator && orator->ctrl && orator->ctrl->crc == 0xc4aff6fbu && orator->ctrl->soundIndex == 755);

    cinema->Reset();
    orators->Reset();
    ai->Reset();
    sound.mmiaStopAllBOLTSources();
    sky->SetSeed(savedSeed);
    CSettings::Get()->missionIndex = savedMission;
}

void testVoiceCinematicCamera() {
    using namespace fsw::game;
    auto* cinema = CCinematicManager::Get();
    auto* cameras = CCameraManager::Get();
    auto* camera = cameras->Main();
    auto* hud = CHUDCmd::Get();
    ZeroWorld world;
    CHuman viewedBody, cinematicBody;
    viewedBody.world = cinematicBody.world = &world;
    viewedBody.node = world.NewObject();
    cinematicBody.node = world.NewObject();
    fsw::scene::Mat4 target;
    target.m[3][0] = 12.0f;
    world.SetLocal(cinematicBody.node, target);
    CAISoldier viewed, actor;
    viewed.body = &viewedBody;
    actor.body = &cinematicBody;
    CAITeam team;
    team.leader = &actor;
    team.soldiers = {&viewed, &actor};
    actor.team = &team;
    camera->lookatVertOffset = {0.6f, 0.5f};
    camera->tiltOffset = {0.2f, 0.3f};
    camera->CutTo(world, viewedBody.node);
    hud->viewed = &viewed;

    cinema->Reset();
    CHECK(cinema->CacheCinFiles(true));
    constexpr uint32_t crc = 0x62015b44;
    ZeroRandom* sky = CRandomManager::Get()->GetSkyRand();
    ZeroRandom* ai = CRandomManager::Get()->GetAIRand();
    const uint32_t savedSky = sky->Seed(), savedAI = ai->Seed();
    sky->SetSeed(0);
    ai->SetSeed(0);
    CHECK(cinema->StartCinematic(&actor, crc, false, true, nullptr, 0.1f));
    cinema->Update(0.02f);
    CHECK(camera->viewed == viewedBody.node);
    cinema->Update(0.02f);
    CHECK(camera->viewed == cinematicBody.node && camera->reference == cinematicBody.node);
    CHECK(sky->Seed() == 0 && ai->Seed() == 0);
    CHECK(camera->vertExtra == 0.4f && camera->vertTarget == 0.4f && camera->vertRate == 0.0f);
    CHECK(camera->lookatVertOffset[0] == 0.0f && camera->lookatVertOffset[1] == 0.5f);
    CHECK(camera->tiltOffset[0] == 0.1f && camera->tiltOffset[1] == 0.3f);
    CHECK(camera->cineZoom == 0.0f);

    int frames = 0;
    for (; frames < 200 && !cinema->IsDone(); ++frames) cinema->Update(0.02f);
    CHECK(frames == 175);
    CHECK(cinema->IsDone() && !cinema->Cineractive());
    // A return flyby can retarget one camera node while the other continues to follow the outgoing actor.
    CHECK(camera->viewed == viewedBody.node || camera->reference == viewedBody.node);
    CHECK(camera->vertExtra == 0.4f && camera->vertTarget == 0.0f && camera->vertRate == -0.4f);
    CHECK(camera->lookatVertOffset[0] == 0.6f && camera->tiltOffset[0] == 0.2f);
    std::printf("Voice cinematic camera: first camera row at update 2, restored after %d more updates\n", frames);

    for (int tick = 0; tick < 51; ++tick) camera->Update(0.02f);
    CHECK(camera->vertExtra == 0.0f);

    CHECK(cinema->StartCinematic(&actor, crc, false, true, nullptr, 0.1f));
    cinema->Update(0.02f);
    cinema->Update(0.02f);
    CHECK(camera->vertTarget == 0.4f);
    cinema->killOnStart = true;
    CHECK(cinema->StartCinematic(&actor, crc, false, true, nullptr, 0.1f));
    cinema->Update(0.02f);
    CHECK(cinema->Current() == crc && !cinema->IsDone());
    CHECK(camera->vertTarget == 0.0f && camera->lookatVertOffset[0] == 0.6f);
    cinema->Update(0.02f);
    cinema->Update(0.02f);
    CHECK(camera->vertTarget == 0.4f);
    cinema->Reset();
    CHECK(camera->vertExtra == 0.0f && camera->vertTarget == 0.0f);
    CHECK(camera->lookatVertOffset[0] == 0.6f && camera->tiltOffset[0] == 0.2f);
    hud->Reset();
    cameras->Reset();
    CAIOratorManager::Get()->Reset();
    sky->SetSeed(savedSky);
    ai->SetSeed(savedAI);
}

void testWorldAudio(CSoundEngine& engine, std::vector<int16_t>& out) {
    using namespace fsw;
    const auto* missions = CUIMissionDataManager::Get();
    constexpr size_t counts[] = {12, 16, 18, 20, 26, 17, 24, 24, 22, 18, 17, 22, 12, 12, 17};
    CHECK(missions->Count() + 1 == std::size(counts));
    auto playing = [&](uint32_t crc) -> CBOLTSoundSource* {
        for (const auto& b : engine.Sources())
            if (b->active && b->crc == crc) return b.get();
        return nullptr;
    };
    for (unsigned i = 0; i < std::size(counts) && i <= missions->Count(); ++i) {
        const char* name = i ? InvertCRC(missions->At(i - 1).crc) : "training1";
        CHECK(name);
        if (!name) continue;
        PakView pak;
        CHECK(pak.Load(ReadFSWFile(DirectStreamPath(GetPakFilePath(name).c_str()).c_str())));
        const uint8_t* bytes = nullptr;
        size_t size = 0;
        WldFile wld;
        CHECK(pak.FindMemFile(name, &bytes, &size) && ParseWld(bytes, size, &wld));
        game::LevelData data;
        DecodeLevel(wld, &data);
        CHECK(data.ambientSounds.size() == counts[i]);
        CHECK(data.musicCue && engine.CheckCueExistance(data.musicCue));
        // the launcher's PS2 level import keeps each imported level's world music by this table
        bool listed = false;
        for (const auto& w : fsw::sound::kPs2WorldMusic) {
            if (CalcLowerCRC(w.level) != CalcLowerCRC(name)) continue;
            listed = true;
            CHECK(w.cue == data.musicCue);
        }
        CHECK(listed);
        std::printf("%s music %08x ambient %zu\n", name, data.musicCue, data.ambientSounds.size());
        for (const auto& sound : data.ambientSounds) {
            CHECK(engine.CheckCueExistance(sound.cue));
            const auto p = sound.position;
            std::printf("%08x %.4f %.4f %.4f %d %d %d %d %d %.1f %.1f %.1f %.1f %.1f\n", sound.cue,
                        double(p.x), double(p.y), double(p.z), sound.radial, sound.complex, sound.timed,
                        sound.limited, sound.once, double(sound.nearRadius), double(sound.farRadius),
                        double(sound.interval), double(sound.variation), double(sound.range));
        }
        if (i == 0 && !data.ambientSounds.empty()) {
            // mout1_start, first CAmbientSound at 0x7142e0.
            const auto& first = data.ambientSounds.front();
            CHECK(data.musicCue == 0xb56164e7 && first.cue == 0xf656d449);
            CHECK(first.position.x == -82 && first.position.z == 58 && first.radial && !first.complex);
            CPositionedAmbientSound bed(first);
            CHECK(bed.CalcVolume(160) == .8f && bed.CalcVolume(561) == 0);
            CHECK(bed.Update(.02f, .99f) && !playing(first.cue));
            const auto active = engine.ActiveSources();
            const float load = engine.GetSourceLoad();
            CHECK(bed.Update(.02f, 1) && playing(first.cue));
            CHECK(engine.ActiveSources() == active + 1 && engine.GetSourceLoad() == load);
            CHECK(bed.Update(.02f, 1.02f));
            if (const auto* bedSource = playing(first.cue)) {
                CHECK(bedSource->source && bedSource->source->inUse && !bedSource->source->is3D &&
                      bedSource->source->position.x == -82 && bedSource->source->position.z == 58);
                CHECK(std::abs(bedSource->volume - .1422f) < .00001f);
                CHECK(bedSource->source && std::abs(bedSource->source->volume - .15f) < .00001f);
            }
            double peak = 0;
            for (int tick = 0; tick < 100; ++tick) peak = std::max(peak, Frame(out));
            CHECK(peak > 0);
            scene::Mat4 far;
            far.m[3][0] = 500;
            engine.SetListener(far);
            CHECK(bed.Update(.02f, 3) && !playing(first.cue));
            engine.SetListener({});
            std::printf("bed peak RMS %.1f\n", peak);
        }
        if (i != 3 || data.ambientSounds.size() != 20) continue;
        // air3. Same cue in two positions. The second is in range of the listener.
        auto record = data.ambientSounds[2];
        CHECK(record.cue == 0x48d937e4 && record.position.x == 116 && record.position.z == -48);
        CHECK(record.interval == 61 && record.variation == 35 && record.range == 210);
        CHECK(data.ambientSounds[10].complex && data.ambientSounds[10].cue == 0x2092f88c);
        CPositionedAmbientSound point(record);
        CHECK(point.Update(61, 61) && !playing(record.cue));
        CHECK(point.Update(.02f, 61.02f));
        auto* b = playing(record.cue);
        CHECK(b && b->controller && b->controller->position && b->controller->position->x == 116);
        CHECK(b && b->source && b->source->is3D && b->source->inUse && b->source->notify);
        point.Stop();
        CHECK(!playing(record.cue));

        auto* voice = game::CAIVOManager::Get();
        CHECK(pak.FindMemFile("VOAI.csv", &bytes, &size));
        CHECK(voice->Load({reinterpret_cast<const char*>(bytes), size}));
        auto* music = CInteractiveMusic::Get();
        CHECK(data.musicCue == 0xd7ca1ffe && music->Init(data.musicCue));
        CHECK(music->Update(.02f) && music->Play(0));
        b = playing(data.musicCue);
        CHECK(b && engine.Variable(0) == 0);
        if (b) {
            const auto quiet = b->member[0];
            CHECK(std::abs(b->volume - .9966f) < .00001f);
            for (int tick = 0; tick < 50; ++tick) Frame(out);
            voice->MicroEvent(CalcLowerCRC("IncomingFire"), nullptr, nullptr);
            CHECK(music->Update(.02f) && engine.Variable(0) == 1000);
            voice->MicroEvent(CalcLowerCRC("Projectile"), nullptr, nullptr);
            CHECK(music->Update(.02f) && engine.Variable(0) == 10000);
            voice->Update(.2f);
            CHECK(music->Update(.02f) && engine.Variable(0) == 10000);
            voice->Update(.2f);
            CHECK(music->Update(.02f) && engine.Variable(0) == 9880);
            double peak = 0;
            int switched = 0;
            for (int tick = 1; tick <= 250; ++tick) {
                peak = std::max(peak, Frame(out));
                if (!switched && b->member[0] != quiet) switched = tick;
            }
            CHECK(std::abs(b->volume - .8834f) < .00001f);
            CHECK(switched >= 151 && switched <= 153);
            std::printf("music fade to high intensity %d ms, gain %.4f\n", switched * 20, double(b->volume));
            CHECK(peak > 0 && b->active && b->member[0] != quiet);
            std::printf("interactive music %08x -> %08x peak RMS %.1f\n", quiet, b->member[0], peak);
            voice->Update(34);
            CHECK(music->Update(.02f) && engine.Variable(0) == 0);
            switched = 0;
            for (int tick = 1; tick <= 250; ++tick) {
                Frame(out);
                if (!switched && b->member[0] == quiet) switched = tick;
            }
            CHECK(switched >= 134 && switched <= 136);
            std::printf("music fade to low intensity %d ms, gain %.4f\n", switched * 20, double(b->volume));
            CHECK(b->active && b->member[0] == quiet);
        }
        music->Stop();
        voice->Reset();
        CHECK(!playing(data.musicCue));
    }
}

static void testVideoTiming(std::vector<int16_t>& out) {
    const int hz = MMI::VBlankRate();
    MMI::SetVBlankRate(50);
    {
        CVideoPlayer movie;
        movie.Load(CalcStrCRC("TRAINING1.STREAM"), true);
        // PAL 29.97 fps: the first four calls return 0, 1, 1, 2. Both calls on
        // frame 1 request a new voice before the next audio housekeeping pass.
        auto tick = [&] {
            movie.Update(20);
            int requested = 0;
            for (int i = 0; i < fsw::audio::Mixer::kVoices; ++i) {
                const auto& v = MMI::VoiceAt(i);
                if (v.status == 3 && (v.flags & 2) && v.rate == 24000) ++requested;
            }
            Frame(out);
            return requested;
        };
        CHECK(tick() == 0);
        CHECK(tick() == 1);
        CHECK(tick() == 1);
        CHECK(tick() == 0);
    }
    if (!HasUsVideoArchive()) {
        // PAL panel reel played once, 451 frames at 29 fps. Frame 450 first
        // appears on tick 776. Play reports the end marker on tick 779.
        CVideoPlayer reel;
        reel.Load(CalcStrCRC("FSW1.STREAM"), true);
        for (int i = 0; i < 778; ++i) reel.Update(20);
        CHECK(!reel.Done());
        reel.Update(20);
        CHECK(reel.Done());
    }
    MMI::SetVBlankRate(hz);
}

int dataTests() {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) {
        std::printf("sound_tests --data: FSW_TEST_INSTALL not set: skipped\n");
        return 77;
    }
    MMI::SetBOLTPath(inst);
    // every bank, every cue record, every sample / stream decodes
    MMI::BOLTLib* audio = nullptr;
    MMI::BOLTLib* video = nullptr;
    CHECK(MMI::OpenBOLTLib(&audio, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath("Bolt/fswaudio.blt").string()));
    CHECK(MMI::OpenBOLTLib(&video, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath("Bolt/mmividef.blt").string()));
    int cues = 0, samples = 0, bad = 0, unreachable = 0, duplicates = 0;
    for (const SoundBankName& b : kSoundBanks) {
        mma::Bank bank;
        CHECK(LoadMMABank(b.name, &bank));
        CHECK(bank.Count() > 0);
        for (uint32_t i = 0; i < bank.Count(); ++i) {
            mma::Cue c;
            if (!bank.ReadCue(i, &c)) {
                // the one broken record: the original never plays it
                CHECK(CSoundEngine::NeverPlays(bank.CueCRC(i)));
                continue;
            }
            ++cues;
            // mmiaPlay2's search finds the cue's own record, or (a few cues) never reaches it
            const long found = bank.Find(c.crc);
            if (found == bank.RecordOf(i)) {
                const auto* cue = fsw::sound::Timing(c.crc);
                CHECK(cue && &kSoundBanks[cue->bank] == &b && cue->variants.size() == c.variants.size());
                if (!cue || cue->variants.size() != c.variants.size()) continue;
                for (size_t j = 0; j < c.variants.size(); ++j) {
                    const auto& v = c.variants[j];
                    const auto& timing = cue->variants[j];
                    CHECK(timing.flags == v.flags && timing.attenuation == v.atten);
                    CHECK(timing.samples.size() == v.samples.size());
                    for (size_t k = 0; k < v.samples.size() && k < timing.samples.size(); ++k) {
                        const auto& sample = v.samples[k];
                        const auto& t = timing.samples[k];
                        CHECK(t.seconds() == sample.length && t.track == sample.track);
                        CHECK(t.loops == ((sample.flags & mma::kLoop) ? sample.loops : 0));
                        CHECK(t.delay == (sample.member == 0x4000a || sample.member == 0x10004 ? 5u :
                                          sample.member == 0x2000c ? 10u : 0u));
                    }
                }
            }
            if (found != bank.RecordOf(i) && found != -1) {
                // a CRC listed twice: the search may land on the other entry, a record of the same cue
                uint32_t same = 0;
                for (uint32_t j = 0; j < bank.Count(); ++j) same += bank.CueCRC(j) == c.crc;
                CHECK(same > 1 && bank.Word(size_t(found)) == c.crc);
                if (same > 1) ++duplicates;
            }
            if (found == -1) {
                ++unreachable;
                std::printf("  %s 0x%08x: not found by the original's search (index %u of %u)\n", b.name, c.crc, i,
                            bank.Count());
            }
            for (const mma::Variant& v : c.variants)
                for (const mma::Sample& s : v.samples) {
                    MMI::AudioSampleInfo info;
                    MMI::BOLTLib* lib = audio;
                    bool ok;
                    if (s.flags & mma::kStream) {
                        const bool vid = c.crc == 0xe6ce46a0u;
                        lib = vid ? video : audio;
                        ok = MMI::CreateAudioStreamInfoForBOLTMember(lib, vid ? 0x30000 : s.member,
                                                                     mma::StreamRate(s.flags), s.flags & mma::kStereo,
                                                                     &info);
                    } else {
                        ok = MMI::ReadMemberVagInfo(audio, s.member, &info);
                    }
                    std::vector<int16_t> pcm;
                    int ch = 0;
                    ok = ok && MMI::DecodeAudioSample(lib, info, &pcm, &ch) && !pcm.empty();
                    ++samples;
                    if (!ok) {
                        ++bad;
                        std::fprintf(stderr, "%s 0x%08x member 0x%06x does not decode\n", b.name, c.crc, s.member);
                    }
                }
        }
    }
    CHECK(bad == 0);
    CHECK(cues > 1000);
    MMI::CloseBOLTLib(&audio);
    MMI::CloseBOLTLib(&video);

    // the boot's order: InitAudio (Bolt3DInit), LoadMMASoundBanks (main), Setup + the banks (RunLevel / InitLevel)
    MMI::BOLTMaxFiles = 6;
    MMI::BOLTMaxStreams = 12;
    MMI::BOLTMaxSfx = 0x140;
    MMI::NumAudioReserveStreams = 2;
    MMI::InitAudio();
    CHECK(MMI::OpenBOLTLib(&MMI::mmivideo_Ptr, MMI::DefaultBOLTProcs(),
                           MMI::MakePlatformFilePath("Bolt/mmividef.blt").string()));
    CSoundEngine* e = CSoundEngine::Get();
    CHECK(e->LoadMMASoundBanks());
    // every effect imported as blocks: FSW's are mono, 12000 Hz, looping from their first block, ending with
    // end + repeat on their last (the shape sound.h describes); the original's SPU memory would hold them all
    int effects = 0, shaped = 0;
    size_t adpcm = 0;
    for (uint32_t g = 0; g < 16; ++g) {
        const unsigned n = MMI::GetGroupIndex(MMI::fswaudio_Ptr, g << 16);
        for (unsigned m = 0; m < n; ++m) {
            const MMI::BOLTMember* mem = MMI::SetupMemberInfo(MMI::fswaudio_Ptr, (g << 16) | m);
            if (!mem || mem->entry.type != MMI::BOLT_AudioSample) continue;
            auto* smp = static_cast<MMI::AudioSample*>(MMI::GetBOLTMember(MMI::fswaudio_Ptr, (g << 16) | m));
            CHECK(smp && smp->sound);
            if (!smp || !smp->sound) continue;
            ++effects;
            adpcm += (smp->info.size + 15) & ~15u;
            const fsw::audio::SoundChannel& c = smp->sound->channels[0];
            if (smp->sound->channels.size() == 1 && smp->sound->rate == 12000 && c.endRepeats && c.loopStart == 0 &&
                c.pcm.empty() && c.loop.empty() && c.loopFrames() == c.mainFrames() && c.mainFrames() == smp->info.size / 16 * 28)
                ++shaped;
        }
    }
    CHECK(effects == 274 && shaped == effects);
    CHECK(0x1d010 + adpcm <= 0x200000);  // the effect area of the original's SPU memory (from 0x1d010) holds them
    CHECK(MMI::LoadedSampleBytes() == adpcm);
    std::printf("sound_tests --data: %d effects imported (%d of the documented shape), %zu bytes of ADPCM, %zu KiB "
                "of ADPCM\n", effects, shaped, adpcm, MMI::LoadedSampleBytes() >> 10);
    CHECK(e->Banks().size() == 11);
    e->Setup();
    for (const SoundBankName& b : kSoundBanks) e->AddSoundBank(CalcStrCRC(b.name));
    for (const auto& b : e->Banks()) CHECK(b.added);
    std::vector<int16_t> out;
    for (int i = 0; i < 5; ++i) Frame(out);
    CHECK(Rms(out) == 0);
    // a menu effect (named by its bank as CalcStrCRC records "Menu::" names): heard, then over
    RecordCRCName(0xce585e44u, "Menu::");
    CHECK(e->CheckCueExistance(0xce585e44u));
    e->Play(0xce585e44u);
    double peak = 0;
    for (int i = 0; i < 10; ++i) peak = std::max(peak, Frame(out));
    CHECK(peak > 300);
    for (int i = 0; i < 40; ++i) Frame(out);
    CHECK(Rms(out) == 0);
    int active = 0;
    for (const auto& b : e->Sources()) active += b->active;
    CHECK(active == 0);
    // MOUT3 tick 31202, the cloud has a controlled source at its position.
    const uint32_t smokeCue = CalcStrCRC("Weapons::wpn_smoke_grenade");
    CHECK(smokeCue == 0x794015fdu && e->CheckCueExistance(smokeCue));
    auto smoke = e->PlayControlledAt(smokeCue, -1.0f, {0, 0, 1});
    CHECK(smoke && smoke->position && smoke->position->z == 1);
    double smokePeak = 0;
    for (int i = 0; i < 50; ++i) smokePeak = std::max(smokePeak, double(Frame(out)));
    CHECK(smokePeak > 0);
    if (smoke) smoke->Stop(true);
    for (int i = 0; i < 8; ++i) Frame(out);
    CHECK(Rms(out) == 0);
    std::printf("smoke cue %08x peak frame RMS %.1f, stopped RMS %.1f\n", smokeCue, smokePeak, Rms(out));
    // the shell music (ShellHandler::StartMusic): a stereo stream that keeps playing
    e->SetVariable(1, 10000);
    // (StartMusic passes CalcLowerCRC; the name is recorded by CalcStrCRC, the same CRC)
    CHECK(CalcLowerCRC("music::shell_music") == CalcStrCRC("music::shell_music"));
    auto music = e->PlayControlledMultichannel(CalcLowerCRC("music::shell_music"));
    CHECK(music != nullptr);
    int loud = 0;
    for (int i = 0; i < 150; ++i) loud += Frame(out) > 50;
    CHECK(loud > 120);
    // music level 0 silences it (category volume -> the voice's volume)
    AdjustMusicLevel(0.0f);
    for (int i = 0; i < 3; ++i) Frame(out);
    CHECK(Rms(out) < 1.0);
    AdjustMusicLevel(1.0f);
    e->mmiaStopAllBOLTSources();
    music.reset();
    for (int i = 0; i < 10; ++i) Frame(out);
    CHECK(Rms(out) < 1.0);
    // Deployment fades the category without changing the saved setting.
    GameState state;
    AdjustMusicLevel(0.65f);
    e->SetCategoryVolume(CSoundEngine::kMusic, 0);
    e->ResetForLevel();
    state.RestoreReboot("training1_0.training", 2);
    CHECK(e->GetCategoryVolume(CSoundEngine::kMusic) == 0.65f);
    e->Setup();
    for (const auto& b : e->Banks()) CHECK(!b.added);
    auto missionMusic = e->PlayControlledMultichannel(CalcLowerCRC("music::shell_music"));
    CHECK(missionMusic);
    for (int i = 0; i < 10; ++i) Frame(out);
    const auto voices = [] {
        int active = 0;
        for (int i = 0; i < 48; ++i) active += MMI::VoiceAt(i).status != 0;
        return active;
    };
    CHECK(voices() > 0);
    e->Pause(CSoundEngine::kMusic);
    e->ResetForLevel();
    CHECK(voices() == 0);
    state.RestoreReboot("shell.pak", 1);
    e->Setup();
    CHECK(e->GetCategoryVolume(CSoundEngine::kMusic) == 0.65f);
    ShellHandler::StartMusic();
    loud = 0;
    for (int i = 0; i < 150; ++i) loud += Frame(out) > 50;
    CHECK(loud > 120);
    ShellHandler::StopMusic();
    for (int i = 0; i < 10; ++i) Frame(out);
    CHECK(Rms(out) < 1.0);
    e->Play(0xce585e44u);
    peak = 0;
    for (int i = 0; i < 10; ++i) peak = std::max(peak, Frame(out));
    CHECK(peak > 300);
    std::printf("After paused reboot: music %d/150 audible frames, menu peak RMS %.1f\n", loud, peak);
    for (int i = 0; i < 40; ++i) Frame(out);
    AdjustMusicLevel(1.0f);
    testWorldAudio(*e, out);
    testOratorInterruption(*e);
    testRadioPlayback(*e);
    testLesson1CinematicSpeech(*e);
    testFirearmAudio(*e);
    testVoiceCinematicCamera();
    testVideoTiming(out);
    CSoundEngine::Destroy();
    MMI::ShutdownAudio();
    std::printf("sound_tests --data: %d cues (%d not reachable by the search, %d duplicate CRCs found at the other entry), %d samples / streams decoded; %d checks, "
                "%d failures\n", cues, unreachable, duplicates, samples, g_checks, g_failures);
    return g_failures;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests();
    testBank();
    testIncompleteBanks();
    testRandom();
    testSilentTiming();
    testCueCounters();
    testSharedTrackSelection();
    testLevelAudioState();
    testVolumes();
    testPositionalSpeech();
    testSourcePool();
    testReleasedAndMovedSources();
    std::printf("sound_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
