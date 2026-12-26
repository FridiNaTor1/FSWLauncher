#pragma once
// Copied from SafeHouse (platform/frame_pacer.h, MIT, same author); namespace renamed. The fsw runtime paces its
// frames to the game's VBlank rate (PAL: 50 per second, NTSC: 60) with it.
// The frame-rate cap's pacer (Sly1-Release main.cpp's FramePacer, shared for Sly2-Release): waits until the frame's
// deadline with a coarse sleep and a short precise finish.
//
// - Windows: a high-resolution waitable timer (Windows 10 1803+; older: timeBeginPeriod(1), link winmm). A plain
//   std::this_thread::sleep_for rounds up to the system timer period (15.6 ms by default), so a frame with time to
//   spare (standing still: less work) overslept its deadline while a busier one (moving) did not sleep at all and
//   kept the rate: the frame rate was lower standing than moving.
// - Linux: the timer slack set to 1 ns (the default 50 us delays the final short sleep past the deadline).
// - A deep idle state's wake-up lateness is measured and the coarse sleep ends that much earlier.
// - With VSync gating at the cap (fSwapPacesFrames), the timer runs 1 % fast so only the swap gates: two gates at
//   nearly equal rates drift against each other and drop a vblank now and then. If the timer still has to wait on
//   every frame the swap is not pacing (a clamped interval, a driver override, a minimized window): exact pacing
//   until the swap configuration changes (swapGeneration).
// - A missed deadline is dropped: the next frame is one interval from now (no catch-up burst), unless the caller
//   allows catching up (`catchUp`, fsw): then a deadline missed by less than that keeps the schedule and Wait returns
//   at once, so a simulation that fell behind runs its next ticks back to back (Lateness() says by how much).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <timeapi.h>  // (timeBeginPeriod / timeEndPeriod; link winmm)
#include "platform/windows_clean.h"
#elif defined(__linux__)
#include <sys/prctl.h>
#endif

namespace fsw {

// The simulation runs once per call, at `simRate` (the VBlank rate: 50 PAL, 60 NTSC). For a 50 Hz simulation on a
// 60 Hz cap, six presentation slots span five ticks; the extra slot finishes a pose without advancing the game. At
// 60 Hz with a 60 Hz (or no) cap every tick is presented once: no 50/60 judder.
struct Presentation {
    int count = 1;
    int rate = 50;
    float fraction = 1;
};

class PresentationClock {
public:
    Presentation tick(int cap, int simRate = 50) {
        if (cap != m_cap || simRate != m_rate) {
            m_cap = cap;
            m_rate = simRate;
            m_credit = 0;
        }
        if (simRate == 50 && cap == 60) {
            m_credit = (m_credit + 10) % 50;
            return {m_credit == 0 ? 2 : 1, 60, float(m_credit ? 60 - m_credit : 10) / 60};
        }
        if (cap <= 0 || cap >= simRate) return {1, simRate, 1};
        m_credit += cap;
        const int count = m_credit / simRate;
        m_credit %= simRate;
        return {count, simRate, 1};
    }

private:
    int m_cap = 0, m_rate = 50, m_credit = 0;
};

// High refresh presentation (QoL, owner 2026-12-17). The simulation keeps its fixed tick (one MMI::WaitVSync, input
// poll, sound frame and game update per VBlank of MMI::VBlankRate); the display may show more frames than that. Each
// extra frame blends the last two simulated states at the time since the newest tick began, so it shows a moment
// between them: at most one tick behind the newest state, never ahead of it (no extrapolation), never faster or
// slower game time.
//
// The display's frame rate: with VSync the display's refresh, below the cap if one is set; without VSync the cap;
// 0 = as fast as the frames are drawn. An unknown refresh counts as 60.
inline int PresentRate(int cap, bool vsync, int refresh) {
    if (!vsync) return cap > 0 ? cap : 0;
    const int display = refresh > 0 ? refresh : 60;
    return cap > 0 ? std::min(cap, display) : display;
}
// Whether to present between ticks: smooth motion on and a frame rate above the simulation's. A cap of 60 or below
// keeps PresentationClock (one picture per 60 Hz tick, PAL's 6 : 5 cadence on a 60 cap) unchanged.
// `ownRate`: the machine's own tick rate when a co-op session runs it at a lower one (a session with a Vita runs at
// 30 Hz, fsw/network/compat.h). Then the frames between ticks are always drawn (blended) whenever the frame rate is
// above the tick rate, smooth motion on or off and at any cap (60 included): the machine keeps drawing at its own
// frame rate, only the ticks (input and turn-queue polling) follow the session.
inline bool PresentsBetweenTicks(bool smooth, int cap, bool vsync, int refresh, int simRate, int ownRate = 0) {
    if (ownRate > simRate) {
        const int rate = PresentRate(cap, vsync, refresh);
        return rate == 0 || rate > simRate;
    }
    if (!smooth || (cap > 0 && cap <= std::max(simRate, 60))) return false;
    const int rate = PresentRate(cap, vsync, refresh);
    return rate == 0 || rate > simRate;
}

// Sample the two poses at the display deadlines, independent of how long the update,
// acquire and recording took. A slot advances by simRate / rate ticks. Carry the
// exact remainder across tick boundaries (e.g. 144 Hz over 60 Hz), even on a skip.
class PresentationSlots {
public:
    // rate > simRate > 0
    void begin(int rate, int simRate) {
        if (rate != m_rate || simRate != m_step) {
            m_rate = rate;
            m_step = simRate;
            m_credit = 0;
        }
        m_taken = false;
        m_next = m_step - m_credit;
        m_credit = (m_credit + rate) % m_step;
    }

    // First slot still ahead of us, or the newest pose if the whole tick ran
    // late. Never burst through expired slots to catch up after a stall.
    double take(double elapsedTicks) {
        while (m_next <= m_rate && m_next <= elapsedTicks * m_rate) m_next += m_step;
        if (m_next > m_rate) {
            if (m_taken) return 0;
            m_taken = true;
            return 1;
        }
        const double fraction = double(m_next) / m_rate;
        m_next += m_step;
        m_taken = true;
        return fraction;
    }

private:
    int m_rate = 0, m_step = 0, m_credit = 0, m_next = 0;
    bool m_taken = false;
};

// One tick's presentation window: the presents from the end of the tick's game update until the next tick is due.
// Times in seconds of one steady clock.
class TickWindow {
public:
    // `start`: when the tick began (the previous VBlank wait returned), `due`: when the next one begins
    void begin(double start, double due, double tickSeconds) {
        m_start = start;
        m_due = due;
        m_tick = tickSeconds > 0 ? tickSeconds : 1.0 / 60;
        m_presents = 0;
    }
    // The blend of a present at `now`: 0 = the previous state, 1 = the newest (clamped: a slow tick holds the newest)
    double fraction(double now) const { return std::clamp((now - m_start) / m_tick, 0.0, 1.0); }
    // Another present at `next` before the tick is due? The first one always (every tick reaches the screen, as
    // before); later ones only when one more present (its measured time, a blocking swap included) ends before the
    // tick is due, so the presents never push the next tick back.
    bool more(double next) const { return m_presents == 0 || next + m_cost <= m_due; }
    // A present finished; `seconds` it took (smoothed: one slow frame does not stop the next window's presents)
    void presented(double seconds) {
        ++m_presents;
        if (seconds > 0) m_cost = m_cost > 0 ? m_cost + (seconds - m_cost) * 0.125 : seconds;
    }
    int presents() const { return m_presents; }
    double due() const { return m_due; }

private:
    double m_start = 0, m_due = 0, m_tick = 1.0 / 60, m_cost = 0;
    int m_presents = 0;
};

// A headset says when it will show the frame it asks for, in even steps of its display period; the moment that the work
// for the frame can begin varies. The game's motion is drawn for the shown time less the usual head start, so it is as
// even as the display. Times in seconds of one steady clock.
class HeadsetClock {
public:
    // `shown`: the predicted display time, `now`: when the wait for the frame ended. The frame's time, never after `now`.
    double frame(double shown, double now) {
        // the longest head start of late, slowly forgotten; a new one after a pause
        const double ahead = shown - now;
        if (!(std::abs(ahead - m_ahead) < 0.1)) m_ahead = ahead;
        else m_ahead = std::max(ahead, m_ahead + (ahead - m_ahead) * 0.02);
        return shown - m_ahead;
    }

private:
    double m_ahead = 1e9;
};

class FramePacer
{
public:
    using Clock = std::chrono::steady_clock;

    FramePacer() : m_deadline(Clock::now())
    {
#ifdef _WIN32
        // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION (0x2), by value for SDKs that predate the name
        m_timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2, TIMER_MODIFY_STATE | SYNCHRONIZE);
        if (m_timer == nullptr)
        {
            m_timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_MODIFY_STATE | SYNCHRONIZE);
            m_fTimerPeriodRaised = timeBeginPeriod(1) == 0u;
            m_minCoarseMargin = std::chrono::milliseconds(2);
        }
#elif defined(__linux__)
        prctl(PR_SET_TIMERSLACK, 1UL, 0UL, 0UL, 0UL);
#endif
    }
    ~FramePacer()
    {
#ifdef _WIN32
        if (m_timer != nullptr) CloseHandle(m_timer);
        if (m_fTimerPeriodRaised) timeEndPeriod(1);
#endif
    }
    FramePacer(const FramePacer&) = delete;
    FramePacer& operator=(const FramePacer&) = delete;

    // frameRate: the cap (> 0). fSwapPacesFrames: VSync should block each swap at that rate. swapGeneration: changes
    // whenever the swap configuration changes.
    void Wait(int frameRate, bool fSwapPacesFrames = false, unsigned swapGeneration = 0,
              Clock::duration catchUp = Clock::duration::zero())
    {
        if (Step(frameRate, fSwapPacesFrames, swapGeneration, catchUp)) SleepUntil(m_deadline);
    }
    // The same without the wait, for a caller that another clock paces. True: the new deadline is still ahead.
    bool Step(int frameRate, bool fSwapPacesFrames = false, unsigned swapGeneration = 0,
              Clock::duration catchUp = Clock::duration::zero())
    {
        m_lateness = Clock::duration::zero();
        if (m_frameRate != frameRate)
        {
            m_frameRate = frameRate;
            m_deadline = Clock::now();
        }
        if (m_swapGeneration != swapGeneration)
        {
            m_swapGeneration = swapGeneration;
            m_fSwapNotPacing = false;
            m_waitStreak = 0;
        }
        const bool fLenient = fSwapPacesFrames && !m_fSwapNotPacing;
        double frameSeconds = 1.0 / double(std::max(frameRate, 1));
        if (fLenient) frameSeconds *= 0.99;
        m_deadline += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(frameSeconds));
        const auto now = Clock::now();
        if (now >= m_deadline)
        {
            if (now - m_deadline < catchUp)
            {
                m_lateness = now - m_deadline;
                return false;
            }
            m_deadline = now;
            m_waitStreak = 0;
            return false;
        }
        if (fLenient && ++m_waitStreak >= 30) m_fSwapNotPacing = true;
        return true;
    }

    // Waits until `deadline` the same precise way, outside the frame-rate schedule (a caller's own time grid)
    void WaitUntil(Clock::time_point deadline)
    {
        if (Clock::now() < deadline) SleepUntil(deadline);
    }

    // After a long stall (a level load): the next frame is one interval from now, with no catch-up.
    void Resync() { m_deadline = Clock::now(); }

    // How late the last Wait returned against the schedule (zero when it waited or dropped the deadline).
    Clock::duration Lateness() const { return m_lateness; }

    // The deadline the next Wait(frameRate, fSwapPacesFrames) aims at (now when the rate changes)
    Clock::time_point Upcoming(int frameRate, bool fSwapPacesFrames = false) const
    {
        if (m_frameRate != frameRate) return Clock::now();
        double frameSeconds = 1.0 / double(std::max(frameRate, 1));
        if (fSwapPacesFrames && !m_fSwapNotPacing) frameSeconds *= 0.99;
        return m_deadline + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(frameSeconds));
    }

private:
    void SleepUntil(Clock::time_point deadline)
    {
        const auto now = Clock::now();
        const auto coarseDeadline = deadline - m_minCoarseMargin - (std::min)(m_wakeLateness, kMaxWakeLateness);
        if (now < coarseDeadline)
        {
#ifdef _WIN32
            if (m_timer != nullptr)
            {
                const auto wait100ns =
                    std::chrono::duration_cast<std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>>(coarseDeadline - now).count();
                LARGE_INTEGER dueTime{};
                dueTime.QuadPart = -(std::max<LONGLONG>)(1, wait100ns);
                if (SetWaitableTimer(m_timer, &dueTime, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(m_timer, INFINITE);
                else std::this_thread::sleep_until(coarseDeadline);
            }
            else std::this_thread::sleep_until(coarseDeadline);
#else
            std::this_thread::sleep_until(coarseDeadline);
#endif
            // (decays by 1/64 a frame: about a second at 60 FPS)
            const auto lateness = Clock::now() - coarseDeadline;
            m_wakeLateness = (std::max)(lateness, m_wakeLateness - m_wakeLateness / 64);
        }
#ifdef _WIN32
        // (SwitchToThread lets the driver and audio threads run; it returns at once when nothing else is ready)
        while (Clock::now() < deadline - kSpinMargin) SwitchToThread();
#else
        // (too short for the idle governor to pick a deep state: wakes within microseconds)
        if (Clock::now() < deadline - kSpinMargin) std::this_thread::sleep_until(deadline - kSpinMargin);
#endif
        while (Clock::now() < deadline)
        {
#if defined(_WIN32)
            YieldProcessor();
#elif defined(__x86_64__) || defined(__i386__)
            __builtin_ia32_pause();
#else
            std::this_thread::yield();
#endif
        }
    }

    static constexpr Clock::duration kSpinMargin = std::chrono::microseconds(50);
    static constexpr Clock::duration kMaxWakeLateness = std::chrono::microseconds(1500);
#ifdef _WIN32
    HANDLE m_timer = nullptr;
    bool m_fTimerPeriodRaised = false;
    Clock::duration m_minCoarseMargin = std::chrono::microseconds(250);
#else
    Clock::duration m_minCoarseMargin = std::chrono::microseconds(200);
#endif
    Clock::duration m_wakeLateness = Clock::duration::zero();
    Clock::time_point m_deadline;
    Clock::duration m_lateness = Clock::duration::zero();
    int m_frameRate = 0;
    int m_waitStreak = 0;
    unsigned m_swapGeneration = 0;
    bool m_fSwapNotPacing = false;
};

} // namespace fsw
