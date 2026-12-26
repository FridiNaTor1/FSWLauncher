// `fsw_tests --data` checks the real FSW.BLT of the install in FSW_TEST_INSTALL (exit 77 = skipped when not set):
// the chapter DLLs and sndata.bin are found by RunLevel's paths, sndata.bin is the executable's .sndata, and every
// StreamFile member reads the same through FSWFILE's 0x8000-byte chunks as decompressed whole.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../../engine/tests/bolt_test_util.h"
#include "main/fswfile.h"
#include "ui/profile.h"
#include "ui/multiplayer.h"
#include "network/compat.h"
#include "main/level.h"
#include "mmi/system.h"
#include "mmi/system.h"
#include "game/input_map.h"
#include "managers/random_manager.h"
#include "managers/replay_manager.h"
#include "main/pakview.h"
#include "import/ps2/mesh_records.h"
#include "import/ps2/shadow_records.h"
#include "import/ps2/scene_pak.h"
#include "interface/crc.h"
#include "reference/mesh_compare.h"
#include "reference/skin.h"
#include "scene/mesh_shading.h"
#include "scene/anim.h"
#include "platform/sha256.h"
#include "shadow_holes.h"

int TextTests(int* checks);      // text_tests.cpp
int TextDataTests(int* checks);  // text_tests.cpp
int UiTests(int* checks);        // ui_tests.cpp

namespace fs = std::filesystem;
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

static std::vector<uint8_t> readAll(FSWFILE& f) {
    std::vector<uint8_t> out;
    std::vector<uint8_t> buf(10000);
    int n;
    while ((n = f.Read(buf.data(), int(buf.size()))) > 0) out.insert(out.end(), buf.begin(), buf.begin() + n);
    return out;
}

static void testReplayInput() {
    using Map = fsw::game::CInputMapManager;
    Map::ReplayInput previous, now, decoded;
    now.buttons[0x104] = true;  // Start is never recorded
    CBitStream bits(128);
    CHECK(Map::Write(bits, now, previous, false, false) && bits.Position() == 0);
    now.buttons[0x108] = now.buttons[0x137] = true;
    now.axes[3] = -32768;
    now.axes[22] = 321;
    now.axes[24] = -1;
    CBitStream small(4);
    CHECK(!Map::Write(small, now, previous, true, false) && small.Position() == 0);
    CHECK(Map::Write(bits, now, previous, true, false));
    CHECK(now.axes[3] == 32767 && now.axes[22] == -321 && bits.Position() == 91);
    previous = now;
    now.buttons[0x108] = false;
    CHECK(Map::Write(bits, now, previous, false, true) && bits.Position() == 105);
    bits.WriteBits(2, 3);
    CHECK(bits.SeekBit(0) && Map::Read(bits, decoded) && bits.Position() == 91);
    CHECK(decoded.axes == now.axes && decoded.buttons[0x108] && decoded.buttons[0x137] && !decoded.buttons[0x104]);
    CHECK(Map::Read(bits, decoded) && !decoded.buttons[0x108] && decoded.buttons[0x137]);
    CHECK(Map::Read(bits, decoded) && bits.Position() == 105);
    for (unsigned tag : {4, 5}) {
        CBitStream bad(4);
        bad.WriteBits(tag, 3);
        bad.WriteBits(0xffffffff, 8);
        CHECK(bad.SeekBit(0) && !Map::Read(bad, decoded) && bad.Position() == 0);
    }
    CBitStream truncated(2);
    truncated.WriteBits(5, 3);
    CHECK(truncated.SeekBit(0) && !Map::Read(truncated, decoded) && truncated.Position() == 0);
}

static void testReplayViewer() {
    using namespace fsw::game;
    struct Viewer : CInputCaptor {
        int down = 0, up = 0, repeated = 0;
        int OnButtonDown(const MButtonMsg& msg) override { down = msg.device; return 3; }
        int OnButtonUp(const MButtonMsg& msg) override { up = msg.device; return 3; }
        int OnButtonRepeat(const MButtonMsg& msg) override { repeated = msg.device; return 3; }
    } viewer;
    CInputMapManager map;
    map.SetCapture(11, &viewer);
    CInputMapManager::ReplayInput recorded, live;
    recorded.axes[1] = 4096;
    recorded.buttons[0x100] = true;
    map.UpdateFrom(recorded.axes.data(), recorded.buttons.data(), 0.02f);
    map.enable = false;
    live.axes[1] = 100;
    live.axes[19] = -300;
    live.buttons[0x100 + 14 + 4] = true;
    map.MapViewer(live, 0.25f);
    CHECK(viewer.down == 11 && !viewer.repeated);
    CHECK(map.GetDigital(8, 0x13c) && map.GetDigital(11, 0x13c) && !map.GetDigital(5, 0x13c));
    CHECK(!map.GetDigital(11, 0x138) && map.GetDigital(5, 0x138));
    CHECK(map.GetAnalog(7, 0) == 100.0f / 32768 && map.GetAnalog(11, 0) == -300.0f / 32768);
    CHECK(map.GetAnalog(5, 0) == 0.125f);
    live.buttons[0x100 + 4] = true;
    live.buttons[0x100 + 14 + 4] = false;
    map.MapViewer(live, 0.25f);
    CHECK(!viewer.up && viewer.repeated == 11);
    map.MapViewer({}, 0.02f);
    CHECK(viewer.up == 11 && !map.GetDigital(11, 0x13c) && !map.GetAnalog(11, 0));
    CHECK(map.Snapshot().axes == recorded.axes && map.Snapshot().buttons == recorded.buttons);
}

static void testReplayPause() {
    using Map = fsw::game::CInputMapManager;
    using Result = CReplayManager::Result;
    CRandomManager random;
    CReplayManager writer, reader;
    Map map;
    Map::ReplayInput pad, decoded;
    pad.axes[3] = -1234;
    pad.buttons[0x100] = true;
    map.UpdateFrom(pad.axes.data(), pad.buttons.data(), 0.02f);
    writer.StartRecording(random);
    CHECK(writer.UpdateRecord(20, 20, random));
    CHECK(writer.RecordInput(map.Snapshot(), true, true));
    CHECK(map.Axes()[3] == -1234);
    writer.Freeze();
    auto frozen = writer.Save(20);
    CHECK(!writer.UpdateRecord(20, 40, random));
    CHECK(!writer.RecordInput({}, true, true));
    CHECK(frozen == writer.Save(20));
    CHECK(reader.StartPlayback(frozen, random));
    CHECK(reader.UpdatePlayback(0, random) == Result::Frame);
    CHECK(Map::Read(reader.Stream(), decoded) && decoded.axes[3] == 1234 && decoded.buttons[0x100]);
    CHECK(reader.UpdatePlayback(20, random) == Result::End);
    const auto offset = writer.Stream().Position();
    writer.Thaw();
    CHECK(writer.ResumeStep() == 20);
    CHECK(writer.UpdateRecord(writer.ResumeStep(), 40, random));
    CHECK(writer.ResumeStep() == 0);
    CHECK(writer.RecordInput(map.Snapshot(), true, true));
    CHECK(writer.Stream().Position() == offset + 11);
    CHECK(writer.UpdateRecord(20, 60, random));
    CHECK(writer.RecordInput({}, true, true));
    writer.Freeze();
    CHECK(reader.StartPlayback(writer.Save(60), random));
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(reader.ReadFrame(20 * i, random) == Result::Frame);
        CHECK(reader.PlaybackInput().buttons[0x100] == (i != 2));
        CHECK(reader.PlaybackInput().axes[3] == (i == 2 ? 0 : 1234));
    }
    CHECK(reader.ReadFrame(60, random) == Result::End);

    // With no pad changes the first zero belongs to the trailer.
    // PAL consumes it and resumes on the second tag.
    CReplayManager live, resumed;
    live.StartRecording(random);
    CHECK(live.UpdateRecord(20, 20, random) && live.RecordInput({}, true, true));
    live.Freeze();
    const auto idle = live.Save(20);
    CHECK(resumed.StartPlayback(idle, random));
    CHECK(resumed.ReadFrame(0, random) == Result::Frame);
    CHECK(resumed.ReadFrame(20, random) == Result::End);
    CHECK(resumed.Stream().Position() == live.Stream().Position() + 3);
    CHECK(resumed.ContinueRecording());
    CHECK(resumed.UpdateRecord(20, 40, random) && resumed.RecordInput(pad, true, true));
    resumed.Freeze();
    CHECK(reader.StartPlayback(resumed.Save(40), random));
    CHECK(reader.ReadFrame(0, random) == Result::Frame);
    CHECK(reader.ReadFrame(20, random) == Result::Frame && reader.PlaybackInput().buttons[0x100]);
    CHECK(reader.ReadFrame(40, random) == Result::End);

    // Falling men with one step a tick (game::CRagdoll::longFalls) rest at other places, so a recording says which
    // steps it had. Whoever plays it back takes those, also after jumping in.
    CHECK(!live.LongFalls() && !resumed.LongFalls());
    for (bool longFalls : {false, true}) {
        CReplayManager mission, viewer;
        mission.StartRecording(random, false, longFalls);
        CHECK(mission.LongFalls() == longFalls);
        CHECK(mission.UpdateRecord(33, 33, random) && mission.RecordInput(pad, true, true));
        mission.Freeze();
        auto file = mission.Save(33);
        CHECK(viewer.StartPlayback(file, random) && viewer.LongFalls() == longFalls);
        CHECK(viewer.ReadFrame(0, random) == Result::Frame && viewer.ReadFrame(33, random) == Result::End);
        CHECK(viewer.ContinueRecording() && viewer.LongFalls() == longFalls);
        CHECK(viewer.UpdateRecord(33, 66, random) && viewer.RecordInput(pad, true, true));
        viewer.Freeze();
        CHECK(mission.StartPlayback(viewer.Save(66), random) && mission.LongFalls() == longFalls);
        CHECK(!viewer.StartPlayback(std::vector<uint8_t>(file.size()), random));
        viewer.Abort();
        CHECK(!viewer.LongFalls());
    }

    // Changed input has its own terminator. The first trailer tag
    // fits in this byte but the second needs the following byte.
    CHECK(offset % 8 == 3);
    for (bool truncate : {false, true}) {
        auto damaged = frozen;
        if (truncate) damaged.pop_back();
        else damaged.back() |= 0x80;
        CHECK(reader.StartPlayback(damaged, random));
        CHECK(reader.ReadFrame(0, random) == Result::Frame);
        CHECK(reader.ReadFrame(20, random) == Result::Invalid);
        CHECK(reader.Stream().Position() == offset);
    }

    // Automatic jump-in with a held button and a changed final frame.
    CReplayManager extended;
    CHECK(!extended.ContinueRecording());
    CHECK(extended.StartPlayback(frozen, random));
    CHECK(extended.ReadFrame(0, random) == Result::Frame);
    CHECK(extended.ReadFrame(20, random) == Result::End);
    CHECK(extended.ContinueRecording() && extended.Recording() && !extended.ContinueRecording());
    CHECK(extended.UpdateRecord(20, 40, random) && extended.RecordInput(map.Snapshot(), true, true));
    extended.Freeze();
    CReplayManager next;
    CHECK(next.StartPlayback(extended.Save(40), random));
    CHECK(next.ReadFrame(0, random) == Result::Frame);
    CHECK(next.ReadFrame(20, random) == Result::Frame && next.PlaybackInput().buttons[0x100]);
    CHECK(next.ReadFrame(40, random) == Result::End && next.ContinueRecording());
    CHECK(next.UpdateRecord(30, 70, random) && next.RecordInput({}, true, true));
    next.Freeze();
    CHECK(extended.StartPlayback(next.Save(70), random) && extended.EndTime() == 70);
    CHECK(extended.ReadFrame(0, random) == Result::Frame);
    CHECK(extended.ReadFrame(20, random) == Result::Frame && extended.PlaybackInput().buttons[0x100]);
    CHECK(extended.ReadFrame(40, random) == Result::Frame && !extended.PlaybackInput().buttons[0x100]);
    CHECK(extended.ReadFrame(70, random) == Result::End);

    // Jump in before the release. Only bytes up to the partial cursor
    // byte belong to the new recording, even if we save immediately.
    const auto original = writer.Save(60);
    CHECK(extended.StartPlayback(original, random));
    CHECK(extended.ReadFrame(0, random) == Result::Frame);
    CHECK(extended.Stream().Position() == offset && offset % 8 != 0);
    CHECK(extended.ContinueRecording());
    const auto& branch = extended.Stream().Data();
    const auto prefix = (offset + 7) / 8;
    CHECK(std::equal(original.begin(), original.begin() + prefix, branch.begin()));
    CHECK(std::all_of(branch.begin() + prefix, branch.end(), [](uint8_t b) { return b == 0; }));
    CHECK(extended.Save(20) == frozen);
    CHECK(extended.UpdateRecord(30, 50, random) && extended.RecordInput(map.Snapshot(), true, true));
    extended.Freeze();
    CHECK(next.StartPlayback(extended.Save(50), random));
    CHECK(next.ReadFrame(0, random) == Result::Frame);
    CHECK(next.ReadFrame(20, random) == Result::Frame && next.Step() == 30);
    CHECK(next.PlaybackInput().buttons[0x100] && next.PlaybackInput().axes[3] == 1234);
    CHECK(next.ReadFrame(50, random) == Result::End);

    // Cut the release inside its axis delta, after a valid timing tag.
    auto cut = writer.Save(60);
    cut.resize((offset + 11 + 4 + 3 + 10) / 8);
    CHECK(reader.StartPlayback(cut, random));
    CHECK(!reader.PlaybackInput().buttons[0x100]);
    CHECK(reader.ReadFrame(0, random) == Result::Frame);
    CHECK(reader.ReadFrame(20, random) == Result::Frame);
    CHECK(reader.ReadFrame(40, random) == Result::Invalid);
    CHECK(reader.Stream().Position() == offset + 11);
    CHECK(reader.PlaybackInput().axes[3] == 1234 && reader.PlaybackInput().buttons[0x100]);
    writer.StartRecording(random);
    // A sync frame with a changed step and all four pads changing
    // can use more than the 1024 bits checked at frame start.
    Map::ReplayInput full;
    full.axes.fill(1);
    full.buttons.fill(true);
    for (int i = 1; i <= 51; ++i) CHECK(writer.UpdateRecord(20, i * 20, random));
    const auto sync = writer;
    for (size_t spare : {0u, 5u, 6u}) {
        writer = sync;
        constexpr size_t frameBits = 59 + 3 + 25 * 22 + 3 + 52 * 8 + 3;
        CHECK(writer.Stream().SeekBit(0x80000 - frameBits - spare));
        CHECK(writer.UpdateRecord(30, 1050, random));
        CHECK(writer.RecordInput(full, false, true));
        CHECK(writer.Stream().Remaining() == spare);
        writer.Freeze();
        const auto saved = writer.Save(1050);
        if (spare < 6) CHECK(saved.empty());
        else CHECK(saved.size() == 65536 && (saved.back() & 63) == 0);
    }
    writer.StartRecording(random);
    CHECK(writer.Stream().SeekBit(0x80000 - 1023));
    CHECK(!writer.UpdateRecord(20, 20, random) && !writer.Recording());
}

static void testReplay30() {
    CRandomManager random, restored;
    random.ResetSeeds(123);
    CReplayManager writer, reader;
    writer.StartRecording(random);
    // Span multiple sync records and preserve both lengths of frame.
    for (unsigned i = 1; i <= 90; ++i) {
        CHECK(writer.UpdateRecord(i % 3 ? 33 : 34, i * 1000 / 30, random));
        CHECK(writer.RecordInput({}, true, true));
    }
    writer.Freeze();  // Save through the last completed input group, as at a checkpoint.
    const auto bytes = writer.Save(3000);
    CHECK(reader.StartPlayback(bytes, restored) && reader.EndTime() == 3000);
    for (unsigned i = 1; i <= 90; ++i) {
        CHECK(reader.ReadFrame((i - 1) * 1000 / 30, restored) == CReplayManager::Result::Frame);
        CHECK(reader.Step() == (i % 3 ? 33u : 34u));
    }
    CHECK(reader.ReadFrame(3000, restored) == CReplayManager::Result::End);
}

static void testReplayClock() {
    CRandomManager random;
    random.GetSoundRand()->SetSeed(1);
    random.GetMissionRand()->SetSeed(2);
    random.GetCameraRand()->SetSeed(3);
    random.GetEffectsRand()->SetSeed(4);
    random.GetAIRand()->SetSeed(5);
    random.GetPropRand()->SetSeed(6);
    random.GetProjectileRand()->SetSeed(7);
    random.GetSkyRand()->SetSeed(8);
    CHECK(random.HashState() == 13);
    CBitStream shortStream(31);
    CHECK(!random.Read(shortStream) && shortStream.Position() == 0 && random.HashState() == 13);
    CReplayManager writer, reader;
    CHECK(writer.Save(0).empty());
    writer.StartRecording(random);
    CHECK(writer.Stream().Position() == 321);
    auto header = writer.Stream();
    CHECK(!header.SeekBit(0x80001) && header.SeekBit(0));
    CHECK(header.Read32Bits() == 20 && !header.ReadBit() && header.Read32Bits() == 0);
    for (unsigned i = 1; i <= 8; ++i) CHECK(header.Read32Bits() == i);
    CHECK(writer.UpdateRecord(30, 30, random));
    CHECK(writer.Stream().Position() == 332);
    CHECK(writer.Stream().Data()[40] == 0x13 && writer.Stream().Data()[41] == 0xc0);
    CHECK(writer.UpdateRecord(30, 60, random));
    CHECK(writer.Stream().Position() == 336);
    for (int i = 3; i <= 34; ++i) CHECK(writer.UpdateRecord(30, 30 * i, random));
    const size_t before = writer.Stream().Position();
    CHECK(writer.UpdateRecord(20, 1040, random));
    CHECK(writer.Stream().Position() == before + 11 + 48);
    CHECK(writer.UpdateRecord(20, 1060, random));
    auto bytes = writer.Save(1060);
    CHECK(writer.Stream().Position() == before + 63);
    CRandomManager restored;
    restored.ResetSeeds(99);
    auto bad = bytes;
    bad[3] ^= 2;  // (22: neither of the two versions)
    CHECK(!reader.StartPlayback(bad, restored));
    bad = bytes;
    bad[4] |= 0x80;
    CHECK(!reader.StartPlayback(bad, restored));
    CHECK(!reader.StartPlayback(std::vector<uint8_t>(40), restored));
    CHECK(!reader.StartPlayback(std::vector<uint8_t>(65537), restored));
    CHECK(restored.GetSkyRand()->Seed() == 99);
    using Result = CReplayManager::Result;
    CHECK(reader.StartPlayback(bytes, restored) && reader.EndTime() == 1060);
    CHECK(restored.GetCameraRand()->Seed() == 3 && restored.HashState() == 13);
    for (int i = 0; i < 34; ++i)
        CHECK(reader.UpdatePlayback(30 * i, restored) == Result::Frame && reader.Step() == 30);
    auto mismatch = reader;
    uint32_t elapsed = 0;
    // Flip the first frame-counter bit after tag, step and sync flag.
    const auto counterBit = before + 11;
    mismatch.Stream().Data()[counterBit / 8] ^= 0x80u >> (counterBit % 8);
    CHECK(mismatch.ReadFrame(1020, restored, &elapsed) == Result::Invalid && elapsed == 20);
    CHECK(mismatch.Stream().Position() == before && mismatch.Step() == 30);
    mismatch = reader;
    CHECK(mismatch.ReadFrame(1021, restored, &elapsed) == Result::Invalid && elapsed == 20);
    CHECK(mismatch.Step() == 30 && mismatch.Stream().Position() == before);
    CHECK(mismatch.ReadFrame(1020, restored) == Result::Frame && mismatch.Step() == 20);
    mismatch = reader;
    CHECK(mismatch.ReadFrame(1020, CRandomManager{}, &elapsed) == Result::Invalid && elapsed == 20);
    mismatch.Abort();
    CHECK(!mismatch.Playing() && !mismatch.Recording() && mismatch.Stream().Data().empty());
    CHECK(!mismatch.ContinueRecording() && mismatch.Save(1040).empty());
    CHECK(mismatch.ReadFrame(1040, restored, &elapsed) == Result::Invalid && elapsed == 0);
    CHECK(reader.UpdatePlayback(1020, restored) == Result::Frame && reader.Step() == 20);
    CHECK(reader.UpdatePlayback(1040, restored) == Result::End && reader.Stream().Position() == before + 59);
    bytes.resize((before + 11 + 47) / 8);
    CHECK(reader.StartPlayback(bytes, restored));
    for (int i = 0; i < 34; ++i) CHECK(reader.UpdatePlayback(30 * i, restored) == Result::Frame);
    CHECK(reader.UpdatePlayback(1020, restored) == Result::Invalid);
}

static void testOnlineProfiles(const fs::path& root) {
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    MMI::SetVSyncHook([] { return false; });
    CProfileManager profiles;
    CHECK(profiles.AddProfile("First", 0, 0));
    profiles.SetCurrentGameOptions({}, {1, 1, 0});
    CHECK(profiles.AddProfile("Second", 0, 0));
    CHECK(profiles.WriteProfileInfo(false));
    CHECK(profiles.SetCurrentProfileIdx(0));
    CGameOptions options;
    options.subtitles = 1;
    profiles.SetCurrentGameOptions(options);
    CHECK(profiles.WriteProfileInfo(false));

    CProfileManager restored;
    CHECK(restored.ReadProfileInfo(false));
    COnlineOptions online;
    CHECK(restored.SetCurrentProfileIdx(restored.FindProfile("First")));
    restored.GetCurrentGameOptions(&options, &online);
    CHECK(options.subtitles == 1);
    CHECK(online.voiceOverSpeakers == 1 && online.voiceMask == 1 && online.appearOnline == 0);
    CHECK(restored.SetCurrentProfileIdx(restored.FindProfile("Second")));
    restored.GetCurrentGameOptions(&options, &online);
    CHECK(online.voiceOverSpeakers == 0 && online.voiceMask == 0 && online.appearOnline == 1);
    restored.SetCurrentGameOptions({}, {1, 1, 0});
    CHECK(restored.DeleteProfile(restored.GetCurrentProfileIdx()));
    CHECK(restored.AddProfile("Replacement", 0, 0));
    restored.GetCurrentGameOptions(&options, &online);
    CHECK(online.voiceOverSpeakers == 0 && online.voiceMask == 0 && online.appearOnline == 1);
    MMI::SetVSyncHook(nullptr);
    CProfileManager::SetSaveRoot(previous);
}

static void testReportFiles(const fs::path& root) {
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    CProfileManager profiles;
    MMI::SetVSyncHook([] { return false; });
    CHECK(profiles.AddProfile("Reports", 0, 0));
    MMI::SetVSyncHook(nullptr);
    const std::vector<std::string> labels{"XRay", "Victor", "Whiskey", "Delta", "Romeo", "Echo", "Kilo", "Sierra"};
    for (const auto& label : labels)
        CHECK(profiles.WriteReport(2, label, "first"));
    CHECK(profiles.ReportLabels(2) == labels);
    CHECK(profiles.WriteReport(2, "Kilo", "second"));
    CHECK(profiles.WriteCheckpoint(Checkpoint::Training, "first", 4));
    CHECK(profiles.ReadCheckpoint(Checkpoint::Training, 3).empty());
    CHECK(profiles.WriteCheckpoint(Checkpoint::Training, "second", 4));
    CHECK(profiles.ReadCheckpoint(Checkpoint::Training, 4) == "second");
    CHECK(profiles.DeployPoints(4).empty());
    CHECK(profiles.WriteCheckpoint(Checkpoint::Training, "next", 4, 1));
    CHECK(profiles.LastTrainingSave(4) == 1);
    profiles.DeleteTrainingSaves(4, 0);
    CHECK(profiles.LastTrainingSave(4) == 0);
    profiles.DeleteTrainingSaves(4);
    CHECK(profiles.LastTrainingSave(4) == -1);
    CHECK(profiles.ReadCheckpoint(Checkpoint::Training, 4).empty());
    CHECK(profiles.ReadCheckpoint(Checkpoint::Report, 2, 6) == "FSW-Report-1 Kilo\nsecond");
    CHECK(profiles.ReadCheckpoint(Checkpoint::Report, 2, 7) == "FSW-Report-1 Sierra\nfirst");
    CHECK(profiles.ReportLabels(2) == labels);
    CHECK(!profiles.WriteReport(3, "bad\nlabel", "first"));
    CHECK(!profiles.WriteReport(3, "Romeo", ""));
    CLoadSaveFile recording, loaded;
    CReplayManager writer, reader;
    CRandomManager random;
    writer.StartRecording(random);
    CHECK(writer.UpdateRecord(20, 20, random));
    CHECK(writer.RecordInput({}, true, true));
    writer.Freeze();
    recording.replay = writer.Save(20);
    recording.missionCRC = CalcStrCRC("Chapter2_1");
    recording.replayStart = profiles.ReadCheckpoint(Checkpoint::Report, 2, 6);
    CHECK(profiles.WriteReport(2, "Kilo", "third", &recording));
    CHECK(profiles.ReadCheckpoint(Checkpoint::Report, 2, 6, &loaded) == "FSW-Report-1 Kilo\nthird");
    CHECK(loaded.hasSave && loaded.missionCRC == recording.missionCRC);
    CHECK(loaded.replayStart == "FSW-Report-1 Kilo\nsecond");
    CHECK(std::string(loaded.save.begin(), loaded.save.end()) == "FSW-Report-1 Kilo\nthird");
    CHECK(reader.StartPlayback(loaded.replay, random));
    CHECK(reader.ReadFrame(0, random) == CReplayManager::Result::Frame);
    CHECK(reader.ReadFrame(20, random) == CReplayManager::Result::End && reader.EndTime() == 20);
    CHECK(profiles.ReportLabels(2) == labels);
    // A failed attempt from an earlier report updates only its recording.
    loaded.hasSave = false;
    loaded.save.clear();
    CHECK(!profiles.SaveFailedReplay(2, loaded));  // old snapshot no longer present
    loaded.replayStart = profiles.ReadCheckpoint(Checkpoint::Report, 2, 6);
    CHECK(profiles.SaveFailedReplay(2, loaded));
    CHECK(!loaded.hasSave && loaded.save.empty() && reader.StartPlayback(loaded.replay, random));
    CHECK(profiles.ReadCheckpoint(Checkpoint::Report, 2, 6, &loaded) == "FSW-Report-1 Kilo\nthird");
    CHECK(loaded.replayStart == "FSW-Report-1 Kilo\nthird" && loaded.replay == recording.replay);
    loaded.hasSave = false;
    loaded.save.clear();
    loaded.replayStart.clear();
    CHECK(profiles.SaveFailedReplay(3, loaded) && reader.StartPlayback(loaded.replay, random));
    CHECK(profiles.DeployPoints(3).empty());
    // report slot 6 of chapter 3 (index 2): Save1 Juliet, Save2 Oscar, then the reports
    const auto path = CProfileManager::ProfileDir("Reports") / "Solo-Ch3 Save9(Kilo)";
    CHECK(fs::exists(path));
    if (fs::exists(path)) fs::resize_file(path, fs::file_size(path) - 5);
    CHECK(profiles.ReadCheckpoint(Checkpoint::Report, 2, 6, &loaded) == "FSW-Report-1 Kilo\nthird");
    CHECK(loaded.replay.empty());
    CHECK(profiles.WriteReport(2, "Kilo", "fourth", &recording));
    CHECK(profiles.WriteReport(2, "Kilo", "fifth"));
    CHECK(profiles.ReadCheckpoint(Checkpoint::Report, 2, 6, &loaded) == "FSW-Report-1 Kilo\nfifth");
    CHECK(!loaded.hasSave && loaded.replay.empty());
    CHECK(profiles.ReportLabels(3).empty());
    CHECK(profiles.DeployPoints(3).empty());
    const auto reports = profiles.DeployPoints(2);
    CHECK(reports.size() == labels.size() && reports.front().kind == Checkpoint::Report && reports.front().slot == 0);
    CHECK(profiles.WriteCheckpoint(Checkpoint::Oscar, "FSW-Oscar-1 1", 2));
    const auto points = profiles.DeployPoints(2);
    CHECK(points.size() == labels.size() + 1 && points.front().kind == Checkpoint::Oscar);
    CHECK(points.back().slot == 7 && points.back().label == "Sierra");
    CHECK(profiles.WriteCheckpoint(Checkpoint::Kilo, "FSW-Kilo-1 1", 0));
    CHECK(profiles.DeployPoints(0).size() == 1 && profiles.DeployPoints(0).front().kind == Checkpoint::Kilo);
    CProfileManager::SetSaveRoot(previous);
}

static void testReplayFiles(const fs::path& root) {
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    const auto dir = CProfileManager::ProfileDir("First");
    CLoadSaveManager saves;
    saves.UpdateUserSavedFileList("First");
    CHECK(saves.UserReplays().empty());
    for (const auto* name : {"Replay-E", "Replay-B", "Replay-A", "Replay-C", "Replay-D", "Replay-0.tmp",
                             "Replay-0Solo", "Replay-0Coop", "Training-Replay-0", "Kilo.sav", "replay-0"})
        CHECK(bolttest::writeFile(dir / name, {1}));
    // Keep the directory distinct from replay-0 even on case-insensitive volumes.
    CHECK(fs::create_directory(dir / "Replay-Dir"));
    saves.UpdateUserSavedFileList("Second");
    CHECK(saves.UserReplays().empty());
    saves.UpdateUserSavedFileList("First");
    CHECK(saves.UserReplays() == std::vector<std::string>({"Replay-A", "Replay-B", "Replay-C", "Replay-D", "Replay-E"}));
    CHECK(!saves.DeleteUserSave("Second", 0));
    // PAL card envelope, with nonzero padding after both streams.
    using bolttest::put32;
    CBitStream header(37);
    header.WriteBits(1, 16);
    for (unsigned i : {10, 20, 30}) header.WriteBits(i, 32);
    header.WriteString("First");
    for (unsigned i : {40, 50, 60}) header.WriteBits(i, 32);
    header.WriteBit(true);
    header.WriteBit(true);
    header.WriteBits(0x89abcdef, 32);
    std::vector<uint8_t> card(12);
    put32(card, 0, 0x43575346);
    put32(card, 4, 37);
    card.insert(card.end(), header.Data().begin(), header.Data().end());
    put32(card, 8, CalcCRC(card.data() + 12, 37));
    auto append = [&](std::vector<uint8_t> payload) {
        const auto at = card.size();
        card.resize(at + 12);
        put32(card, at, uint32_t(payload.size()));
        put32(card, at + 4, CalcCRC(payload.data(), payload.size()));
        put32(card, at + 8, uint32_t(payload.size() + 13));
        card.insert(card.end(), payload.begin(), payload.end());
        card.resize(card.size() + 13, 0xcc);
    };
    append({1, 2});
    append({3, 4, 5});
    card.resize(card.size() + 4);
    CLoadSaveFile parsed;
    auto open = [&](const std::vector<uint8_t>& data) {
        CHECK(bolttest::writeFile(dir / "Replay-A", data));
        return saves.OpenUserReplay("First", 0, parsed);
    };
    CHECK(open(card));
    CHECK(parsed.headerFlag && parsed.missionCRC == 10 && parsed.pakCRC == 20 && parsed.trainingNo == 30);
    CHECK(std::string(parsed.profile) == "First" && parsed.difficulty == 40 && parsed.savePointId == 50);
    CHECK(parsed.savePointNameCRC == 60 && uint32_t(parsed.downloadableIndex) == 0x89abcdef);
    CHECK(parsed.hasSave && parsed.save == std::vector<uint8_t>({1, 2}));
    CHECK(parsed.replay == std::vector<uint8_t>({3, 4, 5}));
    CHECK(!saves.OpenUserReplay("Second", 0, parsed) && !saves.OpenUserReplay("First", 5, parsed));
    for (size_t n = 0; n < card.size(); ++n)
        CHECK(!open(std::vector<uint8_t>(card.begin(), card.begin() + n)));
    for (int at : {0, 8, 61, 88}) {
        auto broken = card;
        broken[at] ^= 1;
        CHECK(!open(broken));
    }
    for (int at : {4, 49, 57, 76, 84}) {
        auto broken = card;
        put32(broken, at, 0xffffffff);
        CHECK(!open(broken));
    }
    CHECK(parsed.replay == std::vector<uint8_t>({3, 4, 5}));
    auto expected = card;
    // the 13 pad bytes after each payload are written as zero (byte loops: GCC 16 cannot see the copy's size and
    // warns -Warray-bounds on a memset)
    for (size_t at : {size_t(63), size_t(91)})
        for (size_t i = 0; i < 13; ++i) expected.at(at + i) = 0;
    put32(expected, 104, 37 + 15 + 16);
    // PAL Write 0x1aa488, captured at Signature::Sign with these fields.
    CHECK(expected.size() == 108);
    CHECK(CalcCRC(expected.data() + 12, 37) == 0x27b4f82c);
    CHECK(CalcCRC(parsed.save.data(), 2) == 0x24d36130);
    CHECK(CalcCRC(parsed.replay.data(), 3) == 0x18133db4);
    CHECK(parsed.EncodeReplay() == expected);
    const auto recording = parsed;
    CHECK(open(parsed.EncodeReplay()));
    card.erase(card.begin() + 49, card.begin() + 76);
    card[12 + 32] &= 0xbf;  // clear hasSave
    put32(card, 8, CalcCRC(card.data() + 12, 37));
    CHECK(open(card) && !parsed.hasSave && parsed.save.empty());
    parsed.replayStart = "FSW-Kilo-1 1";
    CHECK(open(parsed.EncodeReplay()) && !parsed.hasSave && parsed.save.empty());
    CHECK(parsed.replayStart == "FSW-Kilo-1 1");
    parsed.replayStart.resize(65537, '1');
    CHECK(parsed.EncodeReplay().empty());
    parsed.replayStart.clear();
    parsed.replay.resize(1001, 0xaa);
    const auto encoded = parsed.EncodeReplay();
    CHECK(encoded.size() == 49 + 12 + 1015 + 4);
    CHECK(open(encoded) && !parsed.hasSave && parsed.replay.size() == 1001 && parsed.replay.back() == 0xaa);
    // The stream limit applies to raw bytes, excluding card padding.
    parsed.replay.resize(65536, 0xaa);
    const auto full = parsed.EncodeReplay();
    CHECK(!full.empty() && open(full) && parsed.replay.size() == 65536);
    auto empty = full;
    put32(empty, 49, 0);
    put32(empty, 53, CalcCRC(empty.data() + 61, 0));
    CHECK(!open(empty));
    auto tooLong = full;
    put32(tooLong, 49, 65537);
    put32(tooLong, 53, CalcCRC(tooLong.data() + 61, 65537));
    CHECK(!open(tooLong));
    CHECK(parsed.replay.size() == 65536);
    parsed.replay.resize(65537);
    CHECK(parsed.EncodeReplay().empty());
    parsed.replay.resize(0x31000);
    CHECK(parsed.EncodeReplay().empty());
    card[12 + 32] &= 0x7f;
    put32(card, 8, CalcCRC(card.data() + 12, 37));
    CHECK(!open(card));
    CHECK(!saves.DeleteUserSave("First", -1) && !saves.DeleteUserSave("First", 5));
    CHECK(saves.DeleteUserSave("First", 1));
    CHECK(!fs::exists(dir / "Replay-B") && fs::exists(dir / "Replay-A"));
    CHECK(saves.UserReplays() == std::vector<std::string>({"Replay-A", "Replay-C", "Replay-D", "Replay-E"}));
    saves.UpdateUserSavedFileList("First");
    CHECK(saves.UserReplays() == std::vector<std::string>({"Replay-A", "Replay-C", "Replay-D", "Replay-E"}));
    using Result = CLoadSaveManager::SaveResult;
    // PC CheckReplayName: only the same name asks (one file on every system: case-insensitive)
    CHECK(saves.SaveUserReplay("First", "Replay-A", recording) == Result::ConfirmOverwrite);
    CHECK(saves.SaveUserReplay("First", "Replay-a", recording) == Result::ConfirmOverwrite);
    for (auto name : {"Kilo.sav", "Replay-../x", "Replay-Invalid.tmp", "Replay-Solo", "Replay-0", "Replay-Dir"})
        CHECK(saves.SaveUserReplay("First", name, recording, true) == Result::Failed);
    CHECK(saves.SaveUserReplay("First", "Replay-New", parsed, true) == Result::Failed);
    CHECK(fs::exists(dir / "Replay-A") && !fs::exists(dir / "Replay-New"));
    CHECK(saves.SaveUserReplay("First", "Replay-New", recording) == Result::Saved);
    CHECK(saves.UserReplays() ==
          std::vector<std::string>({"Replay-A", "Replay-C", "Replay-D", "Replay-E", "Replay-New"}));
    CHECK(fs::exists(dir / "Replay-E") && fs::exists(dir / "Kilo.sav") && fs::exists(dir / "Replay-0Solo"));
    CHECK(saves.OpenUserReplay("First", 4, parsed) && parsed.EncodeReplay() == expected);
    CHECK(saves.SaveUserReplay("First", "Replay-New", recording) == Result::ConfirmOverwrite);
    for (unsigned size : {0u, 65537u}) {
        auto invalid = recording;
        invalid.replay.resize(size);
        CHECK(saves.SaveUserReplay("First", "Replay-New", invalid, true) == Result::Failed);
        CHECK(saves.OpenUserReplay("First", 4, parsed) && parsed.EncodeReplay() == expected);
    }
    parsed.replay = {6};
    CHECK(saves.SaveUserReplay("First", "Replay-New", parsed, true) == Result::Saved);
    CHECK(saves.OpenUserReplay("First", 4, parsed) && parsed.replay == std::vector<uint8_t>{6});
    CHECK(saves.DeleteUserSave("First", 4));
    CHECK(saves.SaveUserReplay("First", "Replay-Again", recording) == Result::Saved);
    // names a file system cannot hold are stored escaped and listed as typed
    CHECK(saves.SaveUserReplay("First", "Replay-Ch 1? *x*.", recording) == Result::Saved);
    CHECK(fs::exists(dir / "Replay-Ch 1%3F %2Ax%2A%2E"));
    saves.UpdateUserSavedFileList("First");
    const auto& listed = saves.UserReplays();
    CHECK(std::find(listed.begin(), listed.end(), "Replay-Ch 1? *x*.") != listed.end());
    // 64 replays per profile (the PC list), then Full for a new name; the same name still replaces
    for (int i = 0; saves.UserReplays().size() < CLoadSaveManager::kMaxUserReplays; ++i) {
        CHECK(saves.SaveUserReplay("First", "Replay-Fill" + std::to_string(i), recording) == Result::Saved);
        if (i > 100) break;
    }
    CHECK(saves.UserReplays().size() == 64);
    CHECK(saves.SaveUserReplay("First", "Replay-One too many", recording) == Result::Full);
    CHECK(saves.SaveUserReplay("First", "Replay-A", recording, true) == Result::Saved);
    saves.UpdateUserSavedFileList(nullptr);
    CHECK(saves.UserReplays().empty());
    CProfileManager::SetSaveRoot(previous);
}

// The save folder's own records: fixed little-endian bytes on every platform, versioned, CRC-checked.
static void testSaveRecords() {
    using namespace fsw::saves;
    CProfile p;
    std::strcpy(p.name, "Ops");
    p.difficulty = 2;
    p.chaptersDone = 0x7ff;
    p.field18 = 0x1f;
    p.options.music = 0.5f;
    p.online.appearOnline = 0;
    const auto record = ProfileRecord(p);
    CHECK(record.size() == kHeaderSize + 0x50);
    const uint8_t head[] = {'F', 'S', 'W', 'P', 1, 0, 2, 0, 0x50, 0, 0, 0};
    CHECK(std::equal(head, head + sizeof head, record.begin()));
    const uint8_t* body = record.data() + kHeaderSize;
    CHECK(body[0] == 'O' && body[0x10] == 2 && body[0x11] == 0 && body[0x14] == 0xff && body[0x15] == 7);
    CHECK(body[0x18] == 0x1f && body[0x1c + 3] == 0x3f && body[0x1c + 2] == 0x80);  // sound 1.0f, little endian
    CHECK(body[0x20 + 3] == 0x3f && body[0x20 + 2] == 0x00);                      // music 0.5f
    const uint32_t crc = CalcCRC(body, 0x50);
    CHECK(record[12] == uint8_t(crc) && record[15] == uint8_t(crc >> 24));
    CProfile back;
    CHECK(ParseProfileRecord(record, back) && !std::strcmp(back.name, "Ops") && back.difficulty == 2 &&
          back.chaptersDone == 0x7ff && back.field18 == 0x1f && back.options.music == 0.5f &&
          back.online.appearOnline == 0);
    for (size_t at : {size_t(0), size_t(6), size_t(9), size_t(12), kHeaderSize + 3}) {
        auto bad = record;
        bad[at] ^= 1;
        CHECK(!ParseProfileRecord(bad, back));
    }
    CHECK(!ParseProfileRecord({record.begin(), record.end() - 1}, back));
    // a later version appends fields: this build still reads what it knows
    std::vector<uint8_t> payload(record.begin() + kHeaderSize, record.end());
    payload.insert(payload.end(), {1, 2, 3, 4});
    CHECK(ParseProfileRecord(Wrap(Kind::Profile, 7, payload), back) && back.difficulty == 2);
    CHECK(!ParseProfileRecord(Wrap(Kind::List, 1, payload), back));

    ProfileList list{{"Alpha", "bravo two", "C"}, 1, 5, true};
    const auto bytes = ListRecord(list);
    const uint8_t listHead[] = {'F', 'S', 'W', 'P', 1, 0, 1, 0};
    CHECK(std::equal(listHead, listHead + sizeof listHead, bytes.begin()));
    CHECK(bytes[kHeaderSize] == 3 && bytes[kHeaderSize + 4] == 5 && bytes[kHeaderSize + 5] == 'A');
    ProfileList parsed;
    CHECK(ParseListRecord(bytes, parsed) && parsed.names == list.names && parsed.current == 1 &&
          parsed.saveState == 5 && parsed.ironMan);
    auto truncated = bytes;
    truncated.pop_back();
    CHECK(!ParseListRecord(truncated, parsed));
    CHECK(!ParseListRecord(record, parsed));

    // names
    CHECK(EncodeName("default") == "default" && EncodeName("CON") == "%43ON" && EncodeName("nul.txt") == "%6Eul.txt");
    CHECK(EncodeName("a/b\\c:d") == "a%2Fb%5Cc%3Ad" && EncodeName(" x.") == "%20x%2E" && EncodeName("100%") == "100%25");
    for (int c = 1; c < 256; ++c) {
        const std::string name{'x', char(c), 'y'};
        CHECK(DecodeName(EncodeName(name)) == name);
        CHECK(EncodeName(name).find_first_of("/\\:*?\"<>|") == std::string::npos);
    }
    CHECK(ChapterSaveName(2, 1, "Oscar") == "Solo-Ch3 Save2(Oscar)" && TrainingSaveName(0, 29) == "Training-Lesson1 Save30");
}

// 30 profiles (owner 2026-12-15; PS2 / PC 16), in the order they were made, and the list survives a restart.
static void testThirtyProfiles(const fs::path& root) {
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    MMI::SetVSyncHook([] { return false; });
    CProfileManager profiles;
    for (int i = 0; i < CProfileManager::kMax; ++i) {
        const std::string name = "Squad " + std::to_string(30 - i);
        CHECK(profiles.AddProfile(name.c_str(), i % 2, 0));
        CHECK(profiles.WriteProfileInfo(false));
    }
    CHECK(profiles.GetProfileCount() == 30 && !profiles.AddProfile("One more", 0, 0));
    for (int i = 0; i < 30; ++i) {
        CHECK(profiles.SetCurrentProfileIdx(i));
        CHECK(profiles.WriteCheckpoint(Checkpoint::Training, "t", 1, CProfileManager::MaxTrainingSlot));
    }
    CProfileManager restored;
    CHECK(restored.ReadProfileInfo(false) && restored.GetProfileCount() == 30);
    CHECK(!std::strcmp(restored.Profile(0).name, "Squad 30") && !std::strcmp(restored.Profile(29).name, "Squad 1"));
    CHECK(restored.Profile(1).difficulty == 1);
    CHECK(restored.SetCurrentProfileIdx(29) && restored.LastTrainingSave(1) == int(CProfileManager::MaxTrainingSlot));
    // 30 deploy points per chapter: Oscar and 29 reports; a 30th report reuses the last slot
    CHECK(restored.WriteCheckpoint(Checkpoint::Oscar, "FSW-Oscar-1 x", 4));
    for (int i = 0; i < 30; ++i) CHECK(restored.WriteReport(4, "Point" + std::to_string(i), "s"));
    const auto points = restored.DeployPoints(4);
    CHECK(points.size() == 30 && points.back().label == "Point29" && points[28].label == "Point27");
    CHECK(fs::exists(CProfileManager::ProfileDir("Squad 1") / "Solo-Ch5 Save31(Point29)"));
    CHECK(!fs::exists(CProfileManager::ProfileDir("Squad 1") / "Solo-Ch5 Save31(Point28)"));
    // deleting a profile removes its folder and its name from the list
    CHECK(restored.SetCurrentProfileIdx(3) && restored.DeleteProfileFile() && restored.DeleteProfile(3));
    CHECK(!fs::exists(CProfileManager::ProfileDir("Squad 27")));
    CProfileManager again;
    CHECK(again.ReadProfileInfo(false) && again.GetProfileCount() == 29 && again.FindProfile("Squad 27") < 0);
    MMI::SetVSyncHook(nullptr);
    CProfileManager::SetSaveRoot(previous);
}

// Cross-save bundles: a whole profile packed, checked and installed elsewhere (the local one backed up first).
static void testCrossSaveBundle(const fs::path& root) {
    const auto previous = CProfileManager::SaveRoot();
    MMI::SetVSyncHook([] { return false; });
    auto files = [](const fs::path& dir) {
        std::map<std::string, std::vector<uint8_t>> out;
        for (const auto& e : fs::directory_iterator(dir)) {
            std::ifstream in(e.path(), std::ios::binary);
            out[e.path().filename().string()] = {std::istreambuf_iterator<char>(in), {}};
        }
        return out;
    };
    // device A: ALPHA with a checkpoint, a report, a training save and a replay with an encoded name
    CProfileManager::SetSaveRoot(root / "a");
    CProfileManager a;
    CHECK(a.AddProfile("ALPHA", 1, 0) && a.AddProfile("BRAVO", 0, 0));
    CHECK(a.SetCurrentProfileIdx(0) && a.WriteProfileInfo(false));
    CHECK(a.WriteCheckpoint(Checkpoint::Oscar, "FSW-Oscar-1 alpha", 3));
    CHECK(a.WriteReport(3, "Point1", "report"));
    CHECK(a.WriteCheckpoint(Checkpoint::Training, "lesson", 2, 4));
    CHECK(bolttest::writeFile(CProfileManager::ProfileDir("ALPHA") / "Replay-Ch 1%3F", std::vector<uint8_t>(300, 7)));
    // not part of a profile: temporary and foreign files stay out of the bundle
    CHECK(bolttest::writeFile(CProfileManager::ProfileDir("ALPHA") / "notes.txt", std::vector<uint8_t>(3, 1)));
    int64_t newest = 0;
    auto bundle = a.PackProfile(0, &newest);
    CHECK(!bundle.empty() && newest > 1700000000);
    CProfile peek;
    size_t count = 0;
    CHECK(CProfileManager::PeekBundle(bundle, &peek, &count) && !std::strcmp(peek.name, "ALPHA") &&
          peek.difficulty == 1 && count == 5);
    // every byte is covered: a flipped byte anywhere is refused
    for (size_t at : {size_t(0), size_t(9), size_t(17), bundle.size() / 2, bundle.size() - 1}) {
        auto bad = bundle;
        bad[at] ^= 0x40;
        CHECK(!CProfileManager::PeekBundle(bad, &peek));
    }
    CHECK(!CProfileManager::PeekBundle(std::vector<uint8_t>(bundle.begin(), bundle.end() - 1), &peek));
    // device B: its own ALPHA (backed up, not lost), the downloaded one installed in its place
    CProfileManager::SetSaveRoot(root / "b");
    CProfileManager b;
    CHECK(b.AddProfile("CHARLIE", 0, 0) && b.AddProfile("alpha", 0, 0) && b.WriteProfileInfo(false));
    CHECK(bolttest::writeFile(CProfileManager::ProfileDir("alpha") / "Solo-Ch1 Save2(Kilo)", std::vector<uint8_t>(5, 9)));
    const int at = b.InstallProfile(bundle);
    CHECK(at == 1 && b.GetCurrentProfileIdx() == 1 && !std::strcmp(b.Profile(1).name, "ALPHA") && b.GetProfileCount() == 2);
    auto want = files(root / "a" / "Profiles" / "ALPHA");
    want.erase("notes.txt");
    CHECK(files(CProfileManager::ProfileDir("ALPHA")) == want);
    bool backedUp = false;
    for (const auto& e : fs::directory_iterator(root / "b" / "Backup"))
        if (e.path().filename().string().starts_with("alpha ") && fs::exists(e.path() / "Solo-Ch1 Save2(Kilo)"))
            backedUp = true;
    CHECK(backedUp);
    CProfileManager reread;
    CHECK(reread.ReadProfileInfo(false) && reread.GetProfileCount() == 2 && reread.FindProfile("ALPHA") == 1 &&
          reread.Profile(1).difficulty == 1);
    CHECK(reread.SetCurrentProfileIdx(1) && reread.DeployPoints(3).size() == 2);
    // a full device: no room for a new profile (-2), nothing changed; a bad bundle: -1
    CProfileManager::SetSaveRoot(root / "c");
    CProfileManager c;
    for (int i = 0; i < CProfileManager::kMax; ++i) CHECK(c.AddProfile(("P" + std::to_string(i)).c_str(), 0, 0));
    CHECK(c.WriteProfileInfo(false) && c.InstallProfile(bundle) == -2 && c.GetProfileCount() == CProfileManager::kMax);
    auto bad = bundle;
    bad[bad.size() / 2] ^= 1;
    CHECK(c.InstallProfile(bad) == -1 && !fs::exists(CProfileManager::ProfileDir("ALPHA")));
    MMI::SetVSyncHook(nullptr);
    CProfileManager::SetSaveRoot(previous);
}

// The PS2 layout of earlier builds: converted on the first read, the old folders kept under Backup/.
static void writeLegacyProfile(const fs::path& root, const CProfile& p) {
    char dir[32];
    std::snprintf(dir, sizeof dir, "BESLES-53114%08x", CalcStrCRC(p.name));
    std::vector<uint8_t> file(0x54);
    p.ToBytes(file.data() + 4);
    bolttest::put32(file, 0, CalcCRC(file.data() + 4, 0x50));
    CHECK(bolttest::writeFile(root / dir / dir, file));
}

static void testLegacyMigration(const fs::path& root) {
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    MMI::SetVSyncHook([] { return false; });
    // the old system file: CRC (big endian) of the bit stream 'FSWP', count, ..., save state, current, Iron Man
    CBitStream bs(0x704);
    bs.WriteBits(0, 32);
    bs.WriteBits(0x46535750u, 32);
    bs.WriteBits(1, 32);
    bs.WriteString("Vet");
    bs.WriteBits(1, 32);
    for (uint32_t n : {4u, 0x28u, 0xcu, 4u}) {
        const std::vector<uint8_t> zero(n);
        bs.WriteBuffer(zero.data(), n);
    }
    bs.WriteBits(5, 32);
    bs.WriteBits(0, 32);
    bs.WriteBit(true);
    auto& d = bs.Data();
    const uint32_t crc = CalcCRC(d.data() + 4, 0x704 - 4);
    d[0] = uint8_t(crc >> 24), d[1] = uint8_t(crc >> 16), d[2] = uint8_t(crc >> 8), d[3] = uint8_t(crc);
    CHECK(bolttest::writeFile(root / "BESLES-53114" / "Profiles-Settings", d));
    CProfile vet;
    std::strcpy(vet.name, "Vet");
    vet.difficulty = 1;
    vet.chaptersDone = 0x7;
    writeLegacyProfile(root, vet);
    char dir[32];
    std::snprintf(dir, sizeof dir, "BESLES-53114%08x", CalcStrCRC("Vet"));
    const auto old = root / dir;
    auto text = [](const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); };
    CHECK(bolttest::writeFile(old / "Kilo.sav", text("FSW-Kilo-1 k")));
    CHECK(bolttest::writeFile(old / "Oscar-3.sav", text("FSW-Oscar-1 o")));
    CHECK(bolttest::writeFile(old / "Report-3-0.sav", text("FSW-Report-1 Lima\nr0")));
    CHECK(bolttest::writeFile(old / "Report-3-1.sav", text("FSW-Report-1 Mike\nr1")));
    CHECK(bolttest::writeFile(old / "Training-Lesson2 Sv3.sav", text("t")));
    CHECK(bolttest::writeFile(old / "Juliet-3.sav", text("j")));
    CHECK(bolttest::writeFile(old / "Replay-Old run", text("replay")));
    CHECK(bolttest::writeFile(old / "Kilo.sav.tmp", text("partial")));
    // a corrupt profile is not converted but kept with the rest
    CProfile broken;
    std::strcpy(broken.name, "Broken");
    writeLegacyProfile(root, broken);
    std::snprintf(dir, sizeof dir, "BESLES-53114%08x", CalcStrCRC("Broken"));
    {
        std::fstream f(root / dir / dir, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(10);
        f.put('X');
    }
    CProfileManager profiles;
    CHECK(profiles.ReadProfileInfo(false) && profiles.GetProfileCount() == 1);
    CHECK(!std::strcmp(profiles.Profile(0).name, "Vet") && profiles.Profile(0).difficulty == 1 &&
          profiles.Profile(0).chaptersDone == 7 && profiles.IsIronManUnlocked());
    CHECK(profiles.SetCurrentProfileIdx(0));
    CHECK(profiles.ReadCheckpoint(Checkpoint::Kilo, 0) == "FSW-Kilo-1 k");
    CHECK(profiles.ReadCheckpoint(Checkpoint::Oscar, 2) == "FSW-Oscar-1 o");
    CHECK(profiles.ReportLabels(2) == std::vector<std::string>({"Lima", "Mike"}));
    CHECK(profiles.DeployPoints(2).size() == 3);
    CHECK(profiles.LastTrainingSave(1) == 2 && profiles.ReadCheckpoint(Checkpoint::Training, 1, 2) == "t");
    const auto dirNew = CProfileManager::ProfileDir("Vet");
    CHECK(fs::exists(dirNew / "Solo-Ch3 Save1(Juliet)") && fs::exists(dirNew / "Solo-Ch3 Save4(Mike)"));
    CLoadSaveManager replays;
    replays.UpdateUserSavedFileList("Vet");
    CHECK(replays.UserReplays() == std::vector<std::string>{"Replay-Old run"});
    // nothing deleted: the old folders moved under Backup/
    CHECK(!fs::exists(old) && fs::exists(root / "Backup" / "PS2 saves" / old.filename() / "Kilo.sav.tmp"));
    CHECK(fs::exists(root / "Backup" / "PS2 saves" / "BESLES-53114" / "Profiles-Settings"));
    CHECK(fs::exists(root / "Backup" / "PS2 saves" / dir / dir));
    // an old folder copied in later is converted too; an existing profile is never overwritten
    CProfile second;
    std::strcpy(second.name, "Second");
    writeLegacyProfile(root, second);
    vet.difficulty = 0;
    writeLegacyProfile(root, vet);
    CProfileManager later;
    CHECK(later.ReadProfileInfo(false) && later.GetProfileCount() == 2);
    CHECK(later.FindProfile("Second") == 1 && later.Profile(later.FindProfile("Vet")).difficulty == 1);
    CHECK(fs::exists(root / "Backup" / "PS2 saves 2"));
    MMI::SetVSyncHook(nullptr);
    CProfileManager::SetSaveRoot(previous);
}

// Optional: a copy of real old-layout saves (FSW_TEST_LEGACY_SAVES = a saves folder, e.g. a Vita backup); the
// test works on its own copy.
static void testLegacyCopy(const fs::path& work) {
    const char* source = std::getenv("FSW_TEST_LEGACY_SAVES");
    if (!source || !*source) return;
    std::error_code ec;
    fs::copy(source, work, fs::copy_options::recursive, ec);
    CHECK(!ec);
    const auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(work);
    MMI::SetVSyncHook([] { return false; });
    CProfileManager profiles;
    CHECK(profiles.ReadProfileInfo(false) && profiles.GetProfileCount() > 0);
    std::printf("legacy copy: %d profiles converted from %s\n", profiles.GetProfileCount(), source);
    for (int i = 0; i < profiles.GetProfileCount(); ++i) {
        const auto& p = profiles.Profile(i);
        std::printf("  %s: difficulty %d, chapters %#x, bonuses %#x\n", p.name, p.difficulty, p.chaptersDone, p.field18);
        CHECK(fs::exists(CProfileManager::ProfileDir(p.name) / "Profile-Settings"));
    }
    CHECK(fs::exists(work / "Backup" / "PS2 saves"));
    MMI::SetVSyncHook(nullptr);
    CProfileManager::SetSaveRoot(previous);
}

static void testSynthetic() {
    using namespace bolttest;
    const fs::path dir = fs::temp_directory_path() /
                         ("fsw_fswfile_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const char* names[] = {"sndata.bin", "Shell.rel", "Training.rel"};
    std::vector<uint8_t> vs(4 + 4 * 3, 0);
    put32(vs, 0, 3);
    for (int i = 0; i < 3; ++i) {
        put32(vs, 4 + 4 * i, uint32_t(3 - i));  // the file's words are not used
        vs.insert(vs.end(), names[i], names[i] + std::strlen(names[i]) + 1);
    }
    std::vector<std::vector<Member>> groups(1);
    groups[0].push_back({0x00, 9, vs, 0});
    for (int i = 0; i < 3; ++i) groups[0].push_back({0x40, 11, sampleData(30000 + 40000 * size_t(i), 10 + i), 0x8000});
    CHECK(writeFile(dir / "FSW.BLT", buildArchive(groups)));
    CHECK(writeFile(dir / "CHAPDLLS" / "PLAIN.REL", {'p', 'l', 'a', 'i', 'n'}));

    MMI::SetBOLTPath(dir);
    ResetFSWFileSystem();
    CHECK(FindFSWFile("sndata.bin") == 1);
    CHECK(FindFSWFile("chapdlls/shell.rel") == 2);
    CHECK(FindFSWFile("CHAPDLLS\\TRAINING.REL") == 3);
    CHECK(FindFSWFile("chapdlls/chapter1.rel") == 0);
    CHECK(FindFSWFile("Shell") == 0);
    CHECK(MMI::FSW_Ptr != nullptr);
    {
        FSWFILE f;
        CHECK(f.Open("chapdlls/training.rel", "r") && f.IsMember() && f.GetFileSize() == 110000);
        CHECK(readAll(f) == groups[0][3].data && !f.Failed());
        FSWFILE g;  // a second file open at the same time reads independently
        CHECK(g.Open("chapdlls/shell.rel", "r"));
        CHECK(f.Seek(0, 0) == 0);
        uint8_t a[100], b[100];
        CHECK(f.Read(a, 100) == 100 && g.Read(b, 100) == 100);
        CHECK(std::memcmp(a, groups[0][3].data.data(), 100) == 0 && std::memcmp(b, groups[0][2].data.data(), 100) == 0);
    }
    {
        FSWFILE f;  // not in FSW.BLT: the plain file
        CHECK(f.Open("chapdlls/plain.rel", "r") && !f.IsMember() && f.GetFileSize() == 5);
        FSWFILE g;
        CHECK(!g.Open("chapdlls/none.rel", "r"));
    }
    // no FSW.BLT: everything is a plain file
    MMI::SetBOLTPath(dir / "CHAPDLLS");
    ResetFSWFileSystem();
    CHECK(FindFSWFile("shell.rel") == 0 && MMI::FSW_Ptr == nullptr);
    {
        FSWFILE f;
        CHECK(f.Open("plain.rel", "r") && f.GetFileSize() == 5);
    }
    ResetFSWFileSystem();
    // A loose install may lack a single optional PAK. Recheck presence
    // after list creation so a removed file cannot be selected for joining.
    MMI::SetBOLTPath(dir);
    CHECK(writeFile(dir / "Chapters" / "Shell.pak", {1}));
    CHECK(writeFile(dir / "Chapters" / "DL1.pak", {1}));
    CHECK(writeFile(dir / "Chapters" / "DL2.pak", {1}));
    auto* missions = CUIMissionDataManager::Get();
    missions->SetupData();
    CHECK(ui::OnlineMissionAvailable(CalcStrCRC("Epilogue1")));
    CHECK(ui::OnlineMissionAvailable(CalcStrCRC("Epilogue2")));
    CHECK(!ui::OnlineMissionAvailable(CalcStrCRC("Epilogue3")));
    CHECK(!ui::OnlineMissionAvailable(CalcStrCRC("UnknownMission")));
    CHECK(!ui::OnlineMissionAvailable(0));
    const std::vector<uint32_t> installed = {CalcStrCRC("Epilogue1"), CalcStrCRC("Epilogue2")};
    CHECK(ui::HostMissions() == installed);
    const auto map = std::to_string(int32_t(installed.back())) + ",0,1,0,Session";
    CHECK(ui::CanJoinMission(map));
    CHECK(ui::AdvertisedDifficulty(map) == 1);
    CHECK(ui::AdvertisedDifficulty("-1,1,2,1,A,B") == 2);
    CHECK(ui::AdvertisedDifficulty("1,0,0,0,") == 0);
    for (auto bad : {"", "1", "1,0", "1,0,", "1,0,3,0,", "1,0,1x,1,", "1,0,-1,0,"})
        CHECK(ui::AdvertisedDifficulty(bad) == -1);
    CHECK(!ui::CanJoinMission("") && !ui::CanJoinMission("1a,") && !ui::CanJoinMission("4294967296,"));
    {
        // The room's gameplay options: the host's ",go=N" before ",cv=" (a co-op guest plays with them)
        using fsw::game::SessionGameplay;
        CHECK(!ui::AdvertisedGameplay(map) && !ui::AdvertisedGameplay(map + ",cv=5"));
        CHECK((ui::AdvertisedGameplay(map + ",go=5,cv=9") == SessionGameplay{true, false, true}));
        CHECK((ui::AdvertisedGameplay("1,0,1,0,a,go=1,b,go=2,cv=3") == SessionGameplay{false, true, false}));
        CHECK((ui::AdvertisedGameplay(map + ",go=0") == SessionGameplay{false, false, false}));
        for (auto bad : {",go=,cv=1", ",go=8,cv=1", ",go=1x,cv=1", ",go=-1,cv=1"})
            CHECK(!ui::AdvertisedGameplay(map + bad));
        CHECK(ui::WithoutGameplay(map + ",go=6,cv=9") == map + ",cv=9" && ui::WithoutGameplay(map + ",go=6") == map);
        CHECK(ui::WithoutGameplay(map) == map && ui::AdvertisedDifficulty(map + ",go=6,cv=9") == 1);
        auto& o = fsw::game::Options();
        const auto before = o;
        o.stressedVoices = true, o.fasterAiAwareness = false, o.bodyLimit = true;
        CHECK(ui::GameplayField() == ",pv=" + std::to_string(fsw::coop::protocolVersion) + ",go=5");
        // the protocol version (",pv=" before ",go="): another version is refused in the join list
        const auto pv = ",pv=" + std::to_string(fsw::coop::protocolVersion);
        CHECK(ui::AdvertisedProtocol(map + pv + ",go=5,cv=9") == fsw::coop::protocolVersion);
        CHECK(ui::AdvertisedProtocol(map + ",go=5,cv=9") == 0 && ui::AdvertisedProtocol(map) == 0);
        CHECK(ui::AdvertisedProtocol("1,0,1,0,a,pv=9,b,pv=7,go=1,cv=3") == 7);
        CHECK(ui::AdvertisedProtocol(map + ",pv=x,go=5") == 0 && ui::AdvertisedProtocol(map + ",pv=,go=5") == 0);
        CHECK(ui::WithoutGameplay(map + pv + ",go=6,cv=9") == map + ",cv=9");
        CHECK(ui::AdvertisedGameplay(map + pv + ",go=5,cv=9") == (SessionGameplay{true, false, true}));
        CHECK(ui::JoinRestriction(map + pv + ",go=5,cv=9").empty());
        CHECK(ui::JoinRestriction(map + ",go=5,cv=9") == u"Host has an older game version");
        CHECK(ui::JoinRestriction(map + ",pv=2,go=5,cv=9") == u"Host has an older game version");
        CHECK(ui::JoinRestriction(map + ",pv=" + std::to_string(fsw::coop::protocolVersion + 1) + ",go=5,cv=9") ==
              u"Host has a newer game version");
        CHECK(ui::JoinRestriction("1a," + pv) == u"Mission unavailable");
        // the guest takes the room's values, keeps its own for fsw.ini and gets them back at the end
        ui::TakeRoomGameplay(map + ",go=2,cv=9");
        CHECK(fsw::game::HostGameplayActive() && !o.stressedVoices && o.fasterAiAwareness && !o.bodyLimit);
        CHECK(fsw::game::SavedOptions().bodyLimit && !fsw::game::SavedOptions().fasterAiAwareness);
        ui::TakeRoomGameplay(map + ",go=4,cv=9");  // a redeploy into another room keeps the first own values
        CHECK(o.bodyLimit && !o.fasterAiAwareness && !o.stressedVoices);
        fsw::game::RestoreOwnGameplay();
        CHECK(!fsw::game::HostGameplayActive() && o.stressedVoices && !o.fasterAiAwareness && o.bodyLimit);
        ui::TakeRoomGameplay(map + ",cv=9");  // an older host's room: nothing taken
        CHECK(!fsw::game::HostGameplayActive() && o.bodyLimit);
        o = before;
    }
    fs::remove(dir / "Chapters" / "DL2.pak");
    CHECK(!ui::CanJoinMission(map));
    CHECK(ui::HostMissions() == std::vector<uint32_t>{installed.front()});
    CHECK(!ui::OnlineMissionAvailable(CalcStrCRC("Epilogue2")));
    MMI::SetBOLTPath(dir / "CHAPDLLS");
    missions->SetupData();
    testReplayInput();
    testReplayViewer();
    testReplayPause();
    testReplayClock();
    testReplay30();
    testOnlineProfiles(dir / "online-profiles");
    testReportFiles(dir / "reports");
    testReplayFiles(dir / "saves");
    testSaveRecords();
    testThirtyProfiles(dir / "thirty");
    testLegacyMigration(dir / "legacy");
    testCrossSaveBundle(dir / "cross-save");
    testLegacyCopy(dir / "legacy-copy");
    fs::remove_all(dir);
}

// The executable's bytes at virtual address `va` (from the PT_LOAD program headers of the ELF).
static bool elfBytes(const fs::path& elf, uint32_t va, uint32_t size, std::vector<uint8_t>* out) {
    fsw::iso::ImageFile f;  // a packed install keeps the executable in its packages
    if (!f.open(elf)) return false;
    std::vector<uint8_t> d(f.size());
    if (!f.read(0, d.data(), d.size())) return false;
    auto rd32 = [&](size_t o) { return uint32_t(d[o]) | uint32_t(d[o + 1]) << 8 | uint32_t(d[o + 2]) << 16 | uint32_t(d[o + 3]) << 24; };
    if (d.size() < 0x34 || std::memcmp(d.data(), "\x7f" "ELF", 4) != 0) return false;
    const uint32_t phoff = rd32(0x1c);
    const unsigned phentsize = d[0x2a] | d[0x2b] << 8, phnum = d[0x2c] | d[0x2d] << 8;
    for (unsigned i = 0; i < phnum; ++i) {
        const size_t ph = phoff + size_t(i) * phentsize;
        if (ph + 32 > d.size() || rd32(ph) != 1) continue;
        const uint32_t off = rd32(ph + 4), vaddr = rd32(ph + 8), filesz = rd32(ph + 16);
        if (va >= vaddr && uint64_t(va) + size <= uint64_t(vaddr) + filesz && uint64_t(off) + filesz <= d.size()) {
            out->assign(d.begin() + (off + (va - vaddr)), d.begin() + (off + (va - vaddr) + size));
            return true;
        }
    }
    return false;
}

// The Train1 scene as BuildScene reads it: the three object tables, the mesh table, every primitive's packet, the
// materials' classes and buckets, and the level lightmap (lightmap/Train1.LM: CLUT + 512 x 512 T8H)
// two mesh imports with the same vertices, triangles and runs
static bool sameMesh(const fsw::scene::MeshGeometry& a, const fsw::scene::MeshGeometry& b) {
    if (a.vertices.size() != b.vertices.size() || a.indices != b.indices || a.runs.size() != b.runs.size()) return false;
    for (size_t i = 0; i < a.runs.size(); ++i)
        if (a.runs[i].first != b.runs[i].first || a.runs[i].count != b.runs[i].count || a.runs[i].culled != b.runs[i].culled)
            return false;
    return a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof a.vertices[0]) == 0;
}
static int g_sceneGeometries = -1;  // Train1's distinct geometries in the built scene (sceneDataTests)

static void sceneDataTests() {
    using namespace fsw;
    PakView pak;
    CHECK(pak.Load(ReadFSWFile("Train1.pak")));
    scene::Scene sc;
    const ScenePakResult r = BuildScene(pak, &sc, false, true);
    CHECK(r.ok);
    // the six object tables (ZeroObject, its two derived kinds, CWindows, CCSGLoc, CCSGObject), one tree
    CHECK(sc.nodes.size() == size_t(pak.Header(0x124) + pak.Header(0x128) + pak.Header(0x12c) + pak.Header(0x130) +
                                    pak.Header(0x134) + pak.Header(0x138)));
    // the ZeroMesh table, then the ZeroSkinMesh table (+0x98, count +0x110)
    CHECK(sc.meshes.size() == size_t(pak.Header(0x10c) + pak.Header(0x110)) && r.meshCount == 1223);
    CHECK(r.skinCount == pak.Header(0x110) && r.skinCount > 0);
    int prims = 0, packets = 0, skinned = 0, streams = 0, lightmapped = 0, errors = 0, shadows = 0;
    std::set<const scene::MeshGeometry*> geometries;
    for (const scene::Mesh& m : sc.meshes)
        for (const scene::Primitive& p : m.prims) {
            ++prims;
            packets += p.kind != scene::PrimitiveKind::None ? 1 : 0;
            skinned += p.kind == scene::PrimitiveKind::Skinned || p.kind == scene::PrimitiveKind::ShadowVolume ? 1 : 0;
            if (p.kind == scene::PrimitiveKind::Static || p.kind == scene::PrimitiveKind::Skinned) {
                CHECK(p.geometry && p.colours && p.geometry->vertices.size() == p.colours->rgba.size());
                CHECK(p.geometry->skinned == (p.kind == scene::PrimitiveKind::Skinned));
            }
            errors += p.error.empty() ? 0 : 1;
            if (p.kind == scene::PrimitiveKind::ShadowVolume) {  // a decoded skinned shadow volume
                ++shadows;
                CHECK(p.shadow && !p.shadow->triangles.empty() && p.shadow->boneCount > 0);
                CHECK(m.skin && p.shadow && size_t(p.shadow->boneCount) <= m.boneIndex.size());
            }
            if (p.geometry && p.kind == scene::PrimitiveKind::Static) geometries.insert(p.geometry.get());
            // an instance colour stream: the geometry shared with a primitive that has other colours
            streams += p.geometry && p.colours && p.geometry.use_count() > p.colours.use_count() ? 1 : 0;
        }
    CHECK(errors == 0);
    CHECK(shadows > 0 && r.shadowVolumes > 0 && r.shadowCountMismatches == 0);
    g_sceneGeometries = int(geometries.size());
    int buckets[10] = {};
    int lightmapSurface = -1;
    for (const scene::SceneMaterial& m : sc.materials) {
        CHECK(m.m.bucket >= 0 && m.m.bucket < 10);
        if (m.m.bucket >= 0 && m.m.bucket < 10) ++buckets[m.m.bucket];
        lightmapped += m.m.lightingMode() == 3 ? 1 : 0;
        // every lightmapped material's last surface is the one placeholder surface the .LM file replaces
        if (m.m.lightingMode() == 3 && m.surfaceCount >= 2) {
            if (lightmapSurface < 0) lightmapSurface = m.surfaces[m.surfaceCount - 1];
            CHECK(m.surfaces[m.surfaceCount - 1] == lightmapSurface);
        }
    }
    // the skinned primitives (PDMA type 1 / 2) are the ZeroSkinMesh table's; those without a VU1 packet have an
    // XBRenderCookie +0xc != 0 (RenderXBoxMesh, not ported yet)
    CHECK(prims > 0 && packets > prims / 2 && skinned > 0 && streams > 0 && lightmapped > 0);
    CHECK(SceneMeshAt(r, pak.Header(0x94)) == 0 && SceneMeshAt(r, pak.Header(0x94) + 1) == -1);
    std::string err;
    const std::vector<uint8_t> lm = ReadFSWFile("lightmap/Train1.LM");
    CHECK(lm.size() == 0x4e4 + 512 * 512);
    CHECK(LoadSceneLightmap(lm, &sc, &err) && sc.lightmap.id != 0);
    std::printf("fsw_tests --data: Train1 scene %zu nodes, %zu meshes, %d primitives (%d without a mesh, %d with shared geometry), "
                "%d skinned (%d shadow volumes, %d records), %zu materials (%d lightmapped), buckets", sc.nodes.size(), sc.meshes.size(), prims, prims - packets, streams, skinned, shadows, r.shadowVolumes,
                sc.materials.size(), lightmapped);
    for (int b : buckets) std::printf(" %d", b);
    std::printf("%s%s\n", err.empty() ? "" : " ", err.c_str());
}

static void shadowDataTests() {
    using namespace fsw;
    ShadowHoles holes;
    for (const std::string& name : ListFSWPaks()) {
        PakView pak;
        scene::Scene sc;
        if (pak.Load(ReadFSWFile(name.c_str())) && BuildScene(pak, &sc, false, true).ok) holes.add(sc, name.c_str());
    }
    holes.print("fsw_tests --data");
    CHECK(holes.good());
}

// Skinned meshes: every type-1 "PDMA" record of every level pak through PS2SkinMesh (identity bones) with 0 failures,
// every type-2 shadow volume through the importer's decoder (1,402 together; no packet whose triangle count differs
// from what its commands emit); Train1's AnimationSets (7, the soldier set 616 animations x 35
// bones) evaluate to unit quaternions; the soldier template's skin meshes find all their bones (ZeroSkinMesh::
// PostProcess) and their bind matrices give the mesh object's world back (bind x bone world).
static void skinDataTests() {
    using namespace fsw;
    int records = 0, shadows = 0, failed = 0, vertices = 0, shadowFailed = 0, shadowTriangles = 0, shadowMismatches = 0;
    static float ident[256][16];
    for (auto& m : ident) m[0] = m[5] = m[10] = m[15] = 1.0f;
    for (const std::string& name : ListFSWPaks()) {
        PakView pak;
        if (!pak.Load(ReadFSWFile(name.c_str()))) continue;
        const uint32_t table = pak.Header(0x8c), count = pak.Header(0x104);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t vb = table + i * 0x2c;
            if (vb + 0x2c > pak.MainSize()) break;
            uint32_t off;
            std::memcpy(&off, pak.Main() + vb + 0x1c, 4);
            if (size_t(off) + 0x14 > pak.TextureBlockSize()) continue;
            const uint8_t* rec = pak.TextureBlock() + off;
            const size_t limit = pak.TextureBlockSize() - off;
            if (std::memcmp(rec, "PDMA", 4) != 0) continue;
            const int type = rec[0xc] | rec[0xd] << 8;
            if (type == 2) {
                ++shadows;
                const size_t nq = size_t(rec[0x10] | rec[0x11] << 8);
                scene::ShadowVolumeGeometry g;
                import::ps2::ShadowRecordStats sst;
                std::string err = "vertices past the record";
                if (0x14 + nq * 16 > limit ||
                    !import::ps2::DecodeShadowVolumeRecord(rec + 0x14, nq * 16, rec + 0x14 + nq * 16, limit - 0x14 - nq * 16,
                                                           &g, &err, &sst)) {
                    if (shadowFailed++ < 5) std::fprintf(stderr, "  %s vb %u: %s\n", name.c_str(), i, err.c_str());
                    continue;
                }
                shadowTriangles += int(g.triangles.size());
                shadowMismatches += sst.countMismatches;
            }
            if (type != 1) continue;
            ++records;
            const size_t nq = size_t(rec[0x10] | rec[0x11] << 8);
            MMI::SkinOutput so;
            if (0x14 + nq * 16 > limit ||
                !MMI::PS2SkinMesh(rec + 0x14, limit - 0x14, rec + 0x14 + nq * 16, limit - 0x14 - nq * 16, ident, 256, 0, &so)) {
                if (failed++ < 5) std::fprintf(stderr, "  %s vb %u: %s\n", name.c_str(), i, so.error.c_str());
                continue;
            }
            vertices += so.vertices + so.cached;
        }
    }
    std::printf("fsw_tests --data: %d skinned records (%d vertices), %d failed; %d shadow volumes (%d triangles), %d failed, "
                "%d count mismatches\n", records, vertices, failed, shadows, shadowTriangles, shadowFailed, shadowMismatches);
    CHECK(records == 1247 && shadows == 155 && failed == 0);
    CHECK(shadowFailed == 0 && shadowMismatches == 0 && shadowTriangles > 0);

    PakView pak;
    CHECK(pak.Load(ReadFSWFile("Train1.pak")));
    std::vector<scene::AnimationSet> sets;
    std::string err;
    CHECK(LoadAnimationSets(pak, &sets, &err));
    CHECK(sets.size() == 7);
    if (sets.size() == 7) {
        CHECK(sets[4].anims.size() == 616 && sets[4].bones.size() == 35);
        float worst = 0.0f;
        for (const scene::AnimationSet& set : sets)
            for (const scene::Animation& a : set.anims) {
                CHECK(a.tracks.size() == set.bones.size());
                for (const scene::AnimTrack& tr : a.tracks)
                    for (float t : {0.0f, 0.37f, 1.0f}) {
                        const scene::Quat q = scene::TrackRotation(tr, t);
                        worst = std::max(worst, std::fabs(std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w) - 1.0f));
                    }
            }
        CHECK(worst < 0.01f);
    }
    scene::Scene sc;
    const ScenePakResult r = BuildScene(pak, &sc, false, true);
    CHECK(r.ok);
    int bound = 0;
    float bindErr = 0.0f;
    for (size_t i = 0; i < sc.nodes.size(); ++i) {
        const int mi = sc.nodes[i].mesh;
        if (mi < int(r.meshCount) || sc.nodes[i].bones.empty()) continue;
        ++bound;
        const scene::Mesh& m = sc.meshes[size_t(mi)];
        for (size_t b = 0; b < sc.nodes[i].bones.size(); ++b) {
            CHECK(sc.nodes[i].bones[b] >= 0);
            if (sc.nodes[i].bones[b] < 0) continue;
            const scene::Mat4 w = scene::Mul(m.bind[b], sc.World(sc.nodes[i].bones[b])), &mw = sc.World(int(i));
            for (int k = 0; k < 16; ++k) bindErr = std::max(bindErr, std::fabs(w.m[k / 4][k % 4] - mw.m[k / 4][k % 4]));
        }
    }
    std::printf("fsw_tests --data: Train1 %zu animation sets, %d skinned template objects, bind x bone world off by %g\n",
                sets.size(), bound, double(bindErr));
    CHECK(bound > 0 && bindErr < 1e-4f);
}

// The PS2 mesh import against the original's data path on every mesh record of every level pak: each drawable
// (ZeroMesh -> ZeroRenderDescriptor -> XBRenderCookie -> XBVertexBuffer, with its instance colour stream) decoded by
// import/ps2/mesh_records and shaded by scene/mesh_shading, against the record sent through the reference VIF1 and
// the VU1 programs (skinned records through the reference PS2SkinMesh with posed bone matrices). Every vertex's clip
// position, colour bytes, texture coordinates and fog, and every strip triangle (restarts, back-face culling with
// Vulkan's counter-clockwise rule) must agree; the programs rotate over the records (vu1u lit by four point lights,
// vu1dualfsw with two layers and directional lights, vu1lightmapfsw with one point light, unlit vu1u with fog).
static void meshImportDataTests(bool allPaks) {
    using namespace fsw;
    using namespace fsw::render;
    namespace ps2 = fsw::import::ps2;
    // posed bones for the skinned records: a rotation about a tilted axis and a translation per bone
    static float bones[256][16];
    for (int b = 0; b < 256; ++b) {
        const float a = 0.05f * float(b), c = std::cos(a), s = std::sin(a);
        float* m = bones[b];
        std::memset(m, 0, 64);
        m[0] = c, m[2] = -s, m[5] = 1, m[8] = s, m[10] = c, m[15] = 1;
        m[12] = 0.01f * float(b), m[13] = -0.02f * float(b), m[14] = 0.5f;
    }
    // the camera: the m1_500 projection, the view 6 units in front of the model origin
    MeshUniforms base{};
    const float proj[4][4] = {{418.4224f, 0, 0, 0}, {0, -379.8768f, 0, 0}, {2048, 2048, 7074.5366f, 1}, {0, 0, 1676194.75f, 0}};
    std::memcpy(base.proj, proj, sizeof proj);
    const float mv[4][4] = {{0, 0, 1, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}, {0, -1, 6, 1}};
    std::memcpy(base.modelView, mv, sizeof mv);
    base.frame[0] = 2048 - 320, base.frame[1] = 2048 - 224, base.frame[2] = -10.0f, base.frame[3] = 255.0f;
    for (int i = 0; i < 4; ++i) {
        base.ambient[i] = 0.2f;
        base.dirColour[i][0] = 0.3f, base.dirColour[i][1] = 0.4f, base.dirColour[i][2] = 0.1f * float(i);
        base.pointColour[i][0] = 0.8f, base.pointColour[i][1] = 0.6f, base.pointColour[i][2] = 0.2f * float(i);
        base.atten[0][i] = 1.0f, base.atten[1][i] = 0.05f, base.atten[2][i] = 0.01f;
        base.dirAxis[0][i] = 0.48f, base.dirAxis[1][i] = 0.6f, base.dirAxis[2][i] = i & 1 ? 0.64f : -0.64f;
        base.pointAxis[0][i] = 2.0f * float(i) - 3.0f, base.pointAxis[1][i] = 1.5f, base.pointAxis[2][i] = 1.0f;
        base.material[i] = i == 3 ? 1.0f : 0.9f;
    }
    const float tm[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}};
    std::memcpy(base.texMatrix, tm, sizeof tm), std::memcpy(base.texMatrix2, tm, sizeof tm);
    struct Setup {
        int program, layers, flags, dirs, points;
    } const setups[4] = {{kMeshLit, 1, 0, 0, 4}, {kMeshDual, 2, kMeshAdditive, 3, 0}, {kMeshLightmap, 3, 0, 0, 1},
                         {kMeshLit, 1, kMeshUnlit | kMeshFog, 0, 0}};
    int records = 0, skinnedRecords = 0, failed = 0, mismatched = 0;
    // Train1's static records: the distinct geometries their drawables' streams give (an instance stream can place
    // more than colours: the lightmapped instances' lightmap coordinates)
    std::map<const uint8_t*, std::vector<std::shared_ptr<scene::MeshGeometry>>> distinct;
    int movedByStream = 0;
    long vertices = 0, triangles = 0, culled = 0, ambiguous = 0;
    float maxClip = 0, maxUv = 0;
    std::vector<std::string> paks = allPaks ? ListFSWPaks() : std::vector<std::string>{"Train1.pak"};
    for (const std::string& name : paks) {
        PakView pak;
        if (!pak.Load(ReadFSWFile(name.c_str()))) continue;
        const uint8_t* mainb = pak.Main();
        auto u32 = [&](uint32_t o) {
            uint32_t v;
            std::memcpy(&v, mainb + o, 4);
            return v;
        };
        auto has = [&](uint32_t o, size_t n) { return o != 0 && size_t(o) + n <= pak.MainSize(); };
        auto record = [&](uint32_t vb, size_t* limit) -> const uint8_t* {
            if (!has(vb, 0x2c)) return nullptr;
            const uint32_t off = u32(vb + 0x1c);
            if (size_t(off) + 32 > pak.TextureBlockSize()) return nullptr;
            *limit = pak.TextureBlockSize() - off;
            return pak.TextureBlock() + off;
        };
        // every ZeroMesh and ZeroSkinMesh (their ZeroMesh part), as BuildScene walks them
        std::vector<uint32_t> meshes;
        for (uint32_t i = 0; i < pak.Header(0x10c); ++i) meshes.push_back(pak.Header(0x94) + i * 0x20);
        for (uint32_t i = 0; i < pak.Header(0x110); ++i) meshes.push_back(pak.Header(0x98) + i * 0x30);
        for (uint32_t me : meshes) {
            if (!has(me, 0x20)) continue;
            const uint32_t n = uint32_t(mainb[me + 0x10] | mainb[me + 0x11] << 8), descs = u32(me + 0x14);
            for (uint32_t j = 0; j < n; ++j) {
                if (!has(descs + j * 4, 4)) break;
                const uint32_t desc = u32(descs + j * 4);
                if (!has(desc, 0x20)) continue;
                const uint32_t cookie = u32(desc + 0x1c);
                if (!has(cookie, 0x30) || u32(cookie + 0xc) != 0) continue;
                const uint32_t vbn = u32(cookie + 0x10);
                if (vbn < 1 || vbn > 3) continue;
                const uint32_t vb = u32(cookie + 0x24 + (vbn - 1) * 4);
                size_t limit = 0, slimit = 0;
                const uint8_t* rec = record(vb, &limit);
                if (!rec || std::memcmp(rec, "PDMA", 4) != 0) continue;
                const uint8_t* strm = vbn >= 2 ? record(u32(cookie + 0x24), &slimit) : nullptr;
                if (strm && std::memcmp(strm, "STRM", 4) != 0) strm = nullptr;
                const int type = rec[0xc] | rec[0xd] << 8;
                if (type == 2) continue;
                const bool chain = mainb[vb + 0xc] != 0;
                auto gp = std::make_shared<scene::MeshGeometry>();
                scene::MeshGeometry& g = *gp;
                scene::MeshColours col;
                std::string err;
                bool ok;
                std::function<bool(MMI::Vif1&, std::string*)> feed;
                const size_t nq = size_t(rec[0x10] | rec[0x11] << 8);
                if (type == 1) {
                    ok = 0x14 + nq * 16 <= limit &&
                         ps2::DecodeSkinnedRecord(rec + 0x14, limit - 0x14, rec + 0x14 + nq * 16, limit - 0x14 - nq * 16,
                                                  &g, &col, &err);
                    feed = [&](MMI::Vif1& v, std::string* e) {
                        return testref::FeedSkinnedRecord(v, rec + 0x14, limit - 0x14, rec + 0x14 + nq * 16,
                                                          limit - 0x14 - nq * 16, bones, 256, e);
                    };
                    ++skinnedRecords;
                } else {
                    ok = ps2::DecodeStaticRecord(rec, limit, chain, strm, slimit, &g, &col, &err);
                    feed = [&](MMI::Vif1& v, std::string* e) {
                        return testref::FeedStaticRecord(v, rec, limit, chain, strm, slimit, e);
                    };
                }
                ++records;
                if (!ok) {
                    if (failed++ < 5) std::fprintf(stderr, "  %s vb 0x%x: %s\n", name.c_str(), vb, err.c_str());
                    continue;
                }
                if (type == 0 && name == "Train1.pak") {
                    auto& known = distinct[rec];
                    bool seen = false;
                    for (const auto& k : known) seen = seen || sameMesh(*k, g);
                    if (!seen) {
                        movedByStream += known.empty() ? 0 : 1;
                        known.push_back(gp);
                    }
                }
                const Setup& su = setups[records % 4];
                MeshUniforms u = base;
                u.mode[0] = su.program;
                u.mode[2] = su.flags | (type == 1 ? kMeshSkinned : 0);
                u.lights[0] = su.dirs, u.lights[1] = su.points;
                const testref::MeshCompare r =
                    testref::CompareMesh(g, col, u, su.layers, CullMode::Back, type == 1 ? bones : nullptr, feed);
                vertices += r.vertices, triangles += r.triangles, culled += r.culled, ambiguous += r.ambiguousFacing;
                maxClip = std::max(maxClip, r.maxClipError), maxUv = std::max(maxUv, r.maxUvError);
                if (!r.ok()) {
                    if (mismatched++ < 5)
                        std::fprintf(stderr, "  %s vb 0x%x (type %d, program %d): %s%s (colour %d, clip %d, uv %d, fog %d, "
                                     "triangles %d, largest %g px)\n", name.c_str(), vb, type, su.program, r.error.c_str(),
                                     r.firstMismatch.c_str(), r.colourMismatches, r.clipMismatches, r.uvMismatches,
                                     r.fogMismatches, r.triangleMismatches, double(r.maxMismatchArea));
                }
            }
        }
    }
    std::printf("fsw_tests --data: mesh import vs the original's programs: %d drawables (%d skinned), %ld vertices, %ld "
                "triangles drawn, %ld culled, %ld of unclear facing; max clip error %g, UV %g; %d failed to decode, %d "
                "differ\n", records, skinnedRecords, vertices, triangles, culled, ambiguous, double(maxClip), double(maxUv),
                failed, mismatched);
    CHECK(records > 0 && skinnedRecords > 0 && failed == 0 && mismatched == 0);
    size_t train1 = 0;
    for (const auto& d : distinct) train1 += d.second.size();
    std::printf("fsw_tests --data: Train1 static records: %zu, %zu distinct geometries (%d from an instance stream), the "
                "scene keeps %d\n", distinct.size(), train1, movedByStream, g_sceneGeometries);
    // the scene shares a geometry only between drawables whose imports are equal
    CHECK(movedByStream > 0 && (g_sceneGeometries < 0 || size_t(g_sceneGeometries) >= train1));
}

// XBVideo::ConstructMaterial 0x403cc0: a pak material whose name (InvertCRC of +0x04) contains "evm_" becomes the
// Env class (0x11). Every material name is in the level's name list (RecordPakNames, from BuildScene).
static void materialNameTests() {
    using namespace fsw;
    int mats = 0, known = 0, evm = 0, paksSeen = 0;
    for (const std::string& name : ListFSWPaks()) {
        PakView pak;
        if (!pak.Load(ReadFSWFile(name.c_str()))) continue;
        ++paksSeen;
        scene::Scene sc;
        if (!BuildScene(pak, &sc, false, false).ok) continue;
        for (const scene::SceneMaterial& m : sc.materials) {
            ++mats;
            const char* nm = InvertCRC(m.m.desc.nameCrc);
            if (nm) ++known;
            if (nm && std::strstr(nm, "evm_")) {
                ++evm;
                CHECK(m.m.desc.type == 0x11 && m.m.cls == scene::MC_ENV && m.m.bucket == 8);
            }
        }
    }
    std::printf("fsw_tests --data: material names: %d paks, %d materials, %d names known, %d evm_ (Env class)\n",
                paksSeen, mats, known, evm);
    CHECK(paksSeen > 0 && known == mats && evm > 0);
}

static int dataTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) {
        std::puts("fsw_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    for (auto name : {"Chapter1_1", "Epilogue1", "Epilogue2", "Epilogue3"})
        CHECK(ui::OnlineMissionAvailable(CalcStrCRC(name)));
    // RunLevel's files (GetDLLToLoad 0x16cff8 names) are all in FSW.BLT
    for (const char* p : {"sndata.bin", "chapdlls/shell.rel", "chapdlls/training.rel", "chapdlls/chapter1.rel",
                          "chapdlls/chapter2.rel", "chapdlls/chapter3.rel", "chapdlls/chapter4.rel",
                          "chapdlls/chapter5.rel", "chapdlls/chapter6.rel"}) {
        const int id = FindFSWFile(p);
        CHECK(id > 0);
        FSWFILE f;
        CHECK(f.Open(p, "r") && f.IsMember());
        std::vector<uint8_t> d = readAll(f);
        CHECK(!f.Failed() && int(d.size()) == f.GetFileSize() && d.size() > 16);
        // sndata.bin and every DLL start with an SN "SNR2" export/relocation table
        CHECK(d.size() >= 4 && std::memcmp(d.data(), "SNR2", 4) == 0);
        if (std::string(p) == "sndata.bin") {
            // RunLevel reads it over .sndata (VA 0x534000, 0x1910cc bytes): it is the executable's own .sndata
            std::vector<uint8_t> elf;
            CHECK(elfBytes(fs::path(env) / "SLES_531.14", 0x534000, 0x1910cc, &elf));
            CHECK(d.size() == 0x1910cc && d == elf);
        }
    }
    // every StreamFile member through FSWFILE (0x8000 chunks) == decompressed whole
    const auto* names = static_cast<const MMI::BOLTVarStrings*>(MMI::MemberAddr(MMI::FSW_Ptr, 0));
    CHECK(names && names->count + 1 == int(MMI::FSW_Ptr->groups[0].entry.numMembers));
    int streams = 0;
    for (int i = 0; names && i < names->count; ++i) {
        const MMI::BOLTMember* m = MMI::SetupMemberInfo(MMI::FSW_Ptr, MMI::BOLTId(0, uint32_t(i + 1)));
        CHECK(m && m->entry.type == MMI::BOLT_StreamFile);
        CHECK(FindFSWFile(names->str[i]) == i + 1);
        FSWFILE f;
        CHECK(f.Open(names->str[i], "r"));
        fsw::Sha256 h1;
        std::vector<uint8_t> buf(0x5000);
        int n;
        int64_t total = 0;
        while ((n = f.Read(buf.data(), int(buf.size()))) > 0) h1.update(buf.data(), size_t(n)), total += n;
        CHECK(!f.Failed() && total == int64_t(m->entry.size));
        f.Close();
        std::vector<uint8_t> whole;
        CHECK(MMI::ReadBOLTMemberData(MMI::FSW_Ptr, MMI::BOLTId(0, uint32_t(i + 1)), &whole));
        const std::string a = h1.hex(), b = fsw::sha256Hex(whole.data(), whole.size());
        CHECK(a == b);
        if (a != b) std::fprintf(stderr, "  %s differs\n", names->str[i]);
        ++streams;
    }
    std::printf("fsw_tests --data: %d stream members compared, %d checks, %d failures\n", streams, g_checks,
                g_failures);
    sceneDataTests();
    skinDataTests();
    shadowDataTests();
    materialNameTests();
    meshImportDataTests(std::getenv("FSW_TEST_ALL_PAKS") != nullptr);
    ResetFSWFileSystem();
    g_failures += TextDataTests(&g_checks);
    return g_failures;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests();
    testSynthetic();
    g_failures += TextTests(&g_checks);
    g_failures += UiTests(&g_checks);
    std::printf("fsw_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
