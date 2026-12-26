// Tests for the ported boot pieces: CalcStrCRC, the pad chain (scePadRead buffer -> CONTROLLERDATA -> Input), the
// recorded input format, the language file path rule, GetDLLToLoad, CSettings::RestoreLevel and the chapter DLL
// registry. `boot_tests --data` reads the install in FSW_TEST_INSTALL (exit 77 = skipped when not set): the splash
// picture of MODULES.BLT and the language file SetupLanguage opens.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "bolt/mmifile.h"
#include "game/rules_manager.h"
#include "game/input_map.h"
#include "game/players.h"
#include "ui/profile.h"
#include "ui/shell.h"
#include "ui/touch_ui.h"
#include "ui/ui_menu.h"
#include "main/boot.h"
#include "main/controller_reconnect.h"
#include "main/dllreg.h"
#include "main/location.h"
#include "main/settings.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "platform/input_frame.h"
#include "platform/vita_controls.h"
#include "platform/vita_diagnostics.h"
#include "platform/vita_video.h"
#include "platform/vita_submission.h"
#include "render/workers.h"
#include "platform/vita_storage.h"
#include <fstream>
#include "interface/crc.h"
#include "zero/input.h"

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

static std::vector<std::string> g_log;
static void logSink(const char* line) { g_log.push_back(line); }
static bool logHas(const char* text) {
    for (const auto& l : g_log)
        if (l.find(text) != std::string::npos) return true;
    return false;
}

static void testCrc() {
    // CSettings +0x1004 in the reference rig's language_select state (PCSX2) holds CalcStrCRC("shell") = 0x5b31647e.
    CHECK(CalcStrCRC("shell") == 0x5b31647eu);
    CHECK(CalcStrCRC("SHELL") == 0x5b31647eu);  // lower-cased before hashing
    CHECK(CalcStrCRC("training1") == 0x42c9dc47u);
    CHECK(CalcStrCRC("") == 0u);
}

static fsw::input::PadState g_pads[2];
static void attachPad(int port, const fsw::input::PadState& pad) {
    MMI::PS2PAD& p = MMI::sPs2pads[port * 4];
    p.ready = pad.connected;
    p.curId = 7;
    p.type = 4;
    g_pads[port] = pad;
}
// One VBlank: the pad buffers are read again (scePadRead; CONTROLLERDATA::Update inverts bytes 2 and 3 in place).
static void vblank() {
    for (int port = 0; port < 2; ++port) fsw::input::BuildPs2PadData(g_pads[port], MMI::sPs2pads[port * 4].data);
    MMI::VSyncInterrupt();
}

static void testViewHandoff() {
    fsw::vita::NextView next;
    CHECK(next.offer());
    CHECK(next.take());
    next.reset();
    CHECK(!next.take());
    CHECK(!next.offer());

    // Race the end of one job against publication of the next. Exactly
    // one side must own the list and it must see all the producer writes.
    struct Frame {
        fsw::vita::NextView handoff;
        int tick = 0, seen = 0;
    } frame;
    fsw::render::Worker worker;
    for (int tick = 1; tick <= 512; ++tick) {
        frame.handoff.reset();
        worker.start([](void* p) {
            auto& f = *static_cast<Frame*>(p);
            if (f.handoff.take()) f.seen = f.tick;
        }, &frame);
        frame.tick = tick;
        const bool posted = frame.handoff.offer();
        worker.wait();
        CHECK(frame.seen == (posted ? tick : 0));
        frame.seen = 0;
    }
}

// Stall the first record until the second build starts. Store access
// and the next prepare must still observe the previous recording.
static void testWorldPipeline() {
    using namespace fsw::render;
    struct State {
        std::atomic<unsigned> building{}, recorded{};
        bool overlap = false, reserved = true;
    } state;
    struct Frame {
        State& state;
        DisplayList list;
        unsigned tick = 0, observed = 0;
        bool ok = false, failPrepare = false, failRecord = false;
        std::atomic<bool> finished{false};
        MeshUniforms expected{}, actual{};

        explicit Frame(State& s) : state(s) {}
        void build() {
            state.building.store(tick);
            list.finishWorld();
            if (tick % 2 == 0) {
                Meshes();
                observed = state.recorded.load();
            }
        }
        void prepare() {
            ok = !failPrepare && state.recorded.load() + 1 == tick;
            if (!ok) list.clear();
        }
        void record() {
            state.reserved &= secondHelper.test(std::memory_order_relaxed);
            if (tick == 1) {
                const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (state.building.load() < 2 && std::chrono::steady_clock::now() < until)
                    std::this_thread::yield();
                state.overlap = state.building.load() == 2;
            }
            DisplayList::MeshBinding binding;
            list.writeMeshStream(&actual, &binding);
            list.clear();
            state.recorded.store(tick);
            ok = !failRecord;
        }
    } a(state), b(state);
    fsw::vita::WorldPipeline<Frame> pipe;
    unsigned done = 0;
    auto complete = [&](const Frame& frame) {
        CHECK(frame.tick == ++done);
        CHECK(frame.ok == (!frame.failPrepare && !frame.failRecord));
        if (frame.tick % 2 == 0) CHECK(frame.observed == frame.tick - 1);
        if (!frame.failPrepare) CHECK(!std::memcmp(&frame.expected, &frame.actual, sizeof frame.actual));
    };
    for (unsigned i = 1; i <= 129; ++i) {
        if (i > 2 && i % 3 == 0) pipe.collect(false, complete);
        pipe.collect(true, complete, true);
        if (done == 128) break;  // the failure is reported: nothing more is posted
        auto& frame = pipe.available(a, b);
        frame.tick = i;
        frame.failRecord = i == 128;
        frame.expected.modelView[1][2] = float(i);
        frame.expected.lights[2] = int(i);
        frame.list.deferWorld([&frame](DisplayList& list) {
            auto bank = std::make_shared<DisplayList::UniformBank>(1, frame.expected);
            list.addBatchUniforms(bank, 0, 0, frame.tick, {});
        });
        pipe.start(frame);
    }
    pipe.collect(true, complete);
    CHECK(!pipe.active() && done == 128 && state.overlap);
    CHECK(state.reserved && !secondHelper.test(std::memory_order_acquire));
    CHECK(state.recorded.load() == 128 && a.list.uniformCount() == 0 && b.list.uniformCount() == 0);
    a.tick = 129;
    a.failPrepare = true;
    pipe.start(a);
    pipe.collect(true, complete);
    CHECK(done == 129 && state.recorded.load() == 128 && !pipe.active());

    // A helper already running on CPU 2 still owns its claim.
    CHECK(!secondHelper.test_and_set(std::memory_order_acquire));
    a.failPrepare = a.failRecord = false;
    a.list.addMeshUniforms(a.expected);
    pipe.start(a);
    pipe.collect(true, [](const Frame& frame) { CHECK(frame.ok); });
    CHECK(secondHelper.test(std::memory_order_acquire));
    secondHelper.clear(std::memory_order_release);

    // Ahead: views posted without joining the builder queue behind it
    // (three slots) and complete in order, each prepared after the
    // previous recording.
    Frame c(state);
    state.recorded.store(0);
    state.building.store(0);
    done = 0;
    unsigned queuedPosts = 0;
    for (unsigned i = 1; i <= 300; ++i) {
        pipe.collect(false, complete);
        if (pipe.queued() || pipe.inFlight() >= 3) pipe.collect(true, complete, true);
        auto& frame = pipe.available(a, b, &c);
        CHECK(pipe.inFlight() < 3);
        frame.tick = i;
        frame.failPrepare = frame.failRecord = false;
        frame.expected.modelView[1][2] = float(i);
        frame.expected.lights[2] = int(i);
        frame.list.deferWorld([&frame](DisplayList& list) {
            if (frame.tick % 5 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
            auto bank = std::make_shared<DisplayList::UniformBank>(1, frame.expected);
            list.addBatchUniforms(bank, 0, 0, frame.tick, {});
        });
        queuedPosts += helpers()[0].outstanding();
        pipe.start(frame);
    }
    pipe.collect(true, complete);
    CHECK(!pipe.active() && done == 300 && state.recorded.load() == 300 && queuedPosts > 0);
    CHECK(!secondHelper.test(std::memory_order_acquire));
}

static void testVitaDiagnostics() {
    using fsw::vita::Diagnostics;
    auto settings = fsw::ini::parse("[display]\nperf_overlay = 0\n");
    CHECK(!Diagnostics(settings).detailed && !Diagnostics(settings).gpuTest);
    settings.set("trace", "frames", "1500");
    CHECK(Diagnostics(settings).detailed);
    settings.set("trace", "perf_only", "1");
    CHECK(!Diagnostics(settings).detailed);
    settings.set("display", "gpu_timing", "1");
    CHECK(Diagnostics(settings).detailed && !Diagnostics(settings).gpuTest);
    CHECK(Diagnostics(fsw::ini::parse("[vita]\ngpu_selftest=1\n")).gpuTest);
    CHECK(Diagnostics(fsw::ini::parse("[trace]\ncycle=1\n")).detailed);
    for (unsigned hz : {30u, 50u, 60u}) {
        CHECK(Diagnostics::windowTicks(true, hz) == 250);
        CHECK(Diagnostics::windowTicks(false, hz) == 5 * hz);
    }
}

static void testControllerData() {
    using namespace fsw::input;
    CHECK(fsw::vita::resolution(450).width == 800 && fsw::vita::resolution(450).height == 450);
    CHECK(fsw::vita::resolution(544).width == 960);
    CHECK(fsw::vita::resolution(408).width == 720);
    CHECK(fsw::vita::resolution(368).width == 640);
    CHECK(fsw::vita::canScaleDisplay(fsw::vita::resolution(408)));
    CHECK(fsw::vita::canScaleDisplay(fsw::vita::resolution(368)));
    CHECK(!fsw::vita::canScaleDisplay(fsw::vita::resolution(450)));
    CHECK(!fsw::vita::canScaleDisplay(fsw::vita::resolution(544)));
    CHECK(fsw::vita::resolution(400).height == 544);
    CHECK(!fsw::vita::lateFrame(8333, 60));
    CHECK(fsw::vita::lateFrame(8334, 60));
    CHECK(!fsw::vita::lateFrame(10000, 50));
    CHECK(fsw::vita::lateFrame(10001, 50));
    using fsw::vita::WorldStage;
    using fsw::vita::ViewStart;
    using fsw::vita::viewStart;
    for (auto stage : {WorldStage::Building, WorldStage::Opaque, WorldStage::Sorted,
                       WorldStage::Effects, WorldStage::Built}) {
        CHECK(viewStart(stage, false, true, 0) == ViewStart::CheckRing);
        CHECK(viewStart(stage, false, true, 0, 0, 1, 30) == ViewStart::Deferred);
        CHECK(viewStart(stage, false, false, 0, 0, 1, 30) == ViewStart::CheckRing);
        CHECK(viewStart(stage, true, false, 0) == ViewStart::Skip);
        CHECK(viewStart(stage, true, true, 1) == ViewStart::Skip);
        const bool lateStage = stage == WorldStage::Effects || stage == WorldStage::Built;
        CHECK(viewStart(stage, true, true, 0) == (lateStage ? ViewStart::Early : ViewStart::Skip));
        CHECK(viewStart(stage, true, true, 0, 0, 1, 30) ==
              (lateStage || stage == WorldStage::Sorted ? ViewStart::Early : ViewStart::Skip));
    }
    CHECK(viewStart(WorldStage::Built, true, true, 700, 1401, 2) == ViewStart::Early);
    CHECK(viewStart(WorldStage::Built, true, true, 700, 1400, 2) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Built, true, false, 700, 1401, 2) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Built, true, true, 700, 1401, 3) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Effects, true, true, 700, 1401, 2) == ViewStart::Early);
    CHECK(viewStart(WorldStage::Effects, true, true, 700, 1400, 2) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Effects, true, true, 700, 300, 2) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Effects, true, true, 700, 1401, 3) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Effects, true, false, 700, 1401, 2) == ViewStart::Skip);
    CHECK(viewStart(WorldStage::Building, true, true, 700, 1401, 2) == ViewStart::Skip);
    // Ahead at 30 Hz: any stage queues one view; a queued view skips.
    for (auto stage : {WorldStage::Building, WorldStage::Opaque, WorldStage::Sorted, WorldStage::Effects,
                       WorldStage::Built, WorldStage::Prepared}) {
        CHECK(viewStart(stage, true, true, 0, 0, 1, 30, true) == ViewStart::Deferred);
        CHECK(viewStart(stage, true, true, 0, 0, 1, 30, true, true) == ViewStart::Skip);
        CHECK(viewStart(stage, true, true, 700, 0, 1, 30, true) == ViewStart::Deferred);
        CHECK(viewStart(stage, true, true, 700, 0, 1, 60, true) == viewStart(stage, true, true, 700, 0, 1, 60));
        CHECK(viewStart(stage, false, true, 0, 0, 1, 30, true) == ViewStart::Deferred);
        CHECK(viewStart(stage, true, false, 0, 0, 1, 30, true) == viewStart(stage, true, false, 0, 0, 1, 30));
    }
    for (bool recording : {false, true}) {
        CHECK(viewStart(WorldStage::Prepared, recording, true, 1) == ViewStart::Deferred);
        CHECK(viewStart(WorldStage::Prepared, recording, false, 0) == ViewStart::CheckRing);
    }
    CHECK(viewStart(WorldStage::Building, true, true, 0, 0, 1, 30) == ViewStart::Skip);
    CHECK(fsw::vita::levelRate(true, false, 0) == 60);
    CHECK(fsw::vita::levelRate(false, false, 0) == 30);
    CHECK(fsw::vita::levelRate(false, true, 0) == 30);  // online: the session rate with a Vita
    for (int hz : {30, 50, 60}) {
        CHECK(fsw::vita::levelRate(true, false, hz) == hz);
        CHECK(fsw::vita::levelRate(false, false, hz) == hz);
    }
    CHECK(!fsw::vita::lateFrame(16666, 30));
    CHECK(fsw::vita::lateFrame(16667, 30));
    CHECK(viewStart(WorldStage::Effects, true, true, 700, 1401, 1, 30) == ViewStart::Early);
    CHECK(viewStart(WorldStage::Effects, true, true, 700, 1400, 1, 30) == ViewStart::Skip);
    CHECK(fsw::vita::due(1, 0, 30, 30));
    CHECK(fsw::vita::due(0, ~0u, 30, 30));
    CHECK(!fsw::vita::due(1, 0, 30, 50));
    CHECK(fsw::vita::due(1, 0, 0, 30));
    CHECK(fsw::vita::defaultCap == 30);
    CHECK(fsw::vita::frameCap(0) == 0 && fsw::vita::frameCap(50) == 0);
    CHECK(fsw::vita::frameCap(25) == 30 && fsw::vita::frameCap(30) == 30);
    CHECK(fsw::vita::frameCap(42) == 30);
    CHECK(fsw::vita::holdScanout(120, 120));
    CHECK(!fsw::vita::holdScanout(120, 121));
    CHECK(!fsw::vita::holdScanout(~0u, 0));
    CHECK(fsw::vita::due(1, 0, 0));
    CHECK(!fsw::vita::due(1, 0, 30));
    CHECK(fsw::vita::due(2, 0, 30));
    CHECK(fsw::vita::due(4, 0, 30));
    CHECK(fsw::vita::due(1, ~0u, 30));
    CHECK(fsw::vita::due(1, 0, 50));
    CHECK(!fsw::vita::due(1, 0, 25));
    CHECK(fsw::vita::due(2, 0, 25));
    CHECK(fsw::vita::due(0, ~1u, 25));
    {
        // the rear panel's Facing tap (platform/vita_controls.h RearTap)
        using fsw::vita::Panel;
        auto one = [](int id, float x, float y) {
            Panel p;
            p.add(id, x, y);
            return p;
        };
        fsw::vita::RearTap tap;
        CHECK(!tap.update(one(1, .5f, .5f), 0, true));
        CHECK(!tap.update(one(1, .52f, .5f), 100, true));
        CHECK(tap.update({}, 200, true));                      // a tap
        CHECK(!tap.update(one(2, .5f, .5f), 300, true));
        CHECK(!tap.update({}, 300 + fsw::vita::RearTap::kTapMs + 1, true));  // held too long
        CHECK(!tap.update(one(3, .1f, .5f), 1000, true));
        CHECK(!tap.update(one(3, .3f, .5f), 1050, true));
        CHECK(!tap.update({}, 1100, true));                    // a swipe
        CHECK(!tap.update(one(4, .5f, .5f), 1200, false));
        CHECK(!tap.update({}, 1300, true));                    // went down before move mode
        CHECK(!tap.update(one(5, .5f, .5f), 1400, true));
        CHECK(!tap.update({}, 1500, false));                   // lifted after move mode ended
        // a resting finger does not stop a tap; two fresh fingers together (a grip shift) are none
        CHECK(!tap.update(one(6, .9f, .9f), 2000, true));
        Panel both = one(6, .9f, .9f);
        both.add(7, .3f, .3f);
        CHECK(!tap.update(both, 3000, true));
        CHECK(tap.update(one(6, .9f, .9f), 3100, true));
        Panel two = one(6, .9f, .9f);
        two.add(8, .3f, .3f);
        CHECK(!tap.update(two, 4000, true));
        two.add(9, .6f, .3f);
        CHECK(!tap.update(two, 4050, true));
        CHECK(!tap.update(one(6, .9f, .9f), 4100, true));
        // a trace's scripted touches ([trace] touch)
        fsw::vita::TouchScript script;
        CHECK(script.parse("100 f 480 272 2; 200 r 0.25 0.75"));
        CHECK(script.entries.size() == 2);
        CHECK(script.at(99).front.count == 0 && script.at(100).front.count == 1 && script.at(102).front.count == 0);
        CHECK(script.at(100).front.contact[0].x == .5f && script.at(100).front.contact[0].y == .5f);
        CHECK(script.at(203).rear.count == 1 && script.at(204).rear.count == 0);
        script.shift = 10;
        CHECK(script.at(100).front.count == 0 && script.at(110).front.count == 1);
        CHECK(script.parse("") && script.entries.empty());
        CHECK(!script.parse("100 x 1 1") && !script.parse("100 f 1"));
    }
    PadState pad;
    pad.connected = true;
    pad.buttons = kLeft | kRight | kUp | kDown | kCross | kL1 | kR3;
    pad.lx = 0xff;  // full right
    pad.ly = 0x00;  // full up
    pad.pressure[kPCross] = 0x80;
    uint8_t data[32];
    BuildPs2PadData(pad, data);
    CHECK(data[1] == 0x79);
    MMI::CONTROLLERDATA c{};
    c.Update(data);
    // left wins over right, up over down
    CHECK((c.buttons & MMI::kButtonLeft) && !(c.buttons & MMI::kButtonRight));
    CHECK((c.buttons & MMI::kButtonUp) && !(c.buttons & MMI::kButtonDown));
    CHECK(c.buttons & MMI::kButtonCross);
    CHECK(c.buttons & MMI::kButtonL1);
    CHECK(c.buttons & MMI::kButtonR3);
    CHECK(!(c.buttons & MMI::kButtonSquare));
    CHECK(c.lx > 0.99f && c.lx < 1.0f);
    CHECK(c.ly == 1.0f);
    CHECK(c.rx == 0.0f && c.ry == 0.0f);
    CHECK(c.analog[6] > 0.50f && c.analog[6] < 0.51f);  // Cross pressure 0x80 (bit 0x40 = index 6)
    CHECK(c.analog[0] == 0.0f);  // pressure mode: the pressure bytes replace the 0 / 1 values (Left's byte is 0)
    CHECK(c.analog[0x10] == 0.0f && c.analog[0x11] == 1.0f);  // L3 / R3 have no pressure byte

    MMI::CONTROLLERDATA user{};
    c.CopyToUser(user);
    CHECK(user.pressed == c.buttons);
    CHECK(user.released == 0);
    BuildPs2PadData(PadState{}, data);
    c.Update(data);
    c.CopyToUser(user);
    CHECK(user.buttons == 0);
    CHECK(user.pressed == 0);
    CHECK(user.released & MMI::kButtonCross);
}

static void testReadControllers() {
    using namespace fsw::input;
    MMI::ResetControllers();
    Input::ResetState();
    g_pads[0] = g_pads[1] = PadState{};
    MMI::BOLTOptions |= 0x280;
    CHECK(MMI::InitInput());
    CHECK(MMI::BOLTMaxControllers == 2);
    CHECK(MMI::BOLTControllerData[1].port == 1 && MMI::BOLTControllerData[1].slot == 0);

    // nothing attached: no controller is active, Housekeeping only runs when a VBlank has passed
    MMI::DoBackgroundChores();
    CHECK(MMI::BOLTActiveControllers == 0);
    PadState pad;
    pad.connected = true;
    pad.buttons = kCircle;
    attachPad(0, pad);
    MMI::DoBackgroundChores();
    CHECK(MMI::BOLTActiveControllers == 0);  // no VBlank yet
    vblank();
    CHECK(MMI::BOLTVBlankCount == 1);
    MMI::DoBackgroundChores();
    CHECK(MMI::BOLTActiveControllers == 1);
    CHECK(MMI::DoBackgroundChoresFlag == 0);

    // a DualShock 1 (type 3) counts unless DisallowDualshock1; a digital pad (id 4) only with PadType4Support
    MMI::sPs2pads[4].ready = true;
    MMI::sPs2pads[4].curId = 4;
    vblank();
    MMI::DoBackgroundChores();
    CHECK(MMI::BOLTActiveControllers == 1);
    CHECK(MMI::BOLTUnsupportedControllers == 2);
    MMI::sPs2pads[4].curId = 7;
    MMI::sPs2pads[4].type = 3;
    vblank();
    MMI::DoBackgroundChores();
    CHECK(MMI::BOLTActiveControllers == 3);
    MMI::sPs2pads[4].ready = false;

    // Input: the shell swaps circle and triangle
    static int changes = 0;
    Input::SetGamepadChangeHandler([](int, bool) { ++changes; });
    vblank();
    Input::Update();
    const uint8_t* b = Input::ControllerButtons(0);
    CHECK(b[Input::kFace9] == 0x80 && b[Input::kFace11] == 0);
    CHECK(changes == 1);  // controller 0 appeared (port 1 was unplugged again before)
    short axes[Input::kAxes];
    bool buttons[Input::kButtons];
    Input::Query(0.02f, axes, buttons);
    CHECK(buttons[Input::kButtonBase + Input::kFace9]);
    Input::Query(0.02f, axes, buttons);
    CHECK(buttons[Input::kButtonBase + Input::kFace9]);  // still held

    g_IsInShell = 1;
    vblank();
    Input::Update();
    CHECK(b[Input::kFace11] == 0x80 && b[Input::kFace9] == 0);
    Input::Query(0.02f, axes, buttons);
    CHECK(buttons[Input::kButtonBase + Input::kFace11]);
    Input::Query(0.02f, axes, buttons);
    CHECK(!buttons[Input::kButtonBase + Input::kFace9]);  // released by the swap

    // sticks: (v * 31) * 0x380, L1 / R1 as 0x7fff axes
    pad.buttons = kL1 | kStart | kR3;
    pad.rx = 0x00;
    attachPad(0, pad);
    vblank();
    Input::Update();
    Input::Query(0.02f, axes, buttons);
    CHECK(axes[0] == 0);
    CHECK(axes[3] == short(-31 * 0x380));
    CHECK(axes[5] == 0x7fff);
    CHECK(axes[6] == 0);

    CHECK(buttons[Input::kButtonBase + Input::kStart] && buttons[Input::kButtonBase + Input::kR3]);
    // Detaching also clears cached stick and button values in the next query.
    MMI::sPs2pads[0].ready = false;
    vblank();
    Input::Update();
    CHECK(MMI::BOLTActiveControllers == 0);
    Input::Query(0.02f, axes, buttons);
    CHECK(!buttons[Input::kButtonBase + Input::kStart] && axes[3] == 0 && axes[5] == 0);
    CHECK(Input::ControllerButtons(0)[Input::kFace11] == 0);
    CHECK(MMI::gController[0].buttons == 0);
    Input::ResetState();
    MMI::ResetControllers();
}

// CUIFunctionHelper::AdjustRumbleLevel 0x1c7e48, called after the selector writes RumbleData.
static void testRumblePreview() {
    using namespace fsw::game;
    auto* map = CInputMapManager::Get();
    auto* settings = CSettings::Get();
    const int old = settings->rumble;
    MMI::ResetControllers();
    MMI::BOLTMaxControllers = MMI::BOLTActiveControllers = 1;
    MMI::BOLTControllerData[0] = {0, 0};
    static int big;
    static bool small;
    MMI::SetMotorOutput([](int, bool on, int level) { small = on; big = level; });
    map->SetRumblePlayMode(true);
    DataRegistry()->UIRegisterInt("RumbleData", &settings->rumble);
    CUISelectorControl control(0);
    control.itemCount = 2;
    control.dataRef = CalcStrCRC("RumbleData");
    control.activatedFunction = CalcStrCRC("ADJUST_RUMBLE");
    CHECK(control.activatedFunction == 0xd0f81ec1);
    control.SetValueInt(0);
    control.Step(1);
    CHECK(settings->rumble == 1 && small && big == 255);
    CHECK(map->Rumble(1).time[0] == 1 && map->Rumble(1).time[1] == 1);
    CInput::Update(.25f);
    CHECK(map->Rumble(1).strength[0] == .75f && map->Rumble(1).strength[1] == .75f);
    for (int i = 0; i < 3; ++i) CInput::Update(.25f);
    CHECK(!small && big == 0);
    control.Step(-1);
    CHECK(!settings->rumble && map->Rumble(1).time[0] == 0);
    CInputMapManager::CRumble game;
    game.Reset(0);
    game.time[0] = 1;
    game.interval = true;
    game.period = .5f;
    game.Update(*map, .02f);
    CHECK(!game.phase && game.left == .5f && !small && big == 0);
    settings->rumble = old;
    map->ResetRumble();
    MMI::SetMotorOutput(nullptr);
    MMI::ResetControllers();
}

static void testFocusChange() {
    using namespace fsw::game;
    struct Captor : CInputCaptor {
        int down = 0, up = 0, repeats = 0;
        int OnButtonDown(const MButtonMsg&) override { ++down; return 3; }
        int OnButtonUp(const MButtonMsg&) override { ++up; return 3; }
        int OnButtonRepeat(const MButtonMsg&) override { ++repeats; return 3; }
    } live, viewer;
    auto* map = CInputMapManager::Get();
    map->Reset();
    map->SetCapture(5, &live);
    map->SetCapture(11, &viewer);
    CUIInputManager ui;
    ui.FocusChange();
    const int cross = Input::kButtonBase + Input::kCross;
    CHECK(MMI::InitInput());
    fsw::input::PadState pad;
    pad.connected = true;
    pad.buttons = fsw::input::kCross;
    auto poll = [&] {
        attachPad(0, pad);
        vblank();
        Input::Update();
        ui.Update(0.02f);
    };
    poll();
    CHECK(Input::ControllerButtons(0)[Input::kCross]);
    map->Update(0.02f);
    CHECK(map->Snapshot().buttons[cross] && !map->RecordingSnapshot({}).buttons[cross]);
    CHECK(!live.down);
    auto sample = map->Snapshot();
    CInputMapManager::ReplayInput previous;
    previous.buttons[Input::kButtonBase + Input::kSquare] = true;
    CHECK(map->RecordingSnapshot(previous).buttons == previous.buttons);
    map->MapViewer(sample, 0.6f);
    CHECK(!viewer.down && !viewer.repeats);
    map->MapViewer({}, 0.02f);
    CHECK(!viewer.up);
    map->UpdateFrom(sample.axes.data(), nullptr, 0.02f);
    CHECK(live.up == 1);  // recorded input is independent of the viewer
    pad.buttons = 0;
    poll();  // the release clears the saved down state
    map->MapViewer(sample, 0.02f);
    CHECK(!viewer.down);
    map->MapViewer({}, 0.02f);
    poll();  // an idle scan re-enables button dispatch
    map->MapViewer(sample, 0.02f);
    CHECK(viewer.down == 1);
    map->SetCapture(5, nullptr);
    Input::ResetState();
    MMI::ResetControllers();
    map->SetCapture(11, nullptr);
    map->Reset();
}

static void testVitaStorage() {
    namespace card = fsw::vita;
    const auto root = fs::temp_directory_path() /
        ("fsw_card_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto file = root / "profile" / "settings";
    const auto tmp = file.parent_path() / "settings.tmp";
    fs::create_directories(file.parent_path());
    std::ofstream(tmp) << "first";
    CHECK(card::replace(tmp, file));
    CHECK(!card::replace(tmp, file) && fs::file_size(file) == 5);
    fs::rename(file, card::previous(file));
    card::recoverSaves(root);
    CHECK(fs::file_size(file) == 5);
    std::ofstream(tmp) << "second";
    CHECK(card::replace(tmp, file));
    std::ofstream(card::previous(file)) << "old";
    card::recoverSaves(root);
    CHECK(fs::file_size(file) == 6 && !fs::exists(card::previous(file)));
    fs::remove(file);
    fs::remove(file.parent_path());
    fs::remove(root);
}

static void testRecordReplay() {
    using namespace fsw::input;
    const fs::path file = fs::temp_directory_path() /
                          ("fsw_input_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    InputFrame a, b;
    b.pad[0].connected = true;
    b.pad[0].buttons = kStart | kCross;
    b.pad[0].lx = 3;
    SetPressuresFromButtons(b.pad[0]);
    CHECK(b.pad[0].pressure[kPCross] == 0xff && b.pad[0].pressure[kPSquare] == 0);
    b.kbm.setKey(300, true);
    b.kbm.mouseX = -5;
    b.kbm.wheel = 2;
    {
        Recorder r;
        CHECK(r.open(file));
        r.add(0, a);
        r.add(1, a);  // unchanged: no record
        r.add(10, b);
        r.add(11, b);
        r.add(20, a);
    }
    Replay p;
    CHECK(p.open(file));
    CHECK(p.records() == 3);
    CHECK(p.lastFrame() == 20);
    CHECK(!p.at(9).pad[0].connected);
    const InputFrame m = p.at(15);
    CHECK(m.pad[0].connected && m.pad[0].buttons == (kStart | kCross) && m.pad[0].lx == 3);
    CHECK(m.pad[0].pressure[kPCross] == 0xff);
    CHECK(m.kbm.key(300) && !m.kbm.key(299));
    CHECK(m.kbm.mouseX == -5 && m.kbm.wheel == 2);
    CHECK(!p.at(25).pad[0].connected);
    CHECK(p.vblankRate() == 50);
    // a truncated file is refused
    fs::resize_file(file, fs::file_size(file) - 1);
    CHECK(!p.open(file));
    // Version 2 stores the recording rate even across a change of platform.
    for (int hz : {60, 30}) {
        Recorder r;
        CHECK(r.open(file, hz));
        r.add(0, a);
        r.add(12, b);
        r.close();
        CHECK(p.open(file) && p.vblankRate() == hz && p.records() == 2 && p.at(12).pad[0].buttons == (kStart | kCross));
    }
    CHECK(!Recorder{}.open(file, 29));
    CHECK(p.open(file) && p.vblankRate() == 30);
    fs::remove(file);
}

// The text route's keyboard / mouse tokens: keys and buttons are held like pad buttons, the pointer and wheel persist.
static void testRouteKbm() {
    using namespace fsw::input;
    const std::string text = "FSWROUTE\n10 Mouse:100,50+LMB\n20 Key:41 2\n30 Wheel:-2+RMB\n40 Cross+Mouse:7,8\n50 RX:0+LY:255 3\n";
    const fs::path file = fs::temp_directory_path() / "fsw_route_kbm.route";
    {
        std::FILE* f = std::fopen(file.string().c_str(), "wb");
        CHECK(f != nullptr);
        if (!f) return;
        std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
    }
    Replay p;
    CHECK(p.open(file));
    CHECK(p.at(10).kbm.mouseX == 100 && p.at(10).kbm.mouseY == 50 && p.at(10).kbm.mouseButtons == 2u);
    CHECK(p.at(14).kbm.mouseX == 100 && p.at(14).kbm.mouseButtons == 0);  // released, the pointer stays
    CHECK(p.at(20).kbm.key(41) && !p.at(22).kbm.key(41));
    CHECK(p.at(30).kbm.wheel == -2 && p.at(30).kbm.mouseButtons == 8u && p.at(35).kbm.wheel == -2);
    CHECK(p.at(40).pad[0].buttons == kCross && p.at(40).kbm.mouseX == 7 && p.at(45).kbm.mouseY == 8);
    // the sticks: held for the frames, then back to the centre
    CHECK(p.at(52).pad[0].rx == 0 && p.at(52).pad[0].ly == 255 && p.at(52).pad[0].lx == 0x80 &&
          p.at(53).pad[0].rx == 0x80 && p.at(53).pad[0].ly == 0x80);
    CHECK(p.vblankRate() == 50);
    // Text and binary recordings accept the same rates.
    for (const auto& [head, rate] : {std::pair<const char*, int>{"FSWROUTE 60\r\n10 Cross\n", 60},
                                     {"FSWROUTE 50\n10 Cross\n", 50}, {"FSWROUTE 30\n10 Cross\n", 30},
                                     {"FSWROUTE # PAL\n10 Cross\n", 50},
                                     {"FSWROUTE 30 # Vita\r\n10 Cross\n", 30},
                                     {"FSWROUTE 30 extra\n10 Cross\n", 0},
                                     {"FSWROUTE 29\n10 Cross\n", 0}}) {
        if (std::FILE* g = std::fopen(file.string().c_str(), "wb")) {
            std::fwrite(head, 1, std::strlen(head), g);
            std::fclose(g);
        }
        const bool ok = p.open(file);
        CHECK(ok == (rate != 0));
        if (ok) CHECK(p.vblankRate() == rate && p.at(10).pad[0].buttons == kCross);
    }
    // anchors: the lines after `Mission` / `Wait <callback>` wait for them and move by the difference
    {
        const char anchored[] = "FSWROUTE\n100 Mission\n110 Cross\n200 Wait Lesson2::Lesson2Event5\n220 Square\n";
        if (std::FILE* g = std::fopen(file.string().c_str(), "wb")) {
            std::fwrite(anchored, 1, sizeof anchored - 1, g);
            std::fclose(g);
        }
        CHECK(p.open(file) && p.anchors() == 2);
        CHECK(p.at(110).pad[0].buttons == 0);  // the mission is not loaded yet
        CHECK(!p.waitingFor("Lesson2::Lesson2Event5") && p.Reached("Lesson2::Lesson2Event5", 120) == 0);
        CHECK(p.MissionStarted(150) == 50 && p.at(160).pad[0].buttons == kCross);
        CHECK(p.at(270).pad[0].buttons == 0 && p.waitingFor("Lesson2::Lesson2Event5"));
        CHECK(p.Reached("Lesson2::Lesson2Event4", 300) == 0);  // not the next anchor's name
        CHECK(p.Reached("Lesson2::Lesson2Event5", 300) == 100 && p.at(320).pad[0].buttons == kSquare &&
              p.at(324).pad[0].buttons == 0);
    }
    std::FILE* f = std::fopen(file.string().c_str(), "wb");
    if (f) {
        const char bad[] = "FSWROUTE\n10 Key:x\n";
        std::fwrite(bad, 1, sizeof bad - 1, f);
        std::fclose(f);
    }
    CHECK(!p.open(file));
    fs::remove(file);
}

static void testLocation() {
    CHECK(CDirectFilePath("d:\\Language\\Text_English.lng") == "Language\\Text_Eng.lng");
    CHECK(CDirectFilePath("d:\\Language\\Text_French.lng") == "Language\\Text_Fre.lng");
    // (the folder keeps its trailing separator when it is 8 characters or shorter, as the original's sprintf)
    CHECK(CDirectFilePath("d:\\Scripts\\training3.lua") == "Scripts\\\\train3.lua");
    CHECK(CDirectFilePath("d:\\Data\\Chapter12.dat") == "Data\\\\chap12.dat");
    CHECK(CDirectFilePath("d:\\Data\\Epilogue1.dat") == "Data\\\\DL1.dat");
    CHECK(LanguageFilePath(kLanguageGerman) == "d:\\Language\\Text_German.lng");
    CHECK(std::strcmp(LocationGetLanguageName(kLanguageItalian), "Italian") == 0);
    CHECK(LanguageFromCode("ENG") == kLanguageEnglish);
    CHECK(LanguageFromCode("fre") == kLanguageFrench);
    CHECK(LanguageFromCode("GER") == kLanguageGerman);
    CHECK(LanguageFromCode("SPA") == kLanguageSpanish);
    CHECK(LanguageFromCode("ITA") == kLanguageItalian);
    CHECK(LanguageFromCode("XYZ") == kLanguageError);
}

static void testCameraProfiles() {
    using namespace fsw;
    using namespace fsw::game;
    const auto root = fs::temp_directory_path() /
        ("fsw-look-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto previous = CProfileManager::SaveRoot();
    CProfileManager::SetSaveRoot(root);
    MMI::SetVSyncHook([] { return false; });
    MMI::ResetControllers();
    Input::ResetState();
    CHECK(MMI::InitInput());
    ShellHandler::Init(true, false);
    CProfileManager* profiles = CProfileManager::Get();
    CHECK(profiles->AddProfile("ONE", 0, 0));
    CHECK(profiles->AddProfile("TWO", 0, 0));
    CHECK(profiles->SetCurrentProfileIdx(0));
    auto* map = CInputMapManager::Get();
    auto sample = [&](input::PadState pad) {
        pad.connected = true;
        attachPad(0, pad);
        attachPad(1, pad);
        vblank();
        Input::Update();
        map->Update(.02f);
    };
    auto check = [](int v, int h) {
        auto* m = CInputMapManager::Get();
        const auto gps = CInputMapManager::CameraSettings();
        CHECK(m->GetAnalog(5, 2) * (gps.horizontal ? -1 : 1) > .4f);
        CHECK(m->GetAnalog(5, 3) * (gps.vertical ? -1 : 1) < -.4f);
        CHECK(m->GetAnalog(5, 2) * (h ? -1 : 1) > .4f);
        CHECK(m->GetAnalog(5, 3) * (v ? 1 : -1) > .4f);
    };
    // SDL (desktop and Android) and Vita supply the same byte directions.
    input::PadState pad;
    pad.rx = 255;
    pad.ry = 0;
    ui::touch::Controls touchPad;
    ui::touch::Context ctx;
    ctx.screen = ui::touch::Screen::Hud;
    ctx.outW = 640;
    ctx.outH = 480;
    ctx.hudRight = 640;
    const auto drag = touchPad.Update(ctx, {{touch::Phase::Down, 7, 320, 240},
                                             {touch::Phase::Move, 7, 420, 140}}, .02f);
    CHECK(drag.rx > 128 && drag.ry >= 0 && drag.ry < 128);
    auto finger = pad;
    finger.rx = uint8_t(drag.rx);
    finger.ry = uint8_t(drag.ry);
    for (int v : {0, 1}) for (int h : {0, 1}) {
        auto select = [](const char* name, int value) {
            CUISelectorControl row(0);
            row.itemCount = 2;
            row.dataRef = CalcStrCRC(name);
            row.Initialise();
            if (row.selected != value) row.ProcessMessage({1, kMsgRight});
            CHECK(row.selected == value);
        };
        select("CameraVData", v);
        select("CameraHData", h);
        select("RumbleData", 0);
        sample(pad);
        check(v, h);
        auto recorded = map->RecordingSnapshot({});
        CBitStream stream(128);
        CHECK(CInputMapManager::Write(stream, recorded, {}, h, v));
        CHECK(recorded.axes[3] == (h ? -26880 : 26880));
        CHECK(recorded.axes[4] == (v ? 27776 : -27776));
        map->UpdateFrom(recorded.axes.data(), recorded.buttons.data(), .02f);
        check(v, h);
        WriteFlag = 0;  // answer the save prompt by writing directly
        profiles->SetCurrentGameOptions(SettingsGameOptions());
        CHECK(profiles->WriteProfileInfo(false));
        CProfileManager::Reset();
        SetGameOptions({});
        profiles = CProfileManager::Get();
        CHECK(profiles->ReadProfileInfo(false));
        CHECK(profiles->SetCurrentProfileIdx(profiles->FindProfile("ONE")));
        CHECK(!CSettings::Get()->rumble);
        CHECK(GameState{}.RestoreReboot("chapter1.save", 1));
        sample(finger);
        check(v, h);
        std::printf("camera profile V=%d H=%d pad=(%d,%d) touch=(%.3f,%.3f)\n", v, h,
                    recorded.axes[3], recorded.axes[4], map->GetAnalog(5, 2), map->GetAnalog(5, 3));
    }
    coop::splitProfile = profiles->FindProfile("TWO");
    CHECK(coop::splitProfile >= 0);
    coop::Configure(coop::Mode::Split);
    CInputCaptor capture;
    map->SetCapture(5, &capture);
    sample(pad);
    check(1, 1);
    {
        coop::PlayerScope second(coop::Player::Two);
        check(0, 0);
    }
    map->SetCapture(5, nullptr);
    coop::Configure(coop::Mode::Solo);
    CHECK(profiles->SetCurrentProfileIdx(coop::splitProfile));
    coop::splitProfile = -1;
    sample(pad);
    check(0, 0);
    CHECK(CSettings::Get()->rumble);
    map->Reset();
    MMI::ResetControllers();
    MMI::SetVSyncHook(nullptr);
    CProfileManager::Reset();
    CProfileManager::SetSaveRoot(previous);
    fs::remove_all(root);
}

static void testLevels() {
    char buf[64];
    CHECK(std::strcmp(GetDLLToLoad(-1, buf), "chapdlls/shell.rel") == 0);
    CHECK(std::strcmp(GetDLLToLoad(0, buf), "chapdlls/training.rel") == 0);
    CHECK(std::strcmp(GetDLLToLoad(2, buf), "chapdlls/chapter1.rel") == 0);
    CHECK(std::strcmp(GetDLLToLoad(9, buf), "chapdlls/chapter5.rel") == 0);
    CHECK(std::strcmp(GetDLLToLoad(11, buf), "chapdlls/chapter6.rel") == 0);
    CHECK(GetDLLToLoad(13, buf) == nullptr);
    CHECK(aDisplayListSize[0] == 512 && aDisplayListSize[5] == 896);
    CHECK(aFarPlane[3] == 340.0f);

    CSettings::Destroy();
    CSettings* s = CSettings::Get();
    CHECK(CSettings::s_TrainingCRC == CalcStrCRC("training1"));
    GameState state;
    CHECK(state.Restore(nullptr));
    CHECK(s->inShell);
    CHECK(s->levelCRC == 0x5b31647eu);
    CHECK(s->missionIndex == -1);
    s->RestoreLevel("chapter1.save", 0);  // power-on: always the shell
    CHECK(s->inShell && s->saveType == 0);
    s->RestoreLevel("chapter1.save", 1);
    CHECK(!s->inShell && s->saveType == 1 && s->levelCRC == CalcStrCRC("chapter1"));
    s->RestoreLevel("training1.training", 1);
    CHECK(s->saveType == 3 && s->levelCRC == CSettings::s_TrainingCRC);
    CSettings::Destroy();
}

static int g_ctorRuns = 0, g_dtorRuns = 0;
static void testDllRegistry() {
    CHECK(FindNativeModule("chapdlls/shell.rel") && FindNativeModule("chapdlls/shell.rel")->cut);
    CHECK(FindNativeModule("CHAPDLLS\\Training.rel") != nullptr);
    for (int i = 1; i <= 6; ++i) {
        const std::string n = "chapdlls/chapter" + std::to_string(i) + ".rel";
        CHECK(FindNativeModule(n.c_str()) && !FindNativeModule(n.c_str())->cut);
    }
    CHECK(FindNativeModule("chapdlls/chapter7.rel") == nullptr);
    CHECK(LoadChapterDLL("chapdlls/shell.rel") == DllLoad::Cut);
    CHECK(LoadedChapterDLL() == nullptr);
    CHECK(LoadChapterDLL("chapdlls/nothing.rel") == DllLoad::Unknown);

    NativeModule* m = FindNativeModule("chapdlls/chapter3.rel");
    const auto savedCtors = m->ctors, savedDtors = m->dtors;
    m->ctors = {[] { ++g_ctorRuns; }, [] { ++g_ctorRuns; }};
    m->dtors = {[] { ++g_dtorRuns; }};
    CHECK(LoadChapterDLL("chapdlls/chapter3.rel") == DllLoad::Loaded);
    CHECK(g_ctorRuns == 2 && LoadedChapterDLL() == m);
    CHECK(LoadChapterDLL("chapdlls/chapter3.rel") == DllLoad::Loaded);  // reload: the old module is freed first
    CHECK(g_ctorRuns == 4 && g_dtorRuns == 1);
    FreeChapterDLL();
    CHECK(g_dtorRuns == 2 && LoadedChapterDLL() == nullptr);
    m->ctors = savedCtors;
    m->dtors = savedDtors;
}

static void testInputFrameLayout() {
    using namespace fsw::input;
    // the DualShock 2 buffer is the libpad one: buttons active-low, right stick before left
    PadState pad;
    pad.buttons = kSelect | kSquare;
    pad.rx = 1;
    pad.ry = 2;
    pad.lx = 3;
    pad.ly = 4;
    uint8_t d[32];
    BuildPs2PadData(pad, d);
    CHECK(d[0] == 0 && d[2] == 0xfe && d[3] == 0x7f);
    CHECK(d[4] == 1 && d[5] == 2 && d[6] == 3 && d[7] == 4);
}

static int dataTests() {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) {
        std::puts("boot_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(fs::path(inst));
    MMI::SetBootLogSink(logSink);
    std::vector<uint8_t> splash;
    CHECK(MMI::ReadQuickLoadSplash(&splash));
    CHECK(splash.size() == size_t(MMI::kSplashWidth) * MMI::kSplashHeight * 2);
    if (splash.size() == size_t(MMI::kSplashWidth) * MMI::kSplashHeight * 2) {
        auto px = [&](int x, int y) { return uint16_t(splash[(y * MMI::kSplashWidth + x) * 2] | splash[(y * MMI::kSplashWidth + x) * 2 + 1] << 8); };
        CHECK((px(0, 0) & 0x7fff) == 0);  // black border around the logo
        size_t lit = 0;
        for (int y = 0; y < MMI::kSplashHeight; ++y)
            for (int x = 0; x < MMI::kSplashWidth; ++x) lit += (px(x, y) & 0x7fff) != 0;
        CHECK(lit > 20000);  // the logo and the disc icons
    }
    for (int lang : {kLanguageEnglish, kLanguageFrench, kLanguageGerman, kLanguageSpanish, kLanguageItalian}) {
        int size = 0;
        LocationCleanup();
        CHECK(SetupLanguage(lang, &size));
        CHECK(size > 1000);
        CHECK(LocationCurrLanguage() == lang);
    }
    LocationCleanup();
    CHECK(logHas("SetupLanguage(1 English): d:\\Language\\Text_English.lng -> "));
    MMI::SetBootLogSink(nullptr);
    std::printf("boot_tests --data: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}

// ControllerReconnectManager::Update 0x176ca0: 0.2 s of a missing controller starts the message; a returned one
// stops it at the next check; suppressed: nothing changes (in the shell here, so no pause menu)
static bool sPadOut = false;
static void testControllerReconnect() {
    CSettings::Get()->inShell = true;
    auto* m = ControllerReconnectManager::Get();
    m->Reset();
    ControllerReconnectManager::SetLostQuery([](int port) { return port == 0 && sPadOut; });
    m->Update(0.25f);
    CHECK(!m->Displaying() && m->Port() == -1);
    sPadOut = true;
    m->Update(0.1f);
    CHECK(!m->Displaying());  // the timer restarted at the last check
    m->Update(0.1f);
    CHECK(m->Displaying() && m->Port() == 0);
    sPadOut = false;
    m->SetSupressed(true);
    m->Update(1.0f);
    CHECK(m->Displaying());  // suppressed: no check
    m->SetSupressed(false);
    m->Update(0.02f);
    CHECK(!m->Displaying() && m->Port() == -1);
    // LaunchGameMenus 0x1cbfe0 restores reconnect checks only on acceptance.
    extern void LaunchGameMenus();
    MMI::ResetControllers();
    Input::ResetState();
    MMI::BOLTOptions |= 0x280;
    CHECK(MMI::InitInput());
    fsw::input::PadState pad;
    pad.connected = true;
    for (auto button : {fsw::input::kCircle, fsw::input::kStart, fsw::input::kCross}) {
        m->SetSupressed(true);
        pad.buttons = button;
        attachPad(0, pad);
        vblank();
        Input::Update();
        LaunchGameMenus();
        CHECK(m->IsSupressed() == (button == fsw::input::kCircle));
    }
    Input::ResetState();
    MMI::ResetControllers();
    ControllerReconnectManager::SetLostQuery(nullptr);
    m->Reset();
    CSettings::Get()->inShell = false;
}

// PerMissionInit 0x16a660: a replay's header difficulty is the game's until the next mission
static void testLoadedDifficulty() {
    using Rules = fsw::game::CRulesManager;
    const auto profile = Rules::CurrentDifficulty();
    Rules::SetLoadedDifficulty(1);
    CHECK(Rules::CurrentDifficulty() == Rules::Difficulty::hard);
    Rules::SetLoadedDifficulty(2);
    CHECK(Rules::CurrentDifficulty() == Rules::Difficulty::iron);
    Rules::SetLoadedDifficulty(-1);
    CHECK(Rules::CurrentDifficulty() == profile);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests();
    MMI::SetBootLogSink(logSink);
    testCrc();
    testVitaDiagnostics();
    testControllerData();
    testViewHandoff();
    testWorldPipeline();
    testReadControllers();
    testFocusChange();
    testRumblePreview();
    testVitaStorage();
    testRecordReplay();
    testRouteKbm();
    testLocation();
    testLevels();
    testDllRegistry();
    testInputFrameLayout();
    testControllerReconnect();
    testLoadedDifficulty();
    testCameraProfiles();
    std::printf("boot_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
