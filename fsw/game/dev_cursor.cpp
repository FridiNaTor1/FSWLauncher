// FSW_DEV_CURSOR_JUMPS=N (development): as soon as the movement cursor is open, N places all round the team that somebody who stands there can
// see are pointed at one after the other, a quarter each 5, 10, 20 and 40 m from the last one. How many ticks later the cursor stands still, how far from the
// place, and what the tick costs. The same for a mouse that goes there in one tick, and in six. The game goes on as if nothing had been.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>
#include <tuple>
#include <vector>

#include "dev_switch.h"
#include "game/ai_cellmap.h"
#include "game/hud_cmd.h"
#include "game/movement_cursor.h"
#include "game/physics.h"

namespace fsw::game {
using scene::Vec3;

// Microseconds that the processor worked for this thread
static double Spent() {
    timespec t{};
#if defined(CLOCK_THREAD_CPUTIME_ID) && !defined(_WIN32)
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
#endif
    return double(t.tv_sec) * 1e6 + double(t.tv_nsec) * 1e-3;
}

void CMovementCursor::DevJumps() {
    static bool done = false;
    const char* count = fsw::DevSwitch("FSW_DEV_CURSOR_JUMPS");
    if (!count || done || state != kStateActive || mode != kModeMove || formOrient || !loc.cell) return;
    done = true;
    const auto was = std::tuple{loc, lastVisible, m_dragFrom, m_dragEnd, m_dragTarget, m_dragRest};
    std::mt19937 random(7);
    const auto any = [&](float a, float b) { return a + (b - a) * float(random() & 0xffffff) / float(0xffffff); };
    const Vec3 feet = GetSoldierPos(), eye = feet + Vec3{0, 1.6f, 0};
    constexpr float far[] = {5, 10, 20, 40};
    enum Way { Hand, Mouse, Sweep, Drawn, Ways };
    constexpr const char* names[] = {"hand", "mouse at once", "mouse in six ticks", "hand in 24 ticks"};
    struct Sum { int n = 0, there = 0, soon = 0, near = 0; float off = 0; int late = 0; double time = 0, worst = 0; } sums[Ways][4];
    Vec3 last = loc.pos;
    for (int i = 0; i < std::atoi(count); ++i) {
        const int band = i % 4;
        Vec3 to{}, normal;
        bool found = false;
        for (int tries = 0; tries < 400 && !found; ++tries) {
            const float a = any(0, 6.2831853f), d = far[band] * any(.8f, 1.2f);
            const Vec3 over{last.x + d * std::cos(a), feet.y + 3, last.z + d * std::sin(a)};
            if (std::hypot(over.x - feet.x, over.z - feet.z) > 45) continue;
            if (!CPhysicsManager::TraceLineNoDyn(over, over - Vec3{0, 8, 0}, &to, &normal, false) || normal.y < .7f) continue;
            const auto* cell = CAICellmap::Get()->GetCell(to);
            Vec3 hit;
            found = cell && !cell->IsBlocked() && !CPhysicsManager::TraceLineNoDyn(eye, to + Vec3{0, .1f, 0}, &hit, &normal, false);
        }
        if (!found) continue;
        const auto from = std::tuple{loc, lastVisible};
        LocationData best = loc;
        for (int way = 0; way < Ways; ++way) {
            std::tie(loc, lastVisible) = from;
            const Vec3 begin = loc.pos;
            m_dragFrom = {}, m_dragRest = -1, m_dragWent = false, m_dragPause = 0;
            std::vector<Vec3> at;
            double worst = 0, all = 0;
            for (int tick = 0; tick < 40; ++tick) {
                const double clock = Spent();
                if (way == Hand) UpdatePlace(to);
                else if (way == Mouse && !tick) AttemptMoveTo(to);
                else if (way == Sweep && tick < 6) AttemptMoveTo(begin + (to - begin) * (float(tick + 1) / 6));
                else if (way == Drawn) {
                    // (what the line meets on its way: walls, roofs, cars)
                    const Vec3 on = begin + (to - begin) * std::min(1.f, float(tick + 1) / 24);
                    Vec3 ground, n;
                    if (CPhysicsManager::TraceLineNoDyn({on.x, on.y + 3, on.z}, {on.x, on.y - 5, on.z}, &ground, &n, false)) UpdatePlace(ground);
                }
                const double us = Spent() - clock;
                all += us, worst = std::max(worst, us);
                at.push_back(loc.pos);
            }
            int still = 39;
            while (still && std::hypot(at[still - 1].x - at.back().x, at[still - 1].z - at.back().z) < .05f) --still;
            auto& s = sums[way][band];
            const float off = std::hypot(at.back().x - to.x, at.back().z - to.z);
            ++s.n, s.soon += still == 0, s.late = std::max(s.late, still + 1), s.there += off < .3f, s.near += off < 1.5f, s.off += off;
            s.time += all, s.worst = std::max(s.worst, worst);
            if (way == Hand) {
                best = loc;
                if (std::atoi(count) <= 40 || off > 5) std::fprintf(stderr, "cursor jump %d: %.0f m to %.1f %.1f %.1f, still after %d, %.2f m beside it\n", i, far[band], to.x, to.y, to.z, still + 1, off);
            }
        }
        loc = best;
        last = loc.pos;
    }
    for (int way = 0; way < Ways; ++way) for (int band = 0; band < 4; ++band)
        if (const auto& s = sums[way][band]; s.n)
            std::fprintf(stderr, "cursor jumps of %2.0f m, %s: %d, there %d%% (within 1.5 m %d%%, mean %.2f m off), in the first tick %d%%, at the latest in tick %d; %.0f us a jump, worst tick %.0f us\n",
                       far[band], names[way], s.n, 100 * s.there / s.n, 100 * s.near / s.n, s.off / s.n, 100 * s.soon / s.n, s.late, s.time / s.n, s.worst);
    std::tie(loc, lastVisible, m_dragFrom, m_dragEnd, m_dragTarget, m_dragRest) = was;
}
}  // namespace fsw::game
