#include "media/bink.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "import/ps2/scene_pak.h"
#include "main/pakview.h"
#include "ui/map_zoom.h"
#include "main/level.h"
#include "main/menu_text.h"
#include "main/settings.h"
#include "script/chapter6.h"
#include "script/script.h"
#include "script/script_manager.h"
#include "ui/shell.h"
#include "main/mission_load.h"
#include "import/ps2/particle_pak.h"
#include "import/pc/files.h"
#include "import/pc/menu_text.h"
#include "interface/crc.h"
#include "scene/anim.h"
#include "scene/shadow_volume.h"
#include <cstring>
#include "import/pc/audio.h"
#include "sound/sound_engine.h"
#include "sound/timing.h"
#include "managers/random_manager.h"
#include "audio/mixer.h"
#include "bolt/mmifile.h"
#include "import/pc/scene.h"
#include "import/pc/mesh.h"
#include "import/pc/pak.h"
#include "interface/font.h"
#include "render/display_list.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <set>
#include "assets/vfs.h"
#include "assets/overrides.h"
#include "assets/writer.h"
#include "shadow_holes.h"

// The files of a folder of the install and their bytes, for plain and packed installs (notes/ASSETS.md).
static std::vector<std::filesystem::path> installFiles(const std::filesystem::path& root, const char* dir) {
    MMI::SetBOLTPath(root);
    std::vector<std::filesystem::path> out;
    for (const auto& name : fsw::assets::List(root / dir)) out.push_back(root / dir / name);
    return out;
}
static bool readWhole(const std::filesystem::path& file, std::vector<uint8_t>& bytes) {
    fsw::iso::ImageFile f;
    if (!f.open(file)) return false;
    bytes.resize(f.size());
    return f.read(0, bytes.data(), bytes.size());
}

namespace {
using namespace fsw::pc;
using fsw::render::TextureImage;
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::cerr << __LINE__ << ": " #expr "\n"; ++failures; } } while (false)

// Check every input of both the normal test and endpoint selection in
// triangle order. In particular do not merge positions with different skins.
size_t checkShadow(const fsw::scene::ShadowVolumeGeometry& source) {
    auto compact = source;
    compactShadow(compact);
    CHECK(compact.boneCount == source.boneCount && compact.triangles.size() == source.triangles.size());
    CHECK(compact.faces.size() == source.faces.size());
    const auto same = [&](uint32_t a, uint32_t b) {
        return b < compact.vertices.size() &&
               !std::memcmp(&source.vertices[a], &compact.vertices[b], sizeof(fsw::scene::ShadowVertex));
    };
    for (size_t i = 0; i < source.faces.size(); ++i) {
        const auto& a = source.faces[i];
        const auto& b = compact.faces[i];
        CHECK(same(a.p, b.p) && same(a.q, b.q) && same(a.r, b.r));
    }
    for (size_t i = 0; i < source.triangles.size(); ++i) {
        const auto& a = source.triangles[i];
        const auto& b = compact.triangles[i];
        for (unsigned k = 0; k < 3; ++k)
            CHECK(same(a.v[k], b.v[k]) && a.face[k] == b.face[k]);
    }
    return compact.vertices.size();
}

void shadowRules() {
    fsw::scene::ShadowVolumeGeometry v;
    v.boneCount = 2;
    v.vertices.resize(6);
    v.vertices[2].bones[0] = 1;
    v.vertices[3].pos[2] = -0.0f;
    v.vertices[4].weights[0] = 0.5f;
    v.vertices[5] = v.vertices[2];
    v.faces = {{0, 1, 2}, {5, 4, 3}};
    v.triangles.push_back({{5, 1, 4}, {1, 0, 1}});
    CHECK(checkShadow(v) == 4);
}

void rules() {
    using namespace fsw::xact;
    Choices list{{{8,0,2499},{9,2500,9999}},0,2};
    CHECK(list.pick(2499) == 8);
    CHECK(list.pick(0) == 9);
    CHECK(list.pick(9999) == 8);
    list.mode = 4;
    CHECK(list.pick(2500) == 9 && list.pick(2500) == 9);
    list.mode = 3;
    CHECK(list.pick(0,9999) == 9 && list.pick(0,10000) == -1);
    list.pinned = true;
    CHECK(list.pick(0,0) == 9 && !list.pinned);
    Range range{-1024,1024};
    CHECK(range.draw(5000) == 0 && range.draw(0) == -1024);

    auto* rng = CRandomManager::Get()->GetSoundRand();
    const auto seed = rng->Seed();
    Sound sound;
    Event play;
    play.waves = std::make_shared<Choices>(list);
    sound.tracks = {{play}, {play}};
    Playback playback;
    const Playback::Selection second[] = {{1, 1}};
    playback.start(sound, second);
    CHECK(playback.tracks.size() == 1);
    CHECK(playback.tracks.front().events.front().waves->entries.size() == 1);
    CHECK(playback.tracks.front().events.front().waves->entries.front().index == 9);
    CHECK(play.waves->entries.size() == 2);
    const Playback::Selection missing[] = {{0, 2}};
    playback.start(sound, missing);
    CHECK(playback.tracks.front().events.front().waves->entries.empty());
    playback.startLocal(sound);
    CHECK(playback.tracks.size() == 2 && play.waves->entries.size() == 2);
    CHECK(playback.tracks[0].events[0].waves->entries.size() == 1);
    Track track;
    Event fade;
    fade.kind = Event::Volume;
    fade.ramp = fade.relative = true;
    fade.duration = 200;
    fade.volume = {0,-600};
    track.volume.base = -100;
    Event pitch;
    pitch.kind = Event::Pitch;
    pitch.time = 100;
    pitch.pitch = {4096,4096};
    track.events = {fade,pitch};
    CHECK(track.update(100,{1,1}));
    CHECK(track.volume.value() == -400 && track.pitch.value() == 0);
    CHECK(!track.update(100,{1,1}));
    CHECK(track.volume.value() == -700 && track.pitch.value() == 4096);
    Event loop;
    loop.kind = Event::Loop;
    loop.repeats = 2;
    pitch.relative = true;
    pitch.pitch = {100,100};
    Track repeated;
    repeated.events = {loop,pitch};
    for (int i = 0; i < 3; ++i) CHECK(repeated.update(100,{1,1}));
    CHECK(!repeated.update(100,{1,1}) && repeated.pitch.value() == 300);
    CHECK(rng->Seed() == seed);
}

// The courtyard pickup waits for the casualty's skeleton to enter
// its carry pose. Both loose formats supply the same joint targets.
void chapterOneConstraints(fsw::PakView& view) {
    static fsw::game::MissionLevel mission;
    CHECK(fsw::LoadMission(view, "Chapter1_1", false, &mission));
    const auto& skeleton = mission.data.ragdoll;
    CHECK(skeleton.bodies.size() == 11 && skeleton.joints.size() == 10);
    CHECK(mission.data.hinges.size() == 10);
    int targets = 0, carry = 0;
    for (const auto& joint : skeleton.joints) {
        targets += joint.target.has_value();
        carry += joint.carryTarget.has_value();
    }
    CHECK(targets == 5 && carry == 6);
    CHECK(fsw::DecodeHavokDescriptors(view, mission.world, &mission.data));
    CHECK(mission.data.hinges.size() == 10 && skeleton.joints.size() == 10);
}

// PC and Xbox enable four reports dormant on PAL. Chapter 6 also has separate
// records for each difficulty at three boxes. Check the effective labels
// and their bindings, since a raw descriptor count misses both cases.
void chapterReports(fsw::PakView& view, const std::string& level, bool xbox) {
    std::set<std::string> expected{"Delta", "Echo", "Kilo", "Romeo", "Sierra", "Whiskey"};
    if (level != "Chapter2_2") expected.insert("Victor");
    if (level != "Chapter3_2") expected.insert("XRay");
    auto mission = std::make_unique<fsw::game::MissionLevel>();
    CHECK(fsw::LoadMission(view, level.c_str(), false, mission.get()));
    const auto& data = mission->data;
    for (bool hard : {false, true}) {
        std::set<std::string> labels;
        for (const auto& point : data.savePoints) {
            if (!point.active || point.cheat || !(hard ? point.hard : point.easy)) continue;
            CHECK(labels.insert(point.label).second);
            CHECK(!point.triggers.empty() && point.disable.name);
            CHECK(std::any_of(data.triggerBoxes.begin(), data.triggerBoxes.end(),
                              [&](const auto& box) { return box.nameCrc == point.box; }));
        }
        CHECK(labels == expected);
    }
    if (xbox && level == "Chapter3_2") {
        // Sierra shares its down target with three AND expressions and
        // one negated condition in the actor deactivation scripts.
        const auto& points = data.savePoints;
        const auto sierra = std::find_if(points.begin(), points.end(),
                                         [](const auto& p) { return p.label == "Sierra"; });
        CHECK(sierra != points.end() && sierra->triggers.size() == 1);
        if (sierra == points.end() || sierra->triggers.size() != 1) return;
        const auto& down = sierra->triggers.front();
        CHECK(down.downTarget && !down.flags);
        int conjunctions = 0, negations = 0;
        for (const auto& move : data.actorMoves) {
            if (!move.deactivate || move.triggers.size() != 2) continue;
            const auto& first = move.triggers.front();
            const auto& last = move.triggers.back();
            if (first.name == down.name && first.downTarget == down.downTarget &&
                !first.flags && last.flags == 2) ++conjunctions;
            if (last.name == down.name && last.downTarget == down.downTarget &&
                last.flags == 1) ++negations;
        }
        CHECK(conjunctions == 3 && negations == 1);
    }
}

// The extra Xbox opening callbacks come from connected world records.
// Check both ends of each link, including the PAL hard-mode target in Chapter 7.
void xboxOpeningTriggers(fsw::PakView& view, const std::string& level) {
    auto mission = std::make_unique<fsw::game::MissionLevel>();
    CHECK(fsw::LoadMission(view, level.c_str(), false, mission.get()));
    const auto& data = mission->data;
    if (level == "Chapter4_1") {
        constexpr uint32_t target = 4184419916u;
        CHECK(std::any_of(data.manualTriggers.begin(), data.manualTriggers.end(),
                          [](const auto& t) { return t.name == target && t.initial; }));
        std::set<uint32_t> writers;
        for (const auto& setter : data.permanentTriggers) {
            if (setter.target != target) continue;
            CHECK(setter.active && setter.update && !setter.cheat && setter.value);
            CHECK(setter.hard && setter.easy == (setter.name == 840147068u));
            writers.insert(setter.name);
        }
        CHECK((writers == std::set<uint32_t>{840147068u}));
        const auto& setters = data.permanentTriggers;
        CHECK(std::any_of(setters.begin(), setters.end(), [](const auto& s) {
            return s.name == 743764089u && s.target == 3878583881u && s.hard && !s.easy;
        }));
        const auto reader = std::find_if(setters.begin(), setters.end(),
                                         [](const auto& s) { return s.name == 4153693263u; });
        CHECK(reader != setters.end() && reader->triggers.size() == 4 &&
              reader->triggers[3].name == 3878583881u && reader->triggers[3].flags == 2);
        return;
    }

    // All eight boxes use the same repeating timer and common archive clip.
    constexpr uint32_t timer = 2076728678u;
    CHECK(std::any_of(data.timerTriggers.begin(), data.timerTriggers.end(),
                      [](const auto& t) { return t.name == timer && t.repeat && t.seconds == 32; }));
    std::set<uint32_t> boxes;
    for (const auto& gate : data.triggeredCinemas) {
        if (gate.cinematic != 1397806490u) continue;
        CHECK(gate.active && gate.event && gate.reactivate);
        CHECK(gate.triggers.size() == 2 && gate.triggers[0].name == timer &&
              !gate.triggers[0].flags && gate.triggers[1].name == gate.box && gate.triggers[1].flags == 2);
        CHECK(std::any_of(data.triggerBoxes.begin(), data.triggerBoxes.end(),
                          [&](const auto& box) { return box.nameCrc == gate.box; }));
        CHECK(boxes.insert(gate.box).second);
    }
    CHECK(boxes.size() == 8 && boxes.count(736295231u));
}

// PC MapZoom::Display changes the requested loop only on phase boundaries.
// Exercise the loaded bank through real mixer key-ons, including the peer hold.
int mapAudio(bool xbox) {
    const auto* root = std::getenv(xbox ? "FSW_TEST_XBOX_INSTALL" : "FSW_TEST_PC_INSTALL");
    if (!root || !*root) return 77;
    MMI::SetBOLTPath(root);
    unsigned maps = 0;
    for (const auto& file : installFiles(root, "Chapters")) {
        std::vector<uint8_t> bytes;
        fsw::PakView pak;
        if (!readWhole(file, bytes) || !pak.Load(std::move(bytes)) || !pak.Pc()) return 1;
        if (file.stem() == "Shell") continue;
        auto& audio = levelAudio();
        if (!audio.load(*pak.Pc(), file)) return 1;
        MMI::InitAudio();
        fsw::MapZoom zoom;
        CHECK(zoom.Init(pak));
        zoom.StartBankAudio();
        auto frames = [&](const char* name) {
            const auto* cue = audio.find(CalcLowerCRC(name));
            if (!cue || cue->variants.empty() || cue->variants.front().samples.empty()) return size_t{};
            const auto sample = audio.sample(cue->variants.front().samples.front().member, false);
            return sample ? sample->channels.front().mainFrames() : size_t{};
        };
        const auto beep = frames("mapZoom::zoomin_telemetry_loop");
        const auto servo = frames("mapZoom::zoomin_servo_loop");
        CHECK(beep && servo && beep != servo);
        int peak = 0, closures = 0, zooms = 0;
        for (int tick = 0; tick < 300; ++tick) {
            const int stage = zoom.Stage();
            zoom.Advance(1.f / 30);
            MMI::AudioHousekeeping();
            bool telemetry = false, motor = false;
            for (int i = 0; i < fsw::audio::Mixer::kVoices; ++i) {
                const auto& v = MMI::VoiceAt(i);
                if (v.status != 4 || !v.sample || !v.sample->sound) continue;
                const auto n = v.sample->sound->channels.front().mainFrames();
                if (n == beep || n == servo) {
                    CHECK(v.vol[0] < 2500 && v.vol[0] > 0);
                    CHECK(v.rate > v.sample->info.rate);
                    telemetry |= n == beep;
                    motor |= n == servo;
                }
            }
            CHECK(telemetry == (stage % 4 == 1));
            CHECK(motor == (stage % 4 == 3));
            closures += telemetry;
            zooms += motor;
            std::array<int16_t,3200> pcm{};
            MMI::AudioMixer()->Render(pcm.data(),1600);
            for (auto x : pcm) peak = std::max(peak, std::abs(int(x)));
            if (stage == 20) break;
        }
        CHECK(zoom.HoldingMap() && closures && zooms && peak);
        CHECK(zoom.Finish(true));
        // co-op holds the map with its loops until the partner has loaded: a message box in between (Chapter 1's
        // unlocked bonus) ends them, before the game thread's next housekeeping
        auto loudest = [] {
            int top = 0;
            for (int block = 0; block < 4; ++block) {
                std::array<int16_t,3200> pcm{};
                MMI::AudioMixer()->Render(pcm.data(),1600);
                if (block) for (auto x : pcm) top = std::max(top, std::abs(int(x)));
            }
            return top;
        };
        CHECK(loudest() > 0);
        fsw::MapZoom::Silence();
        CHECK(loudest() == 0);
        CHECK(zoom.HoldingMap());
        zoom.SetDoneLoading();
        zoom.Advance(1.f / 30);
        MMI::DrainStoppedSamples();
        for (int i = 0; i < fsw::audio::Mixer::kVoices; ++i)
            CHECK(!MMI::CheckSample(int(MMI::VoiceAt(i).handle)));
        MMI::ShutdownAudio();
        std::cout << file.filename() << " telemetry " << closures << " servo " << zooms << " peak " << peak << '\n';
        ++maps;
    }
    CHECK(maps > 0);
    return failures != 0;
}

int audioBanks() {
    const auto* root = std::getenv("FSW_TEST_PC_INSTALL");
    if (!root || !*root) return 77;
    MMI::SetBOLTPath(root);
    auto* missions = CUIMissionDataManager::Get();
    // (Epilogue 3 only when it was imported from a PS2 install: launcher/core/epilogue3.h)
    missions->SetupData();
    CHECK(missions->Count() == (fsw::pc::ps2Imported() ? 14u : 13u));
    CHECK((missions->GetMissionIndex(CalcStrCRC("Epilogue3")) == ~0u) == !fsw::pc::ps2Imported());
    for (const auto* name : {"Epilogue1", "Epilogue2"}) {
        fsw::PakView view;
        CHECK(view.Load(readFile(GetPakFilePath(name))));
        const uint8_t* world = nullptr;
        size_t length = 0;
        CHECK(view.FindMemFile(levelName(name).c_str(), &world, &length) && length > 0);
    }
    {
        fsw::PakView view;
        CHECK(view.Load(readFile(GetPakFilePath("Chapter1_1"))));
        chapterOneConstraints(view);
    }
    auto& audio = levelAudio();
    unsigned files = 0;
    for (const auto& file : installFiles(root, "Chapters")) {
        std::vector<uint8_t> bytes;
        Pak pak;
        if (!readWhole(file, bytes) || !pak.load(bytes) || !audio.load(pak))
            return 1;
        ++files;
        unsigned pitches = 0, ramps = 0, delayed = 0, lists = 0, loop = 0, plays = 0;
        for (const auto& [crc,program] : audio.programsByCRC()) {
            CHECK(audio.find(crc)->variants.size() == program.sounds.size());
            for (auto& sound : program.sounds) {
                pitches += sound.pitch != 0;
                for (auto& track : sound.tracks) for (auto& event : track) {
                    pitches += event.kind == fsw::xact::Event::Pitch;
                    ramps += event.ramp;
                    delayed += event.time != 0;
                    loop += event.kind == fsw::xact::Event::Loop;
                    if (!event.waves) continue;
                    ++plays;
                    lists += event.waves->entries.size() > 1;
                }
            }
        }
        std::cout << file.filename() << " cues " << audio.cueCount() << " play " << plays
                  << " pitch " << pitches << " ramps " << ramps << " delayed " << delayed
                  << " lists " << lists << " loops " << loop << '\n';
        CHECK(audio.cueCount() > 4000 && pitches && ramps && delayed && lists && loop);
        if (file.filename() != "Training1.PAK") continue;
        {
            // The Vita's load: the pak's wave banks read from the pak file when they play, the same bytes and PCM
            Audio fromFile;
            CHECK(fromFile.load(pak, file) && fromFile.waveCount() == audio.waveCount());
            unsigned inPak = 0;
            for (size_t i = 0; i < audio.waveCount(); ++i) {
                if (audio.inFolder(i)) continue;
                ++inPak;
                std::vector<uint8_t> a, b;
                uint32_t fa = 0, fb = 0;
                CHECK(audio.encoded(i, a, fa) && fromFile.encoded(i, b, fb) && a == b && fa == fb);
                if (inPak % 16) continue;
                const auto wa = audio.wave(Audio::First + uint32_t(i), 0), wb = fromFile.wave(Audio::First + uint32_t(i), 0);
                CHECK(wa && wb && wa->rate == wb->rate && wa->channels.size() == wb->channels.size());
                for (size_t c = 0; wa && wb && c < wa->channels.size(); ++c) CHECK(wa->channels[c].pcm == wb->channels[c].pcm);
            }
            CHECK(inPak > 100);
            {
                // Voices of one wave share its decoded copy, per number of passes and within a budget; what is not
                // there comes from a loader for the mixer's reader thread, the same PCM, also after the level is gone.
                std::vector<uint32_t> ids;
                size_t bytes = 0;
                for (uint32_t i = 0; i < fromFile.waveCount(); ++i)
                    if (!audio.inFolder(i) || i % 97 == 0)
                        if (!audio.streamed(Audio::First + i)) ids.push_back(Audio::First + i);
                const auto play = [&](const Audio& from, uint32_t id, unsigned repeats) {
                    const auto asked = from.request(id, repeats);
                    return asked.sound ? asked.sound : asked.loader ? asked.loader->Load() : nullptr;
                };
                const auto first = play(fromFile, ids[0], 0), looped = play(fromFile, ids[0], ~0u);
                CHECK(first && looped && first != looped && looped->channels[0].repeats == ~0u && !first->channels[0].repeats);
                CHECK(fromFile.wave(ids[0], ~0u) == looped && fromFile.request(ids[0], ~0u).sound == looped);
                CHECK(!audio.request(ids[0], 0).sound && !audio.request(ids[0], 0).loader);  // (from memory: wave())
                CHECK(!fromFile.request(Audio::First + uint32_t(fromFile.waveCount()), 0).loader);
                unsigned folder = 0;
                for (const uint32_t id : ids) {
                    const auto a = audio.wave(id, 2), b = play(fromFile, id, 2);
                    CHECK(a && b && a->rate == b->rate && b->rate == fromFile.waveRate(id) &&
                          a->channels.size() == b->channels.size() && int(b->channels.size()) == fromFile.waveChannels(id));
                    for (size_t c = 0; a && b && c < a->channels.size(); ++c)
                        CHECK(a->channels[c].pcm == b->channels[c].pcm && a->channels[c].loop == b->channels[c].loop &&
                              a->channels[c].repeats == b->channels[c].repeats && a->channels[c].endRepeats == b->channels[c].endRepeats &&
                              a->channels[c].loopStart == b->channels[c].loopStart);
                    const bool shared = audio.inFolder(id - Audio::First);
                    if (a && !shared) bytes += a->Bytes();
                    folder += shared;
                }
                CHECK(folder && bytes > 6 << 20);  // more than it keeps: the first ones are gone, the last is there
                CHECK(!fromFile.request(ids[1], 2).sound && fromFile.request(ids[1], 2).loader);
                const auto late = fromFile.request(ids[1], 0).loader;
                const auto expected = audio.wave(ids[1], 0);
                fromFile = {};
                const auto sound = late ? late->Load() : nullptr;
                CHECK(sound && expected && sound->channels[0].pcm == expected->channels[0].pcm);
                std::cout << "Training1.PAK: " << ids.size() << " waves through the loader, " << folder << " of the folder\n";
            }
            std::cout << "Training1.PAK: " << inPak << " in-pak waves read from the pak file as from memory\n";
        }
        CHECK(audio.find(0xa54bad41) && audio.find(0xa54bad41)->variants.size() == 3);
        CHECK(audio.program(0xa54bad41) && audio.program(0xa54bad41)->choices.entries.size() == 1);
        {
            // A wave's asset override (the asset tool's sounds/<bank>/<n>.wav, rebuilt) replaces its PCM.
            size_t index = 0;
            while (index < audio.waveCount() && audio.inFolder(index)) ++index;
            std::vector<uint8_t> bytes;
            uint32_t format = 0;
            CHECK(index < audio.waveCount() && audio.encoded(index, bytes, format));
            const auto original = audio.wave(Audio::First + uint32_t(index), 0);
            CHECK(original && !original->channels.empty());
            const size_t frames = original->channels[0].pcm.size();
            std::vector<int16_t> pcm(frames * original->channels.size());
            for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = int16_t(i * 37);
            namespace a = fsw::assets;
            const auto tmp = std::filesystem::temp_directory_path() / ("fsw-wave-" + std::to_string(std::random_device{}()));
            a::Source source = a::BytesSource(a::SoundPayload(original->rate, int(original->channels.size()), pcm), "#sound/x", "");
            source.flags = a::kInternal;
            source.assetKind = a::kSoundOverride;
            waveKey(bytes, format, source.assetKey);
            CHECK(a::Write(tmp / a::kFolder, a::kOverrideIndexName, "override-", {source}, {}, nullptr, nullptr));
            CHECK(a::Mount(tmp));
            const auto replaced = audio.wave(Audio::First + uint32_t(index), 0);
            CHECK(!audio.request(Audio::First + uint32_t(index), 0).sound && !audio.request(Audio::First + uint32_t(index), 0).loader);
            a::Unmount();
            a::Mount(root);  // (a packed test install again)
            std::filesystem::remove_all(tmp);
            CHECK(replaced && replaced->rate == original->rate && replaced->channels.size() == original->channels.size());
            for (size_t c = 0; replaced && c < replaced->channels.size(); ++c)
                CHECK(replaced->channels[c].pcm.size() == frames && replaced->channels[c].pcm[1] == int16_t((replaced->channels.size() + c) * 37));
            const auto again = audio.wave(Audio::First + uint32_t(index), 0);
            CHECK(again && again->channels[0].pcm == original->channels[0].pcm);
        }
        MMI::InitAudio();
        auto* engine = CSoundEngine::Get();
        engine->Setup();
        const auto absent = CalcStrCRC("Speech::vo_op_fodder01_death_normal");
        CHECK(!audio.find(absent) && engine->CheckCueExistance(absent));
        CHECK(!engine->CheckCueExistance(CalcStrCRC("MissingBank::unknown")));
        // Empty local exports still reserve the PAL speech interval.
        for (const auto* line : {"lesson4_pl_101", "lesson5_pl_21", "lesson5_pl_22a",
                                 "lesson5_pl_8b", "lessonany_pl_8"}) {
            const auto name = std::string("Speech::VO_platoonleader_") + line + "_normal";
            const auto key = CalcStrCRC(name.c_str());
            CHECK(!audio.find(key) && engine->CheckCueExistance(key));
            auto silent = engine->PlayControlled(key);
            const auto* timing = fsw::sound::Timing(key);
            CHECK(timing && silent && silent->bolt && !silent->bolt->playback && silent->soundIndex == ~0u);
            CHECK(timing && silent && silent->length == timing->variants.front().samples.front().seconds() + .25f);
        }
        // The chapter 1 line and the second epilogue briefing use the same
        // speech bank but different wave banks. Both IDs index English.lip.
        for (const auto& fs : pak.fileSystems()) for (const auto& file : fs)
            if (file.crc == CalcLowerCRC("English.lip")) fsw::game::LoadLipData(file.data.data(), file.data.size());
        for (auto [cue, id] : {std::pair{0xaf38039eu, 6410u}, std::pair{0x59886b2bu, 7117u}}) {
            auto voice = engine->PlayControlled(cue, -1, true);
            CHECK(voice && voice->soundIndex == id && voice->bolt && voice->bolt->soundIndex[0] == id);
            CHECK(!fsw::game::GetSubtitleText(id).empty());
            if (voice) voice->Stop(true);
        }
        auto ctrl = engine->PlayControlled(0xa54bad41,-1,true);
        CHECK(ctrl && ctrl->bolt && ctrl->bolt->playback);
        if (ctrl && ctrl->bolt && ctrl->bolt->playback) {
            auto& tracks = ctrl->bolt->playback->tracks;
            CHECK(!tracks.empty() && !tracks.front().voices.empty());
            int peak = 0;
            for (int frame = 0; frame < 25; ++frame) {
                MMI::AudioHousekeeping();
                std::array<int16_t,1920> pcm{};
                MMI::AudioMixer()->Render(pcm.data(),960);
                for (auto x : pcm) peak = std::max(peak,std::abs(int(x)));
                engine->Update(0.02f);
            }
            std::cout << "Training1 rendered peak " << peak << '\n';
            CHECK(peak > 0);
            // The bank brings its own volumes: besides them only the sound's own slider counts, over its whole range.
            const auto heard = [](const std::shared_ptr<CSoundController>& c) { return c->bolt->volume * c->bolt->bankScale; };
            const float whole = heard(ctrl);
            CHECK(whole > .7f && whole <= 1.0f && (ctrl->bolt->cueFlags & 0x20));
            AdjustSoundLevel(0);
            AdjustMusicLevel(0);
            CHECK(heard(ctrl) == whole);
            for (float level : {0.0f, .01f, .5f, 1.0f}) {
                AdjustSpeechLevel(level);
                CHECK(std::abs(heard(ctrl) - whole * level) < 1e-6f);
            }
            auto shot = engine->PlayControlled(CalcStrCRC("Weapons::wpn_smoke_grenade"), -1, true);
            CHECK(shot && shot->bolt && shot->bolt->playback && heard(shot) == 0);
            AdjustSoundLevel(1);
            // as loud as speech but for the bank's volumes; the game itself goes on with the PAL's volume
            CHECK(shot && shot->bolt && std::abs(heard(shot) - whole) < 1e-6f && shot->bolt->volume < .5f);
            AdjustMusicLevel(1);
            if (shot) shot->Stop(true);
            ctrl->Stop(true);
            CHECK(!ctrl->bolt);
            // Drive a known wave through overlapping starts, pitch and level
            // changes and a stop. Check the real mixer requests on both voices.
            using namespace fsw::xact;
            Track overlap;
            Event play, tune, fade, stop;
            play.waves = std::make_shared<Choices>();
            play.waves->entries.push_back({audio.find(0xa54bad41)->variants.front().samples.front().member,0,9999});
            tune.kind = Event::Pitch;
            tune.pitch = {4096,4096};
            fade.kind = Event::Volume;
            fade.volume = {0,-1200};
            fade.ramp = true;
            fade.duration = 40;
            stop.kind = Event::Stop;
            stop.time = 40;
            overlap.events = {play,fade,tune,play,stop};
            overlap.events[2].time = overlap.events[3].time = 20;
            CHECK(overlap.update(20,{1,1}) && overlap.voices.size() == 1);
            MMI::AudioHousekeeping();
            CHECK(overlap.update(20,{1,1}) && overlap.voices.size() == 2);
            for (auto& voice : overlap.voices) {
                int slot = MMI::GetHandleVoice(voice.handle);
                CHECK(slot >= 0);
                if (slot < 0) continue;
                auto& request = MMI::VoiceAt(slot);
                CHECK(request.rate == unsigned(voice.sample.info.rate)*2);
                CHECK(request.vol[0] == 8210);
            }
            CHECK(!overlap.update(20,{1,1}) && overlap.voices.empty());
            // A flagged sound is twice as loud, also beyond full volume; the menu's levels stay below.
            for (bool boost : {false, true}) for (float gain : {.25f, 1.0f}) {
                Track one;
                one.boost = boost;
                one.events = {play};
                CHECK(one.update(20,{gain,gain}) && one.voices.size() == 1);
                const int slot = one.voices.empty() ? -1 : MMI::GetHandleVoice(one.voices.front().handle);
                CHECK(slot >= 0);
                if (slot >= 0) CHECK(MMI::VoiceAt(slot).vol[0] == int(gain * 16383) && MMI::VoiceAt(slot).boost == (boost ? 2 : 1));
                one.stop();
            }
        }
        CSoundEngine::Destroy();
        MMI::ShutdownAudio();
    }
    CHECK(files == 15);
    return failures != 0;
}

// Epilogue 3 imported into a PC install (import/pc/files.h, launcher/core/epilogue3.h): the level runs with the PS2
// importer, every other level with the install's own files.
void ps2Import() {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("fsw-ps2import-" + std::to_string(std::random_device{}()));
    fs::create_directories(root / "Chapters");
    for (const char* pak : {"Shell.pak", "DL1.PAK", "DL2.PAK"}) std::ofstream(root / "Chapters" / pak) << "x";
    const auto previous = MMI::GetBOLTPath();
    MMI::SetBOLTPath(root);
    auto* missions = CUIMissionDataManager::Get();
    CHECK(fsw::pc::installed() && !fsw::pc::ps2Imported() && !fsw::pc::ps2Level("Epilogue3"));
    missions->SetupData();
    CHECK(missions->Count() == 13);
    CHECK(GetPakFilePath("Epilogue1") == "D:\\Chapters\\DL1.pak");
    // an interrupted import (no marker) is not used
    fs::create_directories(root / "PS2");
    CHECK(!fsw::pc::ps2Imported());
    std::ofstream(root / "PS2" / "fsw_ps2import.ini") << "[import]\ngame = fsw\nlevel = Epilogue3\n";
    MMI::SetBOLTPath(root / "Chapters");  // (the marker is read once per data folder)
    CHECK(!fsw::pc::installed() && !fsw::pc::ps2Imported());
    MMI::SetBOLTPath(root);
    CHECK(fsw::pc::ps2Imported() && fsw::pc::ps2Level("Epilogue3") && fsw::pc::ps2Level("EPILOGUE3"));
    CHECK(!fsw::pc::ps2Level("Epilogue2") && fsw::pc::pcLevel("Epilogue2") && fsw::pc::pcLevel("shell"));
    CHECK(!fsw::pc::pcLevel("Epilogue3"));
    missions->SetupData();
    CHECK(missions->Count() == 14 && missions->GetMissionIndex(CalcStrCRC("Epilogue3")) == 13);
    CHECK(GetPakFilePath("Epilogue1") == "D:\\Chapters\\DL1.pak");
    CHECK(GetPakFilePath("Epilogue3") == "D:\\Chapters\\Epilogue3.pak");
    CHECK(DirectStreamPath(GetPakFilePath("Epilogue3").c_str()) == "Chapters\\DL3.pak");
    CHECK(fsw::pc::ps2Path("Cinemati\\DL3.CIN") == root / "PS2" / "CINEMATI" / "DL3.CIN");
    MMI::SetBOLTPath(previous);
    missions->SetupData();
    std::error_code ec;
    fs::remove_all(root, ec);
}

void synthetic() {
    {
        const uint32_t key = CalcLowerCRC("menu.warnings.WantSave");
        const uint32_t entry[] = {1, 1, 6, key, 2, 0x00410000, 0};
        CLocationStringTable table;
        CHECK(table.SetupWithData(reinterpret_cast<const uint8_t*>(entry), sizeof entry));
        const auto labels = menuText(table, kLanguageEnglish, false);
        const auto unlock = CalcLowerCRC("menu.Globals.Unlock");
        CHECK(labels.at(unlock) == u"New difficulty unlocked.");
        CHECK(menuText(table, kLanguageEnglish, true).at(unlock) == u"New difficulty and epilogue unlocked.");
        const auto mismatch = CalcStrCRC("menu.Shell.Online.NoMatch");
        CHECK(labels.at(CalcLowerCRC("menu.Globals.MainMenu")) == u"Main Menu");
        CHECK(labels.at(CalcLowerCRC("menu.Shell.Online.JoinGame")) == u"JOIN GAME");
        CHECK(labels.at(CalcLowerCRC("menu.XBoxLive.CreateMatch.OptiMatchResultMenu.FindHost")) == u"Find Host");
        CHECK(labels.at(mismatch) == u"Passwords do not match.");
        CHECK(labels.at(CalcLowerCRC("menu.Shell.Online.Logout")) == u"Logout of WarriorSpy?");
        CHECK(menuText(table, kLanguageJapanese, false).at(mismatch) == u"パスワードが一致しません。");
        CHECK(menuText(table, kLanguageKorean, false).at(mismatch) == u"비밀번호가 일치하지 않습니다.");
        CHECK(!labels.contains(key));
        CHECK(!labels.contains(CalcLowerCRC("menu.Warnings.Loading")));
        CHECK(labels.contains(CalcLowerCRC("menu.InGame.SaveSitrep")));
    }

    CHECK(levelName("Chapter1_1") == "Chapter1_1");
    CHECK(levelName("training1") == "training1");
    CHECK(levelName("Epilogue1") == "DL1");
    CHECK(levelName("Epilogue2") == "DL2");
    std::vector<uint8_t> file(0x900);
    auto put = [&](size_t off, uint32_t word) {
        for (int i = 0; i < 4; ++i) file[off + i] = uint8_t(word >> (i * 8));
    };
    // Two PC ANIM chunks separated by one entry in each lookup table.
    // Soldier has no tracks. The second DATA block starts its own offsets.
    put(0, 1);
    put(4, 0x800);
    put(8, 1);
    put(16, 44);
    put(24, 32 + 20 + 12 + 32 + 90 + 20 + 12);
    put(36, 1);
    put(40, 1);
    put(230, 234);
    put(242, 345);
    put(250, 123);
    put(258, 456);
    put(28, 1);
    put(32, 1);
    for (size_t offset : {44, 108}) {
        put(offset, 0x414e494d);
        put(offset + 24, 0x44415441);
    }
    put(112, 1);
    put(116, 2);
    put(136, 90);
    put(142, 123);
    put(146, 50);
    put(150, 2);
    put(158, 0x3f800000);
    fsw::game::CinFile cinema;
    CHECK(fsw::game::ParseCin(file.data(), file.size(), &cinema, nullptr, true));
    CHECK(cinema.entries.size() == 1 && cinema.entries.front().animations.empty() &&
          cinema.entries.front().civilianAnimations.size() == 1 &&
          cinema.entries.front().civilianAnimations.front().nameCrc == 123);
    CHECK(cinema.entries.front().civilianIdles.size() == 1 && cinema.entries.front().civilianIdles[0].exit == 345);
    CHECK(cinema.entries.front().civilianTriggers.size() == 1 && cinema.entries.front().civilianTriggers[0].to == 456);
    put(40, 2);
    CHECK(!fsw::game::ParseCin(file.data(), file.size(), &cinema, nullptr, true));
    put(40, 1);
    put(116, 43);
    CHECK(!fsw::game::ParseCin(file.data(), file.size(), &cinema, nullptr, true));
    std::fill(file.begin(), file.end(), 0);
    put(0, 3);
    // Xbox has 30 tables, with the descriptor immediately after the skin mesh.
    put(4, 0x1d4);
    put(0x178, 256);
    put(12 + 6*4, 40);
    put(0x84 + 6*4, Pak::Base);
    put(0xfc + 6*4, 1);
    Pak xbox;
    CHECK(xbox.load(file));
    CHECK(xbox.count(Pak::SkinMeshPC) == 0 && xbox.count(Pak::Descriptor) == 1);
    // One packed draw, exponent 6 (range +/-2), RGB without alpha.
    file.resize(0x909);
    put(0x174, 9);
    put(0x818, 1);
    put(0x820, 0x600);
    put(0x824, Pak::Base + 40);
    put(0x828 + 4, 6);
    put(0x828 + 16, 1);
    put(0x828 + 28, 9);
    put(0x828 + 48, 0x140010);
    put(0x828 + 56, Pak::Base + 112);
    put(0x870 + 20, 9);
    put(0x900, 0x7fff8000);
    file[0x906] = 23;
    Draw draw;
    CHECK(!xbox.loadMain(std::span(file).first(0x900), 8));
    CHECK(xbox.loadMain(std::span(file).first(0x900), 9) && xbox.textures().empty() && xbox.main().size() == 256);
    CHECK(xbox.load(file) && decodeDraw(xbox, 0, draw));
    CHECK(draw.geometry.vertices.size() == 1 && draw.geometry.vertices[0].pos[0] == -2 &&
          draw.geometry.vertices[0].pos[1] == 2 && draw.colours.rgba[0] == 0x8000000c);
    // ZeroPaletteMesh (SkinMeshPC) draws: packed vertices have no alpha byte for the palette index
    CHECK(!decodeDraw(xbox, 0, draw, false, true));
    {
        // float position, diffuse 10 20 30 with the palette index 3 in its alpha byte (16-byte vertex)
        file.resize(0x910);
        put(0x174, 16);
        put(0x828 + 28, 16);
        put(0x828 + 48, 0x100010);
        put(0x870 + 20, 16);
        put(0x900, 0x3f800000);
        put(0x904, 0x40000000);
        put(0x908, 0x40400000);
        file[0x90c] = 10, file[0x90d] = 20, file[0x90e] = 30, file[0x90f] = 3;
        CHECK(xbox.load(file) && decodeDraw(xbox, 0, draw, false, true));
        const auto& v = draw.geometry.vertices[0];
        CHECK(draw.geometry.skinned && v.pos[0] == 1 && v.pos[2] == 3 && v.flags == 1u << 8 && v.bones[0] == 3 &&
              v.weights[0] == 1 && draw.colours.rgba[0] == 0x800f0a05);
        CHECK(decodeDraw(xbox, 0, draw) && !draw.geometry.skinned && draw.colours.rgba[0] == 0x020f0a05);
        file.resize(0x909);
        std::fill(file.begin() + 0x900, file.end(), 0);
        put(0x174, 9);
        put(0x828 + 28, 9);
        put(0x828 + 48, 0x140010);
        put(0x870 + 20, 9);
        put(0x900, 0x7fff8000);
        file[0x906] = 23;
    }
    // Two inline UV sets. The second is lightmap space only for a
    // lightmapped draw. With paired colours white has unit gain.
    file.resize(0x914);
    put(0x174, 20);
    put(0x820, 0x609);
    put(0x828 + 28, 20);
    put(0x828 + 48, 0x3340230);
    put(0x870 + 20, 20);
    file[0x906] = 255;
    file[0x907] = 128;
    file[0x908] = 0;
    file[0x909] = file[0x90a] = file[0x90b] = 100;
    put(0x910, 0x7fff8000);
    CHECK(xbox.load(file) && decodeDraw(xbox, 0, draw, true));
    CHECK(draw.colours.rgba[0] == 0x80003264);
    CHECK(draw.geometry.vertices[0].uvLightmap[0] == 0 && draw.geometry.vertices[0].uvLightmap[1] == 1);
    CHECK(decodeDraw(xbox, 0, draw) && draw.geometry.vertices[0].uvLightmap[1] == 0);
    put(0x828 + 28, 8);
    CHECK(!decodeDraw(xbox, 0, draw));
    put(0xfc + 6*4, 7);
    CHECK(!xbox.load(file));
    file.assign(0x900, 0);
    put(0, 3);
    put(4, 0x1e0);
    put(0x184, 256);
    put(0x88 + 4, Pak::Base);
    put(0x104 + 4, 2);
    put(0x10, 20);
    put(0x1a0, Pak::Base + 40);
    put(0x828, 1);
    put(0x82c, 7);
    put(0x830, 4);
    put(0x834, Pak::Base + 252);
    Pak pak;
    CHECK(pak.load(file));
    CHECK(pak.indexOf(Pak::Texture, Pak::Base + 20) == 1);
    CHECK(pak.indexOf(Pak::Texture, Pak::Base + 1) == -1);
    CHECK(pak.record(Pak::Texture, 2).empty());
    CHECK(pak.fileSystems()[0].size() == 1 && pak.fileSystems()[0][0].data.size() == 4);
    put(0x830, 5);
    CHECK(!pak.load(file));
    put(0x830, 4);
    put(0x108, 0xffffffff);
    CHECK(!pak.load(file));
    put(0x108, 2);
    put(0x180, 1);
    CHECK(!pak.load(file));

    file.resize(0x910);
    put(0x180, 16);
    put(0x80c, 0x21110039);
    CHECK(pak.load(file));
    Pak::Volume volume{};
    CHECK(pak.readVolume(0, volume));
    CHECK(volume.width == 2 && volume.height == 2 && volume.depth == 4);
    CHECK(volume.texels.size() == 16 && volume.texels.data() == file.data() + 0x900);
    put(0x804, 1);
    CHECK(!pak.readVolume(0, volume));
    CHECK(!pak.readVolume(1, volume));

    // One animation, two rotation keys in the alpha halves of DXT5 blocks.
    file.assign(0x920, 0);
    put(0, 3);
    put(4, 0x1e0);
    put(0x184, 256);
    put(0x180, 32);
    put(0x88 + 4*Pak::Animation, Pak::Base);
    put(0x104 + 4*Pak::Animation, 1);
    put(12 + 4*Pak::Animation, 24);
    put(0x800, Pak::Base+24);
    put(0x804, 1);
    put(0x81c, Pak::Base+72);
    put(0x820, 1);
    put(0x84c, 4);
    put(0x858, 0xbf800000);
    put(0x904, 0x7fff0000);
    put(0x908, 0xdeadbeef);
    put(0x910, 0x7fff0000);
    fsw::PakView view;
    std::vector<fsw::scene::AnimationSet> sets;
    CHECK(view.Load(file));
    CHECK(fsw::LoadAnimationSets(view, &sets, nullptr));
    if (sets.size() == 1 && sets[0].anims.size() == 1 && sets[0].anims[0].tracks.size() == 1) {
        const auto& track = sets[0].anims[0].tracks[0];
        CHECK(track.RotKeys() == 2 && track.rot[3] == 32767 && track.rot[5] == 32767);
    } else CHECK(false);
    put(0x84c, 3);
    fsw::PakView odd;
    CHECK(odd.Load(file) && !fsw::LoadAnimationSets(odd, &sets, nullptr));

    fsw::audio::SoundData sound;
    std::array<uint8_t,72> block{1,0,0,0,2,0,0,0,0x17,0,0,0,0x8f};
    CHECK(decodeWave(block,0x158889,sound));
    CHECK(sound.rate == 44100 && sound.channels.size() == 2 && sound.channels[1].pcm.size() == 64);
    CHECK(sound.channels[0].pcm[1] == 12 && sound.channels[1].pcm[1] == -9);
    block[2] = 89;
    CHECK(!decodeWave(block,0x158889,sound));
    CHECK(!decodeWave(Bytes(block).first(71),0x158889,sound));
    CHECK(decodeWave(Bytes(block).first(4),0x80158888,sound) && sound.channels[1].pcm[0] == 89);
    // A mono PCM wave starting on an odd byte boundary, signed extremes included.
    alignas(int16_t) const std::array<uint8_t, 9> mono{0xff, 0, 0x80, 0xff, 0xff, 0x34, 0x12, 0xff, 0x7f};
    CHECK(decodeWave(Bytes(mono).subspan(1),0x80158884,sound));
    CHECK(sound.rate == 44100 && sound.channels.size() == 1);
    CHECK((sound.channels[0].pcm == std::vector<int16_t>{-32768, -1, 0x1234, 32767}));
    CHECK(!decodeWave(mono,0x80158884,sound));

    TextureImage out;
    uint8_t pixels[] = {0x23, 0xf1, 0x80, 0x40};
    CHECK(decodeImage(pixels, 0x00010429, out) && out.levels[0][0] == 0x80332211);
    CHECK(decodeImage(pixels, 0x00010629, out) && out.levels[0][0] == 0x2023f180);
    std::array<uint8_t, 16> dxt{0, 0xf8, 0x1f, 0, 0xe4};
    CHECK(decodeImage(dxt, 0x02220c29, out) && out.levels.size() == 2 && out.levels[1].size() == 4);
    CHECK(out.levels[0][0] == 0x800000ff && out.levels[0][1] == 0x80ff0000 && out.levels[0][2] == 0x805500aa);
    dxt = {0, 0, 255, 255, 255};
    CHECK(decodeImage(dxt, 0x02210c29, out) && out.levels[0][0] == 0);
    dxt = {0, 255, 7, 0, 0, 0, 0, 0, 0xe0, 7};
    CHECK(decodeImage(dxt, 0x02210f29, out) && out.levels[0][0] == 0x8000ff00 && out.levels[0][1] == 0xff00);
    CHECK(!decodeImage(pixels, 0x02210f29, out));
    CHECK(!decodeImage(dxt, 0x02211f29, out));
    std::array<uint8_t, 40> tiled{};
    for (int i = 0; i < 10; ++i) tiled[4*i+2] = uint8_t(i);
    CHECK(decodeImage(tiled, 0x01220629, out, true));
    CHECK(out.levels.size() == 2 && out.levels[0][2] == 4 && out.levels[0][4] == 2 && out.levels[1][1] == 9);
    CHECK(!decodeImage(Bytes(tiled).first(39), 0x01220629, out, true));
}

int data(bool xbox) {
    const auto* root = std::getenv(xbox ? "FSW_TEST_XBOX_INSTALL" : "FSW_TEST_PC_INSTALL");
    if (!root || !*root) return 77;
    if (fsw::media::Bink::available()) {
        int movies = 0, tracks = 0;
        for (auto dir : {"Movies", "Attract"}) {
          if (!xbox && std::string_view(dir) == "Attract") continue;
            for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(root) / dir)) {
                if (entry.path().extension() != (xbox ? ".stream" : ".bik")) continue;
                fsw::media::Bink movie;
                if (!movie.open(entry.path())) { std::cerr << entry.path() << " open failed\n"; return 1; }
                ++movies;
                if (!movie.pcm.empty()) {
                    ++tracks;
                    CHECK(std::abs(movie.pcm.size()/96000.0 - movie.frames/movie.fps) < (xbox ? 2.0 : 0.25));
                    CHECK(*std::max_element(movie.pcm.begin(),movie.pcm.end()) > 100);
                }
                CHECK(movie.next());
                auto first = movie.pixels;
                while (movie.next()) {}
                CHECK(movie.frame == movie.frames-1);
                CHECK(movie.rewind() && movie.next() && movie.pixels == first);
                std::cout << entry.path().filename() << " frames " << movie.frames
                          << " stereo frames " << movie.pcm.size()/2 << '\n';
            }
        }
        CHECK(movies == (xbox ? 13 : 12) && tracks == (xbox ? 13 : 6));
    }
    size_t animations = 0, civilians = 0, cinematics = 0;
    for (const auto& entry : installFiles(root, "Cinematics")) {
        if (entry.extension() != ".cin") continue;
        std::vector<uint8_t> bytes;
        if (!readWhole(entry, bytes)) return 1;
        fsw::game::CinFile file;
        CHECK(fsw::game::ParseCin(bytes.data(),bytes.size(),&file,nullptr,true));
        ++cinematics;
        for (const auto& cue : file.entries) {
            civilians += cue.civilianAnimations.size();
            for (const auto& animation : cue.animations) {
                CHECK(animation.tracks.size() == 45);
                ++animations;
            }
        }
    }
    std::cout << cinematics << " CIN files with " << animations << " animations\n";
    CHECK(civilians == (xbox ? 33u : 39u));
    CHECK(cinematics == (xbox ? 14u : 16u) && animations == (xbox ? 358u : 394u));
    MMI::SetBOLTPath(root);
    for (auto lang : {kLanguageEnglish, kLanguageGerman, kLanguageFrench, kLanguageItalian, kLanguageSpanish}) {
        if (xbox && lang != kLanguageEnglish && filePath(LanguageFilePath(lang)).empty()) continue;
        CHECK(SetupLanguage(lang));
        const auto unlock = CalcLowerCRC("menu.Globals.Unlock");
        CHECK(LocationStringExists(unlock));
        CLocationStringTable empty;
        const auto campaign = menuText(empty, lang, true);
        const auto difficulty = menuText(empty, lang, false);
        CHECK(campaign.at(unlock) != difficulty.at(unlock));
        // The port's own menu text (main/menu_text.h) answers before the install's table; the install's text only
        // shows for a key the port's tables lack.
        const auto shown = [](uint32_t key, const std::u16string& installed) {
            const char16_t* own = fsw::menutext::Find(key);
            return std::u16string_view(LocationGetString(key)) == (own ? std::u16string_view(own) : installed);
        };
        CHECK(shown(unlock, (xbox ? difficulty : campaign).at(unlock)));
        const auto mismatch = CalcStrCRC("menu.Shell.Online.NoMatch");
        const auto mainMenu = CalcLowerCRC("menu.Globals.MainMenu");
        CHECK(LocationStringExists(mainMenu) && *LocationGetString(mainMenu));
        if (!xbox) CHECK(shown(mainMenu, campaign.at(mainMenu)));
        CHECK(LocationStringExists(mismatch) && *LocationGetString(mismatch));
        if (!xbox) CHECK(shown(mismatch, campaign.at(mismatch)));
        const auto congrats = CalcLowerCRC("menu.Globals.Congrats");
        CHECK(LocationStringExists(congrats) && *LocationGetString(congrats));
        const auto prompt = CalcLowerCRC("menu.warnings.WantSave");
        CHECK(LocationStringExists(prompt) && *LocationGetString(prompt));
        for (const char* key : {"menu.Profile.SaveProfile", "menu.Shell.Profile.SaveProfile",
                                "menu.warnings.save.overwriteWarning2", "menu.General.SaveSuccess",
                                "menu.InGame.UnlockBonus", "script.savepoints.Kilo", "script.savepoints.Oscar",
                                "script.savepoints.Sierra", "script.savepoints.Romeo", "script.savepoints.Victor"}) {
            CHECK(LocationStringExists(CalcLowerCRC(key)));
            CHECK(*LocationGetString(CalcLowerCRC(key)));
        }
        const auto title = LocationGetString(CalcLowerCRC("menu.InGame.SaveSitrep"));
        CHECK(std::u16string_view(title).find(u"%s") != std::u16string_view::npos);
        CHECK(LocationStringExists(0x76581b0f));
        CHECK(shown(CalcLowerCRC("menu.Warnings.Loading"), LocationGetString(0x76581b0f)));
        const uint32_t entry[] = {1, 1, 6, prompt, 2, 0x00410000, 0};
        LocationOverridesSetup(reinterpret_cast<const uint8_t*>(entry), sizeof entry);
        CHECK(std::u16string_view(LocationGetString(prompt)) == u"A");
        LocationOverridesSetup(nullptr, 0);
        LocationCleanup();
        CHECK(!LocationStringExists(prompt));
    }
    if (xbox) {
        const auto* missions = CUIMissionDataManager::Get();
        CHECK(missions->Count() == 11 && missions->GetMissionCRCFromShortName("DL1") == 0);
        // With no player logged in the profile prompts are skipped. Exercise
        // the actual outro callback and check the queued destination.
        auto* settings = CSettings::Get();
        settings->levelCRC = CalcStrCRC("Chapter6_2");
        CHECK(missions->GetMissionIndex(settings->levelCRC) == 10);
        fsw::script::Chapter6Register();
        auto* finale = fsw::script::CreateScript(CalcStrCRC("Chapter6_2Script"), false);
        CHECK(finale);
        if (finale) finale->OnMovieDone();
        char path[128]{};
        int reason = 0;
        CHECK(TakeRebootRequest(path, sizeof path, &reason) && reason == 1);
        CHECK(std::string_view(path) == "shell.pak" && settings->levelCRC == CalcStrCRC("shell"));
        fsw::script::CScriptManager::Get()->Reset();
        fsw::script::Chapter6Unregister();
    }
    int files = 0, textures = 0, fonts = 0, volumes = 0;
    ShadowHoles holes;
    for (const auto& entry : installFiles(root, "Chapters")) {
        auto ext = entry.extension();
        if (ext != ".pak" && ext != ".PAK") continue;
        std::vector<uint8_t> bytes;
        if (!readWhole(entry, bytes)) return 1;
        Pak pak;
        if (!pak.load(bytes)) { std::cerr << "Could not open " << entry << '\n'; return 1; }
        {
            fsw::PakView view;
            CHECK(view.Load(bytes));
            fsw::MapZoomData map;
            if (entry.stem() != "Shell") CHECK(fsw::DecodeMapZoom(view.MapZoomBlock(), map));
            if (entry.stem() == "Chapter1_1") chapterOneConstraints(view);
            const auto level = entry.stem().string();
            if (level == "Chapter2_1" || level == "Chapter2_2" || level == "Chapter3_2")
                chapterReports(view, level, xbox);
            if (xbox && (level == "Chapter4_1" || level == "Chapter4_2"))
                xboxOpeningTriggers(view, level);
            fsw::effects::ParticleLibrary lib;
            CHECK(fsw::LoadParticleLibrary(view, &lib, nullptr));
            if (entry.stem() == "Training1") {
                CHECK(lib.states.size() == (xbox ? 436u : 872u));
                CHECK(lib.descs.size() == (xbox ? 187u : 374u));
                if (!xbox && lib.descs.size() == 374) {
                    CHECK(lib.descs[0].chained == 1 && lib.descs[0].firstState == 0);
                    CHECK(lib.descs[187].chained == 188 && lib.descs[187].firstState == 436);
                    CHECK(lib.descs[0].surface >= 0 && lib.descs[0].surface == lib.descs[187].surface);
                }
            } else if (entry.stem() != "Shell")
                CHECK(!lib.states.empty() && !lib.descs.empty());
        }
        ++files;
        Audio audio;
        CHECK(audio.load(pak));
        CHECK(audio.programsByCRC().size() == audio.cueCount());
        for (const auto& [crc, program] : audio.programsByCRC()) {
            const auto* cue = audio.find(crc);
            CHECK(cue && cue->variants.size() == program.sounds.size());
        }
        if (xbox && entry.stem() == "Training1") {
            // Match the selected speech sound to the installed subtitle
            // and head animation. The cue, wave and sound ordinals differ.
            auto& live = levelAudio();
            live = std::move(audio);
            MMI::InitAudio();
            auto* engine = CSoundEngine::Get();
            engine->Setup();
            auto line = engine->PlayControlled(0xaf38039e);
            CHECK(line && line->bolt && line->soundIndex == 6414 && line->bolt->soundIndex[0] == 6414);
            // Three null Speech exports are also silent in the PAL bank.
            // The first two are the team leaders' SaveRequest lines.
            for (auto key : {CalcStrCRC("Speech::VO_Silverman_SaveRequest_normal"),
                             CalcStrCRC("Speech::VO_Shimenski_SaveRequest_normal")}) {
                CHECK(!live.find(key) && engine->CheckCueExistance(key));
                auto silent = engine->PlayControlled(key);
                CHECK(silent && !silent->bolt && silent->length == 0);
            }
            // Only the hash survives for the third line, with no inverse bank name.
            CHECK(!live.find(0xa2cd2833u));
            auto unnamed = engine->PlayControlled(0xa2cd2833u);
            CHECK(unnamed && !unnamed->bolt && unnamed->length == 0);
            unnamed.reset();
            bool english = false;
            for (const auto& fs : pak.fileSystems()) for (const auto& member : fs) {
                if (member.crc != CalcLowerCRC("English.lip")) continue;
                english = true;
                fsw::game::LoadLipData(member.data.data(), member.data.size());
                CHECK(line && !fsw::game::GetSubtitleText(line->soundIndex).empty());
                CHECK(line && fsw::game::GetSubtitleText(line->soundIndex) != fsw::game::GetSubtitleText(0));
            }
            CHECK(english);
            if (line) line->Stop(true);
            line.reset();
            CSoundEngine::Destroy();
            MMI::ShutdownAudio();
            audio = std::move(live);
            live = {};
            // Effects, Speech and CinemaFX use compact lists in all three releases.
            for (auto [key, count] : {std::pair{0x161014b6u, 3u}, {0x5409c53fu, 2u}, {0x8379f7d0u, 2u}}) {
                const auto* cue = audio.find(key);
                CHECK(cue && cue->variants.size() == 1 && cue->variants.front().samples.size() == count);
                const auto* program = audio.program(key);
                if (!program || program->sounds.empty() || program->sounds[0].tracks.empty() ||
                    program->sounds[0].tracks[0].empty()) {
                    CHECK(false);
                    continue;
                }
                const auto& waves = program->sounds[0].tracks[0][0].waves;
                CHECK(waves && waves->entries.size() == count);
                if (waves) for (const auto& wave : waves->entries)
                    CHECK(audio.sample(wave.index, false) != nullptr);
            }
        }
        CHECK(audio.cuesByCRC().size() == audio.cueCount());
        for (const auto& [crc, cue] : audio.cuesByCRC()) CHECK(audio.find(crc) == &cue);
        std::cout << audio.waveCount() << " waves, " << audio.cueCount() << " cues ";
        if (xbox) {
            CHECK(audio.cueCount() == (entry.filename() == "Shell.pak" ? 4000u : 4165u));
            // The external map zoom bank supplies four cues outside the package hash arrays.
            CHECK(audio.hasSoundBank(CalcLowerCRC("mapZoom")));
            for (const auto* name : {"mapZoom::zoomin_sequence", "mapZoom::zoomin_servo_loop",
                                     "mapZoom::zoomin_telemetry_loop", "mapZoom::staticLoop"}) {
                const auto* cue = audio.find(CalcLowerCRC(name));
                CHECK(cue && !cue->variants.empty());
            }
        } else CHECK(audio.cueCount() > 4000);
        if (xbox && entry.filename() == "Shell.pak" && fsw::media::Bink::available()) {
            int embedded = 0;
            for (const auto& fs : pak.fileSystems()) for (const auto& member : fs) {
                auto bytes = member.data;
                if (bytes.size() < 16 || std::string_view(reinterpret_cast<const char*>(bytes.data()+12),4) != "xobX") continue;
                fsw::media::Bink stream;
                CHECK(stream.open("panel.stream", bytes) && stream.next());
                while (stream.next()) {}
                CHECK(stream.frame == stream.frames - 1 && stream.rewind() && stream.next());
                ++embedded;
            }
            CHECK(embedded == 8);
        }
        if (entry.filename() == "Training1.PAK") {
            CHECK(audio.find(0xa54bad41) && audio.find(0xa54bad41)->variants.size() == 3);
            size_t n = 0, stereo = 0;
            for (unsigned i = 0; i < audio.waveCount(); ++i) {
                auto data = audio.sample(Audio::First+i,false);
                if (!data) { std::cerr << "wave " << i << " failed\n"; ++failures; break; }
                n += data->channels[0].pcm.size();
                stereo += data->channels.size() == 2;
            }
            std::cout << n << " decoded frames, " << stereo << " stereo waves ";
        }
        fsw::scene::Scene scene;
        auto result = buildScene(pak, scene, false, false);
        size_t original = 0, compact = 0;
        for (const auto& mesh : scene.meshes) {
            for (const auto& prim : mesh.prims) {
                if (!prim.shadow) continue;
                original += prim.shadow->vertices.size();
                compact += checkShadow(*prim.shadow);
            }
        }
        if (original) std::cout << "shadow inputs " << original << " -> " << compact << " ";
        holes.add(scene, entry.filename().string().c_str());
        if (!result.ok) { std::cerr << entry << " " << result.error << "\n"; ++failures; }
        Draw draw;
        for (unsigned j = 0; j < pak.count(Pak::Descriptor); ++j) {
            if (!decodeDraw(pak, j, draw)) { std::cerr << entry << " failed draw " << j << "\n"; ++failures; break; }
        }
        std::cout << entry.filename() << " names " << pak.names().size() << " textures "
                  << pak.count(Pak::Texture) << " fonts " << pak.count(Pak::BitmapFont) << '\n';
        for (unsigned i = 0; i < pak.count(Pak::Surface); ++i) CHECK(pak.surfaceTexture(i) >= 0);
        for (unsigned i = 0; i < pak.count(Pak::BitmapFont); ++i) {
            Font font;
            CHECK(pak.readFont(i, font) && !font.path().empty() && font.Width('A') > 0);
            ++fonts;
        }
        for (unsigned i = 0; i < pak.count(Pak::Texture); ++i) {
            TextureImage image;
            Pak::Volume volume{};
            if (pak.readVolume(i, volume)) {
                CHECK(volume.width == 64 && volume.height == 64 && volume.depth == 64);
                ++volumes;
                continue;
            }
            CHECK(pak.decodeTexture(i, image) && !image.levels.empty());
            ++textures;
        }
    }
    std::cout << files << " archives, " << textures << " 2D textures, " << volumes << " volumes, " << fonts << " fonts\n";
    holes.print(xbox ? "Xbox" : "PC");
    CHECK(holes.good());
    const bool usa = xbox && std::filesystem::exists(std::filesystem::path(root) / "Language/Text_Japanese.lng");
    CHECK(files == (xbox ? 13 : 15) && textures == (usa ? 5391 : xbox ? 5404 : 6897) && volumes == 3);
    return failures != 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--map-audio") return mapAudio(argc > 2);
    if (argc > 1 && std::string_view(argv[1]) == "--audio") return audioBanks();
    if (argc > 1) return data(std::string_view(argv[1]) == "--xbox");
    shadowRules();
    rules();
    ps2Import();
    synthetic();
    return failures != 0;
}
