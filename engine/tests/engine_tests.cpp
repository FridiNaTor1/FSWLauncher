// Minimal test runner for engine code: each check prints and counts failures; exit code = failures.
#include <cstdio>
#include <cmath>
#include <cstring>
#include "version.h"
#include "zero/zero_time.h"
#include "mmi/controller.h"
#include "platform/tick_rate.h"
#include "platform/frame_pacer.h"
#include <thread>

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

int main() {
  CHECK(fsw::VersionString() != nullptr && std::strlen(fsw::VersionString()) > 0);
  TestZeroTime();
  TestVBlankRate();
  TestTickWindow();
  TestPacerCatchUp();
  if (g_failures == 0) std::puts("engine_tests: ok");
  return g_failures;
}
