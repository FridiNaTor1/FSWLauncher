// Minimal test runner for engine code: each check prints and counts failures; exit code = failures.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "version.h"
#include "zero/zero_time.h"
#include "once.h"
#include "mmi/controller.h"
#include "platform/eye_scale.h"
#include "platform/headset_costs.h"
#include "platform/headset_log.h"
#include "platform/tick_rate.h"
#include "platform/frame_pacer.h"
#include "platform/log_writer.h"
#include "platform/made_ahead.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

static uint32_t g_clock = 0;
static uint32_t TestClock() { return g_clock; }

// ZeroTime 0x424068..: the step clamps, Pause / Resume keeping the clock's offset, the fixed step
static void TestZeroTime() {
  ZeroTime::SetClockSource(TestClock);
  g_clock = 5000;
  ZeroTime::Init();
  CHECK(ZeroTime::IsPaused() && ZeroTime::GetTimeMs() == 0 && ZeroTime::GetStepMs() == 100 && ZeroTime::Frame() == 0);
  ZeroTime::Resume();
  g_clock += 20;
  ZeroTime::Update();
  CHECK(ZeroTime::GetStepMs() == 20 && ZeroTime::GetTimeMs() == 20 && ZeroTime::Frame() == 1);
  CHECK(ZeroTime::GetStep() == 0.02f && ZeroTime::GetTime() == 0.02f);
  ZeroTime::Update();  // no time passed: 1 ms
  CHECK(ZeroTime::GetStepMs() == 1 && ZeroTime::GetTimeMs() == 21);
  g_clock += 500;  // above 100: 100
  ZeroTime::Update();
  CHECK(ZeroTime::GetStepMs() == 100 && ZeroTime::GetTimeMs() == 121);
  g_clock += 5000;  // above 1000: 30
  ZeroTime::Update();
  CHECK(ZeroTime::GetStepMs() == 30 && ZeroTime::GetTimeMs() == 151);
  // paused 10 s: the time stands; Resume puts back the 7 ms that had passed since the last Update before the pause,
  // so the first step after it is 7 + 20
  g_clock += 7;
  ZeroTime::Pause();
  g_clock += 10000;
  ZeroTime::Update();
  CHECK(ZeroTime::IsPaused() && ZeroTime::GetTimeMs() == 151);
  ZeroTime::Pause();
  ZeroTime::Resume();
  g_clock += 20;
  ZeroTime::Update();
  CHECK(!ZeroTime::IsPaused() && ZeroTime::GetTimeMs() == 151 + 27);
  // the fixed step (CReplayManager's replay / network game)
  ZeroTime::Update(66);
  CHECK(ZeroTime::GetStepMs() == 66 && ZeroTime::GetTimeMs() == 151 + 27 + 66);
  ZeroTime::Update(0);
  CHECK(ZeroTime::GetStepMs() == 0 && ZeroTime::GetStep() == 0.0f);
  ZeroTime::Start(1000);
  CHECK(ZeroTime::GetTimeMs() == 1000 && ZeroTime::GetStepMs() == 100);
  ZeroTime::SetClockSource(nullptr);
}

// The VBlank clock (MMI::VBlankClockMs, ZeroTime's default source): 20 ms per VBlank at 50 Hz, the NTSC 16 / 17 / 17
// at 60 Hz, continuous over a rate change; the presentation plan per rate.
static void TestVBlankRate() {
  MMI::ResetControllers();
  MMI::SetVBlankRate(50);
  CHECK(MMI::VBlankRate() == 50 && MMI::VBlankClockMs() == 0 && MMI::VBlankStepMs() == 20);
  for (int i = 0; i < 50; ++i) MMI::VSyncInterrupt();
  CHECK(MMI::VBlankClockMs() == 1000 && MMI::VBlankStepMs() == 20);
  MMI::SetVBlankRate(60);
  CHECK(MMI::VBlankRate() == 60 && MMI::VBlankClockMs() == 1000);
  uint32_t steps[6] = {};
  for (auto& st : steps) {
    MMI::VSyncInterrupt();
    st = MMI::VBlankStepMs();
  }
  CHECK(steps[0] == 16 && steps[1] == 17 && steps[2] == 17 && steps[3] == 16 && steps[4] == 17 && steps[5] == 17);
  for (int i = 0; i < 54; ++i) MMI::VSyncInterrupt();
  CHECK(MMI::VBlankClockMs() == 2000);  // 60 VBlanks = one second
  ZeroTime::Init();
  ZeroTime::Resume();
  ZeroTime::Start(0);
  MMI::VSyncInterrupt();
  ZeroTime::Update();
  CHECK(ZeroTime::GetStepMs() == 16);
  MMI::SetVBlankRate(30);
  CHECK(MMI::VBlankClockMs() == 2016);
  unsigned samples = 0;
  for (unsigned i = 1; i <= 30; ++i) {
    MMI::VSyncInterrupt();
    ZeroTime::Update();
    CHECK(MMI::VBlankStepMs() == (i % 3 ? 33u : 34u));
    CHECK(MMI::VBlankStepMs() <= fsw::maxTickMs);
    CHECK(ZeroTime::GetStepMs() == MMI::VBlankStepMs());
    CHECK(ZeroTime::GetTimeMs() == 16 + i * 1000 / 30);
    samples += 48 * MMI::VBlankStepMs();
  }
  CHECK(samples == 48000);
  MMI::SetVBlankRate(60);
  CHECK(MMI::VBlankClockMs() == 3016);
  MMI::VSyncInterrupt();
  CHECK(MMI::VBlankClockMs() == 3032);
  MMI::SetVBlankRate(7);  // anything else: 50
  CHECK(MMI::VBlankRate() == 50);
  MMI::ResetControllers();

  fsw::PresentationClock clock;
  for (int cap : {0, 30, 60, 144}) {
    int count = 0;
    for (int tick = 0; tick < 60; ++tick) {
      const auto plan = clock.tick(cap, 60);
      CHECK(plan.rate == 60 && plan.fraction == 1);
      count += plan.count;
    }
    CHECK(count == (cap == 30 ? 30 : 60));  // one picture per 60 Hz tick, no 50 / 60 cadence
  }
}

// High refresh presentation: which settings present between ticks, and one tick's presents
static void TestTickWindow() {
  using fsw::PresentRate;
  using fsw::PresentsBetweenTicks;
  CHECK(PresentRate(0, true, 144) == 144 && PresentRate(120, true, 144) == 120 && PresentRate(240, true, 144) == 144);
  CHECK(PresentRate(0, false, 144) == 0 && PresentRate(165, false, 60) == 165 && PresentRate(0, true, 0) == 60);
  // a 60 cap (and anything at or below the tick) keeps one picture per tick, whatever the display
  CHECK(!PresentsBetweenTicks(true, 60, true, 144, 60) && !PresentsBetweenTicks(true, 60, false, 0, 60));
  CHECK(!PresentsBetweenTicks(true, 30, true, 240, 60));
  // unlocked: the display's refresh with VSync (a 60 Hz display: as before), as fast as drawn without
  CHECK(!PresentsBetweenTicks(true, 0, true, 60, 60) && PresentsBetweenTicks(true, 0, true, 144, 60));
  CHECK(PresentsBetweenTicks(true, 0, false, 60, 60));
  // a cap above 60: its rate (VSync: at most the display's)
  CHECK(PresentsBetweenTicks(true, 120, false, 60, 60) && !PresentsBetweenTicks(true, 120, true, 60, 60));
  CHECK(PresentsBetweenTicks(true, 144, true, 144, 60) && PresentsBetweenTicks(true, 165, true, 240, 60));
  // smooth motion off: one picture per tick
  CHECK(!PresentsBetweenTicks(false, 0, true, 144, 60) && !PresentsBetweenTicks(false, 240, false, 0, 60));
  // PAL: the 60 cap keeps its 6 : 5 cadence; unlocked on a 60 Hz display presents between the 50 Hz ticks
  CHECK(!PresentsBetweenTicks(true, 60, true, 144, 50) && PresentsBetweenTicks(true, 0, true, 60, 50));
  // a 30 Hz co-op session on a 60 Hz machine: frames between the ticks at the machine's own frame rate (a 60 cap
  // included, smooth motion on or off); a cap at or below 30 stays one picture per tick
  CHECK(PresentsBetweenTicks(true, 60, true, 60, 30, 60) && PresentsBetweenTicks(false, 60, false, 0, 30, 60));
  CHECK(PresentsBetweenTicks(false, 0, true, 144, 30, 60) && PresentsBetweenTicks(true, 144, true, 144, 30, 50));
  CHECK(!PresentsBetweenTicks(true, 30, true, 60, 30, 60) && !PresentsBetweenTicks(true, 60, true, 30, 30, 60));
  CHECK(!PresentsBetweenTicks(true, 60, true, 144, 60, 60) && !PresentsBetweenTicks(false, 60, true, 60, 30, 30));

  // A tick from 10 s, due 1/60 s later: the blend is the time since the tick in ticks, clamped (never ahead)
  const double tick = 1.0 / 60, start = 10.0;
  fsw::TickWindow w;
  w.begin(start, start + tick, tick);
  CHECK(w.fraction(start) == 0 && std::fabs(w.fraction(start + tick / 4) - 0.25) < 1e-9);
  CHECK(w.fraction(start + 2 * tick) == 1 && w.fraction(start - 1) == 0);
  // the first present always; at 120 Hz with presents taking 2 ms: two per tick, the second ends before the tick
  CHECK(w.more(start + tick));
  const double slot = start + 0.002;
  w.presented(0.002);
  CHECK(w.presents() == 1 && w.more(slot + 1.0 / 120) && !w.more(start + tick - 0.001));
  w.presented(0.002);
  // the next tick: the measured cost carries over (a blocking swap keeps later presents out)
  w.begin(start + tick, start + 2 * tick, tick);
  CHECK(w.presents() == 0 && w.more(start + 2 * tick));
  for (int i = 0; i < 64; ++i) w.presented(1.0 / 60);
  CHECK(!w.more(start + tick + 0.001));
  // A headset's frames: shown every 1/72 s, the wait before each ends up to 3 ms unevenly. The motion's times step as
  // evenly as the display, never lie in the future, and go on from the new head start after a pause.
  fsw::HeadsetClock headset;
  double before = 0;
  for (int i = 0; i < 400; ++i) {
    const double shown = 5 + i / 72.0 + (i >= 200 ? 3.0 : 0), now = shown - 0.035 + 0.003 * ((i * 7) % 5) / 4;
    const double at = headset.frame(shown, now);
    CHECK(at <= now + 1e-12 && at > before && now - at < 0.0035);
    if (i > 5 && i != 200) CHECK(std::fabs(at - before - 1 / 72.0) < 0.0003);
    before = at;
  }
  // Capped frames have a presentation time independent of the CPU and
  // swapchain work. Include fractional ratios, PAL and a 30 Hz peer.
  fsw::PresentationSlots slots;
  for (int rate : {120, 144, 165, 240}) {
    for (int sim : {60, 50, 30}) {
      int count = 0;
      for (int i = 0; i < sim; ++i) {
        slots.begin(rate, sim);
        double elapsed = 0;
        while (double t = slots.take(elapsed)) {
          ++count;
          CHECK(t > 0 && t <= 1);
          CHECK(std::abs((i + t) * rate - count * sim) < 1e-9);
          elapsed = t;
        }
      }
      CHECK(count == rate);
    }
  }
  slots.begin(240, 60);
  CHECK(slots.take(.12) == .25);
  CHECK(slots.take(.32) == .50);
  CHECK(slots.take(.82) == 1);  // missed the third slot
  CHECK(!slots.take(1.01));
  slots.begin(240, 60);
  CHECK(slots.take(.01) == .25);  // no phase change after a miss
  slots.begin(240, 60);
  CHECK(slots.take(4) == 1 && !slots.take(4));  // a load
  slots.begin(144, 60);
  slots.begin(144, 60);  // skipped a tick
  CHECK(slots.take(0) == .25);
}

// FramePacer with catch-up: a late frame within the allowance keeps the schedule (returns at once, Lateness() set);
// without it (the default) the deadline is dropped as before and nothing is late.
static void TestPacerCatchUp() {
  using namespace std::chrono;
  using Clock = fsw::FramePacer::Clock;
  for (const bool catchUp : {false, true}) {
    fsw::FramePacer pacer;
    const auto allowance = catchUp ? duration_cast<Clock::duration>(milliseconds(250)) : Clock::duration::zero();
    pacer.Wait(100, false, 0, allowance);  // starts the schedule (10 ms)
    CHECK(pacer.Lateness() == Clock::duration::zero());
    std::this_thread::sleep_for(milliseconds(35));  // a slow frame: two and a half intervals
    const auto start = Clock::now();
    pacer.Wait(100, false, 0, allowance);
    CHECK(Clock::now() - start < milliseconds(5));  // late either way: no wait
    CHECK(catchUp ? pacer.Lateness() > milliseconds(10) : pacer.Lateness() == Clock::duration::zero());
    pacer.Wait(100, false, 0, allowance);
    // catching up: the next VBlank's deadline has passed too; dropped: a full interval from the late frame
    CHECK(catchUp ? pacer.Lateness() > Clock::duration::zero() : Clock::now() - start >= milliseconds(9));
  }
}

// The text of every thread in its own order, no wait for the disc in Add, nothing missing after Drain and Finish.
static void TestLogWriter() {
  using namespace std::chrono;
  static std::string out;
  static std::thread::id writer;
  static bool slow = true;
  static std::atomic<bool> stuck;
  fsw::LogWriter log([](const char* text, size_t length) {
    writer = std::this_thread::get_id();
    if (std::exchange(slow, false)) std::this_thread::sleep_for(milliseconds(300));
    while (stuck) std::this_thread::sleep_for(milliseconds(1));
    out.append(text, length);
  });
  const auto start = steady_clock::now();
  log.Add("a1 ", 3);
  std::thread other([&] { for (int i = 0; i < 50; ++i) log.Add("b", 1); });
  for (int i = 0; i < 50; ++i) log.Add("c", 1);
  log.Add(" a2", 3);
  CHECK(steady_clock::now() - start < milliseconds(250));
  other.join();
  log.Drain();
  CHECK(out.size() == 106 && out.starts_with("a1 ") && writer != std::this_thread::get_id());
  CHECK(std::count(out.begin(), out.end(), 'b') == 50 && std::count(out.begin(), out.end(), 'c') == 50);
  CHECK(out.rfind('c') < out.find(" a2"));
  stuck = true;
  log.Add("d", 1);
  log.DrainFor(milliseconds(20));  // (a card that doesn't answer keeps it no longer)
  stuck = false;
  log.DrainFor(minutes(1));
  CHECK(out.back() == 'd' && out.size() == 107);
  log.Finish();
  log.Add("e", 1);  // too late for the thread
  CHECK(out.back() == 'e' && writer == std::this_thread::get_id());
  log.Finish();
}

// A headset's eyes: full while its GPU keeps up, smaller at once when it does not, back in steps, still for an even load
static void TestEyeScale() {
  using fsw::vk::EyeScale;
  constexpr double period = 1000. / 72;
  // the time of a picture whose full size takes `full` ms
  const auto draw = [](EyeScale& eyes, double full, int frames) {
    for (int i = 0; i < frames; ++i) {
      const int at = eyes.percent();
      eyes.measured(full * (1 / 3. + at * at * 2 / 30000.), at, period);
      CHECK(at >= EyeScale::least && at <= EyeScale::full && at % EyeScale::step == 0);
    }
    return eyes.percent();
  };
  EyeScale eyes;
  CHECK(draw(eyes, period * .8, 200) == 100);
  CHECK(draw(eyes, period * 1.5, 1) == 100);  // one slow picture alone
  CHECK(draw(eyes, period * .8, 5) == 100);
  CHECK(draw(eyes, period * 1.0, 2) == 85);  // (.86 of the refresh: 1/3 + 2/3 x .85 x .85 = .815)
  CHECK(draw(eyes, period * 1.0, 1000) == 85);  // no swinging between two sizes
  CHECK(draw(eyes, period * 3, 2) == 75);
  CHECK(draw(eyes, period * 3, 100) == 75);
  const int calm = int(EyeScale::calmMs / period), next = int(EyeScale::nextMs / period);
  CHECK(draw(eyes, period * .5, calm / 2) == 75);
  CHECK(draw(eyes, period * .5, calm / 2 + 3) == 80);
  CHECK(draw(eyes, period * .5, 4 * next + 8) == 100);
  // a load that changes a little does not move it either
  int changes = 0;
  for (int i = 0, before = 100; i < 2000; ++i) {
    const int now = draw(eyes, period * (i / 20 % 2 ? .93 : .89), 1);
    changes += now != std::exchange(before, now);
  }
  CHECK(changes <= 2);
  eyes.measured(0, 100, period);  // without a measurement
  eyes.measured(20, 0, period);
  eyes.measured(20, 100, 0);
}

// What a headset session writes down for later, in the order in which it happened, and the file starts anew when it is full.
static void TestHeadsetLog() {
  using namespace fsw::vk;
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("fsw_headset_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  const fs::path file = dir / "logs" / "headset.csv", old = dir / "logs" / "headset-old.csv";
  const auto lines = [&] {
    std::vector<std::string> out;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) out.push_back(line);
    return out;
  };
  HeadsetLog log([] { return 492.; }, [] { return std::string("36.5,87,0"); });
  log.note("nobody has opened it");
  log.open(file, "a test");
  log.note("mission Chapter1_1");
  HeadsetCosts costs;
  for (int i = 0; i < 100; ++i) {
    costs.frame(i == 50 ? 33.3 : 11.1, 11.1, i == 50 ? 25 : 6, 3);
    costs.gpu.push_back(i == 50 ? 12.f : 8.f);
    ++costs.eyes[i < 50 ? 100 : 75];
  }
  log.row("world", 1234, costs.row(11.1), 1, 60);
  for (int i = 0; i < HeadsetLog::kStood + 20; ++i) log.stood(1300 + i, 4, 25, 6, 1);
  log.close();
  auto text = lines();
  CHECK(text.size() == size_t(3 + HeadsetLog::kStood));
  if (text.size() > 3) {
    CHECK(text[0].starts_with("# 20") && text[0].ends_with(", a test") && text[1] == "# mission Chapter1_1");
    CHECK(text[2].starts_with("world,") && text[2].find(",1234,90,88.3,2,102,33.3,6.19,6.00,25.00,3.00,8.04,8.00,12.00,88,75,1,60,") != std::string::npos);
    CHECK(text[2].ends_with(",60,492,36.5,87,0") || text[2].ends_with(",60,0,36.5,87,0"));
    CHECK(text[3].starts_with("stood,") && text[3].ends_with(",1300,4,25.0,6.0,1"));
  }
  log.open(file, "the same file goes on");
  log.close();
  CHECK(lines().size() == text.size() + 1 && !fs::exists(old));
  fs::resize_file(file, HeadsetLog::kMost + 1);
  log.open(file, "the next one");
  log.close();
  CHECK(lines().size() == 1 && fs::file_size(old) == HeadsetLog::kMost + 1);
  std::error_code ec;
  fs::remove_all(dir, ec);
}

// In the order of the list; one that is wanted earlier is taken, waited for or left to who wants it, never made twice.
static void TestMadeAhead() {
  using namespace std::chrono;
  std::mutex gate;
  std::vector<int> made;
  std::atomic<int> at = 0, ended = 0;
  const auto make = [&](int key) {
    at = key;
    std::lock_guard wait(gate);
    made.push_back(key);
    return key * 10;
  };
  fsw::MadeAhead<int, int> ahead;
  CHECK(!ahead.Take(1) && !ahead.Working());
  gate.lock();
  ahead.Start({1, 2, 3, 4}, 1, make, {}, [&] { ++ended; });
  while (at != 1) std::this_thread::sleep_for(milliseconds(1));
  CHECK(!ahead.Take(3));  // not yet begun: its taker makes it
  std::thread open([&] { std::this_thread::sleep_for(milliseconds(30)); gate.unlock(); });
  CHECK(ahead.Take(1) == 10);  // begun: waited for
  open.join();
  while (ahead.Working()) std::this_thread::sleep_for(milliseconds(1));
  CHECK((made == std::vector{1, 2, 4}) && ended == 1);
  CHECK(ahead.Take(4) == 40 && !ahead.Take(4));
  std::vector<std::pair<int, int>> ready;
  const auto collect = [&](int key, int thing) { ready.emplace_back(key, thing); };
  ahead.Collect(collect);
  CHECK((ready == std::vector<std::pair<int, int>>{{2, 20}}));
  // stopped at the first: that one is still made and stays, the rest is forgotten
  gate.lock();
  at = 0;
  ahead.Start({5, 6}, 1, make, {}, [&] { ++ended; });
  while (at != 5) std::this_thread::sleep_for(milliseconds(1));
  std::thread later([&] { std::this_thread::sleep_for(milliseconds(30)); gate.unlock(); });
  ahead.Stop();
  later.join();
  ready.clear();
  ahead.Collect(collect);
  CHECK((ready == std::vector<std::pair<int, int>>{{5, 50}}) && ended == 1 && !ahead.Working() && !ahead.Take(6));
  ahead.Start({}, 1, make, {}, [&] { ++ended; });
  while (ahead.Working()) std::this_thread::sleep_for(milliseconds(1));
  CHECK(ended == 2);
  // several threads: all of them at work at once, each thing made once, the end once and after the last
  std::vector<int> keys(200);
  for (int i = 0; i < 200; ++i) keys[size_t(i)] = i;
  std::atomic<int> count = 0, begun = 0, atOnce = 0, most = 0;
  ahead.Start(keys, 4, [&](int key) {
    const int now = ++atOnce;
    for (int m = most; now > m && !most.compare_exchange_weak(m, now);) {}
    if (key < 4) while (most < 4) std::this_thread::yield();
    ++count, --atOnce;
    return -key;
  }, [&] { ++begun; }, [&] { CHECK(count >= 199); ++ended; });
  CHECK(ahead.Take(150).value_or(-150) == -150);
  CHECK(ahead.Wait(milliseconds(20000)) && !ahead.Working() && ahead.Left() == 0);
  CHECK(ended == 3 && begun == 4 && most == 4 && count >= 199);
  ready.clear();
  ahead.Collect(collect);
  CHECK(ready.size() >= 198 && ready.size() <= 199);
  // (one thread for one thing)
  begun = 0;
  ahead.Start({7}, 8, [](int key) { return key; }, [&] { ++begun; });
  CHECK(ahead.Wait(milliseconds(20000)) && begun == 1);
}

// Many threads ask at once: one of them makes the object, all of them find it complete and in one place. Each function has its own.
struct Slow {
  int values[64];
  static inline std::atomic<int> made = 0;
  Slow() {
    ++made;
    for (int& v : values) std::this_thread::yield(), v = 7;
  }
};
static Slow& TheSlow() { return fsw::Once([]() -> auto& { static Slow one; return one; }); }
static int& FirstNumber() { return fsw::Once([]() -> auto& { static int n = 1; return n; }); }
static int& SecondNumber() { return fsw::Once([]() -> auto& { static int n = 2; return n; }); }
static const std::vector<int>& Fixed() { return fsw::Once([]() -> auto& { static const std::vector<int> list{3, 4}; return list; }); }
static void TestOnce() {
  std::atomic<int> ready = 0, bad = 0;
  std::vector<std::thread> threads;
  for (int i = 0; i < 8; ++i) threads.emplace_back([&] {
    for (++ready; ready < 8;) {}
    for (int k = 0; k < 1000; ++k)
      for (const Slow& one = TheSlow(); const int v : one.values) bad += v != 7;
  });
  for (std::thread& t : threads) t.join();
  CHECK(Slow::made == 1 && bad == 0 && &TheSlow() == &TheSlow());
  SecondNumber() = 5;
  CHECK(FirstNumber() == 1 && SecondNumber() == 5 && Fixed().size() == 2 && &Fixed() == &Fixed());
}

int main() {
  CHECK(fsw::VersionString() != nullptr && std::strlen(fsw::VersionString()) > 0);
  TestZeroTime();
  TestVBlankRate();
  TestTickWindow();
  TestPacerCatchUp();
  TestLogWriter();
  TestEyeScale();
  TestHeadsetLog();
  TestMadeAhead();
  TestOnce();
  if (g_failures == 0) std::puts("engine_tests: ok");
  return g_failures;
}
