// The AI's navigation and orders (fsw/game/ai_cellmap.cpp, ...):
//   ai_tests                 unit tests on synthetic cells (ContainsPoint's winding, GetCell, FreeCircleFromClosedEdges)
//   ai_tests --cells F       Train1's level.cell through CAICellmap::Load + Setup against the original's cellmap in
//                            EE RAM (tools/pcsx2/cellcap.py from mout1_start): F is either that text or its digest
//                            (counts + FNV-1a 64 of each section; the coordinates themselves stay out of the repo)
//   ai_tests --tuning F      Train1's ai.ini / ui.ini through CAITuning::Setup / UIConfig::Read against the original's
//                            values in EE RAM (tools/pcsx2/tuningcap.py from mout1_start), F as above
//                            (both: FSW_TEST_INSTALL, else 77)
//   ai_tests --cursortrace F the movement cursor against PCSX2 (tools/pcsx2/cursortrace.py from mout1_start): every
//                            tick of F with the cursor on starts from the original's cursor of the tick before and
//                            gets that tick's camera, stick, viewed soldier and dt; CMovementCursor::HandleAxes + Step
//                            must give the original's position, type, validity, off screen side and last visible
//                            point (FSW_TEST_INSTALL, else 77)
//   ai_tests --orders F      Alpha's move order against PCSX2 (tools/pcsx2/ordercap.py from mout1_start, digested
//                            into F): the cursor's position through CHUDCmd::SendCommandOrder must give the original's
//                            CAITeamMoveFormationAction position; then CAIManager::Update + the objects' Update at
//                            50 Hz: the soldiers must start in the original's order 0.5 s apart with the original's
//                            two-point paths, and stop at the original's places (FSW_TEST_INSTALL, else 77)
//   ai_tests --threats F     one MOUT 2 reference frame (combatcap.py --threats) with opponent actors 16 and 24 active.
//                            Uses the captured feet, head and scan inputs with the installed world's collision.
//   ai_tests --route LOG F   the log of tools/routes/mout1_move.route (FSW_DEV_TRACE lines) against the PCSX2
//                            checkpoints F (tools/pcsx2/ordercap.py --abs): the cursor, the order's position, the
//                            soldiers standing before it, their paths in the original's order and gaps, their
//                            positions k ticks into their moves and where they stop; for
//                            tools/routes/mout1_reorient.route the reorient's direction and the soldiers' facings;
//                            for mout1_soldier.route the HUD's states and selected soldiers
//                            Tolerances (the known differences, notes/PROGRESS.md orders): the cursor 0.3 (free running
//                            on the port's 20 ms ticks against the original's 17..26 ms), the paths 0.3 (the cursor, and
//                            FitToEdge's 0.9 / 1.7 slots from the EE FPU's truncating sums), the moves 0.6 and the stops
//                            0.3 (those paths; CalculateFacingAtEdge's slot facings and the lesson's kneeling soldiers
//                            (SetIdlePosture) are stand-ins)
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <atomic>
#include <chrono>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "interface/crc.h"
#include "game/cinematic.h"
#include "game/ai_fire.h"
#include "game/vr_warning.h"
#include "game/ai_voice.h"
#include "game/ai_los.h"
#include "game/rules_manager.h"
#include "game/hud_config.h"
#include "game/target_cursor.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/ai.h"
#include "game/ai_tuning.h"
#include "game/hud_cmd.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "game/physics.h"
#include "game/ui_config.h"
#include "game/weapon.h"
#include "game/mission.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/mission_load.h"
#include "main/pakview.h"
#include "main/settings.h"
#include "mmi/system.h"
#include "script/training.h"
#include "managers/random_manager.h"
#include "zero/random.h"

using namespace fsw;
using namespace fsw::game;
using scene::Vec3;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

static bool Near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }

// ---- a level.cell image: cells as polygons; neighbours found by shared reversed edges
struct TestCell {
    std::vector<std::pair<float, float>> pts;
    float plane = 0;
    uint32_t flags = 0;
};

static void put32(std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
static void put16(std::vector<uint8_t>& b, int16_t v) {
    b.push_back(uint8_t(v));
    b.push_back(uint8_t(uint16_t(v) >> 8));
}
static void putf(std::vector<uint8_t>& b, float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    put32(b, u);
}

static std::vector<uint8_t> MakeCellFile(const std::vector<TestCell>& cells, const std::vector<uint16_t>& bits = {},
                                         const std::vector<float>& parms = {}) {
    std::vector<uint8_t> b;
    put32(b, 0x43454c4cu);
    int edges = 0;
    for (const TestCell& c : cells) edges += int(c.pts.size());
    put16(b, int16_t(cells.size()));
    put16(b, int16_t(edges));
    for (size_t i = 0; i < cells.size(); ++i) {
        char name[0x20] = {};
        std::snprintf(name, sizeof name, "cell%zu", i);
        b.insert(b.end(), name, name + 0x20);
        put32(b, 0);
        put32(b, cells[i].flags);
        putf(b, cells[i].plane);
    }
    int e = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
        const TestCell& c = cells[i];
        put16(b, int16_t(c.pts.size()));
        for (size_t k = 0; k < c.pts.size(); ++k, ++e) {
            const auto a = c.pts[k], z = c.pts[(k + 1) % c.pts.size()];
            int other = -1;
            for (size_t j = 0; j < cells.size() && other < 0; ++j) {
                if (j == i) continue;
                const auto& o = cells[j].pts;
                for (size_t m = 0; m < o.size(); ++m)
                    if (o[m] == z && o[(m + 1) % o.size()] == a) other = int(j);
            }
            put32(b, 0);
            put16(b, int16_t(other));
            put32(b, size_t(e) < bits.size() ? bits[size_t(e)] : 0);
            putf(b, size_t(e) < parms.size() ? parms[size_t(e)] : 0.0f);
            putf(b, a.first);
            putf(b, a.second);
            putf(b, z.first);
            putf(b, z.second);
        }
    }
    return b;
}

static void testCells() {
    // two unit squares side by side, x 0..1 and 1..2, z 0..1; inside = (p - v1) . (-(dz), dx) >= 0 for every edge:
    // counter-clockwise with x right and z up, as the level's cells are
    std::vector<TestCell> cells(2);
    cells[0].pts = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    cells[1].pts = {{1, 0}, {2, 0}, {2, 1}, {1, 1}};
    const std::vector<uint8_t> file = MakeCellFile(cells);
    CAICellmap* m = CAICellmap::Get();
    CHECK(m->Load(file.data(), file.size()) == 0);
    m->Setup();
    CHECK(m->CellList().size() == 2 && m->CellList()[0]->id == 1);  // head first
    const CAICell* c0 = m->Cells()[0].get();
    const CAICell* c1 = m->Cells()[1].get();
    CHECK(c0->edges[1]->other == c1 && c0->edges[1]->otherIndex == 3 && c1->edges[3]->otherIndex == 1);
    CHECK(c0->edges[0]->other == nullptr && c0->edges[0]->otherIndex == 0xff);
    const Vec3 portal{.9f, 0, .5f};
    CHECK(!m->BlockEdge({-2, 0, 0}, true));
    CHECK(m->BlockEdge(portal, true));
    CHECK(c0->edges[1]->typeBits == 0x208 && !c0->IsBlocked());
    CHECK(c1->IsBlocked() && c1->IsGraphDirty() && !c1->edges[3]->typeBits);
    CHECK(m->BlockEdge(portal, false));
    CHECK(!c0->edges[1]->typeBits && !c1->IsBlocked());
    // TraceWall charges the trip to the shared vertex offset toward
    // the cell, including across the open portal between both squares.
    auto& snap = CAITuning::Get()->formationEdgeselectionsnapdistance;
    const float priorSnap = snap;
    snap = 0.125f;
    auto* south = c0->edges[0];
    auto* next = c1->edges[0];
    const Vec3 start{0.5f, 0, 0.125f};
    // PAL IsSingleFile 0x2525b8, same edge and half a metre off the line.
    {
        CSoldier bodies[2];
        CAISoldier members[2];
        CAITeam team;
        for (int i = 0; i < 2; ++i) {
            members[i].human = &bodies[i];
            members[i].body = &bodies[i];
            team.AddSoldier(members[i], i == 0);
            members[i].cacheEdge = south;
        }
        bodies[0].curPos = {};
        bodies[1].curPos = {0, 0, 0.5f};
        CHECK(team.InWallFormation());
        bodies[1].curPos.y = 0.00018f;
        CHECK(team.InWallFormation());
        bodies[1].curPos.y = 0.00025f;
        CHECK(!team.InWallFormation());
        bodies[1].curPos.y = 0;
        members[1].cacheEdge = nullptr;
        CHECK(!team.InWallFormation());
    }
    CHECK(!m->TraceWall(nullptr, start, next, 10));
    CHECK(m->TraceWall(south, start, south, 0));
    bool towardV2 = false;
    CHECK(m->TraceWall(south, start, south, 0, south->v2, &towardV2) && towardV2);
    CHECK(m->TraceWall(south, start, south, 0, start, &towardV2) && !towardV2);
    CHECK(m->TraceWall(south, start, next, 10, {}, &towardV2) && towardV2);
    CHECK(m->TraceWall(next, {1.5f, 0, 0.125f}, south, 10, {}, &towardV2) && !towardV2);
    CHECK(m->TraceWall(south, start, next, 0.5f));
    CHECK(!m->TraceWall(south, start, next, 0.49f));
    CHECK(m->TraceWall(next, {1.5f, 0, 0.125f}, south, 0.5f));
    CHECK(m->TraceWall(south, start, c0->edges[3], 0.375f));
    CHECK(!m->TraceWall(south, start, c0->edges[3], 0.37f));
    next->dynamic = true;
    CHECK(!m->TraceWall(south, start, next, 10) && m->TraceWall(next, start, next, 0));
    next->dynamic = false;
    next->typeBits = 0x200;
    CHECK(!m->TraceWall(south, start, next, 10));
    next->typeBits = 0;
    snap = priorSnap;
    CHECK(c0->ContainsPoint({0.5f, 0, 0.5f}, true, nullptr));
    CHECK(!c0->ContainsPoint({1.5f, 0, 0.5f}, true, nullptr));
    CHECK(!c0->ContainsPoint({0.5f, 2.5f, 0.5f}, true, nullptr));  // the plane's 2 m
    CHECK(m->GetCell({1.5f, 0, 0.5f}) == c1);
    CHECK(m->GetCell({0.5f, 0, 0.5f}) == c0);
    CHECK(m->GetCell({3.0f, 0, 0.5f}) == nullptr);
    Vec3 lo, hi;
    m->GetBounds(&lo, &hi);  // symmetric around the origin
    CHECK(lo.x == -2 && hi.x == 2 && lo.z == -1 && hi.z == 1);
    CHECK(m->LevelWidth() == 4 && m->LevelHeight() == 2);
    CHECK(Near(c1->GetPos().x, 1.5f) && Near(c1->GetPos().z, 0.5f));

    // the circle pushed out of the walls: r 0.3 at (0.1, 0.5) -> x 0.3 (the left wall (x 0) closed; the walls at z 0
    // and 1 are near (r + 0.2) but not touched: no push); the shared edge is open
    CAICellmap::Normals n;
    Vec3 out;
    CHECK(m->FreeCircleFromClosedEdges({0.1f, 0, 0.5f}, 0.3f, &out, nullptr, &n, true, true));
    CHECK(Near(out.x, 0.3f) && Near(out.z, 0.5f) && n.count == 1);
    // a corner: (0.1, 0.1) -> (0.3, 0.3), two pushes
    n = {};
    CHECK(m->FreeCircleFromClosedEdges({0.1f, 0, 0.1f}, 0.3f, &out, nullptr, &n, true, true));
    CHECK(Near(out.x, 0.3f) && Near(out.z, 0.3f) && n.count == 2);
    // across the open edge into cell 1 and against its far wall: (1.9, 0.5) -> (1.7, 0.5)
    n = {};
    CHECK(m->FreeCircleFromClosedEdges({1.9f, 0, 0.5f}, 0.3f, &out, nullptr, &n, true, true));
    CHECK(Near(out.x, 1.7f) && n.count == 1);
    // outside every cell: false
    n = {};
    CHECK(!m->FreeCircleFromClosedEdges({5, 0, 5}, 0.5f, &out, nullptr, &n, true, true));
    // an edge with typeBits 0x100 (not collidable unless `any`)
    std::vector<uint16_t> bits(8, 0);
    bits[3] = 0x100;  // cell 0's x = 0 edge
    const std::vector<uint8_t> file2 = MakeCellFile(cells, bits);
    CHECK(m->Load(file2.data(), file2.size()) == 0);
    m->Setup();
    n = {};
    CHECK(m->FreeCircleFromClosedEdges({0.2f, 0, 0.5f}, 0.3f, &out, nullptr, &n, false, true));
    CHECK(Near(out.x, 0.2f) && n.count == 0);
    m->Reset();
}

static void testMoveCellEdges() {
    // A central cell with four traversable neighbours has no closed edge.
    // GetEdgeDataNearPoint 0x285d00 still succeeds and reports open ground.
    auto& map = *CAICellmap::Get();
    const auto floor = MakeCellFile({
        {{{0, 0}, {8, 0}, {8, 8}, {0, 8}}},
        {{{0, -8}, {8, -8}, {8, 0}, {0, 0}}},
        {{{8, 0}, {16, 0}, {16, 8}, {8, 8}}},
        {{{0, 8}, {8, 8}, {8, 16}, {0, 16}}},
        {{{-8, 0}, {0, 0}, {0, 8}, {-8, 8}}},
    });
    CHECK(map.Load(floor.data(), floor.size()) == 0);
    map.Setup();
    const Vec3 point{4, 0, 4};
    auto* cell = map.Cells().front().get();
    CHECK(map.GetCell(point) == cell);
    CAICellmap::EdgeData data;
    CHECK(map.GetEdgeDataNearPoint(point, nullptr, nullptr, &data));
    CHECK(!data.edge && data.code == CAICellmap::kPosOpen);

    CAITeam team;
    CSoldier body;
    body.lodPos = {1, 0, 2};
    CAISoldier leader;
    leader.body = &body;
    leader.role = 4;
    team.flags200 |= 4;
    team.leader = &leader;
    team.soldiers = {&leader};
    CAIManager::ActionData order;
    order.pos = point;
    CAIFormation preview;
    auto& ai = *CAIManager::Get();
    CHECK(ai.SetupAction(&team, &order, &preview));
    CHECK(order.posCode == CAICellmap::kPosOpen && !order.edge);

    // Same change as the PAL probe: zero the static count (+0x4c) with the
    // full list intact. SetupAction 0x29bf60 rejects the order before snapping.
    cell->edges.clear();
    CHECK(map.GetCell(point) == cell);
    CHECK(!map.GetEdgeDataNearPoint(point, nullptr, nullptr, &data));
    order = {};
    order.pos = point;
    CHECK(!ai.SetupAction(&team, &order));
    CHECK(!ai.SetupAction(&team, &order, &preview));
    map.Reset();
}

static void testDepartureOrder() {
    // Lesson 5 west passage. Hold the second target fixed and vary only
    // the previous landing (native replay, then PAL tick 14400).
    CSoldier bodies[2];
    CAISoldier members[2];
    CAITeam team;
    for (int i = 0; i < 2; ++i) {
        members[i].body = members[i].human = &bodies[i];
        team.AddSoldier(members[i], i == 0);
        members[i].slot = uint16_t(i);
    }
    CAITeamAvoider avoider;
    auto checkDeparture = [&](Vec3 leader, Vec3 partner, int first) {
        bodies[0].curPos = leader;
        bodies[1].curPos = partner;
        avoider.Setup(&team, {-35.326f, 1, 138.123f}, CAIFormation{}, nullptr);
        CHECK(avoider.ClearToMove(&members[first]));
        CHECK(!avoider.ClearToMove(&members[1 - first]));
        avoider.Update(0.5f);
        CHECK(avoider.ClearToMove(&members[1 - first]));
    };
    checkDeparture({-16.541f, 1, 140.045f}, {-16.879f, 1, 141.419f}, 1);
    checkDeparture({-16.846f, 0.613f, 141.061f}, {-17.005f, 1.053f, 142.466f}, 0);
}

static void testFormationOrientation() {
    // Kilo zone 3, L3 toggled at a stationary cursor, ticks 8519, 8591 and 8634.
    CMovementCursor c;
    c.state = CMovementCursor::kStateActive;
    c.formOrient = true;
    c.loc.pos = {-85.978f, -0.032f, 122.767f};
    c.camRow2 = {0.031f, 0, 1};
    c.HandleAxes(-0.5f, 0.5f, 0);
    CHECK(!c.formOrientSet);
    auto check = [&](float cameraX, float cameraZ, int x, int y, float fx, float fz) {
        c.camWorld.m[3][0] = cameraX;
        c.camWorld.m[3][2] = cameraZ;
        c.HandleAxes(x / 32768.0f, y / 32768.0f, 0);
        CHECK(c.formOrientSet && c.stickX == 0 && c.stickY == 0);
        CHECK(std::fabs(c.facing.x - fx) < 0.002f && std::fabs(c.facing.z - fz) < 0.002f && c.facing.y == 0);
    };
    check(-100.369f, 122.689f, 0, 27776, 1, 0.005f);
    check(-100.361f, 122.735f, 26880, 27776, 0.744f, 0.668f);
    check(-100.332f, 122.726f, 26880, 0, 0.031f, 1);
    check(-100.332f, 122.726f, 0, 0, 0.031f, 1);
}

static void testFormationAroundWallEnd() {
    const auto file = MakeCellFile({TestCell{{{0, 0}, {4, 0}, {4, 4}, {0, 4}}}});
    auto& map = *CAICellmap::Get();
    CHECK(map.Load(file.data(), file.size()) == 0);
    map.Setup();

    auto& tuning = *CAITuning::Get();
    const float oldSpacing = tuning.formationLineformationspacing;
    const float oldResolution = tuning.formationPossearchresolution;
    tuning.formationLineformationspacing = 0.8f;
    tuning.formationPossearchresolution = 0.1f;

    CAITeam team;
    CAIFormation formation;
    const Vec3 facing{0, 0, 1};
    const Vec3 anchor{3.3f, 0, 0.5f};
    formation.Setup(&team, 1, facing, facing, false, false);
    auto* edge = map.Cells().front()->edges[0];
    CHECK(formation.FitToEdge(edge, anchor, facing, 0.5f, 0, 4));
    const Vec3 aroundCorner = anchor + formation.offsets[1];
    CHECK(Near(aroundCorner.x, 3.5f) && aroundCorner.z > anchor.z);
    CHECK(Near(formation.facings[1].x, -0.894427f) && Near(formation.facings[1].z, 0.447214f));
    CHECK(Near(formation.offsets[2].x, -0.9f) && Near(formation.offsets[2].z, 0.0f));
    CHECK(Near(formation.facings[3].z, facing.z));
    CHECK(formation.FitToEdge(edge, anchor, facing, 0.5f, 0, 4, &facing));
    CHECK(Near(formation.facings[1].x, 0.0f) && Near(formation.facings[1].z, 1.0f));

    // The nearest wall is too close to the proposed centre slot.
    const float oldSnap = tuning.formationEdgeselectionsnapdistance;
    tuning.formationEdgeselectionsnapdistance = 0.5f;
    const Vec3 inset{2, 0, 0.8f};
    CHECK(formation.FitToEdge(edge, inset, facing, 0.25f, 3, 3));
    CHECK(Near(formation.offsets[3].z, 0.0f));
    CHECK(formation.FitToEdge(edge, inset, facing, 0.5f, 3, 3));
    CHECK(Near(formation.offsets[3].z, -0.3f));
    tuning.formationEdgeselectionsnapdistance = oldSnap;

    // CalculateFacingAtEdge 0x291370 receives both the formation axis and look direction.
    const Vec3 axis{-1, 0, 0}, look{0, 0, 1}, corner{0.5f, 0, 0.5f};
    auto check = [&](int type, int slot, bool flip, bool ordered, float x, float z) {
        formation.Setup(&team, type, axis, look, false, flip);
        CHECK(formation.FitToEdge(edge, corner, axis, 0.5f, slot, slot, ordered ? &look : nullptr));
        CHECK(Near(formation.facings[slot].x, x) && Near(formation.facings[slot].z, z));
    };
    check(1, 3, false, false, -1, 0);
    check(2, 3, false, true, -1, 0);
    check(3, 3, false, false, -1, 0);
    check(3, 3, false, true, 0, 1);
    check(6, 1, false, false, 0.707107f, 0.707107f);
    check(6, 1, true, false, -0.707107f, 0.707107f);
    check(6, 1, true, true, 0, 1);
    // Slot 2 turned onto the left edge, so its outward normal is -X.
    check(6, 2, false, true, -1, 0);
    check(6, 3, false, false, 0, -1);
    check(6, 3, true, true, 0, -1);

    tuning.formationLineformationspacing = oldSpacing;
    tuning.formationPossearchresolution = oldResolution;
    map.Reset();
}

static void testStopPosture() {
    auto& map = *CAICellmap::Get();
    const auto file = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0x20, 0, 0, 0});
    CHECK(map.Load(file.data(), file.size()) == 0);
    map.Setup();
    auto& threshold = CAITuning::Get()->cellmapWallorderthreshold;
    const float saved = threshold;
    threshold = 1;
    auto* rng = CRandomManager::Get()->GetAIRand();
    const auto seed = rng->Seed();
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier body, commander, opponent;
    CAISoldier member, squad, enemy;
    member.body = member.human = &body;
    member.role = 1;
    squad.body = squad.human = &commander;
    squad.role = 5;
    enemy.body = enemy.human = &opponent;
    enemy.SetSide(1);
    enemy.actorFlags |= 2;
    body.curPos = body.lodPos = {4, 0, 4};
    opponent.curPos = opponent.lodPos = {4, 0, 20};
    auto stop = [&](int type) {
        rng->SetSeed(1000);  // First draw above 0.6.
        return member.ChooseStopPosture(type, nullptr, 1, false, body.curPos);
    };
    CHECK(member.IsLeader() && stop(1) == IDLE_KNL_SIGHT);
    ai.AddSoldier(&member, 42);
    ai.AddSoldier(&squad, 42);
    CHECK(!member.IsLeader() && stop(1) == IDLE_STD_SIGHT);
    const Vec3 wall{4, 0, 0.2f};
    CHECK(member.ChooseStopPosture(1, nullptr, 1, false, wall) == IDLE_KNL_SIGHT);
    CHECK(member.ChooseStopPosture(1, nullptr, 0, false, wall) == IDLE_KNL);
    CHECK(squad.ChooseStopPosture(1, nullptr, 1, false, wall) == IDLE_KNL);
    member.experience = 0;
    CHECK(stop(7) == IDLE_STD);
    CHECK(rng->Seed() == ZeroRandom(1000).GetRand());
    member.experience = 2;
    member.scanDir = {0, 0, 1};
    member.scanFov = 100;
    member.threatTracker.Search(member, {&enemy});
    CHECK(member.threatTracker.ChooseThreat() && stop(1) == IDLE_KNL_SIGHT);
    member.threatTracker.Clear(nullptr);
    CWeapon incoming;
    incoming.typeCrc = 0x8dea7abau;
    opponent.weapons[0] = &incoming;
    member.threatTracker.Incoming(member, enemy, 1);
    CHECK(!member.threatTracker.ChooseThreat() && member.IsUnderFire() && stop(1) == IDLE_KNL_SIGHT);
    CHECK(stop(7) == IDLE_STD);
    ai.Reset();
    rng->SetSeed(seed);
    threshold = saved;
    map.Reset();
}

static void testFinishFacings() {
    const auto file = MakeCellFile({TestCell{{{0, 0}, {4, 0}, {4, 4}, {0, 4}}}}, {0x80, 0, 0, 0});
    auto& map = *CAICellmap::Get();
    CHECK(map.Load(file.data(), file.size()) == 0);
    map.Setup();
    auto& tuning = *CAITuning::Get();
    const float scan = tuning.scanningMindistancetoscanaway;
    const float wall = tuning.cellmapWallorderthreshold;
    tuning.scanningMindistancetoscanaway = 0.75f;
    tuning.cellmapWallorderthreshold = 1;
    CSoldier body;
    CAISoldier member;
    CAITeam team;
    member.body = member.human = &body;
    team.AddSoldier(member, true);
    auto* edge = map.Cells().front()->edges[0];
    body.lodPos = {1, 0, 0.5f};
    const auto finish = [&](int type) {
        member.SetStopFacing({0, 0, -1});
        CAITeamMoveFormationAction move;
        CHECK(move.CAISequenceAction::Setup({nullptr, &team}, 0, 0));
        move.team = &team;
        move.formation.type = type;
        team.SetMoveActionDepth(1);
        move.Finish(true);
        return member.stopFacing;
    };
    CHECK(Near(finish(4).z, 1));
    for (int type = 5; type <= 8; ++type) CHECK(Near(finish(type).z, -1));
    CHECK(Near(finish(9).z, 1));
    body.lodPos.z = 0.75f;
    CHECK(Near(finish(1).z, -1));
    body.lodPos.z = 0.5f;
    edge->typeBits = 0x20;
    CHECK(Near(finish(1).z, -1));
    edge->typeBits = 0x40;
    edge->typeParm = 1;
    CHECK(Near(finish(1).z, -1));
    edge->typeBits = 1;
    CHECK(Near(finish(1).x, 1));
    edge->typeBits = 0x2000;
    CHECK(Near(finish(1).x, -1));
    body.lodPos.x = 3;
    CHECK(Near(finish(1).x, 1));
    CAITeamMoveFormationAction busy;
    member.actions.push_back(&busy);
    CHECK(Near(finish(1).z, -1));
    member.actions.clear();
    tuning.scanningMindistancetoscanaway = scan;
    tuning.cellmapWallorderthreshold = wall;
    map.Reset();
}

static void testTransitionOrders() {
    auto& map = *CAICellmap::Get();
    const auto floor = MakeCellFile({
        {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}},
        {{{4, 0}, {7, 0}, {7, 4}, {4, 4}}, 1.5f, CAICell::kStairs},
        {{{7, 0}, {11, 0}, {11, 4}, {7, 4}}, 3.0f},
    }, {0, 0x100, 0, 0, 0, 0x100, 0, 0x100, 0, 0, 0, 0x100});
    CHECK(map.Load(floor.data(), floor.size()) == 0);
    map.Setup();

    CAICellEdge* lower = map.Cells()[0]->edges[1];
    CAICellEdge* upper = map.Cells()[2]->edges[3];
    Vec3 landing;
    CHECK(lower->FindStairLanding(false, &landing) == lower);
    CHECK(Near(landing.x, 2.8f) && Near(landing.y, 0.0f) && Near(landing.z, 2.0f));
    CHECK(lower->FindStairLanding(true, &landing) == upper);
    CHECK(Near(landing.x, 8.2f) && Near(landing.y, 3.0f) && Near(landing.z, 2.0f));
    CHECK(upper->FindStairLanding(true, &landing) == lower);
    CHECK(Near(landing.x, 2.8f) && Near(landing.y, 0.0f));
    CHECK(map.Cells()[0]->edges[0]->FindStairLanding(true, &landing) == nullptr);

    CAITeam team;
    team.flags200 |= 4;
    CSoldier body;
    body.lodPos = {1, 0, 2};
    CAISoldier leader;
    leader.body = &body;
    leader.role = 4;
    team.leader = &leader;
    team.soldiers = {&leader};
    auto& tuning = *CAITuning::Get();
    const float savedWallThreshold = tuning.cellmapWallorderthreshold;
    const float savedSnapDistance = tuning.formationEdgeselectionsnapdistance;
    tuning.cellmapWallorderthreshold = 0.8f;
    tuning.formationEdgeselectionsnapdistance = 0.5f;

    auto& ai = *CAIManager::Get();
    const Vec3 cursor{3.8f, 0.0f, 2.0f};
    CAIManager::ActionData order;
    order.pos = cursor;
    CAIFormation formation;
    CHECK(ai.SetupAction(&team, &order, &formation));
    CHECK(order.posCode == CAICellmap::kPosStairs && formation.type == 5);
    CHECK(Near(formation.anchor.x, 2.8f) && Near(formation.anchor.z, 2.0f));
    CHECK(Near(formation.offsets[0].x, -0.6f));
    CHECK(Near(formation.facings[0].x, -0.9486833f) && Near(formation.facings[0].z, 0.3162278f));
    CHECK(Near(formation.facings[2].x, 1.0f) && Near(formation.facings[3].x, 1.0f));
    const auto preview = ai.PreviewFormation(&team, cursor);
    CHECK(preview.occupied[3] && Near(preview.positions[3].x, 2.8f));

    // 0x26efa8 / 0x26ec48. The approach alone has no crossing.
    body.lodPos.z = 1.25f;
    CAITeamClimbStairsAction approach;
    CHECK(approach.Setup(team, *lower, 1, 1, false));
    CHECK(approach.flags == 1 && approach.subs.size() == 1);
    auto* move = dynamic_cast<CAITeamMoveFormationAction*>(approach.subs.front().get());
    CHECK(move && !move->bound && move->formation.type == 5 && move->mflags == 0x9cd);
    CHECK(Near(move->pos.x, 2.8f) && Near(move->facing.x, 1.0f));
    approach.Finish(false);
    CHECK(team.moveActionDepth == 0 && body.stairDirection == 0);

    for (bool down : {false, true}) {
        CAITeamClimbStairsAction climb;
        CHECK(climb.Setup(team, down ? *upper : *lower, 1, 1, true));
        CHECK(climb.flags == 0x29 && climb.subs.size() == 1);
        // Simulate the path finishing on the first tick. The parent must
        // still run LateSetup before advancing to the suspended bound.
        climb.subs.front()->Finish(true);
        CHECK(climb.Update(0.02f));
        CHECK(climb.flags == 0x39 && climb.step == 0 && climb.subs.size() == 2);
        auto* crossing = dynamic_cast<CAITeamMoveFormationAction*>(climb.subs.front().get());
        CHECK(crossing && crossing->bound && crossing->flags == 0x25 && crossing->start == 1);
        CHECK(crossing->edge == (down ? lower : upper));
        CHECK(Near(crossing->pos.x, down ? 2.8f : 8.2f));
        CHECK(body.stairDirection == (down ? 2 : 1));
        CHECK(Near(body.stairStart, down ? 2.9f : -0.1f) && Near(body.stairEnd, down ? -0.1f : 2.9f));
        CHECK(climb.Update(0.02f));
        CHECK(climb.step == 1 && !(crossing->flags & CAIAction::kSuspended));
        climb.Finish(down);
        CHECK(body.stairDirection == 0 && Near(body.stairStart, -0.1f) && Near(body.stairEnd, -0.1f));
        CHECK(team.moveActionDepth == 0);
    }

    lower->typeBits = 1;
    body.lodPos.z = 1.0f;
    order = {};
    order.pos = cursor;
    CHECK(!ai.SetupAction(&team, &order, &formation));
    CHECK(order.posCode == CAICellmap::kPosDoor);
    CHECK(Near(order.pos.x, 3.5f) && Near(order.pos.z, 0.0f));
    // The door handler returns false after the travel posture decision.
    // Its snapped edge lets us inspect the trace flag without a live action.
    leader.cacheEdge = order.edge;
    leader.cachePosCode = CAICellmap::kPosWall;
    const auto traced = [&](unsigned flags) {
        CAIManager::ActionData test;
        test.pos = cursor;
        test.flags = flags;
        CHECK(!ai.SetupAction(&team, &test));
        return (test.flags & 2) != 0;
    };
    CHECK(traced(8));
    CHECK(!traced(9));
    leader.cachePosCode = CAICellmap::kPosOpen;
    CHECK(!traced(8));
    Vec3 midpoint = cursor;
    ai.SnapSelectionPoint(&midpoint, &lower, {}, CAICellmap::kPosDoor, nullptr, nullptr, nullptr, nullptr);
    CHECK(Near(midpoint.x, 4.0f) && Near(midpoint.z, 2.0f));

    // The indoor open-order path supplies a corner code to the stack
    // preview even when the cursor is well away from the nearest vertex.
    map.Cells()[0]->flags |= CAICell::kIndoor;
    team.formationType = 4;
    const auto depth = team.moveActionDepth;
    order = {};
    order.pos = {2, 0, 1};
    CHECK(ai.SetupAction(&team, &order, &formation));
    CHECK(order.posCode == CAICellmap::kPosOpen && (order.flags & 4));
    CHECK(formation.type == 2);
    CHECK(team.formationType == 4 && team.moveActionDepth == depth);

    // Force a line too long to fit. Only the live attempt finishes
    // the empty stack and releases scanner permission (0x27b784).
    const float spacing = tuning.formationLineformationspacing;
    tuning.formationLineformationspacing = 100.f;
    order = {};
    order.edge = map.Cells()[0]->edges[0];
    order.posCode = CAICellmap::kPosWall;
    order.pos = {2, 0, 0.5f};
    order.flags = 0x10;
    order.facing = {0, 0, 1};
    leader.flags98 |= 1ull << 11;
    CHECK(!ai.SetupAction_MoveToEdge(&team, &order, 1, &formation));
    CHECK(team.formationType == 4 && team.moveActionDepth == depth);
    CHECK(leader.flags98 & (1ull << 11));
    CHECK(!ai.SetupAction_MoveToEdge(&team, &order, 1, nullptr));
    CHECK(team.formationType == 0 && team.moveActionDepth == depth);
    CHECK(Near(team.formationPos.x, 2) && Near(team.formationDir.z, 1));
    CHECK(!(leader.flags98 & (1ull << 11)));
    tuning.formationLineformationspacing = spacing;

    tuning.cellmapWallorderthreshold = savedWallThreshold;
    tuning.formationEdgeselectionsnapdistance = savedSnapDistance;
    map.Reset();
}

static void testIndividualCarryMove() {
    CSoldier helper, patient;
    CAISoldier actor;
    actor.human = &helper;
    for (int phase : {0, 1, 2}) {
        helper.carried = phase ? &patient : nullptr;
        helper.dropping = phase == 2;
        CAISoldierMoveAction action;
        CHECK(action.Setup(actor, {{2, 0, 1}}, {1, 0, 0}, MOVE_RUN, IDLE_STD, nullptr, 0, 0, false));
        CHECK(action.move == (phase == 1 ? MOVE_CARRY : MOVE_RUN));
        CHECK(action.idle == (phase == 1 ? IDLE_KNL_CARRY : IDLE_STD));
    }
}

// The pathfinder keeps its graph until the cellmap changes: whatever moves, opens or closes in between, a search gives
// the path of a graph built for it.
static void testKeptPathGraph() {
    CAICellmap& map = *CAICellmap::Get();
    float& spacing = CAITuning::Get()->formationLineformationspacing;
    const float savedSpacing = spacing;
    spacing = 0.8f;
    std::vector<TestCell> cells;
    for (int z = 0; z < 5; ++z)
        for (int x = 0; x < 5; ++x) {
            const float a = float(x) * 4, b = float(z) * 4;
            cells.push_back({{{a, b}, {a + 4, b}, {a + 4, b + 4}, {a, b + 4}}});
        }
    const auto floor = MakeCellFile(cells);
    CHECK(map.Load(floor.data(), floor.size()) == 0);
    CAIDynamicCellPrototype crate;
    crate.edges = {{{-1, 0, -1}, {1, 0, -1}}, {{1, 0, -1}, {1, 0, 1}}, {{1, 0, 1}, {-1, 0, 1}}, {{-1, 0, 1}, {-1, 0, -1}}};
    uint32_t seed = 3;
    const auto draw = [&](uint32_t n) { return (seed = seed * 1664525u + 1013904223u) / 65536 % n; };
    const auto at = [&](float x, float z) {
        scene::Mat4 m;
        m.m[3][0] = x, m.m[3][2] = z;
        return m;
    };
    std::vector<CAIDynamicCell*> crates;
    for (int i = 0; i < 5; ++i)
        crates.push_back(map.CreateDynamicCell("crate", &crate, at(2.3f + 3.1f * float(i), 17.6f - 3.3f * float(i))));
    map.Setup();
    CAISoldier soldier;
    CAITeam team;
    soldier.team = &team;
    unsigned found = 0, changed = 0, kept = 0;
    std::vector<Vec3> last;
    const Vec3 corner{0.7f, 0, 0.6f}, opposite{19.2f, 0, 19.4f};
    for (int step = 0; step < 300; ++step) {
        const uint32_t before = cellmapRevision;
        CAIDynamicCell* moved = crates[draw(5)];
        const float x = float(draw(200)) * 0.1f, z = float(draw(200)) * 0.1f;
        switch (draw(6)) {
        case 0: moved->SetActive(!moved->IsActive()); break;
        case 1: moved->SetMatrix(at(x, z)); moved->CalcFootprint(); break;
        case 2: moved->SetMatrixFast(at(x, z)); break;
        case 3: map.BlockEdge({x, 0, z}, draw(2) != 0); break;
        case 4: moved->ClearFootprint(); break;
        default: ++kept; CHECK(cellmapRevision == before); break;
        }
        for (int i = 0; i < 4; ++i) {
            const Vec3 from = i ? Vec3{float(draw(200)) * 0.1f, 0, float(draw(200)) * 0.1f} : corner;
            const Vec3 to = i ? Vec3{float(draw(200)) * 0.1f, 0, float(draw(200)) * 0.1f} : opposite;
            CAISoldier* who = i & 1 ? &soldier : nullptr;
            std::vector<Vec3> path, fresh;
            const bool ok = Pathfind(from, to, who, i != 2, &path);
            ++cellmapRevision;
            const bool again = Pathfind(from, to, who, i != 2, &fresh);
            bool same = ok == again && path.size() == fresh.size();
            for (size_t k = 0; same && k < path.size(); ++k)
                same = path[k].x == fresh[k].x && path[k].y == fresh[k].y && path[k].z == fresh[k].z;
            CHECK(same);
            found += ok;
            if (i) continue;
            changed += path.size() != last.size() || !std::equal(path.begin(), path.end(), last.begin(), [](const Vec3& a, const Vec3& b) {
                return a.x == b.x && a.z == b.z;
            });
            last = path;
        }
        // (the searches above built a new graph each time: leave the next step one that has been used)
        std::vector<Vec3> path;
        for (int i = 0; i < 3; ++i)
            Pathfind({float(draw(200)) * 0.1f, 0, float(draw(200)) * 0.1f}, opposite, i & 1 ? &soldier : nullptr, false, &path);
    }
    CHECK(found > 600 && changed > 10 && kept > 20);
    map.Reset();
    spacing = savedSpacing;
}

static void testPathfinding() {
    CAICellmap& map = *CAICellmap::Get();
    float& spacing = CAITuning::Get()->formationLineformationspacing;
    const float savedSpacing = spacing;
    spacing = 0.8f;
    const Vec3 start{0.5f, 0.0f, 2.8f}, goal{3.2f, 0.0f, 5.5f};
    const auto bentFloor = MakeCellFile({
        {{{0, 0}, {3, 0}, {3, 3}, {0, 3}}},
        {{{3, 0}, {6, 0}, {6, 3}, {3, 3}}},
        {{{3, 3}, {6, 3}, {6, 6}, {3, 6}}},
    });
    CHECK(map.Load(bentFloor.data(), bentFloor.size()) == 0);
    map.Setup();
    std::vector<Vec3> path;
    CHECK(Pathfind(start, goal, nullptr, true, &path));
    CHECK(path.size() > 2);
    if (!path.empty()) {
        CHECK(path.front().x == start.x && path.front().z == start.z);
        CHECK(path.back().x == goal.x && path.back().z == goal.z);
    }
    for (size_t i = 1; i < path.size(); ++i) {
        CAICell* cell = map.GetCell(path[i - 1]);
        CHECK(cell != nullptr);
        CHECK(!map.LineCellCollides(cell, path[i - 1], path[i], nullptr, nullptr, nullptr, false, nullptr,
                                    nullptr, false, false));
    }
    CAISoldier soldier;
    CAITeam team;
    soldier.team = &team;
    // A script blocks a portal from one side (CActivateCellEdge). That keeps the player's teams out of the cell across
    // it, and only them: NodeToNodeValid 0x28c560 asks for side 0 with a team. The straight line (CanShort 0x28bea8)
    // knows the edge alone, and only from the blocked side: a team that stands inside can still leave.
    CHECK(map.BlockEdge({2.9f, 0, 1.5f}, true));
    CHECK(!map.Cells()[0]->IsBlocked() && map.Cells()[1]->IsBlocked() && !map.Cells()[2]->IsBlocked());
    const Vec3 before{1, 0, 1.5f}, inside{4, 0, 1.5f}, beyond{4, 0, 5};
    for (bool shortcut : {true, false}) {
        CHECK(!Pathfind(start, goal, &soldier, shortcut, &path) && path.empty());
        CHECK(!Pathfind(before, inside, &soldier, shortcut, &path));
        CHECK(Pathfind(inside, before, &soldier, shortcut, &path) == shortcut);
        CHECK(Pathfind(inside, beyond, &soldier, shortcut, &path) == shortcut);
    }
    for (int side : {1, 2}) {
        for (CAITeam* own : {static_cast<CAITeam*>(nullptr), &team}) {
            CAISoldier other;
            other.side = side, other.team = own;
            for (bool shortcut : {true, false}) {
                CHECK(Pathfind(inside, before, &other, shortcut, &path));
                CHECK(Pathfind(inside, beyond, &other, shortcut, &path));
                CHECK(Pathfind(before, inside, &other, shortcut, &path));
                CHECK(Pathfind(start, goal, &other, shortcut, &path) && path.size() > 2);
            }
        }
    }
    CHECK(Pathfind(start, goal, nullptr, true, &path));
    CHECK(map.BlockEdge({2.9f, 0, 1.5f}, false));
    CHECK(Pathfind(start, goal, &soldier, true, &path));
    CHECK(Pathfind(before, inside, &soldier, false, &path));

    const auto openFloor = MakeCellFile({{{{0, 0}, {6, 0}, {6, 6}, {0, 6}}}});
    CHECK(map.Load(openFloor.data(), openFloor.size()) == 0);
    CAIDynamicCellPrototype crate;
    crate.edges = {
        {{2, 0, 2}, {4, 0, 2}}, {{4, 0, 2}, {4, 0, 4}},
        {{4, 0, 4}, {2, 0, 4}}, {{2, 0, 4}, {2, 0, 2}},
    };
    CAIDynamicCell* obstacle = map.CreateDynamicCell("obstacle", &crate, scene::Mat4{});
    map.Setup();
    const Vec3 left{1, 0, 3}, right{5, 0, 3};
    CHECK(Pathfind(left, right, nullptr, true, &path));
    CHECK(path.size() > 2);
    for (size_t i = 1; i < path.size(); ++i)
        CHECK(!map.LineCellCollides(map.GetCell(path[i - 1]), path[i - 1], path[i], nullptr, nullptr, nullptr,
                                    false, nullptr, nullptr, false, false));
    obstacle->SetActive(false);
    CHECK(Pathfind(left, right, nullptr, true, &path));
    CHECK(path.size() == 2);
    // 0x28ce14. Without a shortcut the isolated floor has no graph
    // node at either end once the obstacle deactivates.
    CHECK(!Pathfind(left, right, &soldier, false, &path));
    CHECK(path.empty());
    CHECK(Pathfind(left, right, &soldier, true, &path));
    CHECK(path.size() == 2);
    // Private Lesson 1 circle probes (0x28dec8), translated to this
    // floor. The preferred side reverses when its waypoint hits a wall.
    const auto detour = [&](float x, float dx, float offset, float z = 3.0f, bool used = false) {
        CAISoldierPathAction action;
        action.soldier = &soldier;
        action.path = {{x, 0, 1}, {x, 0, 5}};
        action.obstacles.push_back({{x + offset, 0, z}, {dx, 0, 0}, 0, used});
        action.AdjustPathForObstacles();
        return action.path;
    };
    const auto checkBend = [&](float x, float dx, float offset, float expected) {
        const auto bent = detour(x, dx, offset);
        CHECK(bent.size() == 3 && Near(bent[1].x, expected) && Near(bent[1].z, 3.0f));
    };
    checkBend(3, 1, 0, 3.71f);
    checkBend(3, -1, 0, 2.29f);
    checkBend(3, 0, 0, 3.71f);
    checkBend(3, 1, 0.69f, 4.4f);
    checkBend(0.6f, -1, 0, 1.31f);
    CHECK(detour(3, 1, 0.71f).size() == 2);
    CHECK(detour(3, 1, 0, 3, true).size() == 2);
    CHECK(detour(3, 1, 0, 1.69f).size() == 2);
    CHECK(detour(3, 1, 0, 4.31f).size() == 2);

    // 0x28e828, ref171. The rear waypoint is protected from Tighten.
    using Obstacle = CAISoldierPathAction::Obstacle;
    const auto zones = [&](std::vector<Obstacle> records) {
        CAISoldierPathAction action;
        action.soldier = &soldier;
        action.path = {{3, 0, 0.5f}, {3, 0, 5.5f}};
        action.obstacles = std::move(records);
        action.AdjustPathForObstacles();
        return std::make_pair(action.path, action.obstacles);
    };
    const Obstacle zone{{2, 0, 3}, {3, 0, 0}, 0, false, true};
    CHECK(zone.Contains({0.61f, 0, 3}) && !zone.Contains({0.59f, 0, 3}));
    CHECK(zone.Contains({5.69f, 0, 3}) && !zone.Contains({5.71f, 0, 3}));
    for (float sign : {1.0f, -1.0f}) {
        for (float height : {0.0f, 0.69f, 1.0f}) {
            const auto [bent, records] = zones({{{3 - sign, height, 3}, {3 * sign, 0, 0}, 0, false, true}});
            CHECK(records[0].used == (height < 0.7f));
            CHECK(bent.size() == (height < 0.7f ? 3u : 2u));
            if (bent.size() == 3) {
                CHECK(Near(bent[1].x, 3 - 1.7f * sign));
                CHECK(Near(bent[1].y, height) && Near(bent[1].z, 3));
            }
        }
    }
    CHECK(zones({{{0.5f, 0, 3}, {4, 0, 0}, 0, false, true}}).first.size() == 2);
    CHECK(zones({zone, {{2, 0, 0.5f}, {3, 0, 0}, 0, false, true}}).first.size() == 2);
    const auto [bent, records] = zones({{{2, 0, 3}, {}, 0, false, false, 1},
                                         {{2, 0, 3}, {3, 0, 0}, 0, false, true, 0},
                                         {{2.15f, 0, 4.25f}, {1, 0, 0}}});
    CHECK(bent.size() == 3 && Near(bent[1].x, 1.3f));
    CHECK(records[0].used && records[1].used && !records[2].used);

    // AdjustPathForObstacles 0x28d6c0 skips lengths up to 0.5 m.
    // Keep both endpoints outside the radius in each case.
    for (float length : {0.48f, 0.5f, 0.51f, 0.6f}) {
        for (bool elongated : {false, true}) {
            CAISoldierPathAction action;
            action.soldier = &soldier;
            action.path = {{3, 0, 3 - length / 2}, {3, 0, 3 + length / 2}};
            const float x = elongated ? 3.84f : 3.69f;
            action.obstacles.push_back({{x, 0, 3}, {-0.15f, 0, 0}, 0, false, elongated});
            action.AdjustPathForObstacles();
            CHECK(action.obstacles.front().used == (length > 0.5f));
            CHECK(action.path.size() == (length > 0.5f ? 3u : 2u));
        }
    }

    // 0x28dec8. The first insertion leaves the previous iterator
    // null on the initial segment. The second bend can turn back.
    for (float gap : {0.35f, 0.45f, 0.7f}) {
        CAISoldierPathAction action;
        action.soldier = &soldier;
        action.path = {{3, 0, 0.5f}, {3, 0, 5.5f}};
        action.obstacles = {{{3, 0, 2.5f}, {1, 0, 0}}, {{2.9f, 0, 2.5f + gap}, {-1, 0, 0}}};
        action.AdjustPathForObstacles();
        CHECK(action.obstacles[0].used);
        CHECK(action.obstacles[1].used == (gap > 0.35f));
        CHECK(action.path.size() == 3);
        if (action.path.size() == 3) {
            CHECK(Near(action.path[1].x, gap > 0.35f ? 2.20908f : 3.71f));
        }
    }

    // 0x49e838. Within 1% of segment length a zone takes priority,
    // and between circles the nearer one goes first. Link the pair so
    // only the winner contributes a waypoint.
    for (float gap : {0.045f, 0.055f}) {
        const Obstacle circle{{3, 0, 3}, {1, 0, 0}, 0, false, false, 1};
        const Obstacle crossing{{2, 0, 3 + gap}, {3, 0, 0}, 0, false, true, 0};
        const auto crossingPath = zones({circle, crossing}).first;
        CHECK(crossingPath.size() == 3 && Near(crossingPath[1].x, gap < 0.05f ? 1.3f : 3.71f));
        const Obstacle farther{{3.5f, 0, 3}, {1, 0, 0}, 0, false, false, 1};
        const Obstacle closer{{3.1f, 0, 3 + gap}, {-1, 0, 0}, 0, false, false, 0};
        const auto circlePath = zones({farther, closer}).first;
        CHECK(circlePath.size() == 3 && Near(circlePath[1].x, gap < 0.05f ? 2.39f : 4.21f));
    }

    // 0x28c190, ref169. An already consumed obstacle leaves only
    // the final Tighten pass on the three-node path.
    for (float bend : {0.71f, 1.4f, 1.6f, 1.7f, 2.0f}) {
        CAISoldierPathAction action;
        action.soldier = &soldier;
        action.path = {{3, 0, 1}, {3 + bend, 0, 3}, {3, 0, 5}};
        action.obstacles.push_back({{3, 0, 3}, {}, 0, true});
        action.AdjustPathForObstacles();
        CHECK(action.path.size() == (bend < 1.7f ? 3u : 2u));
    }

    // PAL 0x28d6c0 runs Tighten even without obstacles. A zone detour
    // at the same bend carries flag 1 and survives the final pass.
    for (bool withZone : {false, true}) {
        CAISoldierPathAction action;
        action.soldier = &soldier;
        action.path = {{3, 0, 1}, {3, 0, 5}};
        if (withZone)
            action.obstacles.push_back(zone);
        else
            action.path.insert(action.path.begin() + 1, zone.Rear());
        action.AdjustPathForObstacles();
        CHECK(action.path.size() == (withZone ? 3u : 2u));
        if (withZone && action.path.size() == 3) CHECK(Near(action.path[1].x, 1.3f));
    }

    // Equal turns. When the first shortcut fails the height test,
    // Tighten skips the second turn despite its clear shortcut.
    for (float height : {0.f, 3.f}) {
        CAISoldierPathAction action;
        action.soldier = &soldier;
        action.path = {{1, height, 1}, {2, 0, 2}, {1, 0, 3}, {2, 0, 4}};
        action.AdjustPathForObstacles();
        CHECK(action.path.size() == (height == 0 ? 3u : 4u));
    }

    // The same X/Z position on disconnected floors is not a short path.
    const auto stackedFloors = MakeCellFile({
        {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}},
        {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, 3.0f},
    });
    CHECK(map.Load(stackedFloors.data(), stackedFloors.size()) == 0);
    map.Setup();
    CHECK(!Pathfind({2, 0.5f, 2}, {2, 2.5f, 2}, nullptr, true, &path));
    CHECK(path.empty());

    const auto adjoiningRooms = MakeCellFile({
        {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}},
        {{{4, 0}, {8, 0}, {8, 4}, {4, 4}}, 0, CAICell::kIndoor},
    });
    CHECK(map.Load(adjoiningRooms.data(), adjoiningRooms.size()) == 0);
    map.Setup();
    CHECK(Pathfind({2, 0, 2}, {6, 0, 2}, nullptr, true, &path));
    CHECK(path.size() >= 2);
    // NodeToNodeValid 0x28c560. Bit 3 allows a change of indoor
    // status during graph search, independently of the direct shortcut.
    for (bool tryShort : {false, true}) {
        for (float x : {2.0f, 6.0f}) {
            const Vec3 from{x, 0, 2}, to{8 - x, 0, 2};
            CHECK(!Pathfind(from, to, &soldier, tryShort, &path));
            CHECK(path.empty());
            CHECK(Pathfind(from, to, &soldier, tryShort, &path, true));
        }
    }
    CHECK(!Pathfind({2, 0, 2}, {20, 0, 2}, nullptr, true, &path));
    CHECK(path.empty());

    const auto corridor = MakeCellFile({
        {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}},
        {{{4, 0}, {8, 0}, {8, 4}, {4, 4}}},
        {{{8, 0}, {12, 0}, {12, 4}, {8, 4}}},
        {{{0, 4}, {4, 4}, {4, 8}, {0, 8}}},
        {{{4, 4}, {8, 4}, {8, 8}, {4, 8}}},
        {{{8, 4}, {12, 4}, {12, 8}, {8, 8}}},
    });
    CHECK(map.Load(corridor.data(), corridor.size()) == 0);
    map.Setup();
    // A room that scripts have closed from each side (an edge stops the straight line from its own side only): a team
    // goes round it, everybody else walks straight through.
    const Vec3 corridorStart{2, 0, 2}, blocked{6, 0, 2}, corridorEnd{10, 0, 2};
    const Vec3 outside[] = {{3.9f, 0, 2}, {6, 0, 4.1f}, {8.1f, 0, 2}};
    for (const Vec3& p : outside) CHECK(map.BlockEdge(p, true));
    CHECK(map.Cells()[1]->IsBlocked());
    for (bool tryShort : {false, true}) {
        CHECK(!Pathfind(corridorStart, blocked, &soldier, tryShort, &path));
        CHECK(path.empty());
        CHECK(Pathfind(corridorStart, corridorEnd, &soldier, tryShort, &path));
        CHECK(path.size() > 2);
        for (size_t i = 1; i < path.size(); ++i) {
            std::vector<CAICell*> traversed;
            CHECK(!map.LineCellCollides(map.GetCell(path[i - 1]), path[i - 1], path[i], nullptr, nullptr,
                                        nullptr, false, &traversed, nullptr, true, false));
            CHECK(std::none_of(traversed.begin(), traversed.end(), [](const CAICell* cell) { return cell->IsBlocked(); }));
        }
        CHECK(Pathfind(corridorStart, blocked, nullptr, tryShort, &path));
    }
    CHECK(Pathfind(corridorStart, corridorEnd, nullptr, true, &path));
    CHECK(path.size() == 2);
    for (const Vec3& p : outside) CHECK(map.BlockEdge(p, false));
    CHECK(Pathfind(corridorStart, corridorEnd, &soldier, true, &path));
    CHECK(path.size() == 2);

    // GetCell picks the far cell on this shared edge. The trace ends at
    // the edge, so a direct path can reach it without entering that cell.
    const Vec3 onPortal{8, 0, 2};
    CHECK(map.GetCell(onPortal) == map.Cells()[1].get());
    CHECK(Pathfind(corridorEnd, onPortal, nullptr, true, &path));
    CHECK(path.size() == 2);
    CHECK(Pathfind(onPortal, corridorEnd, nullptr, true, &path));
    CHECK(path.size() == 2);
    map.Cells()[1]->edges[1]->typeBits |= 0x100;
    map.Cells()[2]->edges[3]->typeBits |= 0x100;
    ++cellmapRevision;
    CHECK(Pathfind(corridorEnd, onPortal, nullptr, true, &path));
    CHECK(path.size() > 2);

    map.Reset();
    spacing = savedSpacing;
}

// ---- Train1 against the original
static bool LoadTrain1(MissionLevel* m) {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) return false;
    MMI::SetBOLTPath(env);
    ResetFSWFileSystem();
    static PakView pak;
    if (!pak.Load(ReadFSWFile("Train1.pak"))) return false;
    CSettings::Get()->levelCRC = CSettings::s_TrainingCRC;
    AddPakMemFiles(pak, m);
    return LoadMission(pak, "training1", false, m);
}

static int threatTraceTest(const char* path) {
    if (!std::getenv("FSW_TEST_INSTALL")) return 77;
    static MissionLevel mission;
    if (!LoadTrain1(&mission)) return 1;
    // The reference started in MOUT 2 with these two actors enabled in the private rig.
    const auto soldiers = CAIManager::Get()->AllSoldiers();
    if (soldiers.size() <= 24 || !soldiers[16]->human || !soldiers[24]->human) return 1;
    for (const size_t index : {16, 24})
        if (!soldiers[index]->ActivateOpponent()) return 1;

    std::ifstream trace(path);
    int frame = -1;
    int contacts = 0;
    int missing = 0;
    int ratingDifferences = 0;
    int losDifferences = 0;
    int flagDifferences = 0;
    int orderDifferences = 0;
    int poolContacts = 0;
    int poolDifferences = 0;
    std::map<size_t, size_t> expectedCounts;
    std::map<size_t, size_t> nextContact;
    float worstPosition = 0;
    std::string line;
    while (std::getline(trace, line)) {
        std::istringstream row(line);
        char kind = 0;
        row >> kind;
        if (kind == 'T') row >> frame;
        if (frame != 65 || (kind != 'E' && kind != 'H')) continue;
        size_t i = 0;
        row >> i;
        if (!row || i >= soldiers.size() || !soldiers[i]->human) return 1;
        CAISoldier& soldier = *soldiers[i];
        CSoldier& human = *soldier.human;
        if (kind == 'E') {
            row >> human.curPos.x >> human.curPos.y >> human.curPos.z >>
                human.headCache.x >> human.headCache.y >> human.headCache.z >>
                soldier.scanDir.x >> soldier.scanDir.y >> soldier.scanDir.z >> soldier.scanFov;
            if (!human.IsIdle()) return 1;
            human.headCacheIdle = human.queue.front().idle;
        } else {
            row >> human.lodPos.x >> human.lodPos.y >> human.lodPos.z >> human.curAngle;
        }
        if (!row) return 1;
    }
    for (const size_t index : {24, 16, 6, 5, 4, 3, 2, 1, 0, 7})
        soldiers[index]->threatTracker.Search(*soldiers[index], soldiers);
    for (CAISoldier* soldier : soldiers)
        soldier->threatTracker.Update(*soldier, 0.02f);

    trace.clear();
    trace.seekg(0);
    while (std::getline(trace, line)) {
        std::istringstream row(line);
        char kind = 0;
        row >> kind;
        if (kind == 'T') row >> frame;
        if (frame != 65) continue;
        if (kind == 'Q') {
            size_t observer = 0, count = 0;
            int side = 0, active = 0, locked = 0;
            unsigned flags = 0;
            row >> observer >> side >> active >> std::hex >> flags >> std::dec >> locked >> count;
            if (!row || observer >= soldiers.size()) return 1;
            expectedCounts.emplace(observer, count);
        }
        if (kind == 'J') {
            uint32_t teamCRC = 0;
            size_t target = 0;
            float rating = 0;
            unsigned flags = 0, refs = 0;
            row >> std::hex >> teamCRC >> std::dec >> target >> rating >> std::hex >> flags >> std::dec >> refs;
            if (!row || target >= soldiers.size()) return 1;
            const CAITeam* team = CAIManager::Get()->GetTeamByCRC(teamCRC);
            if (!team) return 1;
            const auto& pool = team->threatPool.Contacts();
            const auto it = std::find_if(pool.begin(), pool.end(), [&](const CAIThreatPool::Contact& contact) {
                return contact.threat.target == soldiers[target];
            });
            ++poolContacts;
            if (it == pool.end() || it->references != refs) ++poolDifferences;
        }
        if (kind != 'K') continue;
        size_t observer = 0, target = 0;
        float rating = 0, timeLeft = 0;
        unsigned flags = 0;
        int los = 0;
        Vec3 current{}, known{};
        row >> observer >> target >> rating >> std::hex >> flags >> std::dec >> los >> timeLeft >>
            current.x >> current.y >> current.z >> known.x >> known.y >> known.z;
        if (!row || observer >= soldiers.size() || target >= soldiers.size()) return 1;
        const auto& tracked = soldiers[observer]->threatTracker.Contacts();
        const size_t expectedIndex = nextContact[observer]++;
        const auto it = std::find_if(tracked.begin(), tracked.end(),
                                     [&](const CAIThreat& contact) { return contact.target == soldiers[target]; });
        ++contacts;
        if (it == tracked.end()) {
            std::printf("missing %zu -> %zu\n", observer, target);
            ++missing;
            continue;
        }
        const Vec3 offset = it->current - current;
        worstPosition = std::max(worstPosition, std::sqrt(scene::Dot(offset, offset)));
        const Vec3 knownOffset = it->lastKnown - known;
        worstPosition = std::max(worstPosition, std::sqrt(scene::Dot(knownOffset, knownOffset)));
        if (expectedIndex != size_t(it - tracked.begin())) ++orderDifferences;
        if (it->directLOS != (los != 0)) ++losDifferences;
        if (it->lost != bool(flags & 1) || it->shared != bool(flags & 0x20)) ++flagDifferences;
        if (std::fabs(it->rating - rating) > std::max(1.0f, std::fabs(rating)) * 1e-6f) {
            std::printf("%zu -> %zu rating %.9g (reference %.9g)\n",
                        observer, target, double(it->rating), double(rating));
            ++ratingDifferences;
        }
    }
    for (const auto& [observer, count] : expectedCounts)
        CHECK(soldiers[observer]->threatTracker.Contacts().size() == count);
    std::printf("ai_tests --threats: %d reference contacts, %d missing, %d LOS, %d flag, %d order, "
                "%d rating differences, maximum position difference %g m, %d of %d pool reference counts match\n",
                contacts, missing, losDifferences, flagDifferences, orderDifferences, ratingDifferences,
                double(worstPosition),
                poolContacts - poolDifferences, poolContacts);
    return g_failures || contacts == 0 || poolContacts == 0 || missing || losDifferences || flagDifferences ||
           orderDifferences || ratingDifferences || poolDifferences || worstPosition > 0.2f;
}

// the cellcap.py text of the port's cellmap (the cell flags as the original holds them after Setup: Clean, i.e.
// without the dirty bit; the visited bit 0x20, which the US soldiers' AI update sets on the cells they stand in
// (CAISoldier's cell update, 0x247b00), is masked on both sides)
static std::vector<std::string> CellText() {
    const CAICellmap* m = CAICellmap::Get();
    std::vector<std::string> out;
    char buf[512];
    std::snprintf(buf, sizeof buf, "extent %.9g %.9g", double(m->LevelHeight()), double(m->LevelWidth()));
    out.push_back(buf);
    for (const auto& c : m->Cells()) {
        std::snprintf(buf, sizeof buf, "cell %d flags %u group %u plane %.9g name %s", c->id, c->flags & ~0x21u,
                      unsigned(c->group), double(c->plane), c->name.empty() ? "-" : c->name.c_str());
        out.push_back(buf);
        for (const CAICellEdge* e : c->edges) {
            std::snprintf(buf, sizeof buf, "edge %d %d %.9g %.9g %.9g %.9g other %d otheridx %d bits %u parm %.9g", c->id,
                          int(e->index), double(e->v1.x), double(e->v1.z), double(e->v2.x), double(e->v2.z),
                          e->other ? e->other->id : -1, int(e->otherIndex), unsigned(e->typeBits), double(e->typeParm));
            out.push_back(buf);
        }
    }
    std::string l = "list";
    for (const CAICell* c : m->CellList()) l += " " + std::to_string(c->id);
    out.push_back(l);
    for (int row = 0; row < 32; ++row)
        for (int col = 0; col < 32; ++col) {
            const auto& g = m->GridList(col, row);
            if (g.empty()) continue;
            std::string s = "grid " + std::to_string(row) + " " + std::to_string(col);
            for (const CAICell* c : g) s += " " + std::to_string(c->id);
            out.push_back(s);
        }
    // the dynamic cells (the props' footprints)
    const auto& dyn = m->DynamicCells();
    auto dynIndex = [&dyn](const CAICell* c) {
        for (size_t i = 0; i < dyn.size(); ++i)
            if (dyn[i] == c) return int(i);
        return -1;
    };
    for (size_t i = 0; i < dyn.size(); ++i) {
        const CAIDynamicCell* d = dyn[i];
        std::string s;
        std::snprintf(buf, sizeof buf, "dyn %zu flags %u plane %.9g active %d name %s footprint", i, d->flags & ~0x21u,
                      double(d->plane), d->active ? 1 : 0, d->name.empty() ? "-" : d->name.c_str());
        s = buf;
        for (const CAICell* c : d->footprint) s += " " + std::to_string(c->id);
        out.push_back(s);
        for (const CAICellEdge* e : d->edges) {
            std::snprintf(buf, sizeof buf, "dynedge %zu %d %.3f %.3f %.3f %.3f bits %u parm %.9g cross", i,
                          int(e->index), double(e->v1.x), double(e->v1.z), double(e->v2.x), double(e->v2.z),
                          unsigned(e->typeBits), double(e->typeParm));
            s = buf;
            for (const CAICell* c : e->crossCells) s += " " + std::to_string(c->id);
            out.push_back(s);
        }
    }
    for (const auto& c : m->Cells()) {
        if (c->dynCells.empty()) continue;
        std::string s = "full " + std::to_string(c->id);
        for (const CAICellEdge* e : c->fullEdges)
            s += e->parent == c.get() ? " s" + std::to_string(int(e->index))
                                      : " d" + std::to_string(dynIndex(e->parent)) + ":" + std::to_string(int(e->index));
        out.push_back(s);
    }
    return out;
}

// digest: per section (first word) the line count and FNV-1a 64 over the lines (each + '\n')
static std::string Digest(const std::vector<std::string>& lines) {
    std::vector<std::string> keys;
    std::vector<std::pair<int, uint64_t>> v;
    for (const std::string& s : lines) {
        const std::string k = s.substr(0, s.find(' '));
        size_t i = 0;
        while (i < keys.size() && keys[i] != k) ++i;
        if (i == keys.size()) keys.push_back(k), v.push_back({0, 1469598103934665603ull});
        ++v[i].first;
        for (char ch : s + "\n") v[i].second = (v[i].second ^ uint8_t(ch)) * 1099511628211ull;
    }
    std::string d = "digest";
    char buf[64];
    for (size_t i = 0; i < keys.size(); ++i) {
        std::snprintf(buf, sizeof buf, " %s:%d:%016llx", keys[i].c_str(), v[i].first,
                      static_cast<unsigned long long>(v[i].second));
        d += buf;
    }
    return d;
}

// the reference text (comments dropped, `fix` applied per line), against `ours`: a digest line or the full text
template <typename Fix>
static void CompareText(const char* path, const std::vector<std::string>& ours, Fix fix) {
    std::ifstream f(path);
    std::vector<std::string> ref;
    for (std::string s; std::getline(f, s);) {
        if (s.empty() || s[0] == '#') continue;
        ref.push_back(fix(s));
    }
    CHECK(!ref.empty());
    if (!ref.empty() && ref[0].rfind("digest", 0) == 0) {
        const std::string d = Digest(ours);
        if (d != ref[0]) std::fprintf(stderr, "ours: %s\nref:  %s\n", d.c_str(), ref[0].c_str());
        CHECK(d == ref[0]);
    } else {
        int diffs = 0;
        for (size_t i = 0; i < std::max(ours.size(), ref.size()); ++i) {
            const std::string a = i < ours.size() ? ours[i] : "(none)", b = i < ref.size() ? ref[i] : "(none)";
            if (a != b && ++diffs <= 10) std::fprintf(stderr, "line %zu\n  ours %s\n  ref  %s\n", i + 1, a.c_str(), b.c_str());
        }
        std::printf("%zu lines, %d differ; digest %s\n", ref.size(), diffs, Digest(ref).c_str());
        CHECK(diffs == 0);
    }
}

static bool HaveInstall(const char* what) {
    if (std::getenv("FSW_TEST_INSTALL") && *std::getenv("FSW_TEST_INSTALL")) return true;
    std::printf("ai_tests %s: FSW_TEST_INSTALL not set, skipped\n", what);
    return false;
}

static int cellsTest(const char* path) {
    if (!HaveInstall("--cells")) return 77;
    static MissionLevel m;
    CHECK(LoadTrain1(&m));
    CompareText(path, CellText(), [](std::string s) {
        if (s.rfind("cell ", 0) == 0) {  // mask the visited bit
            const size_t at = s.find(" flags ") + 7, end = s.find(' ', at);
            s = s.substr(0, at) + std::to_string(std::stoul(s.substr(at, end - at)) & ~0x21ul) + s.substr(end);
        }
        return s;
    });
    std::printf("ai_tests --cells: %zu cells, %zu edges; %d checks, %d failures\n", CAICellmap::Get()->Cells().size(),
                CAICellmap::Get()->EdgeCount(), g_checks, g_failures);
    return g_failures;
}

// tuningcap.py's text of the port's CAITuning and UIConfig (floats to 6 digits: the EE's FPU truncates products, the
// port rounds; the cosines to 5 decimals)
static std::vector<std::string> TuningText() {
    std::vector<std::string> out;
    char buf[128];
    const auto* t = reinterpret_cast<const unsigned char*>(CAITuning::Get());
    for (size_t o = 0; o < sizeof(CAITuning);) {
        if (o == 0x58 || o == 0x5a || o == 0xdc || o == 0xde) {
            int16_t v;
            std::memcpy(&v, t + o, 2);
            std::snprintf(buf, sizeof buf, "ai +0x%zx %d", o, int(v));
            o += 2;
        } else {
            float v;
            std::memcpy(&v, t + o, 4);
            const bool isCos = o == 0x60 || o == 0x70 || o == 0x74 || o == 0xac || o == 0xb0 || o == 0xb4;
            std::snprintf(buf, sizeof buf, isCos ? "ai +0x%zx %.5f" : "ai +0x%zx %.6g", o, double(v));
            o += 4;
        }
        out.push_back(buf);
    }
    const UIConfig& u = *UIConfig::Get();
    auto f = [&](const char* n, float v) { std::snprintf(buf, sizeof buf, "ui %s %.6g", n, double(v)); out.push_back(buf); };
    auto x = [&](const char* n, uint32_t v) { std::snprintf(buf, sizeof buf, "ui %s 0x%08x", n, v); out.push_back(buf); };
    auto b = [&](const char* n, bool v) { std::snprintf(buf, sizeof buf, "ui %s %d", n, v ? 1 : 0); out.push_back(buf); };
    x("uiOpt", u.uiOpt); b("showRayhitVectors", u.showRayhitVectors); f("size", u.size);
    f("minHorizSpeed", u.minHorizSpeed); f("horizSpeedFactor", u.horizSpeedFactor); f("minVertSpeed", u.minVertSpeed);
    f("vertSpeedFactor", u.vertSpeedFactor); b("freeRoaming", u.freeRoaming); f("maxCursorDist", u.maxCursorDist);
    f("outOfSightDist", u.outOfSightDist); f("deadOrInjuredRadius", u.deadOrInjuredRadius);
    f("cursorInteractDist", u.cursorInteractDist); f("minCamDist", u.minCamDist); f("cursorBoundary", u.cursorBoundary);
    f("cursorFactor", u.cursorFactor); f("cursorMaxPush", u.cursorMaxPush); f("offscreenBoundary", u.offscreenBoundary);
    f("stickyCursorScale", u.stickyCursorScale); f("cursorWidth", u.cursorWidth); f("cursorRotSpeed", u.cursorRotSpeed);
    f("cursorFadeInSpeed", u.cursorFadeInSpeed); f("cursorFadeOutSpeed", u.cursorFadeOutSpeed);
    f("cursorInactiveAlpha", u.cursorInactiveAlpha); f("cursorTrailDecay", u.cursorTrailDecay);
    f("arrowWidth", u.arrowWidth); f("arrowHeight", u.arrowHeight); f("arrowHoverDist", u.arrowHoverDist);
    f("leaveBehindWidth", u.leaveBehindWidth); f("leaveBehindHeight", u.leaveBehindHeight);
    f("liveMarkWidth", u.liveMarkWidth); f("liveMarkHeight", u.liveMarkHeight); f("liveMarkHoverDist", u.liveMarkHoverDist);
    x("cursorFgColor", u.cursorFgColor); x("cursorBgColor", u.cursorBgColor); x("cursorHitColor", u.cursorHitColor);
    x("cursorErrColor", u.cursorErrColor); x("cursorMeshFgColor", u.cursorMeshFgColor);
    x("targetYesColor", u.targetYesColor); x("targetNoColor", u.targetNoColor); x("exitYesColor", u.exitYesColor);
    x("exitNoColor", u.exitNoColor); x("cursorMeshBgColor", u.cursorMeshBgColor); x("liveMarkColor", u.liveMarkColor);
    x("liveMarkTLColor", u.liveMarkTLColor);
    return out;
}

static int tuningTest(const char* path) {
    if (!HaveInstall("--tuning")) return 77;
    static MissionLevel m;
    UIConfig::ResetForTests();
    CHECK(LoadTrain1(&m));
    CompareText(path, TuningText(), [](std::string s) { return s; });
    std::printf("ai_tests --tuning: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}

// ---- the movement cursor against PCSX2 (cursortrace.py)
static int cursortraceTest(const char* path) {
    if (!HaveInstall("--cursortrace")) return 77;
    struct Rec {
        unsigned n = 0;
        std::vector<uint8_t> c, t, s, d;  // cursor +0 (0xe0), cursor +0x1bb0 (0x30), soldier (12), device 5 (12)
        uint32_t stepMs = 0;              // CReplayManager +0x130 at the tick's first read: its ProcessGame dt
        float facing = 0;                 // the selected soldier's CHuman +0xb0
        float f(const std::vector<uint8_t>& b, int o) const { float v; std::memcpy(&v, b.data() + o, 4); return v; }
        int i(const std::vector<uint8_t>& b, int o) const { int v; std::memcpy(&v, b.data() + o, 4); return v; }
        Vec3 v3(const std::vector<uint8_t>& b, int o) const { return {f(b, o), f(b, o + 4), f(b, o + 8)}; }
        short ax(int k) const { return short(d[size_t(2 * k)] | d[size_t(2 * k + 1)] << 8); }
    };
    std::vector<Rec> recs;
    {
        std::ifstream in(path);
        std::string line;
        auto bytes = [](const std::string& hex) {
            std::vector<uint8_t> v;
            for (size_t k = 0; k + 1 < hex.size(); k += 2) v.push_back(uint8_t(std::stoul(hex.substr(k, 2), nullptr, 16)));
            return v;
        };
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ls(line);
            Rec r;
            std::string c, t, h, so, d, st, fa;
            if (!(ls >> r.n >> c >> t >> h >> so >> d >> st >> fa)) break;
            r.c = bytes(c), r.t = bytes(t), r.s = bytes(so), r.d = bytes(d);
            const std::vector<uint8_t> sb = bytes(st);
            if (r.c.size() != 0xe0 || r.t.size() != 0x30 || r.s.size() != 12 || r.d.size() != 12 || sb.size() != 8) break;
            std::memcpy(&r.stepMs, sb.data() + 4, 4);
            const std::vector<uint8_t> fb = bytes(fa);
            if (fb.size() != 4) break;
            std::memcpy(&r.facing, fb.data(), 4);
            recs.push_back(std::move(r));
        }
    }
    CHECK(recs.size() > 2);
    if (recs.size() < 2) return 1;
    static MissionLevel m;
    CHECK(LoadTrain1(&m));
    CMovementCursor& c = *CMovementCursor::Get();
    CHUDCmd* hud = CHUDCmd::Get();
    CHECK(hud->viewed && hud->viewed->human);
    if (!hud->viewed || !hud->viewed->human) return 1;
    int ticks = 0, starts = 0, posBad = 0, typeBad = 0, validBad = 0, offBad = 0, visBad = 0, moving = 0, blocked = 0;
    float worst = 0;
    auto near3 = [](const Vec3& a, const Vec3& b, float tol) {
        return std::fabs(a.x - b.x) <= tol && std::fabs(a.y - b.y) <= tol && std::fabs(a.z - b.z) <= tol;
    };
    for (size_t k = 1; k < recs.size(); ++k) {
        const Rec& p = recs[k - 1];
        const Rec& r = recs[k];
        if (r.n != p.n + 1) continue;
        const int pState = p.i(p.c, 0xd8), rState = r.i(r.c, 0xd8);
        hud->viewed->human->lodPos = r.v3(r.s, 0);
        // the camera of this tick (UpdateCameraInfo's copy)
        for (int a = 0; a < 16; ++a) c.camWorld.m[a / 4][a % 4] = r.f(r.c, 4 * a);
        c.camRow0 = r.v3(r.c, 0x84), c.camRow2 = r.v3(r.c, 0x90), c.zoom = r.f(r.c, 0x9c);
        const float dt = float(r.stepMs) / 1000.0f;
        if (pState == CMovementCursor::kStateOff && rState == CMovementCursor::kStateActive) {
            // CHUDMoveCursorState::Enter: SetActiveState(1, the viewed soldier's position) -> ChooseInitialPosition
            c.state = CMovementCursor::kStateOff;
            if (hud->selected && hud->selected->human) hud->selected->human->curAngle = r.facing;
            c.SetActiveState(CMovementCursor::kStateActive, r.v3(r.s, 0));
            ++starts;
            const Vec3 want = r.v3(r.c, 0xa0);
            if (!near3(c.loc.pos, want, 2e-4f)) {
                std::fprintf(stderr, "tick %u: initial position %g %g %g, original %g %g %g\n", r.n, c.loc.pos.x,
                             c.loc.pos.y, c.loc.pos.z, want.x, want.y, want.z);
                ++posBad;
            }
            continue;
        }
        if (pState == CMovementCursor::kStateOff || rState == CMovementCursor::kStateOff) continue;
        // the original's cursor of the tick before
        c.loc.pos = p.v3(p.c, 0xa0), c.loc.normal = p.v3(p.c, 0xac);
        c.loc.cell = CAICellmap::Get()->GetCell(c.loc.pos);
        c.lastVisible = p.v3(p.c, 0xcc);
        c.state = pState, c.mode = p.i(p.c, 0xdc), c.formOrient = p.c[0xbc] != 0;
        c.type = p.i(p.t, 0), c.valid = p.t[9] != 0, c.offscreen = p.i(p.t, 0x28);
        c.HandleAxes(float(int(r.ax(0))) * 3.0517578e-05f, float(int(r.ax(1))) * 3.0517578e-05f, dt);
        c.Step(dt);
        ++ticks;
        const Vec3 want = r.v3(r.c, 0xa0), from = p.v3(p.c, 0xa0);
        const bool moved = !near3(want, from, 1e-6f);
        moving += moved;
        const float e = std::max({std::fabs(c.loc.pos.x - want.x), std::fabs(c.loc.pos.y - want.y),
                                  std::fabs(c.loc.pos.z - want.z)});
        worst = std::max(worst, e);
        if (e > 2e-4f) {
            if (++posBad <= 10)
                std::fprintf(stderr, "tick %u: position %g %g %g, original %g %g %g (from %g %g %g)\n", r.n,
                             c.loc.pos.x, c.loc.pos.y, c.loc.pos.z, want.x, want.y, want.z, from.x, from.y, from.z);
        }
        if (!moved && (r.ax(0) || r.ax(1))) ++blocked;
        if (c.type != r.i(r.t, 0) && ++typeBad <= 10)
            std::fprintf(stderr, "tick %u: type %d, original %d\n", r.n, c.type, r.i(r.t, 0));
        if (c.valid != (r.t[9] != 0) && ++validBad <= 10)
            std::fprintf(stderr, "tick %u: valid %d, original %d\n", r.n, c.valid, r.t[9]);
        if (c.offscreen != r.i(r.t, 0x28) && ++offBad <= 10)
            std::fprintf(stderr, "tick %u: off screen %d, original %d\n", r.n, c.offscreen, r.i(r.t, 0x28));
        if (!near3(c.lastVisible, r.v3(r.c, 0xcc), 2e-4f) && ++visBad <= 10) {
            const Vec3 o = r.v3(r.c, 0xcc), po = p.v3(p.c, 0xcc);
            std::fprintf(stderr, "tick %u: last visible %g %g %g, original %g %g %g (before %g %g %g)\n", r.n,
                         c.lastVisible.x, c.lastVisible.y, c.lastVisible.z, o.x, o.y, o.z, po.x, po.y, po.z);
            if (std::getenv("FSW_CURSOR_DEBUG")) {
                const Vec3 q{o.x, from.y + 1.5f, o.z}, cam = c.camWorld.Translation();
                Vec3 hit, n;
                const bool camHit = CPhysicsManager::TraceLineNoDyn(cam, q, &hit, &n, false);
                std::fprintf(stderr, "   camera %g %g %g -> %g %g %g: %s (%g %g %g)\n", cam.x, cam.y, cam.z, q.x, q.y,
                             q.z, camHit ? "hit" : "clear", hit.x, hit.y, hit.z);
                if (const CAITeam* t = CAIManager::Get()->GetTeamFromUI(c.team))
                    for (const CAISoldier* s : t->soldiers)
                        std::fprintf(stderr, "   soldier at %g %g %g: %s\n", s->human->curPos.x, s->human->curPos.y,
                                     s->human->curPos.z, c.IsVisibleFrom(s, q) ? "sees" : "blocked");
            }
        }
    }
    std::printf("ai_tests --cursortrace: %d ticks (%d moving, %d with the stick held but not moving), %d starts; "
                "position at most %g off, %d ticks off; type %d, valid %d, off screen %d, last visible %d differ\n",
                ticks, moving, blocked, starts, worst, posBad, typeBad, validBad, offBad, visBad);
    // the same input free running: the cursor keeps its own state from the start on
    float drift = 0;
    int run = 0, runType = 0;
    bool on = false;
    for (size_t k = 1; k < recs.size(); ++k) {
        const Rec& p = recs[k - 1];
        const Rec& r = recs[k];
        if (r.n != p.n + 1) continue;
        hud->viewed->human->lodPos = r.v3(r.s, 0);
        for (int a = 0; a < 16; ++a) c.camWorld.m[a / 4][a % 4] = r.f(r.c, 4 * a);
        c.camRow0 = r.v3(r.c, 0x84), c.camRow2 = r.v3(r.c, 0x90), c.zoom = r.f(r.c, 0x9c);
        const float dt = float(r.stepMs) / 1000.0f;
        if (!on) {
            if (p.i(p.c, 0xd8) == CMovementCursor::kStateOff && r.i(r.c, 0xd8) == CMovementCursor::kStateActive) {
                // (what the cursor kept from its last use: the original's, as the tick before shows it)
                c.state = CMovementCursor::kStateOff;
                c.type = p.i(p.t, 0), c.valid = p.t[9] != 0, c.offscreen = p.i(p.t, 0x28), c.mode = p.i(p.c, 0xdc);
                if (hud->selected && hud->selected->human) hud->selected->human->curAngle = r.facing;
                c.SetActiveState(CMovementCursor::kStateActive, r.v3(r.s, 0));
                on = true;
            }
            continue;
        }
        c.HandleAxes(float(int(r.ax(0))) * 3.0517578e-05f, float(int(r.ax(1))) * 3.0517578e-05f, dt);
        c.Step(dt);
        ++run;
        const Vec3 want = r.v3(r.c, 0xa0);
        drift = std::max({drift, std::fabs(c.loc.pos.x - want.x), std::fabs(c.loc.pos.z - want.z)});
        if (std::getenv("FSW_CURSOR_DEBUG"))
            std::fprintf(stderr, "run %u: %g %g vs %g %g\n", r.n, c.loc.pos.x, c.loc.pos.z, want.x, want.z);
        runType += c.type != r.i(r.t, 0);
    }
    std::printf("ai_tests --cursortrace: free running %d ticks: position at most %g off, type %d ticks differ\n", run,
                drift, runType);
    CHECK(run > 0 && drift < 0.01f && runType == 0);
    CHECK(ticks > 0 && starts > 0);
    CHECK(posBad == 0 && typeBad == 0 && validBad == 0 && offBad == 0 && visBad == 0);
    return g_failures;
}

// ---- a move order against PCSX2 (ordercap.py)
static int ordersTest(const char* path) {
    if (!HaveInstall("--orders")) return 77;
    struct PathRec {
        int tick = 0;
        std::vector<Vec3> pts;
    };
    Vec3 cursor{}, actionPos{}, actionFacing{};
    int orderTick = 0, lastTick = 0;
    std::map<int, Vec3> start, end;
    std::map<int, PathRec> paths;
    {
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ls(line);
            std::string k;
            ls >> k;
            int i = 0;
            Vec3 v;
            if (k == "order") ls >> orderTick >> cursor.x >> cursor.y >> cursor.z;
            else if (k == "action") ls >> i >> actionPos.x >> actionPos.y >> actionPos.z;
            else if (k == "facing") ls >> i >> actionFacing.x >> actionFacing.y >> actionFacing.z;
            else if (k == "start" && (ls >> i >> v.x >> v.y >> v.z)) start[i] = v;
            else if (k == "end" && (ls >> i >> v.x >> v.y >> v.z)) end[i] = v;
            else if (k == "last") ls >> lastTick;
            else if (k == "path") {
                PathRec r;
                int n = 0;
                ls >> i >> r.tick >> n;
                for (int a = 0; a < n && (ls >> v.x >> v.y >> v.z); ++a) r.pts.push_back(v);
                paths[i] = r;
            }
        }
    }
    CHECK(orderTick > 0 && lastTick > orderTick && paths.size() == 4);
    if (paths.size() != 4) return 1;
    static MissionLevel m;
    CHECK(LoadTrain1(&m));
    std::vector<CHuman*> humans;  // creation order: the PS2 table 0x711a90's index
    for (auto& o : m.sim.objects)
        if (auto* h = dynamic_cast<CHuman*>(o.get())) humans.push_back(h);
    // mout1_start is past the lesson's opening walk (the script's moves, not ported): the soldiers go where the
    // original's stood at the order (their feet on the ground of the order's start points, facing +x as there)
    for (const auto& [i, v] : start) {
        CHECK(size_t(i) < humans.size());
        if (size_t(i) >= humans.size()) return 1;
        CHuman* h = humans[size_t(i)];
        const float y = paths.count(i) ? paths[i].pts.front().y : -0.15f;
        h->curAngle = 1.5707964f;
        h->SetCurrPosition({v.x, y, v.z});
    }
    std::printf("ai_tests --orders: line spacing %g, search resolution %g, snap %g\n",
                double(CAITuning::Get()->formationLineformationspacing),
                double(CAITuning::Get()->formationPossearchresolution),
                double(CAITuning::Get()->formationEdgeselectionsnapdistance));
    // the order: the cursor where the original's was, Cross released in CHUDMoveCursorState
    CMovementCursor& c = *CMovementCursor::Get();
    c.loc.pos = cursor;
    c.loc.cell = CAICellmap::Get()->GetCell(cursor);
    c.valid = true;
    CAIManager& ai = *CAIManager::Get();
    CAITeam* team = ai.GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam());
    CHECK(team != nullptr);
    if (!team) return g_failures;
    // Lesson 1 tick 43125, controlled wall offsets, slot 4 vacant.
    {
        CSoldier bodies[4];
        CAISoldier members[4];
        CAITeam wall;
        for (int i = 0; i < 4; ++i) {
            members[i].human = &bodies[i];
            members[i].body = &bodies[i];
            members[i].role = i + 1;
            wall.AddSoldier(members[i], i == 3);
            members[i].slot = uint16_t(i);
        }
        // PAL ValidateFacings at the straight wall and the near corner.
        for (int i = 0; i < 4; ++i) {
            bodies[i].lodPos = {-75.35f, 0.3f, i == 1 ? 101.85f : 105.0f};
            members[i].SetStopFacing(i < 2 ? Vec3{-1, 0, 0} : Vec3{0, 0, i == 2 ? -1.f : 1.f});
        }
        CAITeamMoveFormationAction completed;
        CHECK(completed.CAISequenceAction::Setup({nullptr, &wall}, 0, 0));
        completed.team = &wall;
        completed.formation.type = 1;
        wall.SetMoveActionDepth(1);
        completed.Finish(true);
        CHECK(Near(members[0].stopFacing.x, 1));
        CHECK(Near(members[1].stopFacing.z, -1));
        CHECK(Near(members[2].stopFacing.z, -1));
        CHECK(Near(members[3].stopFacing.z, 1));
        CAITeamReformAction reform;
        CAIFormation start;
        const float x[] = {1, 3, 0, 2, 4};
        for (int i = 0; i < 5; ++i) start.offsets[i] = {x[i], 0, float(i / 2)};
        CAICellEdge edge;
        edge.v1 = {};
        edge.v2 = {3, 0, 0};
        bodies[3].lodPos = {2, 0, 2};
        const auto feet = wall.leader->GetFeetPos();
        auto checkOrder = [&](Vec3 dir, std::initializer_list<int> slots) {
            reform.SortSoldiers(wall, start, edge, feet + dir);
            CHECK(scene::Dot(reform.tangent, dir) == 1);
            int rank = 0;
            for (int slot : slots) {
                CHECK(reform.ordered[rank] == (slot < 0 ? nullptr : &members[slot]));
                ++rank;
            }
        };
        checkOrder({1, 0, 0}, {-1, 1, 3, 0, 2});
        checkOrder({-1, 0, 0}, {2, 0, 3, 1, -1});
        edge.v2 = {0, 0, 5};
        checkOrder({0, 0, 1}, {-1, 2, 0, -1, -1});

        // CalculateFormationTarget uses the nearest to the mean for
        // a line and the nearest to the order for a corner or door.
        CAITeamStackAction selection;
        selection.actor.team = &wall;
        bodies[0].lodPos = {-75.34963f, 0.65896f, 101.85023f};
        bodies[1].lodPos = {-75.35036f, 0.62187f, 101.04947f};
        bodies[2].lodPos = {-75.34995f, 0.69599f, 102.64998f};
        bodies[3].lodPos = {-75.35055f, 0.58484f, 100.24958f};
        for (int type : {1, 2, 3}) {
            selection.formation.type = type;
            for (float z : {99.f, 105.f}) {
                selection.pos = {-75.35f, 0, z};
                const int slot = type == 1 ? 1 : z == 99 ? 3 : 2;
                CHECK(Near(selection.CalculateFormationTarget().z, bodies[slot].lodPos.z));
            }
        }

        // Controlled reform at 43125. Slot 1 is occupied but has no
        // valid destination, so slot 3 follows slot 0 directly.
        CAIFormation target;
        target.anchor = {-75.35f, 0, 104};
        const float z[] = {1.6f, 0.8f, 2.4f, 0, 3.2f};
        for (int i = 0; i < 5; ++i) {
            start.offsets[i] = target.offsets[i] = {0, 0, z[i]};
            target.valid[i] = i != 1 && i != 4;
            target.facings[i] = {1, 0, 0};
            if (i < 4) bodies[i].curPos = {-75.35f, 0, 100.25f + z[i]};
        }
        CAICellmap::EdgeData data;
        CHECK(CAICellmap::Get()->GetEdgeDataNearPoint(bodies[3].curPos, nullptr, nullptr, &data) && data.edge);
        wall.leader->cacheEdge = data.edge;
        auto* rng = CRandomManager::Get()->GetAIRand();
        const auto seed = rng->Seed();
        CHECK(reform.Setup(wall, start, target.anchor, target, *data.edge, 0, false, 1, false));
        rng->SetSeed(seed);
        CHECK(reform.subs.size() == 3);
        CAITeamShuffleAction* previous = nullptr;
        CAITeamShuffleAction* shuffles[4] = {};
        int index = 3;
        for (int slot : {2, 0, 3}) {
            auto* child = dynamic_cast<CAITeamShuffleAction*>(reform.subs[--index].get());
            CHECK(child && child->actor.soldier == &members[slot] && child->predecessor == previous);
            CHECK(child->bits == (slot == 3 ? 0x2du : 0x25u));
            CHECK(Near(child->dest.z, 104 + z[slot]) && child->stopFacing.x == 1);
            CHECK(child->edge == data.edge && child->nextEdge == data.edge);
            shuffles[slot] = child;
            previous = child;
        }
        // Stack signals step 1. Reform resumes at once, its children
        // on the next tick. Only the front member can start moving.
        CHECK(reform.Signal(1) && reform.step == 1);
        CHECK(shuffles[3]->step == 0);
        CHECK(reform.Update(0.02f));
        CHECK(shuffles[3]->step == 1 && shuffles[2]->subs.empty());
        CHECK(reform.Update(0.02f));
        CHECK(shuffles[2]->subs.size() == 1 && shuffles[2]->subs.front()->start == 2);
        CHECK(shuffles[0]->subs.empty() && shuffles[3]->subs.empty());
        shuffles[2]->Finish(true);
        CHECK(reform.Update(0.02f));
        CHECK(shuffles[0]->subs.size() == 1 && shuffles[3]->subs.empty());

        // The fallback pull uses slot order, skips invalid destinations
        // and starts every occupied path at step 2 (0x27b0d8).
        reform.Finish(true);
        CAITeamStackAction pull;
        pull.actor.team = &wall;
        pull.edge = data.edge;
        pull.pos = pull.formation.anchor = {-75.35f, 0, 105};
        pull.formation.type = 1;
        // A valid but unoccupied slot must not grant scan permission.
        for (auto& member : members) member.flags98 &= ~(1ull << 11);
        pull.formation.valid[4] = true;
        pull.SetupPull(12, false);
        CHECK(pull.subs.empty());
        for (auto& member : members) CHECK(!(member.flags98 & (1ull << 11)));
        pull.formation.valid[4] = false;
        const float offsets[] = {-1.7f, -0.9f, 0.9f, 0};
        for (int i = 0; i < 4; ++i) {
            members[i].experience = 2;
            pull.formation.valid[i] = i != 1;
            pull.formation.offsets[i] = {0, 0, offsets[i]};
            pull.formation.facings[i] = {1, 0, 0};
        }
        pull.SetupPull(12, false);
        rng->SetSeed(seed);
        CHECK(pull.subs.size() == 3);
        for (auto& member : members) CHECK(member.flags98 & (1ull << 11));
        int childIndex = 0;
        for (int slot : {3, 2, 0}) {
            auto* path = dynamic_cast<CAISoldierWallHugAction*>(pull.subs[childIndex++].get());
            CHECK(path && path->actor.soldier == &members[slot] && path->start == 2);
            CHECK(path->startEdge == nullptr && path->endEdge == data.edge);
            CHECK(path->movePosture == 12 && !path->specialRush && path->stopFacing.x == 1);
            CHECK(Near(path->dest.z, 105 + offsets[slot]));
        }
    }
    // NeedForward, Lesson 1 tick 43125. The wall is just west of member 2.
    {
        CSoldier body;
        body.curPos = {-75.35009f, 0.08253437f, 102.649895f};
        body.lodPos = {-75.349945f, 0.6959885f, 102.64998f};
        CAISoldier member;
        member.body = &body;
        member.human = &body;
        CAICellEdge edge;
        edge.v1 = {};
        edge.v2 = {1, 0, 0};
        CAITeamShuffleAction previous;
        auto checkShuffle = [&](float x, float z, float sign, bool forward) {
            const Vec3 delta{x, 0, z};
            CAITeamShuffleAction shuffle;
            CHECK(shuffle.Setup(member, body.curPos + delta, {}, scene::Normalize(delta) * sign,
                                1, &previous, edge, nullptr, 0, false, false));
            CHECK(bool(shuffle.bits & 1) == forward);
            CHECK(bool(shuffle.bits & 2) == (!forward && scene::Dot(delta, delta) < 4));
            CHECK((shuffle.predecessor != nullptr) == (forward && scene::Dot(delta, delta) >= 0.04f));
            CHECK(scene::Dot(shuffle.edgeDir, shuffle.travel) >= 0);
        };
        checkShuffle(1, 0, 1, true);
        checkShuffle(1, 0, 0, true);
        checkShuffle(1, 0, -1, false);
        checkShuffle(-1, 0, -1, true);
        for (float distance : {1.f, -1.f, 20.f, -20.f}) checkShuffle(0, distance, -1, false);
        checkShuffle(20, 0, -1, true);
        checkShuffle(-20, 0, -1, true);
        checkShuffle(0.1f, 0, -1, true);

        // LateSetup at tick 43125, then WallHug at 43142. Short and long
        // backward moves snap to the floor at the wall before the slot.
        CAICellmap::EdgeData data;
        CHECK(CAICellmap::Get()->GetEdgeDataNearPoint(body.curPos, nullptr, nullptr, &data) && data.edge);
        member.cacheEdge = data.edge;
        for (float distance : {1.f, 3.f}) {
            for (bool endPose : {false, true}) {
                CAITeamShuffleAction shuffle;
                const auto dest = body.curPos - Vec3{0, 0, distance};
                CHECK(shuffle.Setup(member, dest, {1, 0, 0}, {0, 0, 1}, 3, nullptr,
                                    *data.edge, data.edge, 0, false, false));
                if (!endPose) shuffle.bits &= ~0x20u;
                CHECK(shuffle.Update(0.02f) && shuffle.subs.size() == 1);
                auto* move = dynamic_cast<CAISoldierMoveAction*>(shuffle.subs.front().get());
                CHECK(move && move->start == 1 && move->move == 1 && move->points.size() == 2);
                CHECK(move->idle == (endPose ? 3 : 22));
                CHECK(move->facing.x == (endPose ? 1 : 0) && move->facing.z == (endPose ? 0 : 1));
                CHECK(Near(move->points[0].x, -75.35f) && Near(move->points[0].y, 0));
                CHECK(Near(move->points[0].z, 102.649895f));
                CHECK(Near(move->points[1].z, dest.z) && Near(move->points[1].y, body.curPos.y));
            }
        }
        for (bool last : {false, true}) {
            CAITeamShuffleAction shuffle;
            const auto dest = body.curPos - Vec3{0, 0, 3};
            CHECK(shuffle.Setup(member, dest, {1, 0, 0}, {0, 0, -1}, 3, nullptr,
                                *data.edge, data.edge, 0, last, false));
            CHECK(shuffle.Update(0.02f) && shuffle.subs.size() == 1);
            auto* wall = dynamic_cast<CAISoldierWallHugAction*>(shuffle.subs.front().get());
            CHECK(wall && wall->start == 1 && wall->startEdge == (last ? nullptr : data.edge));
            CHECK(shuffle.Update(0.02f) && shuffle.step == 1);
            CHECK(shuffle.Update(0.02f) && wall->subs.size() == 1);
            auto* path = dynamic_cast<CAISoldierPathAction*>(wall->subs.front().get());
            CHECK(path && path->start == 0 && path->move == 1 && path->idle == 3 && path->bits == 0x84);
            CHECK(Near(path->dest.z, 99.649895f) && Near(path->dest.y, body.curPos.y));
            CHECK(path->facing.x == 1 && path->facing.z == 0);
        }

        // PCSX2 0x269468. Angles of 0, 60, 90, 120 and 180 degrees
        // between the requested facing and the direction along this wall.
        const int postures[2][5] = {{14, 5, 6, 7, 8}, {14, 11, 10, 9, 8}};
        for (int side : {0, 1}) {
            int angle = 0;
            for (float cosine : {1.f, 0.5f, 0.f, -0.5f, -1.f}) {
                CAISoldierWallHugAction wall;
                Vec3 facing{std::sqrt(1.f - cosine * cosine), 0, side ? -cosine : cosine};
                const auto dest = body.curPos + Vec3{0, 0, side ? -1.f : 1.f};
                // 0x269468 falls back to the cached edge only when no end edge was supplied.
                CHECK(wall.Setup(member, dest, facing, 3, data.edge, nullptr, true));
                CHECK(wall.ChoosePorcupineRush(side != 0) == postures[side][angle]);
                wall.endEdge = data.edge;
                CHECK(wall.Signal(1) && wall.Update(0.02f) && wall.subs.size() == 1);
                auto* path = dynamic_cast<CAISoldierPathAction*>(wall.subs.front().get());
                CHECK(path && path->move == postures[side][angle]);
                ++angle;
            }
        }
        // IsEnder at the same tick. The first route runs four metres along X.
        CAITeamReformAction reform;
        auto target = std::make_unique<CAITeamShuffleAction>();
        auto& candidate = *target;
        reform.AddSubAction(std::move(target));
        auto route = std::make_unique<CAITeamShuffleAction>();
        auto& first = *route;
        CHECK(first.Setup(member, body.curPos + Vec3{4, 0, 0}, {}, {1, 0, 0},
                          1, nullptr, edge, nullptr, 0, false, false));
        reform.AddSubAction(std::move(route));
        auto checkClearance = [&](float x, float z, bool clear) {
            candidate.dest = body.curPos + Vec3{x, 0, z};
            CHECK(reform.IsEnder(candidate) == clear);
        };
        checkClearance(2, 0.69f, false);
        checkClearance(2, 0.71f, true);
        checkClearance(6, 0, true);
        checkClearance(-2, 0, true);
        checkClearance(2, 0, false);
        CHECK(reform.IsEnder(first));
    }
    // Lesson 1 halt, PCSX2 tick 43467. Only slot 2 is outside 6 m.
    {
        CSoldier bodies[4];
        CAISoldier members[4];
        CAITeam halted;
        const Vec3 feet[] = {{-66.7193f, 0, 95.2028f}, {-65.8468f, 0.0001f, 93.5615f},
                             {-70.8138f, 0, 98.656f}, {-63.4446f, -0.15f, 90.663f}};
        for (int i = 0; i < 4; ++i) {
            bodies[i].curPos = feet[i];
            members[i].human = &bodies[i];
            members[i].body = &bodies[i];
            members[i].role = i + 1;
            halted.AddSoldier(members[i], i == 3);
        }
        CAIFormation regroup;
        regroup.Setup(&halted, 4, {}, {}, false, false);
        regroup.MakeRegrouping(6);
        for (int i = 0; i < 4; ++i) {
            const auto expected = i == 2 ? Vec3{-0.9991f, 0.0138f, 0.0406f} : feet[i] - feet[3];
            const auto delta = regroup.offsets[i] - expected;
            CHECK(scene::Dot(delta, delta) < 1e-6f);
        }

        // A predicted slot blocks the first otherwise reachable candidate.
        const Vec3 reserved[] = {feet[3] + regroup.offsets[2]};
        const auto alternative = members[2].FindTarget(feet[3], 1, reserved);
        CHECK(!CAISoldier::CloseToPoint(alternative, reserved[0], CAITuning::Get()->formationLineformationspacing));
        CHECK(!CAISoldier::CloseToPoint(alternative, feet[3], 0.9f));

        CAITeamGetLOSAction los;
        los.team = &halted;
        los.points[0] = feet[3] + Vec3{10, 0, 0};
        CHECK(CAISoldier::CloseToPoint(los.FindRearPosition(&members[2]), feet[2], 0));
        los.pred[0] = {&members[3], feet[3], {}, 0, true};
        los.pred[1] = {&members[1], feet[3] + Vec3{3, 0, 0}, {}, 0, true};
        const auto rear = los.FindRearPosition(&members[2]);
        CHECK(rear.x < feet[3].x && CAISoldier::CloseToPoint(rear, feet[3], 3));
        CHECK(CAISoldier::CloseToPoint(los.FindRearPosition(&members[0]), feet[0], 0));

        // PCSX2 Lesson 1 tick 43125, slot 2 with controlled predictions.
        bodies[2].curPos = {-75.35009f, 0.08253437f, 102.649895f};
        los.bits = 4;
        const auto diff = los.FindRearPosition(&members[2]) - Vec3{-65.243614f, -0.138522f, 90.700745f};
        CHECK(scene::Dot(diff, diff) < 1e-6f);

        // BringUpRear at the same tick, with the first soldier as anchor,
        // then an explicit position and finally an assigned formation slot.
        auto* rng = CRandomManager::Get()->GetAIRand();
        const auto seed = rng->Seed();
        bodies[2].lodPos = {-75.349945f, 0.695988f, 102.64998f};
        CAISoldierGetLOSAction follow;
        follow.soldier = &members[2];
        follow.firstSoldier = &members[3];
        follow.index = 6;
        bodies[3].curPos = {-75.3507f, -0.028618f, 100.24952f};
        Vec3 dest, dir;
        CHECK(follow.BringUpRear(&dest, &dir));
        CHECK(!follow.pathAction && CAISoldier::CloseToPoint(dest, bodies[2].curPos, 0));

        follow.bits = 4;
        follow.index = 1;
        follow.pos = feet[3];
        follow.target = los.points[0];
        follow.movePosture = 2;
        CHECK(follow.BringUpRear(&dest, &dir));
        const auto error = dest - Vec3{-64.444496f, -0.136237f, 90.666405f};
        CHECK(scene::Dot(error, error) < 1e-6f);
        CHECK(Near(dir.x, 0.877245f, 1e-5f) && Near(dir.z, -0.480043f, 1e-5f));
        auto* path = dynamic_cast<CAISoldierPathAction*>(follow.pathAction);
        CHECK(path && path->move == 2 && (path->bits & 4));

        CAISoldierGetLOSAction slot;
        slot.soldier = &members[2];
        slot.bits = 0x34;
        slot.pos5c = {-65, -0.15f, 90};
        slot.dir68 = {0, 0, -1};
        CHECK(slot.BringUpRear(&dest, &dir));
        CHECK(slot.pathAction && CAISoldier::CloseToPoint(dest, slot.pos5c, 0) && dir.z == -1);
        rng->SetSeed(seed);
    }
    // Lesson 1, 0x261480. Eight other members include three on
    // this team. Path bit 2 also treats those three as obstacles.
    // LoadTrain1 skips the script. Restore the active unteamed roster
    // from the probe (actor 0x134c4f0) for this comparison only.
    std::vector<std::pair<CAISoldier*, uint32_t>> savedFlags;
    for (auto* other : ai.Unteamed()) {
        savedFlags.emplace_back(other, other->actorFlags);
        if (other->name == 0x76be99c4) other->actorFlags |= 2;
        else other->actorFlags &= ~2u;
    }
    for (unsigned mode : {0u, 4u}) {
        CAISoldierPathAction avoidance;
        avoidance.soldier = team->leader;
        avoidance.bits = mode;
        avoidance.AvoidOtherSoldiers();
        const size_t expected = mode ? 8 : 5;
        CHECK(avoidance.obstacles.size() == expected);
        CHECK(avoidance.bits & 0x200);
        avoidance.AvoidOtherSoldiers();
        CHECK(avoidance.obstacles.size() == expected);
    }
    // ref172. A teammate with an active zone contributes two linked records.
    for (auto* member : team->soldiers) {
        if (member == team->leader) continue;
        const auto flags = member->flags98;
        const auto pos = member->fireZonePos, dir = member->fireZoneVec;
        member->SetFireZone({1, 0, 0});
        CAISoldierPathAction avoidance;
        avoidance.soldier = team->leader;
        avoidance.bits = 4;
        avoidance.AvoidOtherSoldiers();
        const auto& list = avoidance.obstacles;
        CHECK(list.size() == 9);
        for (size_t i = 0; i < list.size(); ++i) {
            if (!list[i].zone) continue;
            CHECK(i && list[i].sibling == i - 1 && list[i - 1].sibling == i);
            CHECK(Near(list[i].direction.x, 8));
        }
        member->flags98 = flags;
        member->fireZonePos = pos;
        member->fireZoneVec = dir;
        break;
    }
    for (const auto& [other, saved] : savedFlags) other->actorFlags = saved;
    const size_t actionCount = ai.Actions().size();
    const int formationType = team->formationType;
    const int moveDepth = team->moveActionDepth;
    const uint32_t teamFlags = team->flags200;
    // Lesson 1, PCSX2 frame 43125. The wall ends at (-75.85, 112.15).
    {
        CAISoldier viewer;
        CTargetBoxInfo aim{};
        aim.viewerPos = aim.pos = {-77.6888f, -0.15f, 112.65f};
        const Vec3 directions[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1},
                                   {0.6f, 0, 0.8f}, {0.6f, 0, -0.8f}, {-0.6f, 0, 0.8f}, {-0.6f, 0, -0.8f}};
        for (const auto& dir : directions) {
            aim.dir = dir;
            CHECK(IsCornerFire(&viewer, aim, false) == (dir.z < 0));
        }
        aim.dir = {0, 0, -1};
        aim.pos = {-75.85f, 1.5f, 127.15f};
        CHECK(IsCornerFire(&viewer, aim, false));
        aim.pos.z = 127.25f;
        CHECK(!IsCornerFire(&viewer, aim, false));
        aim.pos.z = 112.15f;
        CHECK(!IsCornerFire(&viewer, aim, true));
        aim.dir = {0.8660254f, 0, -0.5f};
        CHECK(!IsCornerFire(&viewer, aim, false));
        aim.dir = {0.865f, 0, -0.501f};
        CHECK(IsCornerFire(&viewer, aim, false));
        aim.dir = {0.867f, 0, -0.499f};
        CHECK(!IsCornerFire(&viewer, aim, false));

        // ref262 +7. Derive the anchor from the Lesson 1 wall.
        CornerFormation corner;
        CHECK(!IsCornerFire(&viewer, aim, false, &corner));
        CHECK(!corner.edge);
        aim.dir = {0, 0, -1};
        CHECK(IsCornerFire(&viewer, aim, false, &corner));
        CHECK(corner.edge);
        if (corner.edge) {
            CHECK(Near(corner.anchor.x, -75.899994f, 0.00005f));
            CHECK(Near(corner.anchor.y, 0));
            CHECK(Near(corner.anchor.z, 112.649994f, 0.00005f));
            const auto point = GenerateTargetPointFromRay(corner.rayOrigin, aim.dir, nullptr, false, false, 100);
            CHECK(Near(point.x, -74.850021f, 0.00005f));
            CHECK(Near(point.y, 1.5f));
            CHECK(Near(point.z, 78.133804f, 0.00005f));
            CAIFormation fitted{};
            CHECK(corner.Fit(*team, fitted));
            CHECK(fitted.valid[0] && fitted.valid[1] && !fitted.valid[2] && !fitted.valid[3]);
            using Assignment = CornerFormation::Assignment;
            CAITeam split;
            for (auto* member : team->soldiers) {
                const auto expected = member->slot == 3 ? Assignment::First :
                                      member->slot == 2 ? Assignment::Second : Assignment::Formation;
                CHECK(CornerFormation::Assign(*team, *member) == expected);
                split.leader = member;
                CHECK(CornerFormation::Assign(split, *member) == Assignment::First);
                split.leader = nullptr;
                CHECK(CornerFormation::Assign(split, *member) == Assignment::Second);
            }
            CAISoldier unavailable;
            CHECK(CornerFormation::Assign(split, unavailable) == Assignment::Formation);
            auto* leader = team->leader;
            const auto savedDestination = leader->squadDestination;
            const auto slot = fitted.anchor + fitted.offsets[leader->slot];
            leader->squadDestination = slot;
            CHECK(corner.Fit(*team, fitted));
            leader->squadDestination = savedDestination;
            for (auto* member : team->soldiers) {
                if (member == leader) continue;
                const auto saved = member->squadDestination;
                member->squadDestination = slot;
                CHECK(!corner.Fit(*team, fitted));
                CAITeamFireAction occupied;
                CHECK(occupied.Setup(*team, false, 0, aim, true));
                occupied.LateSetup();
                CHECK(occupied.bits == 0x90610 && occupied.losAction);
                occupied.Finish(true);
                member->squadDestination = saved;
                break;
            }
            // ref262 +1. Both children share the projected point but
            // have different delays, origins and progress.
            aim.cosine = -1.5f;
            CAITeamFireAction order;
            CHECK(order.Setup(*team, false, 0, aim, true));
            order.LateSetup();
            CHECK(order.bits == 0x10611 && !order.losAction && order.subs.size() == 3);
            CHECK(order.front[0] && order.front[1] && !order.InPosition());
            if (order.front[0] && order.front[1]) {
                for (int index = 0; index < 2; ++index) {
                    auto* child = order.front[index];
                    CHECK(child->actor.soldier->slot == 3 - index);
                    CHECK(child->orderEdge == corner.edge && child->second == (index == 1));
                    CHECK(Near(child->origin.x, -75.899994f, 0.00005f));
                    CHECK(Near(child->origin.z, 112.649994f + index, 0.00005f));
                    CHECK(Near(child->target.x, point.x) && Near(child->target.y, point.y) &&
                          Near(child->target.z, point.z));
                    // ref271 +2..+6. Neither timer advances during these updates.
                    for (int i = 0; i < 5; ++i) {
                        CHECK(child->Update(0.02f));
                        CHECK(!child->ready && Near(child->delay, float(index)));
                    }
                    CHECK(child->Update(0.019f));
                    CHECK(child->ready && Near(child->delay, float(index) - 0.019f));
                    if (index) CHECK(child->Update(1.0f));
                    auto* path = child->subs.empty() ? nullptr :
                        dynamic_cast<CAISoldierPathAction*>(child->subs.back().get());
                    CHECK(path && path->idle == (index ? IDLE_STD_SIGHT : IDLE_KNL_SIGHT));
                }
                auto* rear = dynamic_cast<CAITeamMoveFormationAction*>(order.subs.back().get());
                CHECK(rear && rear->mflags == 0xb && rear->formation.type == 6 && rear->movePosture == 13);
                CHECK(rear && !rear->formation.valid[2] && !rear->formation.valid[3]);
                order.front[0]->phase = CAISoldierCornerFireAction::Down;
                order.front[1]->phase = CAISoldierCornerFireAction::Moving;
                CHECK(!order.InPosition());
                order.front[1]->phase = CAISoldierCornerFireAction::BeginWatch;
                CHECK(order.InPosition());
            }
            order.Finish(true);
            CHECK(!order.front[0] && !order.front[1] && order.subs.empty());
            CHECK(team->moveActionDepth == moveDepth);
            // 0x27285c: a suppress order gives its corner children Setup's bit 8 (+0xec 0x100) and the team's
            // bullet type, so they fire the suppression burst (0x25a33c)
            CAITeamFireAction suppress;
            CHECK(suppress.Setup(*team, true, 0, aim, true));
            CHECK(suppress.IsSuppress() && suppress.SetupCornerFormation(corner, fitted));
            CHECK(suppress.front[0] && suppress.front[1]);
            for (auto* child : suppress.front)
                if (child) CHECK(child->suppressOrder && child->bullet == 0);
            // 0x273540: the attacks are logged, and the men's bit 29 cleared, only with everybody at rest, ammunition left
            // and the team in position
            {
                CAITeamFireAction log;
                CHECK(log.Setup(*team, true, 0, aim, true));
                log.flags |= CAIAction::kLateSetupDone;
                log.cflags |= 2;  // (goes on without a child)
                auto* man = team->soldiers.back()->human;
                const auto queue = man->queue;
                for (auto* member : team->soldiers)
                    if (!member->human->IsIdle()) member->human->QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
                const auto update = [&] { log.timer = 0, log.bits &= ~0x200u; CHECK(log.Update(0.02f)); return (log.bits & 0x200) != 0; };
                CHECK(!update());  // not in position
                log.bits |= 0x100000;
                const auto mode = man->queue.front().mode;
                man->queue.front().mode = HumanAnim::TRANSITION;
                CHECK(!update());  // one still gets up
                man->queue.front().mode = mode;
                CHECK(update());
                log.Finish(true);
                man->queue = queue;
            }
            suppress.Finish(true);
            CHECK(team->moveActionDepth == moveDepth);
            team->formationType = formationType;
            for (int i = 0; i < 4; ++i) {
                const auto& offset = fitted.offsets[i];
                CHECK(Near(offset.x, i == 0 ? -3.3f : i == 1 ? -2.5f : 0, 0.00005f));
                CHECK(Near(offset.y, 0) && Near(offset.z, i == 2 ? 1 : 0));
            }
        }
    }
    CAIManager::ActionData low;
    low.pos = {-52.11786f, -0.15f, 85.06973f};
    CAIFormation compact;
    CHECK(ai.SetupAction(team, &low, &compact));
    // Lesson 1, tick 43121. PCSX2 preview at the recorded cursor, including the spare slot.
    CHECK(compact.type == 1 && Near(compact.anchor.x, -51.3556f, 0.0001f) &&
          Near(compact.anchor.z, 84.6957f, 0.0001f) && Near(compact.anchor.y, 0));
    for (int i = 0; i < 5; ++i) {
        const auto& o = compact.offsets[i];
        CHECK(Near(o.x, i == 2 || i == 3 ? 0 : -0.8f) && Near(o.y, 0));
        CHECK(Near(o.z, i == 0 || i == 2 ? 0.7f : 0));
    }
    CAIManager::ActionData previewOrder;
    previewOrder.pos = cursor;
    CAIFormation preview;
    CHECK(ai.SetupAction(team, &previewOrder, &preview));
    CHECK(ai.Actions().size() == actionCount && team->moveActionDepth == moveDepth);
    CHECK(team->formationType == formationType && team->flags200 == teamFlags);
    CHUDCmd::Get()->SendCommandOrder();
    CAITeamMoveFormationAction* act = nullptr;
    for (const auto& a : CAIManager::Get()->Actions())
        if (auto* t = dynamic_cast<CAITeamMoveFormationAction*>(a.get())) act = t;
    CHECK(act != nullptr);
    if (!act) return g_failures;
    CHECK(Near(preview.anchor.x, act->formation.anchor.x) && Near(preview.anchor.z, act->formation.anchor.z));
    if (!Near(act->pos.x, actionPos.x, 1e-3f) || !Near(act->pos.y, actionPos.y, 1e-3f) ||
        !Near(act->pos.z, actionPos.z, 1e-3f)) {
        std::fprintf(stderr, "action position %g %g %g, original %g %g %g\n", act->pos.x, act->pos.y, act->pos.z,
                     actionPos.x, actionPos.y, actionPos.z);
        ++g_failures;
    }
    if (std::getenv("FSW_ORDERS_DEBUG") && act->edge) {
        const CAICellEdge* e = act->edge;
        std::printf("edge %g %g -> %g %g cell %s dyn %d bits %x parm %g\n", e->v1.x, e->v1.z, e->v2.x, e->v2.z,
                    e->parent ? e->parent->name.c_str() : "-", int(e->dynamic), e->typeBits, e->typeParm);
        for (int k = -20; k <= 20; ++k) {
            Vec3 p = act->pos;
            p.x += 0.1f * float(k);
            CAICell* c = CAICellmap::Get()->GetCell(p);
            CAICellEdge* n = c ? c->FindNearestEdge(p, false, nullptr, nullptr) : nullptr;
            std::printf("  %+.1f cell %s nearest %s %g %g -> %g %g (%s)\n", 0.1f * float(k), c ? c->name.c_str() : "-",
                        n == e ? "WALL" : "other", n ? n->v1.x : 0, n ? n->v1.z : 0, n ? n->v2.x : 0, n ? n->v2.z : 0,
                        n && n->parent ? n->parent->name.c_str() : "-");
        }
    }
    // (to 1e-6: the EE FPU truncates, 1 / 24.3 x 24.3 gives 0.99999994 there and 1 in IEEE)
    if (!Near(act->facing.x, actionFacing.x, 1e-6f) || !Near(act->facing.y, actionFacing.y, 1e-6f) ||
        !Near(act->facing.z, actionFacing.z, 1e-6f)) {
        std::fprintf(stderr, "action facing %.9g %.9g %.9g, original %.9g %.9g %.9g\n", act->facing.x, act->facing.y,
                     act->facing.z, actionFacing.x, actionFacing.y, actionFacing.z);
        ++g_failures;
    }
    // 50 Hz: the AI's actions (ProcessGame's AI slot), then the objects
    const float dt = 0.02f;
    std::map<int, int> got;  // human -> the tick its path showed up
    std::map<int, std::vector<Vec3>> gotPts;
    for (int t = orderTick + 1; t <= lastTick + 400; ++t) {
        CAIManager::Get()->Update(dt);
        for (auto& o : m.sim.objects) o->Update(dt);
        for (const auto& [i, r] : paths) {
            auto* s = dynamic_cast<CSoldier*>(humans[size_t(i)]);
            if (s && !got.count(i) && !s->path.empty()) {
                got[i] = t;
                for (const auto& w : s->path) gotPts[i].push_back(w.pos);
            }
        }
    }
    // Compare the stagger here. The full mission route also checks the gesture and the first path's tick.
    std::vector<std::pair<int, int>> want, have;
    for (const auto& [i, r] : paths) want.push_back({r.tick, i});
    for (const auto& [i, t] : got) have.push_back({t, i});
    std::sort(want.begin(), want.end());
    std::sort(have.begin(), have.end());
    CHECK(have.size() == want.size());
    for (size_t k = 0; k < want.size() && k < have.size(); ++k) {
        const int gw = int(k) ? want[k].first - want[k - 1].first : 0;
        const int gh = int(k) ? have[k].first - have[k - 1].first : 0;
        std::printf("  human %d: path at +%d (gap %d), original human %d at +%d (gap %d)\n", have[k].second,
                    have[k].first - orderTick, gh, want[k].second, want[k].first - orderTick, gw);
        CHECK(have[k].second == want[k].second);
        CHECK(std::abs(gh - gw) <= 1);
    }
    // the paths: two points, the soldier's feet and its slot
    float worstPath = 0, worstEnd = 0;
    for (const auto& [i, r] : paths) {
        const auto& g = gotPts[i];
        CHECK(g.size() == r.pts.size());
        for (size_t k = 0; k < g.size() && k < r.pts.size(); ++k) {
            const float e = std::max({std::fabs(g[k].x - r.pts[k].x), std::fabs(g[k].y - r.pts[k].y),
                                      std::fabs(g[k].z - r.pts[k].z)});
            worstPath = std::max(worstPath, e);
            std::printf("  human %d point %zu: %.4f %.4f %.4f, original %.4f %.4f %.4f\n", i, k, g[k].x, g[k].y,
                        g[k].z, r.pts[k].x, r.pts[k].y, r.pts[k].z);
        }
    }
    // where they stop (the soldiers PCSX2's trace saw stop; their slot otherwise)
    for (const auto& [i, r] : paths) {
        auto* s = dynamic_cast<CSoldier*>(humans[size_t(i)]);
        const Vec3 p = s->lodPos;
        const Vec3 w = end[i];
        const bool stopped = !(Near(w.x, start[i].x, 1e-3f) && Near(w.z, start[i].z, 1e-3f)) &&
                             std::fabs(w.x - r.pts.back().x) < 0.05f && std::fabs(w.z - r.pts.back().z) < 0.05f;
        const Vec3 ref = stopped ? w : r.pts.back();
        const float e = std::max(std::fabs(p.x - ref.x), std::fabs(p.z - ref.z));
        worstEnd = std::max(worstEnd, e);
        std::printf("  human %d stops at %.4f %.4f %.4f (moving %d), original %.4f %.4f %.4f%s\n", i, p.x, p.y, p.z,
                    int(!s->path.empty() || !s->IsIdle()), ref.x, ref.y, ref.z, stopped ? "" : " (its slot)");
    }
    std::printf("ai_tests --orders: paths at most %g off, stops at most %g off\n", worstPath, worstEnd);
    CHECK(worstPath <= 0.15f);
    CHECK(worstEnd <= 0.15f);
    // Lesson 1, live SetupAction at PCSX2 tick 43125. Place Alpha on
    // the same edge and issue the same unsnapped order as the probe.
    const float wallStart[] = {101.8502f, 101.0494f, 102.6499f, 100.2495f};
    const float wallEnd[] = {103.3f, 104.1f, 105.9f, 105.f};
    for (auto* member : team->soldiers) {
        CHECK(member->slot < 4);
        if (member->slot >= 4) return 1;
        member->human->SetCurrPosition({-75.35f, 0, wallStart[member->slot]});
        member->UpdateCaches();
    }
    CAIManager::ActionData order;
    order.pos = {-75.35f, 0, 105};
    CHECK(ai.SetupAction(team, &order));
    CHECK(order.flags & 2);
    if (ai.Actions().empty()) return 1;
    const auto* stack = dynamic_cast<CAITeamStackAction*>(ai.Actions().front().get());
    CHECK(stack && stack->subs.size() == 5);
    if (!stack) return 1;
    for (int i = 0; i < 4; ++i)
        CHECK(Near(stack->formation.anchor.z + stack->formation.offsets[i].z, wallEnd[i], 0.001f));
    int elapsed = 0;
    while (elapsed < 600 && !ai.Actions().empty()) {
        ai.Update(dt);
        for (auto& o : m.sim.objects) o->Update(dt);
        ++elapsed;
    }
    CHECK(ai.Actions().empty() && team->moveActionDepth == 0);
    CHECK(team->formationType == 1 && Near(team->formationPos.z, 105));
    for (auto* member : team->soldiers) {
        const auto p = member->GetFeetPos();
        std::printf("wall slot %u at tick +%d: %.5f %.5f %.5f\n", unsigned(member->slot), elapsed, p.x, p.y, p.z);
        CHECK(Near(p.x, -75.35f, 0.01f) && Near(p.z, wallEnd[member->slot], 0.01f));
        CHECK(!member->squadDestination);
    }
    // Private Lesson 1 ref177. Queue while a fast move is active.
    CAIManager::ActionData fast;
    fast.flags = 1;
    fast.pos = {-71, 0, 107};
    // SetupAction 0x29bf60 skips cancellation only for the preview.
    // An old soldier action would keep the next corner peek waiting.
    CAIAction individual;
    CHECK(individual.Setup({team->leader, nullptr}, 0, 0));
    CAIFormation previewFormation;
    auto fastPreview = fast;
    CHECK(ai.SetupAction(team, &fastPreview, &previewFormation));
    CHECK(!individual.Finished());
    CHECK(ai.SetupAction(team, &fast));
    CHECK(individual.Finished());
    MFireOrder fire;
    fire.team = UIGetTeamID(team);
    fire.box.pos = {-60, 1, 107};
    fire.box.dir = {1, 0, 0};
    fire.box.viewerPos = fire.box.cameraPos = {-71, 1, 107};
    ai.HandleFireOrder(fire);
    CHECK(!GetFireActionPtr(team));
    fire.box.pos.x = -55;
    ai.HandleFireOrder(fire);
    CHECK(!GetFireActionPtr(team));
    fire.box.pos.x = 0;  // the queue owns the replacement message
    for (int tick = 0; tick < 600 && !GetFireActionPtr(team); ++tick) {
        ai.Update(dt);
        for (auto& o : m.sim.objects) o->Update(dt);
    }
    const auto* dispatched = GetFireActionPtr(team);
    CHECK(dispatched && Near(dispatched->box.pos.x, -55));
    CHECK(team->moveActionDepth == 0);

    // Private Lesson 1 ref213, frames 43125 and 43135. An ordinary
    // unsplit team replaces its previous move before manager cleanup.
    CAIManager::ActionData firstMove, secondMove;
    firstMove.flags = secondMove.flags = 1;
    firstMove.pos = {-71, 0, 107};
    secondMove.pos = {-75.35f, 0, 105};
    CHECK(!(team->flags200 & 4));
    CHECK(ai.SetupAction(team, &firstMove));
    const auto* previousMove = ai.Actions().front().get();
    CHECK(!previousMove->Finished());
    CHECK(ai.SetupAction(team, &secondMove));
    CHECK(previousMove->Finished() && !ai.Actions().front()->Finished());

    // Team reactions can consume a queued order before the move ends.
    // The usual idle pass must leave it pending, and dispatch cannot
    // requeue it on the very same move.
    fire.box.pos.x = -54;
    ai.HandleFireOrder(fire);
    CHECK(ai.HaveQueuedFireAction(*team));
    ai.UseQueuedFireAction(*team);
    // 0x271828 sets both preservation bits. The earlier order survives
    // both move requests until the queued replacement is dispatched.
    CHECK(ai.HaveQueuedFireAction(*team) && GetFireActionPtr(team) == dispatched);
    CHECK(dispatched && !dispatched->Finished() && Near(dispatched->box.pos.x, -55));
    {
        CAIAction atomic;
        CHECK(atomic.Setup({nullptr, team}, 0, 0));
        atomic.flags |= CAIAction::kAtomic;
        const auto count = team->actions.size();
        ai.HandleCancelOrder(fire.team);
        CHECK(!ai.HaveQueuedFireAction(*team) && team->actions.size() == count && !atomic.Finished());
    }
    ai.HandleFireOrder(fire);
    CHECK(ai.HaveQueuedFireAction(*team));
    ai.UseQueuedFireAction(*team, true);
    CHECK(!ai.HaveQueuedFireAction(*team));
    const auto* replacement = GetFireActionPtr(team);
    CHECK(dispatched && dispatched->Finished());
    CHECK(replacement && Near(replacement->box.pos.x, -54));
    // A background child supplies IsMoving even when the foreground
    // action supplying IsBusy is a different order.
    CAITeamMoveFormationAction child;
    CHECK(child.CAISequenceAction::Setup({nullptr, team}, 0, 0));
    child.team = team;
    child.flags |= CAIAction::kBackground;
    child.mflags = 0x10;
    fire.box.pos.x = -53;
    ai.HandleFireOrder(fire);
    CHECK(ai.HaveQueuedFireAction(*team) && !child.Finished() && GetFireActionPtr(team) == replacement);
    child.Finish(true);
    ai.HandleFireOrder(fire);
    CHECK(!ai.HaveQueuedFireAction(*team) && replacement && replacement->Finished());
    CHECK(GetFireActionPtr(team) && Near(GetFireActionPtr(team)->box.pos.x, -53));
    return g_failures;
}

// ---- tools/routes/mout1_move.route against PCSX2 (the route's FSW_DEV_TRACE log, ordercap.py checkpoints)
static int routeTest(const char* logPath, const char* refPath, const char* stepsPath = nullptr) {
    const int kVBlankToTick = 3354;  // MissionHandler::_nFrames = the port's VBlank - 3354 (the trace's t)
    struct Human {
        Vec3 p;
        float facing = 0;
        int waypoints = 0;
    };
    std::map<int, Vec3> cursor;                    // tick -> the port's cursor
    std::map<int, std::map<int, Human>> humans;    // tick -> human -> position
    std::map<int, std::pair<int, std::vector<Vec3>>> paths;  // human -> (tick, points)
    std::pair<int, Vec3> action{-1, {}}, turn{-1, {}};
    struct Hud {
        std::string state;
        int viewed = -1, selected = -1;
    };
    std::map<int, Hud> hud;  // tick -> the HUD's state and its viewed / selected humans
    struct Fire {
        int tick = -1;
        Vec3 target, pos, dir;
        float cosine = 0;
        unsigned bits = 0;
    } fire;
    std::map<int, std::pair<float, float>> tcursor;          // tick -> the target cursor's yaw / pitch
    std::map<int, std::map<int, std::pair<float, Vec3>>> cone;  // tick -> human -> the fire sector cone
    std::map<int, std::pair<unsigned, unsigned>> seeds;      // tick -> the AI / camera random seeds after it
    std::map<int, std::map<int, int>> posture;                  // tick -> human -> the stop posture (cone lines)
    {
        std::ifstream in(logPath);
        std::string line;
        while (std::getline(in, line)) {
            const size_t at = line.find("trace: v=");
            if (at == std::string::npos) continue;
            std::istringstream ls(line.substr(at + 9));
            unsigned v = 0;
            std::string t, what;
            ls >> v >> t >> what;
            // MissionHandler::_nFrames after the tick: the trace's t (= VBlank - 3354; the presses of the orders
            // routes come at VBlank = the PCSX2 key's nFrames + 3354, so the order shows up on the original's tick)
            const int tick = t.size() > 2 ? std::atoi(t.c_str() + 2) : int(v) - kVBlankToTick;
            Vec3 p;
            int i = 0, n = 0;
            if (what == "cursor" && (ls >> p.x >> p.y >> p.z)) cursor[tick] = p;
            else if (what == "action" && (ls >> p.x >> p.y >> p.z) && action.first < 0) action = {tick, p};
            else if (what == "turn" && (ls >> p.x >> p.y >> p.z) && turn.first < 0) turn = {tick, p};
            else if (what == "fire" && fire.tick < 0) {
                std::string b, d, c, bi;
                Fire f;
                if (ls >> f.target.x >> f.target.y >> f.target.z >> b >> f.pos.x >> f.pos.y >> f.pos.z >> d >> f.dir.x >>
                    f.dir.y >> f.dir.z >> c >> f.cosine >> bi >> std::hex >> f.bits) {
                    f.tick = tick;
                    fire = f;
                }
            } else if (what == "tcursor") {
                int st = 0;
                float yaw = 0, pitch = 0;
                if (ls >> st >> yaw >> pitch) tcursor[tick] = {yaw, pitch};
            } else if (what == "posture") {
                int st = -1;
                if (ls >> i >> st) posture[tick][i] = st;
            } else if (what == "cone") {
                float c = 0;
                std::string pw;
                int st = -1;
                if (ls >> i >> c >> p.x >> p.y >> p.z) {
                    cone[tick][i] = {c, p};
                    if (ls >> pw >> st && pw == "posture") posture[tick][i] = st;
                }
            }
            else if (what == "rand") {
                std::string cam;
                unsigned ai = 0, c = 0;
                if (ls >> std::hex >> ai >> cam >> c) seeds[tick] = {ai, c};
            }
            else if (what == "hud") {
                Hud h;
                std::string flags;
                if (ls >> h.state >> flags >> h.viewed >> h.selected) hud[tick] = h;
            }
            else if (what == "human") {
                std::string facing, wp;
                Human h;
                if (ls >> i >> h.p.x >> h.p.y >> h.p.z >> facing >> h.facing >> wp >> h.waypoints) humans[tick][i] = h;
            } else if (what == "path" && (ls >> i >> n) && !paths.count(i)) {
                std::vector<Vec3> pts;
                for (int k = 0; k < n && (ls >> p.x >> p.y >> p.z); ++k) pts.push_back(p);
                paths[i] = {tick, pts};
            }
        }
    }
    CHECK(!humans.empty());
    if (humans.empty()) return 1;
    int cursorBad = 0, posBad = 0, relBad = 0, stopBad = 0, pathBad = 0, facingBad = 0;
    float worstCursor = 0, worstPos = 0, worstRel = 0, worstStop = 0, worstPath = 0, worstFacing = 0;
    std::vector<std::pair<int, int>> want, have;  // (path tick, human)
    std::map<int, int> wantStart;
    auto dxz = [](const Vec3& a, const Vec3& b) { return std::max(std::fabs(a.x - b.x), std::fabs(a.z - b.z)); };
    std::ifstream in(refPath);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        std::string k;
        ls >> k;
        int tick = 0, i = 0, n = 0;
        Vec3 p;
        if (k == "cursor" && (ls >> tick >> p.x >> p.y >> p.z)) {
            // the cursor is free running from the stick's first tick on (dt per tick: the port's 20 ms against the
            // original's 17..26 ms)
            const auto it = cursor.find(tick);
            const float e = it == cursor.end() ? 1e9f : dxz(it->second, p);
            worstCursor = std::max(worstCursor, e);
            std::printf("  cursor at %d: %s, original %.4f %.4f (%.3f off)\n", tick,
                        it == cursor.end() ? "-" : (std::to_string(it->second.x) + " " + std::to_string(it->second.z)).c_str(),
                        p.x, p.z, e);
            if (e > 0.3f) ++cursorBad;
        } else if (k == "action" && (ls >> tick >> p.x >> p.y >> p.z)) {
            const float e = action.first < 0 ? 1e9f : dxz(action.second, p);
            std::printf("  order at %d: %.4f %.4f %.4f, original at %d: %.4f %.4f %.4f\n", action.first,
                        action.second.x, action.second.y, action.second.z, tick, p.x, p.y, p.z);
            CHECK(action.first >= 0 && std::abs(action.first - tick) <= 2 && e <= 0.3f && std::fabs(action.second.y - p.y) < 1e-3f);
        } else if (k == "turn" && (ls >> tick >> p.x >> p.y >> p.z)) {
            // the reorient's CAITeamTurnAction +0x30: the camera's heading when Cross went up
            const float e = turn.first < 0 ? 1e9f : std::max(dxz(turn.second, p), std::fabs(turn.second.y - p.y));
            std::printf("  turn at %d: %.5f %.5f %.5f, original at %d: %.5f %.5f %.5f\n", turn.first, turn.second.x,
                        turn.second.y, turn.second.z, tick, p.x, p.y, p.z);
            CHECK(turn.first >= 0 && std::abs(turn.first - tick) <= 2 && e <= 0.01f);
        } else if (k == "hud") {
            // a change of the HUD's state or its selected soldier: the port's must come within 3 ticks
            Hud want;
            if (!(ls >> tick >> want.state >> want.viewed >> want.selected)) continue;
            int at = -1;
            for (const auto& [t, h] : hud)
                if (t >= tick - 5 && h.state == want.state && h.viewed == want.viewed && h.selected == want.selected) {
                    at = t;
                    break;
                }
            std::printf("  hud %s viewed %d selected %d at %d, original at %d\n", want.state.c_str(), want.viewed,
                        want.selected, at, tick);
            CHECK(at >= 0 && std::abs(at - tick) <= 3);
        } else if (k == "tcursor") {
            // the target cursor's yaw / pitch: the camera's heading when Square went up, then the stick's steps
            float yaw = 0, pitch = 0;
            if (!(ls >> tick >> yaw >> pitch)) continue;
            const auto it = tcursor.find(tick);
            std::printf("  target cursor at %d: %s, original %.5f %.5f\n", tick,
                        it == tcursor.end() ? "-" : (std::to_string(it->second.first) + " " +
                                                     std::to_string(it->second.second)).c_str(), yaw, pitch);
            CHECK(it != tcursor.end() && std::fabs(it->second.first - yaw) < 1e-3f && std::fabs(it->second.second - pitch) < 1e-4f);
        } else if (k == "fire") {
            // the CAITeamFireAction: the box's direction and cosine and the order's bits as the original's; the box's
            // origin (the viewed soldier's eye) and so the target point are 0.11 m apart across the aim: CHuman::
            // GetHeadPos keeps the head of the first call while idle, and the original's first call comes from AI
            // parts not ported yet (perception), before the idle animation moved the head (notes/PROGRESS.md)
            Fire w;
            std::string bits;
            if (!(ls >> tick >> w.target.x >> w.target.y >> w.target.z >> w.pos.x >> w.pos.y >> w.pos.z >> w.dir.x >>
                  w.dir.y >> w.dir.z >> w.cosine >> bits))
                continue;
            w.bits = unsigned(std::stoul(bits, nullptr, 16));
            std::printf("  fire at %d: target %.4f %.4f %.4f box %.4f %.4f %.4f dir %.5f %.5f %.5f cos %.7f bits %08x\n"
                        "    original at %d: target %.4f %.4f %.4f box %.4f %.4f %.4f dir %.5f %.5f %.5f cos %.7f bits %08x\n",
                        fire.tick, fire.target.x, fire.target.y, fire.target.z, fire.pos.x, fire.pos.y, fire.pos.z,
                        fire.dir.x, fire.dir.y, fire.dir.z, double(fire.cosine), fire.bits, tick, w.target.x, w.target.y,
                        w.target.z, w.pos.x, w.pos.y, w.pos.z, w.dir.x, w.dir.y, w.dir.z, double(w.cosine), w.bits);
            const float dirE = std::max(dxz(fire.dir, w.dir), std::fabs(fire.dir.y - w.dir.y));
            CHECK(fire.tick >= 0 && std::abs(fire.tick - tick) <= 2 && dirE < 0.002f &&
                  std::fabs(fire.cosine - w.cosine) < 1e-6f && fire.bits == w.bits);
            CHECK(dxz(fire.pos, w.pos) < 0.15f && std::fabs(fire.pos.y - w.pos.y) < 1e-3f);
            CHECK(dxz(fire.target, w.target) < 0.15f && std::fabs(fire.target.y - w.target.y) < 1e-3f);
        } else if (k == "cone") {
            // the fire sector cone: its cosine and its heading
            float c = 0;
            if (!(ls >> tick >> i >> c >> p.x >> p.y >> p.z)) continue;
            const auto it = cone.find(tick);
            const bool have = it != cone.end() && it->second.count(i);
            float e = 1e9f;
            if (have) {
                const Vec3& d = it->second[i].second;
                e = std::fabs(std::atan2(d.x, d.z) - std::atan2(p.x, p.z));
                std::printf("  human %d cone at %d: %.7f %.5f %.5f %.5f, original %.7f %.5f %.5f %.5f\n", i, tick,
                            double(it->second[i].first), d.x, d.y, d.z, double(c), p.x, p.y, p.z);
            }
            CHECK(have && std::fabs(it->second[i].first - c) < 1e-6f && e < 0.02f);
        } else if (k == "posture" && (ls >> tick >> i >> n)) {
            // CHuman +0x1b8 (the requested idle posture) changes to `n` (CAISoldierGetLOSAction's kneel after its
            // desync wait): the tick ours changes, within one tick (the order itself reaches the AI 2 ticks before
            // the original's, see "fire"; from it to the kneels ours take one tick more)
            auto get = [&](int t) {
                const auto it = posture.find(t);
                return it != posture.end() && it->second.count(i) ? it->second[i] : -1;
            };
            int at = -1;
            for (int t = tick - 3; t <= tick + 3 && at < 0; ++t)
                if (get(t) == n && get(t - 1) != n && get(t - 1) != -1) at = t;
            std::printf("  human %d posture %d at %d, original at %d\n", i, n, at, tick);
            CHECK(at >= 0 && std::abs(at - tick) <= 1);
        } else if (k == "firefacing" && (ls >> tick >> i >> p.x)) {
            // the soldiers turned to the target point (0.11 m off across the aim, see "fire": up to 0.015 here)
            const auto it = humans.find(tick);
            const bool have = it != humans.end() && it->second.count(i);
            float e = have ? std::fabs(it->second[i].facing - p.x) : 1e9f;
            e = std::min(e, std::fabs(e - 6.2831855f));
            std::printf("  human %d facing at %d: %.5f, original %.5f\n", i, tick, have ? it->second[i].facing : 0.0f, p.x);
            CHECK(have && e < 0.02f);
        } else if (k == "facing" && (ls >> tick >> i >> p.x)) {
            // CHuman +0xb0 once the turns are over (the AI's random delays differ: the start ticks are not compared)
            const auto it = humans.find(tick);
            if (it == humans.end() || !it->second.count(i)) {
                ++facingBad;
                continue;
            }
            float e = std::fabs(it->second[i].facing - p.x);
            e = std::min(e, std::fabs(e - 6.2831855f));
            worstFacing = std::max(worstFacing, e);
            std::printf("  human %d facing at %d: %.5f, original %.5f\n", i, tick, it->second[i].facing, p.x);
            if (e > 0.01f) ++facingBad;
        } else if (k == "pos" && (ls >> tick >> i >> p.x >> p.y >> p.z)) {
            const auto it = humans.find(tick);
            if (it == humans.end() || !it->second.count(i)) {
                ++posBad;
                continue;
            }
            const float e = dxz(it->second[i].p, p);
            worstPos = std::max(worstPos, e);
            if (e > 0.01f) {
                ++posBad;
                std::printf("  human %d at %d: %.4f %.4f, original %.4f %.4f\n", i, tick, it->second[i].p.x,
                            it->second[i].p.z, p.x, p.z);
            }
        } else if (k == "path" && (ls >> i >> tick >> n)) {
            std::vector<Vec3> pts;
            for (int q = 0; q < n && (ls >> p.x >> p.y >> p.z); ++q) pts.push_back(p);
            want.push_back({tick, i});
            wantStart[i] = tick;
            const auto it = paths.find(i);
            if (it == paths.end() || it->second.second.size() != pts.size()) {
                ++pathBad;
                continue;
            }
            have.push_back({it->second.first, i});
            for (size_t q = 0; q < pts.size(); ++q) {
                const float e = std::max(dxz(it->second.second[q], pts[q]), std::fabs(it->second.second[q].y - pts[q].y));
                worstPath = std::max(worstPath, e);
                std::printf("  human %d path point %zu: %.4f %.4f %.4f, original %.4f %.4f %.4f\n", i, q,
                            it->second.second[q].x, it->second.second[q].y, it->second.second[q].z, pts[q].x, pts[q].y,
                            pts[q].z);
            }
        } else if (k == "rel" && (ls >> i >> n >> p.x >> p.y >> p.z)) {
            // Compare movement from each soldier's own SetPath tick. The first start is also checked below.
            const auto pit = paths.find(i);
            if (pit == paths.end()) {
                ++relBad;
                continue;
            }
            const auto it = humans.find(pit->second.first + n);
            if (it == humans.end() || !it->second.count(i)) {
                ++relBad;
                continue;
            }
            const float e = dxz(it->second[i].p, p);
            worstRel = std::max(worstRel, e);
            std::printf("  human %d %3d ticks into its move: %.4f %.4f, original %.4f %.4f (%.3f off)\n", i, n,
                        it->second[i].p.x, it->second[i].p.z, p.x, p.z, e);
            if (e > 0.6f) ++relBad;
        } else if (k == "stop" && (ls >> i >> tick >> p.x >> p.y >> p.z)) {
            const auto pit = paths.find(i);
            if (pit == paths.end()) {
                ++stopBad;
                continue;
            }
            // the port's soldier where it stopped (its waypoints gone), the same time after its SetPath
            int at = -1;
            for (const auto& [t, hs] : humans)
                if (t > pit->second.first && hs.count(i) && hs.at(i).waypoints == 0) {
                    at = t;
                    break;
                }
            if (at < 0) {
                ++stopBad;
                continue;
            }
            const Vec3 q = humans[at][i].p;
            const float e = dxz(q, p);
            worstStop = std::max(worstStop, e);
            std::printf("  human %d stops %d ticks into its move at %.4f %.4f, original %d ticks: %.4f %.4f (%.3f off)\n",
                        i, at - pit->second.first, q.x, q.z, tick - wantStart[i], p.x, p.z, e);
            if (e > 0.3f) ++stopBad;
        }
    }
    // the AI and camera random seeds after every tick against the PCSX2 run's (the steps file's S <tick> <ms> <AI>
    // <camera>, tools/pcsx2/randhook.py), up to the checkpoints' "seedsto" tick (default: every tick)
    if (stepsPath) {
        int seedsTo = 1 << 30;
        {
            std::ifstream rin(refPath);
            while (std::getline(rin, line))
                if (line.rfind("seedsto ", 0) == 0) seedsTo = std::atoi(line.c_str() + 8);
        }
        std::ifstream sin(stepsPath);
        int compared = 0, aiBad = 0, camBad = 0, firstBad = -1;
        while (std::getline(sin, line)) {
            std::istringstream ls(line);
            std::string k;
            int tick = 0, ms = 0;
            unsigned ai = 0, cam = 0;
            if (!(ls >> k >> tick >> ms) || k != "S" || tick > seedsTo) continue;
            if (!(ls >> std::hex >> ai >> cam)) continue;
            const auto it = seeds.find(tick);
            ++compared;
            const bool a = it != seeds.end() && it->second.first == ai, c = it != seeds.end() && it->second.second == cam;
            aiBad += !a;
            camBad += !c;
            if ((!a || !c) && firstBad < 0) {
                firstBad = tick;
                std::printf("  seeds at %d: %08x %08x, original %08x %08x\n", tick, it == seeds.end() ? 0u : it->second.first,
                            it == seeds.end() ? 0u : it->second.second, ai, cam);
            }
        }
        std::printf("ai_tests --route: %d ticks' seeds compared (to %d): AI %d bad, camera %d bad\n", compared,
                    std::min(seedsTo, 99999), aiBad, camBad);
        CHECK(compared > 0 && aiBad == 0 && camBad == 0);
    }
    std::sort(want.begin(), want.end());
    std::sort(have.begin(), have.end());
    CHECK(want.size() == have.size());
    for (size_t q = 0; q < want.size() && q < have.size(); ++q) {
        const int gw = q ? want[q].first - want[q - 1].first : 0, gh = q ? have[q].first - have[q - 1].first : 0;
        std::printf("  path %zu: human %d at %d (gap %d), original human %d at %d (gap %d)\n", q, have[q].second,
                    have[q].first, gh, want[q].second, want[q].first, gw);
        CHECK(have[q].second == want[q].second);
        if (q == 0) CHECK(have[q].first == want[q].first);
        CHECK(std::abs(gh - gw) <= 1);
    }
    std::printf("ai_tests --route: cursor at most %.3f off (%d bad), standing soldiers %.4f (%d bad), paths %.3f (%d bad), "
                "moves %.3f (%d bad), stops %.3f (%d bad), facings %.4f (%d bad)\n", worstCursor, cursorBad, worstPos,
                posBad, worstPath, pathBad, worstRel, relBad, worstStop, stopBad, worstFacing, facingBad);
    CHECK(cursorBad == 0 && posBad == 0 && pathBad == 0 && worstPath <= 0.3f && relBad == 0 && stopBad == 0 &&
          facingBad == 0);
    return g_failures;
}

// The fire orders' pure parts: the action signals, the at-ease postures, the target cursor's frame and box
static void testFire() {
    using namespace fsw::game;
    // CAIAction::Signal 0x28f290: the end step finishes, the start step resumes, step 0 is always true
    {
        CAIAction a;
        CHECK(a.Setup(AIActorRef{}, 2, 4));
        CHECK((a.flags & CAIAction::kSuspended) != 0);  // a later start begins suspended
        CHECK(!a.Signal(1) && (a.flags & CAIAction::kSuspended));
        CHECK(a.Signal(2) && !(a.flags & CAIAction::kSuspended) && !a.Finished());
        CHECK(a.Signal(0));
        CHECK(a.Signal(4) && a.Finished());
    }
    // Queue suspends only running siblings, then resumes in reverse order.
    {
        struct Child : CAIAction {
            std::vector<CAIAction*>* log;
            void Resume() override { log->push_back(this); CAIAction::Resume(); }
        };
        CAISoldier soldier;
        std::vector<CAIAction*> log;
        Child old, preserved;
        old.log = preserved.log = &log;
        CAIAction finished, later, order;
        CHECK(old.Setup({&soldier}, 0, 0) && finished.Setup({&soldier}, 0, 0));
        finished.Finish(true);
        CHECK(later.Setup({&soldier}, 2, 0) && preserved.Setup({&soldier}, 0, 0));
        preserved.flags |= CAIAction::kPreserveOnCancel;
        CHECK(order.Setup({&soldier}, 0, 0));
        {
            CAIAction temporary;
            CHECK(temporary.Setup({&soldier}, 0, 0));
            order.Queue();
            CHECK(temporary.flags == 5);
        }
        CHECK(order.flags == 0x401 && preserved.flags == 0x105 && old.flags == 5);
        CHECK(finished.flags == 3 && later.flags == 5);
        order.LateSetup();
        CHECK(!preserved.Finished());
        order.Finish(false);
        CHECK(log.size() == 2 && log[0] == &old && log[1] == &preserved);
        CHECK(preserved.flags == 0x101 && later.flags == 5 && finished.flags == 3 && old.flags == 1);
    }
    // CAIAction::Update 0x28f1b8, including the training surrender exception.
    {
        CSoldier body, buddy;
        CAISoldier soldier, other;
        soldier.body = &body;
        other.body = &buddy;
        CAIAction action;
        CHECK(action.Setup({&soldier, nullptr}, 0, 0));
        CHECK(action.Update(.02f));
        soldier.actorFlags &= ~2u;
        CHECK(!action.Update(.02f) && !action.Finished());
        soldier.actorFlags |= 2u;
        const int prior = CSettings::Get()->missionIndex;
        CSettings::Get()->missionIndex = 0;
        body.bodyState = 6;
        CHECK(action.Update(.02f));
        body.bodyReleased = true;
        action.Suspend();
        CHECK(!action.Update(.02f) && !action.Finished());
        action.Resume();
        CHECK(!action.Update(.02f) && action.Finished());
        body.bodyReleased = false;
        CSettings::Get()->missionIndex = -1;
        CAIAction campaign;
        CHECK(campaign.Setup({&soldier, nullptr}, 0, 0));
        CHECK(!campaign.Update(.02f) && campaign.Finished());
        CSettings::Get()->missionIndex = prior;
        CAITeam team;
        team.soldiers = {&soldier, &other};
        team.flags200 |= 4;
        CAIAction group;
        CHECK(group.Setup({nullptr, &team}, 0, 0));
        CHECK(group.Update(.02f));
        buddy.bodyState = 4;
        CHECK(!group.Update(.02f) && group.Finished());
    }
    // 0x2a2d00 resumes the entire sequence at its deferred start.
    {
        CAISequenceAction sequence;
        CHECK(sequence.Setup({}, 3, 7));
        sequence.flags |= CAIAction::kNoStep;
        sequence.step = 1;
        CAIAction& action = sequence;
        CHECK(action.Signal(3));
        CHECK(sequence.step == 3 && sequence.end == 7);
        CHECK(!(sequence.flags & CAIAction::kSuspended) && (sequence.flags & CAIAction::kNoStep));
        sequence.step = 5;
        action.Suspend();
        action.Resume();
        CHECK(sequence.step == 3 && !sequence.Finished());
    }
    // a sequence's sub-action kept out of the step count (0x40, the team fire's point fires) starts at its step through
    // CAICompoundAction::SignalAll
    {
        struct Seq : CAISequenceAction {};
        Seq q;
        CHECK(q.Setup(AIActorRef{}, 0, 0));
        auto sub = std::make_unique<CAIAction>();
        CHECK(sub->Setup(AIActorRef{}, 1, 0));
        sub->flags |= CAIAction::kNoStep;
        CAIAction* p = sub.get();
        q.AddSubAction(std::move(sub));
        CHECK((p->flags & CAIAction::kSuspended) != 0);
        q.Update(0.02f);  // nothing at step 0 holds the sequence: step 1, the sub-action resumed
        CHECK(q.step == 1 && !(p->flags & CAIAction::kSuspended));
    }
    // CAISoldier::IsAtEasePosture 0x247798
    CHECK(IsAtEasePosture(0) && IsAtEasePosture(2) && IsAtEasePosture(19) && IsAtEasePosture(22));
    CHECK(!IsAtEasePosture(1) && !IsAtEasePosture(3) && !IsAtEasePosture(4) && !IsAtEasePosture(23));
    {
        CSoldier body;
        CWeapon weapon;
        CAISoldier soldier;
        soldier.human = &body;
        body.weapons[0] = &weapon;
        weapon.fireMode = 3;
        weapon.bulletType = 2;
        weapon.envDamage = true;
        soldier.SetFireSectorCone(0.5f, {0, 0, 1});

        // CAITeamFireAction::LateSetup 0x272ab0: the team action's +0x328 bits 5 / 2 / 12 / 13 become the point
        // fire's no scan (4), ammunition check (5: the suppress order fires at the area without a threat), 15 and 16;
        // the pool (9) always
        {
            CAISoldierPointFireAction area;
            CHECK(area.Setup(soldier, {0, 0, 10}, 1, 2, nullptr, 0x4u));
            CHECK((area.bits & 0x20) && (area.bits & 0x200) && !(area.bits & 0x10) && area.bullet == 2);
            CAISoldierPointFireAction other;
            CHECK(other.Setup(soldier, {0, 0, 10}, 1, 1, nullptr, 0x20u | 0x1000u | 0x2000u));
            CHECK((other.bits & 0x10) && !(other.bits & 0x20) && (other.bits & 0x8000) && (other.bits & 0x10000));
            CHECK(soldier.KillActions());
        }

        CAISoldierPointFireAction pending;
        CHECK(pending.Setup(soldier, {0, 0, 10}, 1, 1, nullptr, 0u));
        CHECK(soldier.KillActions() && pending.Finished());
        CHECK(weapon.fireMode == 3 && weapon.bulletType == 2 && weapon.envDamage);
        CHECK(soldier.coneOn);

        CAISoldierPointFireAction active;
        CHECK(active.Setup(soldier, {0, 0, 10}, 0, 1, nullptr, 0u));
        active.bits |= 0x10;  // Skip the scanner so this case exercises weapon setup in isolation.
        active.LateSetup();
        CHECK(weapon.bulletType == 1);
        soldier.body = &body;
        body.queue.emplace_back();
        body.queue.front().mode = HumanAnim::MOVE;
        body.curAngle = -1.365f;
        soldier.scanTimer = 2;
        for (int move = MOVE_RSH60; move <= MOVE_RSH; ++move) {
            body.moveReq = move;
            body.bClearTweaks = false;
            CHECK(active.Update(0.02f));
            const bool special = move != MOVE_RSH270 && move != MOVE_RSH;
            CHECK(body.bClearTweaks == special);
            CHECK(soldier.scanTimer == 2);
            if (special) {
                CHECK(Near(soldier.scanDir.x, soldier.GetCurrFacing().x));
                CHECK(Near(soldier.scanDir.z, soldier.GetCurrFacing().z));
            }
        }
        body.moveReq = MOVE_RSH60;
        body.queue.clear();
        CHECK(!soldier.IsSpecialRushing());
        // Unlike the rush branch above, entering state 1 disables the scanner.
        active.bits |= 0x4000u | 0x20000u;
        soldier.scanWait = 3;
        soldier.scanFlags = 5;
        CHECK(active.Update(0.02f));
        CHECK(soldier.scanTimer == 0 && soldier.scanWait == 3);
        CHECK((soldier.scanFlags & 0xdu) == 0xdu);
        CHECK(soldier.KillActions() && active.Finished());
        CHECK(weapon.fireMode == 0 && weapon.bulletType == 2 && !weapon.envDamage);
        CHECK(!soldier.coneOn);

        CAIAction atomic, preserved;
        CHECK(atomic.Setup({&soldier}, 0, 0) && preserved.Setup({&soldier}, 0, 0));
        atomic.flags |= CAIAction::kAtomic;
        preserved.flags |= CAIAction::kPreserveOnCancel;
        CHECK(!soldier.KillActions() && !atomic.Finished());
        CHECK(soldier.KillActions(false) && atomic.Finished() && !preserved.Finished());
    }
    // During a wall move the companion must wait for the soldier's
    // shuffle, but never for itself. Lesson 1 slot 0, ticks 43431–2.
    {
        CSoldier body;
        CAISoldier member;
        member.human = &body;
        member.body = &body;
        CAIAction motion;
        CHECK(motion.Setup({&member, nullptr}, 0, 0));
        PointFireArgs args;
        args.standing = args.noScan = args.untilFinished = true;
        CAISoldierPointFireAction companion;
        CHECK(companion.Setup(member, {}, 0, args));
        companion.flags |= CAIAction::kNoStep;
        CHECK((companion.bits & 0xff) == 0x52);
        companion.LateSetup();
        CHECK(companion.Update(0.02f) && !member.IsFinished(&companion));
        motion.Finish(true);
        CHECK(!member.IsFinished() && member.IsFinished(&companion));
        CHECK(!companion.Update(0.02f) && companion.Finished() && member.IsFinished());
    }
    // CTargetCursor::UpdateMat 0x20c278 / UpdateTargetBoxInfo 0x20bce8 / GetConeWidth 0x20cd10 (the HUD table's
    // defaults: cone 0.35, zoomed 0.17): the frame from yaw / pitch, the box's cosine 1 / sqrt(w^2 + 1)
    {
        HUDConfigSetupUsingDefaults();
        CTargetCursor c;
        c.Clear();
        c.yaw = 2.17656f;
        c.pitch = -0.00044f;
        c.eye = {-83.5379f, 1.7501f, 86.9453f};
        c.UpdateMat();
        c.UpdateTargetBoxInfo();
        const Vec3 f = c.rows[0];
        CHECK(Near(f.x, std::cos(c.pitch) * std::cos(c.yaw), 1e-5f) && Near(f.y, std::sin(c.pitch), 1e-5f) &&
              Near(f.z, std::cos(c.pitch) * std::sin(c.yaw), 1e-5f));
        CHECK(Near(f.x * c.rows[2].x + f.y * c.rows[2].y + f.z * c.rows[2].z, 0.0f) &&
              Near(f.x * c.rows[1].x + f.y * c.rows[1].y + f.z * c.rows[1].z, 0.0f));
        CHECK(Near(c.box.pos.x, c.eye.x) && Near(c.box.pos.z, c.eye.z) && Near(c.box.dir.x, f.x));
        CHECK(Near(c.GetConeWidth(), 0.35f) && Near(c.box.cosine, 0.9438583f, 1e-6f));
        for (const Vec3& k : c.box.corners) CHECK(Near(k.x * k.x + k.y * k.y + k.z * k.z, 1.0f, 1e-5f));
        c.SetZoom(true);
        CHECK(Near(c.GetConeWidth(), 0.17f));
    }
}

// CAISoldier::Panic 0x24ddf0: a panicked soldier lobs a grenade (6 m/s toward the threat, 3 m/s up, from the hand)
// when the second AI draw is below 0.33, fires suppressive point fire at the threat's last known position from 0.67
static void testPanic() {
    auto& map = *CAICellmap::Get();
    const auto file = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0x20, 0, 0, 0});
    CHECK(map.Load(file.data(), file.size()) == 0);
    map.Setup();
    auto* tuning = CAITuning::Get();
    const float savedChance = tuning->stressPanicactionchance;
    tuning->stressPanicactionchance = 100;
    auto* rng = CRandomManager::Get()->GetAIRand();
    const auto seed = rng->Seed();
    auto& ai = *CAIManager::Get();
    // seeds the AI random so that the first draw passes the 100 % chance and the second picks the branch
    auto seedFor = [&](bool wantGrenade) {
        uint32_t pick = 0;
        for (uint32_t candidate = 1; candidate < 1000 && !pick; ++candidate) {
            ZeroRandom probe(candidate);
            probe.GetRandFloat();
            const float second = probe.GetRandFloat();
            if (wantGrenade ? second < 0.33f : second >= 0.67f) pick = candidate;
        }
        rng->SetSeed(pick);
    };
    for (const bool grenade : {true, false}) {
        ai.Reset();
        CSoldier body, opponent;
        CAISoldier member, enemy;
        member.body = member.human = &body;
        member.role = 1;
        enemy.body = enemy.human = &opponent;
        enemy.SetSide(1);
        enemy.actorFlags |= 2;
        body.queue.emplace_back();  // idle
        body.curPos = body.lodPos = {4, 0, 4};
        opponent.curPos = opponent.lodPos = {4, 0, 20};
        member.scanDir = {0, 0, 1};
        member.scanFov = 100;
        member.threatTracker.Search(member, {&enemy});
        CHECK(member.threatTracker.ChooseThreat());
        seedFor(grenade);
        member.Panic();
        CHECK(member.actions.size() == 1);
        if (member.actions.size() != 1) continue;
        if (grenade) {
            const auto* toss = dynamic_cast<CAISoldierGrenadeAction*>(member.actions.front());
            CHECK(toss && toss->fromHand && toss->item == 1);
            if (toss) CHECK(std::fabs(toss->velocity.x) < 1e-4f && toss->velocity.y == 3 && std::fabs(toss->velocity.z - 6) < 1e-4f);
        } else {
            CHECK(dynamic_cast<CAISoldierPointFireAction*>(member.actions.front()));
        }
        ai.Reset();
    }
    rng->SetSeed(seed);
    tuning->stressPanicactionchance = savedChance;
    map.Reset();
}

// CAISoldier::Mourn 0x24d480, ChooseDuckingPosture 0x24a128, LogBullet 0x24bce0's +0x98 bit 5 (SelfPreservation
// 0x249538 clears it), the grenade action's duck under suppression (0x260a20)
static void testIdleReactions() {
    auto* ai = CAIManager::Get();
    ai->Reset();
    auto* voice = CAIVOManager::Get();
    voice->Reset();
    CSoldier bodies[3];
    for (auto& b : bodies) b.queue.emplace_back();
    bodies[0].lodPos = bodies[0].curPos = {0, 0, 0};
    bodies[1].lodPos = bodies[1].curPos = {1, 0, 0};
    bodies[2].lodPos = bodies[2].curPos = {0, 0, 1};
    auto* mourner = ai->NewSoldier(1, &bodies[0], 4, 0);
    auto* buddy = ai->NewSoldier(2, &bodies[1], 4, 0);
    auto* enemy = ai->NewSoldier(3, &bodies[2], 4, 1);
    const auto count = [&](uint32_t type, const CAISoldier* who) {
        return std::count_if(voice->PendingMessages().begin(), voice->PendingMessages().end(),
                             [&](const MVOMacroEvent& e) { return e.type == type && e.soldier == who; });
    };
    // a buddy back on his feet after 5 s down, within DEADNOTICERADIUSSQ: US 0x7dd8fa71, OPFOR 0x33323fb2
    auto& noticeSq = CAITuning::Get()->deadnoticeradiussq;
    const float oldNoticeSq = noticeSq;
    noticeSq = 1.5f;
    buddy->outTime = 4.9f;
    mourner->Mourn(0.02f);
    CHECK(count(0x7dd8fa71u, mourner) == 0);
    buddy->outTime = 5;
    mourner->Mourn(0.02f);
    CHECK(count(0x7dd8fa71u, mourner) == 1);
    enemy->outTime = 5;
    buddy->Mourn(0.02f);
    CHECK(count(0x33323fb2u, buddy) == 0);  // 2 m: outside the radius
    mourner->Mourn(0.02f);
    CHECK(count(0x33323fb2u, mourner) == 1 && count(0x7dd8fa71u, mourner) == 2);
    // ChooseDuckingPosture: over the cover, pinned under suppression, the RPG's own
    CHECK(mourner->ChooseDuckingPosture(false) == IDLE_KNL_SIGHT_OC);
    CHECK(mourner->ChooseDuckingPosture(true) == IDLE_STD_SIGHT_OC);
    CWeapon gun;
    gun.clip = gun.clipSize = 30;
    gun.typeCrc = 0x2b2b4a49u;
    bodies[2].weapons[0] = &gun;
    mourner->threatTracker.Incoming(*mourner, *enemy, 2);
    CHECK(mourner->UnderSuppression());
    CHECK(mourner->ChooseDuckingPosture(false) == IDLE_KNL_SIGHT_PIN);
    CHECK(mourner->ChooseDuckingPosture(true) == IDLE_STD_SIGHT_PIN);
    // LogBullet: the hostile round sets +0x98 bit 5 with self preservation allowed; SelfPreservation clears it
    CHECK(ai->allowSelfPreservation && (mourner->flags98 & 0x20));
    mourner->SelfPreservation();
    CHECK(!(mourner->flags98 & 0x20));
    // the grenade action ducks to ChooseDuckingPosture(false) under suppression and does not throw
    {
        CAISoldierGrenadeAction grenade;
        grenade.destination = {0, 0, 10};
        grenade.direction = {0, 0, 1};
        CHECK(grenade.Setup({mourner, nullptr}, 0, 0));
        CHECK(grenade.Update(0.02f));  // LateSetup only
        CHECK(bodies[0].GetIdlePosture() == IDLE_KNL);
        CHECK(grenade.Update(0.02f) && bodies[0].GetIdlePosture() == IDLE_KNL_SIGHT_PIN && !grenade.started);
        grenade.Finish(true);
    }
    // RemoveFromBulletList marks the entry; Idle's attackers block drops it
    CAIThreatTracker::RemoveFromAllAttackerLists(*enemy);
    CHECK(mourner->threatTracker.Attackers().size() == 1);
    mourner->IdleAttackers();
    CHECK(mourner->threatTracker.Attackers().empty() && !mourner->UnderSuppression());
    // Panic in practice (every PAL level's ai.ini: STRESS_PANICLEVEL 100, STRESS_DECAY 5, STRESS_PANICACTIONCHANCE 0):
    // the stress stops at 100 (AddStress 0x24d3f0) and Idle 0x248470 decays it before IsPanicked, so a soldier at 100
    // is below the level by the test; only the orator's "_panic" cues see the 100 (until the next Idle)
    auto& tuning = *CAITuning::Get();
    const float oldLevel = tuning.stressPaniclevel, oldDecay = tuning.stressDecay;
    tuning.stressPaniclevel = 100;
    tuning.stressDecay = 5;
    mourner->AddStress(250);
    CHECK(mourner->stress == 100 && mourner->IsPanicked());
    mourner->Idle(1.0f / 60.0f);
    CHECK(mourner->stress < 100 && !mourner->IsPanicked());
    tuning.stressPaniclevel = oldLevel;
    tuning.stressDecay = oldDecay;
    bodies[2].weapons[0] = nullptr;
    noticeSq = oldNoticeSq;
    voice->Reset();
    ai->Reset();
}

static void testProjectileWarning() {
    auto* manager = CAIManager::Get();
    manager->Reset();
    CSoldier body;
    body.lodPos = {};
    body.queue.emplace_back();
    CAISoldier s;
    s.human = &body;
    s.body = &body;
    s.SetSide(0);
    manager->allowSelfPreservation = false;
    // PAL mout5_start, DetectProjectiles 0x247c90. Tracking still runs
    // during the Lesson 2 lockout, before the interruption check.
    manager->ReleaseGrenade({0, 10.25f, 0}, 1, {}, nullptr);
    manager->ReleaseGrenade({}, 2, {}, nullptr);
    manager->FireRPG({}, {});
    manager->ReleaseGrenade({}, 1, {}, nullptr, -1, {}, &s);
    manager->DetectProjectiles(s);
    CHECK(!s.incomingProjectile);
    manager->ReleaseGrenade({0, 9.75f, 0}, 1, {}, nullptr);
    manager->DetectProjectiles(s);
    CHECK(s.incomingProjectile == 5);
    manager->Reset();
    s.incomingProjectile = 0;
    manager->allowSelfPreservation = false;
    manager->ReleaseGrenade({7.25f, 0, 0}, 1, {}, nullptr, -1, {}, &s);
    manager->ReleaseGrenade({6.75f, 0, 0}, 1, {}, nullptr, -1, {}, &s);
    manager->Update(3);
    manager->DetectProjectiles(s);
    CHECK(s.incomingProjectile == 2);
    manager->ReleaseGrenade({}, 1, {}, nullptr);
    manager->DetectProjectiles(s);
    CHECK(s.incomingProjectile == 3);
    CHECK(manager->FindProjectile(3) && manager->FindProjectile(3)->remaining == 5);
    CAISoldierSelfPreservationAction action;
    CHECK(action.Setup(s) && (action.flags & CAIAction::kAtomic));
    CHECK(action.Update(1) && action.phase == CAISoldierSelfPreservationAction::Duck);
    CHECK(action.Update(.02f) && action.phase == CAISoldierSelfPreservationAction::Sheltering);
    CHECK(action.Update(2) && s.incomingProjectile == 3);
    manager->Reset();
    CHECK(!action.Update(3) && !s.incomingProjectile && action.Finished());
    s.incomingProjectile = 1;
    manager->ReleaseGrenade({}, 1, {}, nullptr);
    // (the manager's update drops a finished action before Idle; IsBusy 0x28f9d0 counts every listed one)
    std::erase_if(s.actions, [](const CAIAction* a) { return a->Finished(); });
    s.Idle(.02f);
    CHECK(!s.actions.empty() && dynamic_cast<CAICompoundAction*>(s.actions.front()));
    CHECK(!s.actions.empty() && !dynamic_cast<CAISoldierSelfPreservationAction*>(s.actions.front()));
    manager->Reset();
}

static void testSoldierScanTurn(int side) {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier body, other;
    other.curPos = other.lodPos = {0, 0, 20};
    auto* target = ai.NewSoldier(1, &other, 4, 1 - side);
    ai.AddSoldier(target, 0);
    auto* observer = ai.NewSoldier(2, &body, 4, side);
    if (side == 0) ai.AddUSSoldier(observer, kTeam0);
    else ai.AddSoldier(observer, 0);
    observer->scanDir = {0, 0, 1};
    observer->scanFov = 100;
    ai.RegisterPropActor();
    // Only the US member has a squad, parent and two buddy teams ahead of it.
    const int first = side == 0 ? 6 : 2;
    const int lap = first + 2;
    for (int turn = 1; turn <= first + lap; ++turn) {
        ai.UpdateThreatScans();
        CHECK(observer->threatTracker.Knows(*target) == (turn == first || turn == first + lap));
        observer->threatTracker.Clear(nullptr);
    }
    ai.Reset();
}

static void testNeutralScanTurn(bool soldierBody) {
    auto* ai = CAIManager::Get();
    ai->Reset();
    CSoldier soldier;
    CCivilian body;
    CSoldier leader;
    soldier.curPos = soldier.lodPos = {0, 0, 2};
    auto* target = ai->NewSoldier(1, &soldier, 4, 0);
    ai->AddUSSoldier(target, kTeam0);
    auto* observer = soldierBody ? ai->NewSoldier(2, &leader, 0, 2) : ai->NewSoldier(2, nullptr, 0, 2, &body);
    ai->AddSoldier(observer, 0);
    ai->RegisterPropActor();
    CHECK(observer->scanRegistration == 6);
    auto scan = [&] {
        ai->UpdateThreatScans();
        const auto* contact = observer->threatTracker.ChooseCuriosity();
        return contact && contact->target == target;
    };
    CHECK(!scan());  // prop
    ai->RegisterPropActor();  // prepended, waits for the next lap
    CHECK(scan());
    observer->threatTracker.Clear(nullptr);
    // Buddy pair, parent, squad, soldier, null, then both props.
    for (int i = 0; i < 8; ++i) CHECK(!scan());
    CHECK(scan());
    ai->Reset();
}

static void testCivilianLook() {
    ZeroWorld world;
    CCivilian body;
    CAISoldier actor;
    actor.body = &body;
    scene::AnimationSet set;
    set.bones.resize(2);
    for (const char* key : {"civ_std_idle0", "civ_std_tweak_H", "gesture"}) {
        auto& a = set.anims.emplace_back();
        a.nameCrc = CalcStrCRC(key);
        a.duration = 1;
        a.tracks.resize(2);
    }
    set.anims[1].tracks[1].pos = {-32767, 0, 0, 32767, 0, 0};
    set.anims[2].tracks[1].pos = {32767, 0, 0};
    body.world = &world;
    body.node = world.NewObject();
    body.set = &set;
    body.physicsActive = true;
    body.Posture(CCivilian::Stand);
    body.queue.front().inBlend = 0;
    CHECK(CAIScannerScan(actor, {2, 0, 0}, true, false, false, false));
    CHECK(!body.IsTweakCleared() && body.GetTweakDirection().x == 1);
    // PAL mout1_start, dt encoded as 0x3ca40000, clear before the fourth tick.
    constexpr float dt = .02001953125f;
    for (float expected : {.0040078163f, .012023449f, .024046898f}) {
        body.Update(dt);
        CHECK(std::fabs(body.lookOffset - expected) < .000001f);
        CHECK(std::fabs(body.pose[1].pos.x - expected) < .00001f);
    }
    CHECK(body.GetCurTweakDirection().x > 0);
    actor.ScanNone();
    body.Update(dt);
    CHECK(std::fabs(body.lookOffset - .018309925f) < .000001f);
    CHECK(std::fabs(body.lookSpeed - .28656882f) < .000001f && !body.IsTweakCleared());
    CHECK(body.QueueCustomAnim("gesture", 0, 0, false, true));
    body.Update(.875f);
    CHECK(body.IsTweakCleared());
    CHECK(std::fabs(body.pose[1].pos.x - .5f) < .00001f);
}

static void testCivilianIdleTurn() {
    ZeroWorld world;
    CCivilian body;
    scene::AnimationSet set;
    for (const char* key : {"civ_std_idle0", "civ_std_turn", "civ_std_toStd_W", "civ_std_toStd_E",
                            "civ_std_toStd_S_CCW", "civ_std_toStd_S_CW"}) {
        auto& a = set.anims.emplace_back();
        a.nameCrc = CalcStrCRC(key);
        a.duration = 1;
        a.tracks.resize(2);
    }
    body.world = &world;
    body.node = world.NewObject();
    body.set = &set;
    body.physicsActive = true;
    body.Posture(CCivilian::Stand);
    CAISoldier actor;
    actor.body = &body;
    actor.SetStopPosture(CCivilian::Kneel, true, false);
    CHECK(actor.prePosture == CCivilian::Stand && body.idleReq == CCivilian::Kneel);
    actor.SetStopPosture(CCivilian::Stand, false, false);
    actor.SetStopFacing({1, 0, 0});
    CHECK(body.hasRequestedDir && actor.GetStopFacing().x > .999f);
    body.SetOrientation(.01f);
    body.Update(.02f);
    CHECK(body.IsIdle() && !body.hasRequestedDir);
    body.SetOrientation(.78515625f);
    body.Update(.02f);
    CHECK(!body.hasRequestedDir && body.queue.size() == 2);
    const auto& turn = body.queue.front();
    CHECK(turn.mode == HumanAnim::TURN && turn.inBlend == 1);
    CHECK(turn.anim.anim == &set.anims[2] && turn.anim2.anim == &set.anims[1]);
    CHECK(std::fabs(turn.blend - .500154f) < .000001f);
    body.Update(1);
    CHECK(body.IsIdle(CCivilian::Stand));
    body.SetOrientation(-2.3561945f);
    body.Update(.02f);
    CHECK(body.queue.front().anim.anim == &set.anims[3] && body.queue.front().anim2.anim == &set.anims[5]);
    CHECK(std::fabs(body.queue.front().blend - .5f) < .000001f);
}

static void testCivilianGesture() {
    ZeroWorld world;
    CCivilian body;
    scene::AnimationSet set;
    for (const char* key : {"civ_std_idle0", "civ_std_aid", "civ_knl_idle", "civ_knl_toStd", "civ_std_Wave"}) {
        auto& a = set.anims.emplace_back();
        a.nameCrc = CalcStrCRC(key);
        a.duration = 1;
        a.tracks.resize(2);
    }
    set.anims[1].duration = 8.6f;
    body.world = &world;
    body.node = world.NewObject();
    body.set = &set;
    body.physicsActive = true;
    body.Posture(CCivilian::Stand);
    float duration = 0;
    CinEntry entry;
    {
        CSoldier soldier, casualty;
        auto tables = std::make_unique<SoldierTables>();
        const auto stdKey = CalcLowerCRC("IDLE_STD"), knlKey = CalcLowerCRC("IDLE_KNL");
        tables->stdIdles[IDLE_STD] = stdKey;
        tables->stdIdles[IDLE_KNL] = knlKey;
        tables->transitions[IDLE_STD][IDLE_STD][0] = {&set.anims[0], 0};
        tables->transitions[IDLE_KNL][IDLE_KNL][0] = {&set.anims[2], 0};
        soldier.tables = tables.get();
        soldier.set = &set;
        soldier.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {&set.anims[0], 0}, {}, 0, 1, 1);
        entry.animations.push_back(set.anims[4]);
        entry.animations.back().nameCrc = CalcLowerCRC("SceneGesture");
        entry.soldierTriggers.push_back({entry.animations.back().nameCrc, stdKey, knlKey});
        soldier.carried = &casualty;
        CHECK(!entry.QueueAnimation(soldier, "SceneGesture"));
        soldier.carried = nullptr;
        CHECK(entry.QueueAnimation(soldier, "SceneGesture"));
        CHECK(soldier.queue.size() == 4 && soldier.queue.back().idle == IDLE_KNL && soldier.idleReq == IDLE_KNL);
        CHECK(std::prev(soldier.queue.end(), 2)->anim.anim == &entry.animations.back());
        CHECK(entry.QueueAnimation(soldier, "IDLE_KNL") && soldier.queue.back().idle == IDLE_KNL);
        // 0x118bd0. With no standard base the exit goes directly to kneeling.
        soldier.ClearQueue();
        soldier.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {&set.anims[0], 0}, {}, 0, 1, 1);
        entry.soldierIdles.push_back({entry.animations.back().nameCrc, 0, 0, 0, 0});
        CHECK(entry.QueueAnimation(soldier, "SceneGesture"));
        CHECK(soldier.queue.back().mode == HumanAnim::CUSTOM_IDLE);
        CHECK(entry.QueueAnimation(soldier, "IDLE_KNL"));
        CHECK(soldier.queue.size() == 3 && soldier.queue.back().idle == IDLE_KNL &&
              soldier.queue.back().inBlend == 0);
    }
    CHECK(!entry.QueueAnimation(body, "civ_std_aid"));
    const auto stand = CalcLowerCRC("IDLE_STD");
    entry.civilianTriggers.push_back({CalcLowerCRC("civ_std_aid"), stand, stand});
    CHECK(entry.QueueAnimation(body, "CIV_STD_AID"));
    CHECK(body.queue.size() == 4 && std::next(body.queue.begin())->inBlend == 1);
    body.Update(.02f);
    CHECK(body.queue.size() == 2 && body.queue.front().mode == HumanAnim::CUSTOM &&
          body.queue.front().idle == IDLE_NONE && body.queue.front().inBlend == 1 && body.queue.front().outBlend == 0);
    body.Update(8.6f);
    CHECK(body.IsIdle(CCivilian::Stand));
    CHECK(entry.QueueAnimation(body, "CIV_IDLE_KNL"));
    body.Update(.02f);
    CHECK(body.IsIdle(CCivilian::Kneel) && body.idleReq == CCivilian::Kneel);
    body.Posture(CCivilian::Stand);
    entry.civilianAnimations.push_back(set.anims[4]);
    auto& extra = entry.civilianAnimations.back();
    extra.nameCrc = CalcLowerCRC("ExtraIdle");
    entry.civilianIdles.push_back({extra.nameCrc, stand, set.anims[4].nameCrc, set.anims[1].nameCrc, 0});
    CHECK(entry.QueueAnimation(body, "ExtraIdle"));
    CHECK(body.queue.back().mode == HumanAnim::CUSTOM_IDLE && body.queue.back().anim.anim == &extra);
    CHECK(entry.QueueAnimation(body, "IDLE_STD"));
    CHECK(body.queue.size() == 6 && std::prev(body.queue.end(), 2)->anim.anim == &set.anims[1]);
    body.Posture(CCivilian::Stand);
    CHECK(body.QueueCustomAnim("civ_std_aid", CCivilian::Stand, CCivilian::Kneel, true, true, &duration));
    CHECK(duration == 8.6f && body.idleReq == CCivilian::Stand);
    CHECK(body.queue.size() == 3 && body.IsIdle(CCivilian::Stand));
    CHECK(body.queue.back().mode == HumanAnim::IDLE && body.queue.back().idle == CCivilian::Kneel);
    body.Update(.02f);
    CHECK(body.queue.size() == 2 && body.queue.front().mode == HumanAnim::CUSTOM);
    CHECK(body.queue.front().inBlend == 1 && body.queue.front().outBlend == 1);
    body.Update(8.6f);
    CHECK(body.IsTransition() && body.queue.front().anim.anim == &set.anims[3]);
    body.Update(1);
    CHECK(body.IsIdle(CCivilian::Stand));
    CHECK(body.QueueCustomAnim("civ_std_Wave", 0, 0, false, false));
    CHECK(body.QueueCustomAnim("civ_std_aid", 0, 2, true, true));
    body.Update(.02f);
    CHECK(body.queue.front().anim.anim == &set.anims[4]);
    body.Update(1);
    CHECK(body.queue.front().anim.anim == &set.anims[1]);

    // The station medic uses standing endpoints and both blends (0x267d78).
    body.Posture(CCivilian::Stand);
    CHECK(body.QueueCustomAnim("civ_std_aid", 0, 0, true, true));
    CHECK(body.queue.size() == 3 && body.queue.back().idle == CCivilian::Stand);
    body.Update(.02f);
    CHECK(body.queue.front().inBlend == 1 && body.queue.front().outBlend == 1);
    body.Update(8.6f);
    CHECK(body.IsIdle(CCivilian::Stand) && body.queue.size() == 1);
}

static void testCivilianBounds() {
    ZeroWorld world;
    CCivilian body;
    body.world = &world;
    body.node = world.NewObject();
    body.physicsActive = true;
    body.effectors[0] = world.NewObject();
    body.effectors[1] = world.NewObject();
    scene::Mat4 neck, wrist;
    neck.m[3][1] = 1.5f;
    wrist.m[3][0] = -.25f;
    wrist.m[3][2] = .5f;
    world.SetLocal(body.effectors[0], neck);
    world.SetLocal(body.effectors[1], wrist);
    body.Update(.02f);
    const auto& root = world.NodeAt(body.node);
    CHECK(root.dims[0] == .5f && std::fabs(root.dims[1] - 1.65f) < .00001f && root.dims[2] == .65f);
    const float radius = root.radius;
    CHECK(std::fabs(radius - std::sqrt(.25f + 1.65f * 1.65f + .65f * .65f)) < .00001f);
    body.Down();
    world.SetLocal(body.effectors[0], {});
    body.Update(.02f);
    CHECK(root.radius == radius);
}

static void testCivilianShortPath() {
    CCivilian body;
    const scene::Vec3 east{1, 0, 0};
    CHECK(!body.SetPath({{}, {.04f, 7, 0}}, 1, CCivilian::Cower, east, false));
    CHECK(body.idleReq == CCivilian::Cower && body.hasRequestedDir);
    CHECK(std::fabs(body.requestedDir - 1.5707963f) < .0001f);
    CHECK(body.curWaypoint == -1 && body.path.size() == 2);
    body.hasRequestedDir = false;
    // The 5 cm boundary takes the travel path (no animation set in this fixture).
    CHECK(!body.SetPath({{.025f, 0, 0}, {0, 0, 0}}, 1, CCivilian::Kneel, east, false));
    CHECK(!body.hasRequestedDir && body.idleReq == CCivilian::Cower);
    body.bodyState = 4;
    CHECK(!body.SetPath({}, 1, CCivilian::Kneel, east, false));
    CHECK(!body.hasRequestedDir && body.path.size() == 2);
}

static void testCuriosity() {
    CCivilian body;
    CAISoldier observer, first, second;
    CSoldier farBody, nearBody;
    observer.body = &body;
    observer.SetSide(2);
    first.human = &farBody;
    first.body = &farBody;
    second.human = &nearBody;
    second.body = &nearBody;
    first.actorFlags |= 2;
    second.actorFlags |= 2;
    body.curPos = body.lodPos = {};
    farBody.curPos = farBody.lodPos = {5, 0, 0};
    nearBody.curPos = nearBody.lodPos = {0, 0, 2};
    auto& tracker = observer.threatTracker;
    tracker.Search(observer, {&first});
    CHECK(!tracker.ChooseCuriosity());
    farBody.curPos = farBody.lodPos = {3, 0, 0};
    tracker.Search(observer, {&first, &second});
    CHECK(!tracker.ChooseThreat() && tracker.Contacts().empty());
    CHECK(tracker.ChooseCuriosity() && tracker.ChooseCuriosity()->target == &second);
    ZeroWorld world;
    body.world = &world;
    observer.scanLookObject = world.NewObject();
    scene::Mat4 pose;
    pose.m[3][0] = 4;
    world.SetLocal(observer.scanLookObject, pose);
    observer.scanWait = 1;
    observer.ScannerUpdate(0.02f);
    CHECK(observer.scanWait == 1 && observer.scanDir.z > 0 && !(observer.scanFlags & 2));
    second.actorFlags &= ~2u;
    tracker.Update(observer, 0.02f);
    CHECK(tracker.ChooseCuriosity() && tracker.ChooseCuriosity()->target == &first);
    // Chapter 1 after the barn briefing, tick 3401. Actor 38 looks
    // at actor 3's centre even though the idle scan is still active.
    const float oldRange = CRulesManager::Get()->rangeShort;
    CRulesManager::Get()->rangeShort = 15.0f;
    body.curPos = {-110.377457f, -0.09979266f, 118.339752f};
    body.lodPos = {-110.377579f, 0.51364672f, 118.339638f};
    body.headCache = {-110.237106f, 1.2884451f, 118.478302f};
    body.headCacheIdle = body.queue.emplace_back().idle;
    farBody.curPos = {-107.210648f, -0.10761088f, 121.152817f};
    farBody.lodPos = {-107.210800f, 0.50584322f, 121.152756f};
    tracker.Update(observer, 0.02f);
    const auto* selected = tracker.ChooseCuriosity();
    CHECK(selected && Near(selected->rating, 17986.607f, 0.01f));
    observer.scanFlags = 5;
    observer.scanTimer = 0.45f;
    observer.ScannerUpdate(0.02f);
    CHECK(Near(observer.scanDir.x, 0.71357268f, 1e-5f));
    CHECK(Near(observer.scanDir.y, -0.30519807f, 1e-5f));
    CHECK(Near(observer.scanDir.z, 0.63060945f, 1e-5f));
    CHECK(observer.scanFlags == 5 && observer.scanTimer == 0.45f);
    CRulesManager::Get()->rangeShort = oldRange;
    observer.SetSide(1);
    tracker.Update(observer, 0.02f);
    CHECK(!tracker.ChooseCuriosity());
    observer.SetSide(2);
    pose.m[3][0] = body.headCache.x;
    pose.m[3][1] = body.headCache.y;
    pose.m[3][2] = body.headCache.z + 5;
    world.SetLocal(observer.scanLookObject, pose);
    observer.ScannerUpdate(0.02f);
    CHECK(observer.scanDir.z > 0.99f && observer.scanTimer == 0.45f);

    // A sideways head scan alone does not turn the body. Only the
    // scanner's bit 1 selects its direction for PointIsForward.
    body.requestedDir = 0;
    observer.scanDir = {1, 0, 0};
    auto ahead = observer.GetWorldPos(), side = ahead;
    ahead.z += 2;
    side.x += 2;
    observer.scanFlags &= ~2u;
    CHECK(observer.PointIsForward(ahead, .9f, true));
    CHECK(!observer.PointIsForward(side, .9f, true));
    observer.scanFlags |= 2u;
    CHECK(!observer.PointIsForward(ahead, .9f, true));
    CHECK(observer.PointIsForward(side, .9f, true));
}

static void testCharacterRoundRules() {
    using namespace fsw::game;
    const CRulesManager& rules = *CRulesManager::Get();
    using Round = CRulesManager::CharacterRound;
    CSoldier firer, recipient;
    CWeapon weapon;
    firer.weapons[0] = &weapon;
    weapon.hitProbabilityScale = 0.75f;
    firer.baseHitProbability = 80;
    recipient.curPos.z = rules.rangeMedium + 1.0f;
    CAISoldier shooter, target;
    shooter.human = &firer;
    shooter.body = &firer;
    target.human = &recipient;
    target.body = &recipient;
    target.SetSide(1);
    CHECK(Near(rules.GetHitProbability(shooter, &target, {}),
               80 * rules.hitprobLongrange * rules.hitprobSoldiersEasy * weapon.hitProbabilityScale));
    CHECK(Near(rules.GetHitProbability(shooter, &target, {CRulesManager::Difficulty::iron, true}),
               80 * rules.hitprobLongrange * rules.hitprobSmoke * rules.hitprobSoldiersIron *
                   weapon.hitProbabilityScale));
    firer.bodyState = 2;
    shooter.flags98 = uint64_t{1} << 24;
    CHECK(!shooter.IsUnderFire());
    CHECK(Near(rules.GetHitProbability(shooter, &target, {}),
               80 * rules.hitprobLongrange * rules.hitprobSoldiersEasy * weapon.hitProbabilityScale *
                   rules.hitprobInjured));
    CWeapon incoming;
    incoming.typeCrc = 0x8dea7abau;  // One point suffices in mode 1.
    recipient.weapons[0] = &incoming;
    shooter.threatTracker.Incoming(shooter, target, 1);
    CHECK(shooter.IsUnderFire());
    shooter.PointToPoint({0, 0, 50});
    CHECK(shooter.gestures.empty());
    CHECK(Near(rules.GetHitProbability(shooter, &target, {}),
               80 * rules.hitprobLongrange * rules.hitprobSoldiersEasy * weapon.hitProbabilityScale *
                   rules.hitprobInjured * rules.hitprobSloppy));
    recipient.weapons[0] = nullptr;
    CHECK(!shooter.IsUnderFire());
    shooter.PointToPoint({0, 0, 50});
    CHECK(shooter.gestures.size() == 1);
    firer.bodyState = 0;
    shooter.flags98 = 0;
    recipient.idleReq = IDLE_PRN;
    CHECK(Near(rules.GetDamageProbability(shooter, &target), 100 + rules.coverProtectionProne));
    recipient.idleReq = IDLE_STD;

    constexpr uint32_t before = 0x9ec356ff, afterAim = 0x9feaf852, afterDamage = 0x3a503b89;
    ZeroRandom random(before);
    firer.baseHitProbability = 0.0f;
    CHECK(rules.RollCharacterRound(shooter, target, {}, 1, random) == Round::missed);
    CHECK(random.Seed() == afterAim);

    firer.baseHitProbability = -1.0f;
    shooter.flags98 = uint64_t{1} << 21;
    random.SetSeed(before);
    target.SetSide(0);
    CHECK(rules.RollCharacterRound(shooter, target, {}, 1, random) == Round::missed);
    CHECK(random.Seed() == afterAim);
    target.SetSide(2);
    CHECK(!target.TakesFireFrom(shooter, 1, rules.rangeShort));
    CHECK(target.TakesFireFrom(shooter, 2, rules.rangeShort));
    target.SetSide(1);
    target.flags98 = uint64_t{1} << 29;
    recipient.lodPos.z = rules.rangeShort + 1;
    CHECK(!target.TakesFireFrom(shooter, 1, rules.rangeShort));
    recipient.lodPos.z = 0;
    CHECK(target.TakesFireFrom(shooter, 1, rules.rangeShort));
    target.flags98 = 0;

    firer.baseDamageProbability = ZeroRandom(afterAim).GetRandFloat() * 100.0f;
    random.SetSeed(before);
    CHECK(rules.RollCharacterRound(shooter, target, {}, 1, random) == Round::damageRejected);
    CHECK(random.Seed() == afterDamage);

    firer.baseDamageProbability = -1.0f;
    random.SetSeed(before);
    CHECK(rules.RollCharacterRound(shooter, target, {}, 1, random) == Round::hit);
    CHECK(random.Seed() == afterDamage);
    random.SetSeed(before);
    fsw::script::Lesson1 lesson;
    lesson.m_6ec[0] = &target;
    lesson.SetPlayerInvincible(true);
    CHECK(rules.RollCharacterRound(shooter, target, {}, 1, random) == Round::damageRejected);
    CHECK(random.Seed() == afterDamage);
    lesson.SetPlayerInvincible(false);
    random.SetSeed(before);
    CHECK(rules.RollCharacterRound(shooter, target, {}, 1, random) == Round::hit);

    random.SetSeed(0xdd5ec502);
    target.SetSide(0);
    CHECK(rules.ChooseWound(target, &shooter, CRulesManager::Difficulty::easy, random) == 4);
    CHECK(random.Seed() == 0x79efc079);
    CHECK(rules.ChooseBodyPart(4, random) == 5);
    CHECK(random.Seed() == 0xc01cef84);

    const auto root = target.GetFeetPos();
    random.SetSeed(before);
    CHECK(rules.RollVehicleRound(1, root, nullptr, {}, 1, random) == Round::missed);
    CHECK(random.Seed() == afterAim);
    random.SetSeed(before);
    CHECK(rules.RollVehicleRound(0, root, &target, {}, 1, random) == Round::missed);
    CHECK(random.Seed() == afterAim);
    random.SetSeed(before);
    CHECK(rules.RollVehicleRound(1, root, &target, {}, 1, random) == Round::hit);
    CHECK(random.Seed() == afterDamage);
    recipient.invincible = true;
    random.SetSeed(before);
    CHECK(rules.RollVehicleRound(1, root, &target, {}, 1, random) == Round::damageRejected);
    CHECK(random.Seed() == afterDamage);
}

// CRulesCache 0x198028 / 0x198198 / 0x197fd8: exact-key hits, the least recently touched entry replaced, Flush.
static void testRulesCache() {
    auto* cache = CRulesCache::Get();
    cache->Flush();
    CAISoldier a, b;
    CCoverZone* zone = nullptr;
    int rating = 0;
    const scene::Vec3 target{0, 0, 10};
    CHECK(!cache->CoverCacheQuery({1, 0, 0}, target, &a, &zone, &rating));
    cache->CacheCoverCalculation({1, 0, 0}, target, &a, nullptr, 3);
    CHECK(cache->CoverCacheQuery({1, 0, 0}, target, &a, &zone, &rating) && rating == 3 && !zone);
    CHECK(!cache->CoverCacheQuery({1, 0, 0}, target, &b, &zone, &rating));
    CHECK(!cache->CoverCacheQuery({1.0001f, 0, 0}, target, &a, &zone, &rating));
    for (int i = 0; i < 99; ++i) cache->CacheCoverCalculation({float(i + 2), 0, 0}, target, &a, nullptr, 4);
    CHECK(cache->ValidEntries() == 100);
    cache->CoverCacheQuery({1, 0, 0}, target, &a, &zone, &rating);  // touched: entry 2 is now the oldest
    cache->CacheCoverCalculation({500, 0, 0}, target, &a, nullptr, 2);
    CHECK(cache->ValidEntries() == 100 && cache->CoverCacheQuery({1, 0, 0}, target, &a, &zone, &rating) &&
          !cache->CoverCacheQuery({2, 0, 0}, target, &a, &zone, &rating) &&
          cache->CoverCacheQuery({500, 0, 0}, target, &a, &zone, &rating) && rating == 2);
    // GetCoverage stores what it worked out (no cellmap here: 1)
    cache->Flush();
    CHECK(cache->ValidEntries() == 0);
    CHECK(CRulesManager::Get()->GetCoverage({7, 0, 0}, target, &a, nullptr) == 1 && cache->ValidEntries() == 1);
    cache->Flush();
}

// CAILocalNodeGraph::UpdateNeighbourVisibility 0x288d90 (from UpdateDirtyCells) re-tests the people graph's links in a
// dirty cell (CAILocalNode::Visible: LineCellCollides with the active dynamic cells). The port's pathfinder builds its
// graph and tests every segment per query, so a prop's cell turned off opens the way at once
static void testPathAfterDynamicCellChange() {
    auto& map = *CAICellmap::Get();
    const auto floor = MakeCellFile({{{{0, 0}, {20, 0}, {20, 20}, {0, 20}}}});
    CHECK(map.Load(floor.data(), floor.size()) == 0);
    CAIDynamicCellPrototype wall;
    wall.edges = {
        {{9, 0, 2}, {11, 0, 2}}, {{11, 0, 2}, {11, 0, 18}},
        {{11, 0, 18}, {9, 0, 18}}, {{9, 0, 18}, {9, 0, 2}},
    };
    CAIDynamicCell* box = map.CreateDynamicCell("wall", &wall, scene::Mat4{});
    map.Setup();
    map.UpdateDirtyCells();
    std::vector<scene::Vec3> path;
    CHECK(Pathfind({5, 0, 10}, {15, 0, 10}, nullptr, true, &path) && path.size() > 2);
    box->SetActive(false);
    map.UpdateDirtyCells();
    CHECK(Pathfind({5, 0, 10}, {15, 0, 10}, nullptr, true, &path) && path.size() == 2);
}

// CAISoldierGetLOSAction::PosValid 0x25e4f8: in cover (3 and more) at a wall of 1 .. 9.9 m (CCoverZone::GetEdge), the
// standing posture fires over it; MidSetup 0x25f700 keeps a soldier in his low-wall cover on his feet position
static void testGetLOSLowWall() {
    auto& map = *CAICellmap::Get();
    auto& rules = *CRulesManager::Get();
    const auto saved = rules;
    rules.coverProximitythreshold = 1.0f;
    rules.coverProtectionDepth = 0.5f;
    rules.coverAnglethresholdDotUs = rules.coverAnglethresholdDotOpfor = 0.5f;
    for (const float height : {1.5f, 0.0f}) {
        const auto floor = MakeCellFile({{{{0, 0}, {20, 0}, {20, 20}, {0, 20}}}}, {0x40}, {height});
        CHECK(map.Load(floor.data(), floor.size()) == 0);
        map.Setup();
        map.BuildCoverZones();
        map.UpdateDirtyCells();
        CRulesCache::Get()->Flush();
        CSoldier body;
        body.curPos = body.lodPos = {10, 0, 0.6f};
        CAISoldier s;
        s.body = &body;
        s.cacheCell = map.GetCell(body.curPos);
        CAISoldierGetLOSAction los;
        los.soldier = &s;
        los.target = {10, 0, -10};
        int posture = -1;
        CHECK(los.PosValid(body.curPos, false, false, &posture));
        CHECK(posture == (height > 1 ? 1 : 3));
    }
    CRulesCache::Get()->Flush();
    rules = saved;
}

// The headset warning reads the occupied wall and the actual attacker list.
static void testPinnedCover() {
    auto& map = *CAICellmap::Get();
    auto& reach = CRulesManager::Get()->coverProximitythreshold;
    const float saved = reach;
    reach = 1;
    const auto cell = MakeCellFile({{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0x40}, {1.24f});
    CHECK(map.Load(cell.data(), cell.size()) == 0);
    map.Setup();
    map.BuildCoverZones();
    CSoldier body, shooter;
    CAISoldier observer, enemy;
    observer.body = &body;
    body.curPos = {4, 0, .5f};
    observer.flags98 |= 0x1000;
    observer.hostileSides = 2;
    enemy.side = 1;
    enemy.human = &shooter;
    CWeapon gun;
    shooter.weapons[0] = &gun;
    gun.clip = 20;
    CHECK(!std::isfinite(warning::cover(observer)));
    observer.threatTracker.Incoming(observer, enemy, 2);
    CHECK(warning::cover(observer) == 1.24f);
    body.curPos.z = 4;
    CHECK(!std::isfinite(warning::cover(observer)));
    reach = saved;
    map.Reset();
}

// Behind whole cover an enemy is safe from the front, however many rounds come: a player's own pulls (rifle.cpp) are more than a squad's bursts,
// and go through the same roll. From the side that the wall doesn't guard they hurt.
static void testRoundsAtCover() {
    auto& map = *CAICellmap::Get();
    auto& rules = *CRulesManager::Get();
    const auto saved = rules;
    rules.coverProximitythreshold = 1;
    rules.coverProtectionDepth = .5f;
    rules.coverAnglethresholdDotUs = rules.coverAnglethresholdDotOpfor = .5f;
    rules.coverProtectionFull = -100;  // (as the game's own rules have it)
    const auto cell = MakeCellFile({{{{0, 0}, {80, 0}, {80, 80}, {0, 80}}}}, {0x40}, {1.24f});
    CHECK(map.Load(cell.data(), cell.size()) == 0);
    map.Setup();
    map.BuildCoverZones();
    CSoldier firer, recipient;
    CAISoldier shooter, target;
    shooter.human = &firer, shooter.body = &firer;
    target.human = &recipient, target.body = &recipient;
    target.SetSide(1);
    recipient.curPos = recipient.lodPos = {40, 0, .5f};
    recipient.requestedDir = 3.14159f;  // (he looks over the wall)
    int hurt[2]{};
    for (const int behind : {0, 1}) {
        firer.curPos = firer.lodPos = {40, 0, behind ? 25.f : -25.f};
        CRulesCache::Get()->Flush();
        ZeroRandom random(1);
        for (int i = 0; i < 20000; ++i)
            hurt[behind] += rules.RollCharacterRound(shooter, target, {}, 1, random) == CRulesManager::CharacterRound::hit;
    }
    CHECK(hurt[0] == 0);
    CHECK(hurt[1] > 1000);
    rules = saved;
    CRulesCache::Get()->Flush();
    map.Reset();
}

// GetCoverage 0x19e1d8 -> GetOccupiedCover 0x19de28: the soldier's offset (+0xc4) moves the point the cover list is
// gathered at, its radius (+0x104) widens the list's reach (and HaveCoverFrom's depth)
static void testOccupiedCover() {
    auto& map = *CAICellmap::Get();
    auto& rules = *CRulesManager::Get();
    auto* cache = CRulesCache::Get();
    const auto saved = rules;
    rules.coverProximitythreshold = 1.0f;
    rules.coverProtectionDepth = 0.5f;
    rules.coverAnglethresholdDotUs = rules.coverAnglethresholdDotOpfor = 0.5f;
    const auto floor = MakeCellFile({{{{0, 0}, {20, 0}, {20, 20}, {0, 20}}}});
    CHECK(map.Load(floor.data(), floor.size()) == 0);
    CAIDynamicCellPrototype crate;
    crate.edges = {
        {{5, 0, 5}, {8, 0, 5}}, {{8, 0, 5}, {8, 0, 8}},
        {{8, 0, 8}, {5, 0, 8}}, {{5, 0, 8}, {5, 0, 5}},
    };
    map.CreateDynamicCell("box", &crate, scene::Mat4{});
    map.Setup();
    map.BuildCoverZones();
    map.UpdateDirtyCells();
    CSoldier body;
    body.curPos = body.lodPos = {3.5f, 0, 6.5f};  // 1.5 m west of the box
    CAISoldier s;
    s.body = &body;
    const scene::Vec3 enemy{12, 0, 6.5f};
    const auto coverage = [&] {
        cache->Flush();
        return rules.GetCoverage(body.curPos, enemy, &s, nullptr);
    };
    CHECK(coverage() == 1);           // beyond COVER_PROXIMITYTHRESHOLD
    s.coverRadius = 1.0f;             // corner fire: 2 x COVER_PROTECTION_DEPTH
    CHECK(coverage() == 4);
    s.coverRadius = 0;
    s.coverOffset = {1, 0, 0};        // the cover point 1 m towards the box
    CHECK(coverage() == 4);
    s.coverOffset = {-1, 0, 0};
    CHECK(coverage() == 1);
    // a point the soldier does not stand on (0.4) takes the plain list at that point
    s.coverOffset = {1, 0, 0};
    cache->Flush();
    CHECK(rules.GetCoverage({3.5f, 0, 6.0f}, enemy, &s, nullptr) == 1);
    cache->Flush();
    // What the picture asks doesn't stay for the game: the partner's machine has another picture
    s.coverOffset = {};
    {
        const CRulesCache::ForPicture picture;
        CHECK(rules.GetCoverage(body.curPos, enemy, &s, nullptr) == 1 && CRulesCache::Get()->ValidEntries() == 1);
    }
    CHECK(cache->ValidEntries() == 0);
    s.coverRadius = 1.0f;
    CHECK(rules.GetCoverage(body.curPos, enemy, &s, nullptr) == 4);
    {
        const CRulesCache::ForPicture picture;
        cache->Flush();
        CHECK(CRulesCache::Get()->ValidEntries() == 0);  // the zones may be gone: both are emptied
    }
    CHECK(cache->ValidEntries() == 0);
    rules = saved;
}

// CAICellmap::UpdateDirtyCells 0x2813f8: a dirty cell's cover zones are dropped and built again where its edges are
// now (UpdateCoverZonesFromCell 0x19f3d8); an inactive dynamic cell builds none
static void testDirtyCoverZones() {
    auto& map = *CAICellmap::Get();
    auto* cache = CRulesCache::Get();
    const auto floor = MakeCellFile({{{{0, 0}, {20, 0}, {20, 20}, {0, 20}}}});
    CHECK(map.Load(floor.data(), floor.size()) == 0);
    CAIDynamicCellPrototype crate;
    crate.edges = {
        {{5, 0, 5}, {8, 0, 5}}, {{8, 0, 5}, {8, 0, 8}},
        {{8, 0, 8}, {5, 0, 8}}, {{5, 0, 8}, {5, 0, 5}},
    };
    CAIDynamicCell* box = map.CreateDynamicCell("box", &crate, scene::Mat4{});
    map.Setup();
    map.BuildCoverZones();
    const size_t zones = map.CoverZones().size();
    const auto span = [&](float lo, float hi) {
        for (CAICellEdge* e : box->edges) {
            if (!e->coverZone) return false;
            const CCoverZone& z = *e->coverZone;
            for (float x : {z.a.x, z.b.x, z.a.z, z.b.z})
                if (x < lo || hi < x) return false;
        }
        return true;
    };
    CHECK(zones >= 4 && span(5, 8));
    map.UpdateDirtyCells();  // (the setup leaves the box and its footprint dirty, as in the original)
    CHECK(map.CoverZones().size() == zones && span(5, 8) && !box->IsGraphDirty());
    // moved 4 m along x: its zones follow, the rules cache is flushed
    CAISoldier a;
    cache->CacheCoverCalculation({1, 0, 0}, {2, 0, 0}, &a, nullptr, 3);
    scene::Mat4 moved;
    moved.m[3][0] = 4;
    box->ClearFootprint();
    box->SetMatrix(moved);
    box->CalcFootprint();
    CHECK(span(5, 8));  // (nothing rebuilt before the update)
    map.UpdateDirtyCells();
    CHECK(map.CoverZones().size() == zones && cache->ValidEntries() == 0);
    bool movedX = true;
    for (CAICellEdge* e : box->edges)
        movedX = movedX && e->coverZone && std::min(e->coverZone->a.x, e->coverZone->b.x) >= 9 - 1e-4f &&
                 std::max(e->coverZone->a.x, e->coverZone->b.x) <= 12 + 1e-4f;
    CHECK(movedX);
    // turned off (a prop broken with remove-cell-on-break, a moving prop): no zones on its edges any more
    box->SetActive(false);
    map.UpdateDirtyCells();
    bool none = true;
    for (CAICellEdge* e : box->edges) none = none && !e->coverZone;
    CHECK(none && map.CoverZones().size() == zones - 4);
    cache->Flush();
}

static void testFiringRounds() {
    auto& rules = *CRulesManager::Get();
    // The cover action samples the independent SYNC_TIME counter.
    // Lesson 4, PCSX2 12118 through 12159. Recreate the elapsed
    // half-second rounds, then sample both counters at the crossings.
    auto measured = rules;
    for (int i = 0; i < 589; ++i) measured.AdvanceRoundClock(0.5f);
    measured.AdvanceRoundClock(0.042f);
    CHECK(measured.Round() == 589 && measured.SyncCount() == 294);
    uint32_t observed = measured.SyncCount();
    measured.AdvanceRoundClock(0.461f);
    CHECK(measured.Round() == 590 && measured.Synced(observed) && observed == 295);
    measured.AdvanceRoundClock(0.499f);
    CHECK(measured.Round() == 591 && !measured.Synced(observed));
    measured.AdvanceRoundClock(0.508f);
    CHECK(measured.Round() == 592 && measured.Synced(observed) && observed == 296);

    auto clocks = rules;
    uint32_t first = clocks.SyncCount(), second = first;
    clocks.AdvanceRoundClock(0.5f);
    CHECK(clocks.Round() == 1 && !clocks.Synced(first));
    clocks.AdvanceRoundClock(0.625f);
    CHECK(clocks.Round() == 2 && clocks.Synced(first) && first == 1);
    CHECK(!clocks.Synced(first));
    clocks.AdvanceRoundClock(0.875f);
    CHECK(clocks.Synced(second) && second == 2);
    CHECK(clocks.Synced(first) && first == second);
    clocks.AdvanceRoundClock(2.25f);
    CHECK(clocks.Synced(first) && first == 3);
    clocks.AdvanceRoundClock(0.02f);
    CHECK(clocks.Synced(first) && first == 4);

    CAISoldier opponent, friendly;
    opponent.SetSide(1);
    ZeroRandom random(0x12345678);
    uint32_t opponentRound = 0;
    uint32_t friendlyRound = 0;
    const float halfPeriod = rules.roundTime * 0.5f;

    rules.AdvanceRoundClock(halfPeriod);
    CHECK(!rules.NextRound(opponentRound, halfPeriod, opponent, true, random));
    rules.AdvanceRoundClock(halfPeriod);
    CHECK(rules.NextRound(opponentRound, halfPeriod, opponent, true, random));
    CHECK(opponentRound == 1 && random.Seed() == 0x12345678);
    CHECK(!rules.NextRound(opponentRound, halfPeriod, opponent, true, random));

    CHECK(!rules.NextRound(friendlyRound, halfPeriod, friendly, true, random));
    CHECK(friendlyRound == 1 && random.Seed() == 0x75432777);
    const float halfDelay = friendly.firingRoundDelay * 0.5f;
    CHECK(halfDelay > 0.0f && halfDelay < halfPeriod * 0.5f);
    CHECK(!rules.NextRound(friendlyRound, halfDelay, friendly, true, random));
    CHECK(rules.NextRound(friendlyRound, halfDelay, friendly, true, random));
    CHECK(!rules.NextRound(friendlyRound, halfDelay, friendly, true, random));
    CHECK(random.Seed() == 0x75432777);
}

static void testLos() {
    using namespace fsw::game;
    // CRulesManager::Load 0x19bab8's defaults (no rules.ini here): SYNC_TIME 1, the burst sizes 5 / 1
    const CRulesManager* r = CRulesManager::Get();
    CHECK(Near(r->syncTime, 1.0f) && Near(r->roundTime, 0.5f) && r->firingSuppressionBurstsize == 5 &&
          r->firingPointBurstsize == 1 && Near(r->coverProtectionFull, 100.0f) && r->ammoM4Easy == 0);
    // CAISoldier::CalcDesyncTime 0x24e8f0: SYNC_TIME x {0, 3, 1, 2, 0, 0}[role] / 4 (the PCSX2 reference's kneels
    // come 0.75 / 0.25 / 0.5 / 0 s after each soldier's turn: roles 1, 2, 3, 4)
    {
        CAISoldier s;
        const float want[6] = {0.0f, 0.75f, 0.25f, 0.5f, 0.0f, 0.0f};
        for (int k = 0; k < 6; ++k) {
            s.role = k;
            CHECK(Near(s.CalcDesyncTime(), want[k]));
        }
    }
    // CAISoldier::GetFratricideDot 0x246df8: distance / 1.04 clamped to 1, x 0.92; CloseToPoint 0x246d08 (x / z)
    CHECK(Near(CAISoldier::GetFratricideDot({0, 0, 0}, {0.52f, 0, 0}), 0.46f));
    CHECK(Near(CAISoldier::GetFratricideDot({0, 0, 0}, {0, 5, 0}), 0.92f));
    CHECK(CAISoldier::CloseToPoint({0, 0, 0}, {3, 100, 4}, 5.0f) && !CAISoldier::CloseToPoint({0, 0, 0}, {3, 0, 4}, 4.9f));
    // CAITeamGetLOSAction's predictions (FindPrediction 0x274988 and the Set / Get pairs: any Set marks it)
    {
        CAITeamGetLOSAction a;
        CAISoldier s1, s2;
        a.pred[0].soldier = &s1;
        CHECK(a.CanPredict(&s1) && !a.CanPredict(&s2) && !a.HavePrediction(&s1));
        a.SetFutureHeight(&s1, 1);
        CHECK(a.HavePrediction(&s1) && a.GetFutureHeight(&s1) == 1);
        a.SetFuturePos(&s1, {1, 2, 3});
        a.SetFutureDir(&s1, {0, 0, 1});
        CHECK(Near(a.GetFuturePos(&s1).y, 2.0f) && Near(a.GetFutureDir(&s1).z, 1.0f));
    }
}

static void testDeviateOffset() {
    auto& map = *CAICellmap::Get();
    auto& tuning = *CAITuning::Get();
    const auto saved = tuning;
    const auto data = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0, 0, 0, 0});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    tuning.formationLineformationspacing = 0.8f;
    tuning.formationEdgeselectionsnapdistance = 0.35f;
    CAIFormation f{};
    const scene::Vec3 centre{4, 0, 4};
    const scene::Vec3 trials[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int i = 0; i < 4; ++i) {
        CHECK(f.DeviateOffset(4, centre));
        CHECK(Near(f.offsets[4].x, trials[i].x) && Near(f.offsets[4].z, trials[i].z));
        f.offsets[i] = trials[i];
        f.offsets[4] = {};
    }
    CHECK(!f.DeviateOffset(4, centre));
    CHECK(Near(f.offsets[4].x, 0) && Near(f.offsets[4].z, 0));
    f.offsets[0] = {};
    CHECK(!f.DeviateOffset(4, {6.8f, 0, 4}));
    CHECK(f.DeviateOffset(4, {6.6f, 0, 4}));

    auto* random = CRandomManager::Get()->GetAIRand();
    const auto seed = random->Seed();
    CAITeam team;
    CAISoldier member;
    member.role = 1;
    team.AddSoldier(member, false);
    auto checkPath = [&](unsigned initial, int experience, bool enabled, float x, float facing) {
        random->SetSeed(initial);
        member.experience = experience;
        CAITeamMoveFormationAction action{};
        action.CAISequenceAction::Setup({nullptr, &team}, 0, 0);
        action.team = &team;
        action.mflags = 0x30 | (enabled ? 0x800 : 0);
        action.pos = action.formation.anchor = centre;
        action.formation.valid[0] = true;
        action.formation.facings[0] = {1, 0, 0};
        action.formation.facings[3] = {-1, 0, 0};
        CHECK(action.SetupMovement());
        const auto* path = action.GetPathAction(&member);
        CHECK(path && Near(path->dest.x, x) && Near(path->facing.x, facing));
        action.Finish(true);
    };
    CHECK(member.experience == 2);
    checkPath(5, 2, true, 4, 1);
    checkPath(5, 0, false, 4, 1);
    checkPath(5, 1, true, 4, -1);     // only the facing roll fails
    checkPath(1500, 1, true, 5, 1);   // only the offset roll fails
    random->SetSeed(seed);
    tuning = saved;
    map.Reset();
}

static void testCornerFirePosition() {
    // Lesson 4 ref254, +0x64, +0x8c, +0x98, +0x58 and +0xb0.
    CAICellEdge edge;
    edge.v1 = {-100.65272f, 0, 0.85247248f};
    edge.v2 = {-96.379456f, 0, 0.85247260f};
    const auto p = CornerFirePosition::FromEdge(edge, edge.v2, {-96.97934723f, 0, 1.352282f}, {-98, 1.25f, -15}, true);
    CHECK(Near(p.along.x, -1) && Near(p.along.z, 0));
    CHECK(Near(p.scanStart.x, -95.56513f) && Near(p.scanStart.z, 2.766495f));
    CHECK(Near(p.scanEnd.x, -98.39355469f) && Near(p.scanEnd.z, -0.0619315f));
    CHECK(Near(p.destination.x, -96.379456f) && Near(p.destination.z, 2.352472f));
    CHECK(Near(p.facing.x, -0.0929852f) && Near(p.facing.z, -0.9956675f) && p.facing.y == 0);
    // ref263, second slot at +56. Facing is relative to the original
    // slot even when the intersection changes the requested position.
    edge.v1 = {-80, 0, 112.15f};
    edge.v2 = {-75.85f, 0, 112.15f};
    // ref262 +7. Use the captured anchor and direction as inputs.
    // Both front slots must start on the same side of the edge.
    CAIFormation pair;
    const Vec3 direction{0.99999994f, 0, 0};
    pair.Setup(nullptr, 6, direction, direction, false, false);
    pair.anchor = {-75.899994f, 0, 112.649994f};
    const auto first = pair.anchor + pair.offsets[3];
    const auto slot = pair.anchor + pair.offsets[2];
    CHECK(Near(first.x, -75.899994f) && Near(first.z, 112.649994f));
    CHECK(Near(slot.x, -75.899994f) && Near(slot.z, 113.649986f, 0.00001f));
    CHECK(first.y == 0 && slot.y == 0);
    // Update +8 with the standing bit set on the first slot. The
    // recheck uses the original diagonal and the current ground height.
    auto moved = CornerFirePosition::FromEdge(edge, edge.v2, first, {-74.85f, 1.5f, 78.13f}, false);
    CHECK(moved.IntersectContact({-94.534363f, 1.75f, 60.253376f}, edge.v2, first, {0, -0.02861756f, 0}));
    CHECK(Near(moved.destination.x, -75.540596f, 0.00005f) && Near(moved.destination.z, 113.009377f, 0.00005f));
    CHECK(Near(moved.destination.y, -0.02861756f));
    auto tracked = CornerFirePosition::FromEdge(edge, edge.v2, slot, {-74.85f, 1.5f, 78.13f}, true);
    CHECK(tracked.IntersectContact({-94.534363f, 1.75f, 60.253376f}, edge.v2, slot, {0, 0.08253437f, 0}));
    CHECK(Near(tracked.destination.x, -74.97802f, 0.00005f) && Near(tracked.destination.z, 114.571945f, 0.00005f));
    CHECK(Near(tracked.destination.y, 0.08253437f));
    CHECK(Near(tracked.facing.x, -0.329493f) && Near(tracked.facing.z, -0.944158f));
    CHECK(!tracked.IntersectContact({-76, 0, 113}, edge.v2, slot, {}));
    CHECK(!tracked.IntersectContact({-90, 0, 112.15f}, edge.v2, slot, {}));
    CHECK(Near(tracked.destination.x, -74.97802f, 0.00005f));
    edge.v1 = {0, 0, 0};
    edge.v2 = {0, 0, 5};
    const auto other = CornerFirePosition::FromEdge(edge, edge.v1, {0, 2, 0}, {4, 1, 0}, false);
    CHECK(Near(other.along.z, 1) && Near(other.destination.x, -0.5f));
    CHECK(other.scanStart.y == 0 && other.scanEnd.y == 0 && Near(other.facing.x, 1));
}

static void testSandbagOrder() {
    auto& rules = *CRulesManager::Get();
    const auto savedRules = rules;
    auto* random = CRandomManager::Get()->GetAIRand();
    const auto seed = random->Seed();
    auto& map = *CAICellmap::Get();
    const auto data = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0x40, 0, 0, 0});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    map.Cells().front()->edges[0]->typeParm = 1.4f;
    map.BuildCoverZones();
    rules.coverProtectionDepth = rules.coverProximitythreshold = 1;
    CSoldier body;
    CWeapon weapon;
    CAISoldier viewer;
    viewer.body = viewer.human = &body;
    viewer.role = 3;
    body.weapons[0] = &weapon;
    body.curPos = body.lodPos = {4, 0, 0.5f};
    body.QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
    viewer.UpdateCaches();
    for (bool launcher : {false, true}) {
        CAISoldierFireAction individual;
        CHECK(individual.Setup(viewer, {4, 1.25f, -15}, 0.94f, launcher));
        CHECK(individual.Update(0.02f));
        CHECK(individual.subs.size() == 2 && individual.step == 0);
        if (individual.subs.size() == 2) {
            auto* fire = individual.subs.front().get();
            CHECK(fire->start == 1 && (fire->flags & CAIAction::kSuspended));
            if (launcher) {
                auto* point = dynamic_cast<CAISoldierPointFireAction*>(fire);
                CHECK(point && point->firing == 1 && point->bits == 0x106a && Near(point->cone, 0.94f));
            } else CHECK(dynamic_cast<CAISoldierCoverFireAction*>(fire));
            CHECK(individual.Update(1.51f) && individual.step == 1);
            CHECK(!(fire->flags & CAIAction::kSuspended));
        }
        individual.Finish(true);
        CHECK(individual.subs.empty());
    }
    // PAL 0x24f5b8 / 0x28f738 / 0x28f610. Registration precedes
    // manager insertion, and applies to nested actions too.
    {
        CAITeam owner;
        CAIAction replacement, deferred, done, paused;
        auto keep = std::make_unique<CAIAction>();
        CHECK(replacement.Setup({nullptr, &owner}, 0, 0));
        CHECK(deferred.Setup({nullptr, &owner}, 0, 0));
        CHECK(keep->Setup({nullptr, &owner}, 0, 0));
        CHECK(done.Setup({nullptr, &owner}, 0, 0));
        CHECK(paused.Setup({nullptr, &owner}, 1, 0));
        deferred.flags = 0x101;
        keep->flags = 0x301;
        done.flags = 0x103;
        paused.flags = 0x105;
        replacement.LateSetup();
        CHECK(deferred.flags == 0x103 && keep->flags == 0x301 && done.flags == 0x103 && paused.flags == 0x107);
        keep.reset();
        CHECK(owner.actions == std::vector<CAIAction*>({&paused, &done, &deferred, &replacement}));
        CAICompoundAction parent;
        auto child = std::make_unique<CAIAction>();
        CHECK(child->Setup({nullptr, &owner}, 0, 0));
        child->flags |= CAIAction::kAtomic;
        parent.AddSubAction(std::move(child));
        CHECK(CAIManager::Get()->IsBusyAtomic(owner));
        parent.Finish(false);
        CHECK(!CAIManager::Get()->IsBusyAtomic(owner) && owner.actions.size() == 4);
    }
    // KillActions 0x28f7c0 / 0x24fa20. Refuse before touching the
    // parent if a member is atomic. A forced halt also clears bit 8.
    {
        CAITeam team;
        CAISoldier member;
        team.soldiers = {&member};
        CAIAction exempt, saved, individual;
        CAICompoundAction parent;
        auto child = std::make_unique<CAIAction>();
        CHECK(exempt.Setup({nullptr, &team}, 0, 0));
        CHECK(saved.Setup({nullptr, &team}, 0, 0));
        CHECK(individual.Setup({&member}, 0, 0));
        CHECK(child->Setup({nullptr, &team}, 0, 0));
        parent.AddSubAction(std::move(child));
        CHECK(parent.Setup({nullptr, &team}, 0, 0));
        saved.flags = 0x301;
        individual.flags = 0x109;
        auto* manager = CAIManager::Get();
        CHECK(!manager->KillTeamActions(&team) && !parent.Finished());
        individual.flags = 0x101;
        CHECK(manager->KillTeamActions(&team, &exempt, true));
        CHECK(parent.Finished() && parent.subs.empty() && team.actions.size() == 3);
        CHECK(saved.flags == 0x301 && individual.flags == 0x101 && !exempt.Finished());
        individual.flags |= CAIAction::kAtomic;
        CHECK(manager->KillTeamActions(&team, &exempt, false, false));
        CHECK(saved.flags == 0x303 && individual.Finished() && !exempt.Finished());
    }
    {
        struct BlockOnFinish : CAIAction {
            CAIAction memberOrder;
            void Finish(bool completed) override {
                memberOrder.flags |= kAtomic;
                CAIAction::Finish(completed);
            }
        };
        CAITeam team;
        CAISoldier first, last;
        team.soldiers = {&first, &last};
        CAIAction pending;
        BlockOnFinish block;
        CHECK(pending.Setup({&first}, 0, 0));
        CHECK(block.memberOrder.Setup({&last}, 0, 0));
        CHECK(block.Setup({nullptr, &team}, 0, 0));
        CHECK(!CAIManager::Get()->KillTeamActions(&team));
        CHECK(block.Finished() && !pending.Finished());
    }
    // One walk per kill (KillActions 0x28f7c0, FinishLateKillActions 0x28f738): an action whose Finish refuses
    // (stays unfinished) is offered Finish once, the actions after it are still finished
    {
        struct Refuses : CAIAction {
            int calls = 0;
            void Finish(bool completed) override {
                CAIAction::Finish(completed);
                if (++calls == 1) flags &= ~uint32_t(kFinished);  // (a second call gives in: the test fails, no hang)
            }
        };
        CAITeam team;
        Refuses refuses;
        CAIAction after;
        CHECK(after.Setup({nullptr, &team}, 0, 0));
        CHECK(refuses.Setup({nullptr, &team}, 0, 0));
        CHECK(team.actions == std::vector<CAIAction*>({&refuses, &after}));
        CHECK(CAIManager::Get()->KillTeamActions(&team));
        CHECK(refuses.calls == 1 && !refuses.Finished() && after.Finished());
        Refuses deferred;
        CAIAction replacement;
        CHECK(deferred.Setup({nullptr, &team}, 0, 0));
        deferred.flags |= CAIAction::kPreserveOnCancel;
        CHECK(replacement.Setup({nullptr, &team}, 0, 0));
        replacement.LateSetup();
        CHECK(deferred.calls == 1 && !deferred.Finished());
        refuses.flags = deferred.flags = CAIAction::kFinished;
    }
    {
        CSoldier body;
        CAISoldier actor;
        actor.human = &body;
        actor.role = 4;
        CAIAction previous;
        CHECK(previous.Setup({&actor}, 0, 0));
        CAIManager orders;
        CHECK(orders.HandleGrenadeOrder(actor, {}, 1, 4, {}));
        CHECK(!previous.Finished() && (previous.flags & CAIAction::kSuspended));
        if (!orders.Actions().empty()) orders.Actions().front()->Finish(false);
        CHECK(!previous.Finished() && !(previous.flags & CAIAction::kSuspended));
    }
    // Lesson 4, ref243. The old point order (0x171) survives cancellation
    // and queued setup, then finishes on the first ordinary replacement.
    CAIAction previous, persistent, queued;
    CHECK(previous.Setup({&viewer}, 0, 0) && persistent.Setup({&viewer}, 0, 0) && queued.Setup({&viewer}, 0, 0));
    previous.flags |= CAIAction::kWaitLateSetup | CAIAction::kNoStep | CAIAction::kPreserveOnCancel;
    previous.LateSetup();
    persistent.flags |= CAIAction::kPreserveOnCancel | CAIAction::kPreserveOnLateSetup;
    persistent.LateSetup();
    queued.flags |= CAIAction::kQueued;
    queued.LateSetup();
    CHECK(previous.flags == 0x171 && !persistent.Finished());
    CAISoldierUseCoverAction order;
    CHECK(order.Setup(viewer, {4, 1.25f, -15}));
    CHECK(order.Update(0.02f) && order.Update(0.02f));
    CHECK(previous.flags == 0x173 && !persistent.Finished() && !queued.Finished());
    auto* child = order.subs.empty() ? nullptr : dynamic_cast<CAISoldierCoverFireAction*>(order.subs[0].get());
    CHECK(child && !child->fireAtPoint && order.bits == 0x5d && weapon.fireMode == 3);
    CHECK(body.reloadTrigger == 12);
    if (child) {
        CHECK(child->phase == CAISoldierCoverFireAction::Wait);
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Raise);
        CHECK(Near(child->delay, 0.5f) && Near(child->window, 2.0f));
        CHECK(order.Update(0.49f) && body.GetIdlePosture() == IDLE_STD);
        CHECK(order.Update(0.016f) && body.GetIdlePosture() == IDLE_STD_SIGHT);
        CHECK(weapon.bulletType == 1 && (viewer.flags98 & 0x4000000));
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Raise);
        scene::Animation ready;
        auto tables = std::make_unique<SoldierTables>();
        tables->shoot[IDLE_STD_SIGHT].anim = &ready;
        body.tables = tables.get();
        body.queue.front().idle = IDLE_STD_SIGHT;
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::StartWindow);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Watch);
        CHECK(order.Update(0.04f) && Near(child->window, 1.96f));
        // ref245, changing the soldier's under-fire modifiers affected the
        // attack window even before the incoming event.
        body.coverModifiers.underFire = {0.75f, 25, -0.25f};
        body.coverModifiers.engaged = {-0.5f, -25, 0.5f};
        child->phase = CAISoldierCoverFireAction::StartWindow;
        CHECK(order.Update(0.02f) && Near(child->window, 1.75f));
        // ref234, the private probe entered state 3 with no pressure.
        child->phase = CAISoldierCoverFireAction::WaitToDuck;
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::WaitToDuck);
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Duck);
        CHECK(Near(child->delay, 0.5f) && Near(child->window, 0));
        CHECK(order.Update(0.533f) && body.GetIdlePosture() == IDLE_STD_SIGHT_OC);
        body.queue.front().idle = IDLE_STD_SIGHT_OC;
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Down);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Wait);
        // A second probe used LogBullet at 12166. The ordinary action
        // switched to phase 3, then requested idle 16 after the sync.
        CSoldier other;
        CAISoldier opponent;
        CWeapon equipped;
        opponent.body = opponent.human = &other;
        other.weapons[0] = &equipped;
        viewer.SetSide(0);
        opponent.SetSide(1);
        viewer.threatTracker.Incoming(viewer, opponent, 2);
        CHECK(!viewer.threatTracker.HasActiveAttacker());
        other.shootAnim = &ready;
        CHECK(viewer.threatTracker.HasActiveAttacker());
        // Keep the same active source but remove the suppression event.
        // Check both ends of the adjusted chance without relying on a seed.
        viewer.threatTracker.Incoming(viewer, opponent, 1);
        child->phase = CAISoldierCoverFireAction::Watch;
        body.queue.front().idle = IDLE_STD_SIGHT;
        body.SetIdlePosture(IDLE_STD_SIGHT);
        body.coverModifiers.underFire.duckChance = -100;
        child->window = 0;
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Watch);
        body.coverModifiers.underFire.duckChance = 100;
        child->window = 0;
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::WaitToDuck);
        viewer.threatTracker.Incoming(viewer, opponent, 2);
        other.QueueAnim(HumanAnim::TRIGGER, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
        other.queue.back().trigger = 9;
        CHECK(!viewer.threatTracker.HasActiveAttacker());
        child->phase = CAISoldierCoverFireAction::Watch;
        body.queue.front().idle = IDLE_STD_SIGHT;
        body.SetIdlePosture(IDLE_STD_SIGHT);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::WaitToDuck);
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Duck);
        CHECK(Near(child->window, 3.75f) && Near(child->delay, 0.5f));
        viewer.SetSide(1);
        child->phase = CAISoldierCoverFireAction::StartWindow;
        CHECK(order.Update(0.02f) && Near(child->window, rules.attackwindowEngaged + 0.5f));
        child->phase = CAISoldierCoverFireAction::WaitToDuck;
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(order.Update(0.02f) && Near(child->window, rules.ducktimeEngaged - 0.5f));
        viewer.SetSide(0);
        body.coverModifiers = {};
        child->phase = CAISoldierCoverFireAction::WaitToDuck;
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(order.Update(0.02f) && Near(child->window, 3) && Near(child->delay, 0.5f));
        CHECK(order.Update(0.501f) && body.GetIdlePosture() == IDLE_STD_SIGHT_PIN);
        body.queue.front().idle = IDLE_STD_SIGHT_PIN;
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Down);
        CHECK(order.Update(3.05f) && child->phase == CAISoldierCoverFireAction::Down);
        viewer.threatTracker.Clear(nullptr);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Recover);
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(order.Update(0.02f) && child->phase == CAISoldierCoverFireAction::Duck && Near(child->window, 2));
        CAIVOManager::Get()->Reset();
        body.tables = nullptr;
    }
    order.Finish(true);
    CHECK(order.subs.empty() && !(viewer.flags98 & 0x4008000) && weapon.fireMode == 0);
    CHECK(body.reloadTrigger == -1);
    struct Variant { uint32_t type; int side, trigger; };
    for (const auto& v : {Variant{0xab99537cu, 0, 11}, Variant{0x0879ebbau, 1, 9},
                          Variant{0xb9e462c8u, 0, 9}, Variant{0xe4e3865eu, 0, 12}, Variant{0xe4e3865eu, 1, 13}}) {
        CAISoldierCoverFireAction action;
        viewer.SetSide(v.side);
        weapon.typeCrc = v.type;
        CHECK(action.Setup(viewer, {4, 1.25f, -15}));
        action.LateSetup();
        CHECK(body.reloadTrigger == v.trigger);
        action.Finish(true);
        CHECK(body.reloadTrigger == -1);
    }
    // Only a fixed point allows a wall order to fire with no contact.
    {
        ZeroWorld world;
        CSoldier shooter;
        CAISoldier observer;
        CWeapon gun;
        observer.body = observer.human = &shooter;
        shooter.curPos = shooter.lodPos = body.curPos;
        shooter.world = &world;
        shooter.node = world.NewObject();
        shooter.physicsActive = true;
        shooter.weapons[0] = &gun;
        gun.owner = &shooter;
        gun.node = world.NewObject();
        gun.muzzle = world.NewObject();
        gun.clip = gun.clipSize = 30;
        gun.typeCrc = 0x2b2b4a49u;
        scene::Animation ready;
        auto tables = std::make_unique<SoldierTables>();
        tables->shoot[IDLE_STD_SIGHT].anim = &ready;
        shooter.tables = tables.get();
        shooter.SetIdlePosture(IDLE_STD_SIGHT);
        shooter.QueueAnim(HumanAnim::IDLE, IDLE_STD_SIGHT, 0, 0, {}, {}, 0, 1, 1);
        observer.UpdateCaches();
        auto* projectile = CRandomManager::Get()->GetProjectileRand();
        const auto saved = projectile->Seed();
        rules.firingPointBurstsize = 3;
        for (bool fixed : {false, true}) {
            CAISoldierCoverFireAction wall;
            CHECK(wall.SetupStatic(observer, {12, 1, 0}, observer.GetFeetPos(), false, fixed));
            wall.LateSetup();
            wall.phase = CAISoldierCoverFireAction::Watch;
            wall.window = 1;
            rules.AdvanceRoundClock(rules.syncTime);
            CHECK(wall.Update(0.02f));
            CHECK(gun.clip == (fixed ? 29 : 30));
            wall.Finish(true);
        }
        // 0x25aab8: away from his wall he neither fires nor comes up; the state before the window resets his pace
        {
            CAISoldierCoverFireAction wall;
            CHECK(wall.SetupStatic(observer, {12, 1, 0}, observer.GetFeetPos() + Vec3{5, 0, 0}, false, true));
            wall.LateSetup();
            shooter.timeScale = 0.5f;
            wall.phase = CAISoldierCoverFireAction::StartWindow;
            CHECK(wall.Update(0.02f) && wall.phase == CAISoldierCoverFireAction::Watch && Near(shooter.timeScale, 1));
            const int clip = gun.clip;
            rules.AdvanceRoundClock(rules.syncTime);
            CHECK(wall.Update(0.02f) && gun.clip == clip);
            wall.phase = CAISoldierCoverFireAction::Down;
            wall.window = 0;
            CHECK(wall.Update(0.02f) && wall.phase == CAISoldierCoverFireAction::Down);
            wall.Finish(true);
        }
        projectile->SetSeed(saved);
    }
    // A static hold still synchronizes and raises before ducking.
    {
        using Wall = CAISoldierCoverFireAction;
        Wall held;
        body.queue.front().idle = IDLE_STD_SIGHT;
        body.SetIdlePosture(IDLE_STD_SIGHT);
        CHECK(held.SetupStatic(viewer, {4, 1.25f, -15}, viewer.GetFeetPos(), true));
        CHECK(held.start == 0 && held.phase == Wall::Wait);
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(held.Update(0.02f) && held.phase == Wall::Raise);
        CHECK(held.Update(0.51f) && held.phase == Wall::WaitToDuck);
        held.phase = Wall::Watch;
        CHECK(held.Update(0.02f) && held.phase == Wall::WaitToDuck);
        held.Finish(true);
    }
    // ref249: changing only edge height selected the same child and
    // requested the kneeling pinned posture instead of standing.
    viewer.SetSide(0);
    weapon.typeCrc = 0xab99537cu;
    auto* wall = map.Cells().front()->edges[0];
    wall->typeParm = 0.9f;
    body.queue.front().idle = IDLE_STD_SIGHT;
    body.SetIdlePosture(IDLE_STD_SIGHT);
    CAISoldierUseCoverAction low;
    CHECK(low.Setup(viewer, {4, 1.25f, -15}, true));
    CHECK(low.Update(0.02f) && low.Update(0.02f));
    auto* duck = low.subs.empty() ? nullptr : dynamic_cast<CAISoldierCoverFireAction*>(low.subs[0].get());
    CHECK(duck && duck->fireAtPoint && low.bits == 0xdd);
    if (duck) {
        CSoldier source;
        CWeapon equipped;
        CAISoldier opponent;
        opponent.body = opponent.human = &source;
        source.weapons[0] = &equipped;
        opponent.SetSide(1);
        viewer.threatTracker.Incoming(viewer, opponent, 2);
        duck->phase = CAISoldierCoverFireAction::WaitToDuck;
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(low.Update(0.02f) && duck->phase == CAISoldierCoverFireAction::Duck);
        CHECK(low.Update(0.51f) && body.GetIdlePosture() == IDLE_KNL_SIGHT_PIN);
        body.queue.front().idle = IDLE_KNL_SIGHT_PIN;
        CHECK(low.Update(0.02f) && duck->phase == CAISoldierCoverFireAction::Down);
        viewer.threatTracker.Clear(nullptr);
        CHECK(low.Update(0.02f) && duck->phase == CAISoldierCoverFireAction::Down);
        CHECK(low.Update(3.05f) && duck->phase == CAISoldierCoverFireAction::Wait);
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(low.Update(0.02f) && duck->phase == CAISoldierCoverFireAction::Raise);
        CHECK(low.Update(0.51f) && body.GetIdlePosture() == IDLE_KNL_SIGHT);
    }
    low.Finish(true);
    // ref251: a bit 5 edge starts the same child. With no second
    // low edge it holds its delay even across a sync.
    wall->typeBits = 0x20;
    body.queue.front().idle = IDLE_STD;
    body.SetIdlePosture(IDLE_STD);
    CAISoldierUseCoverAction alternate;
    CHECK(alternate.Setup(viewer, {4, 1.25f, -15}));
    CHECK(alternate.Update(0.02f) && alternate.Update(0.02f));
    auto* waiting = alternate.subs.empty() ? nullptr : dynamic_cast<CAISoldierCoverFireAction*>(alternate.subs[0].get());
    CHECK(waiting);
    if (waiting) {
        rules.AdvanceRoundClock(rules.syncTime);
        CHECK(alternate.Update(0.02f) && waiting->phase == CAISoldierCoverFireAction::Wait);
        auto* other = wall->parent->FindNearestEdge(viewer.GetFeetPos(), false, nullptr, wall);
        CHECK(other && other != wall);
        if (other) {
            other->typeBits |= 0x40;
            other->typeParm = 0.9f;
            CHECK(alternate.Update(0.02f) && waiting->phase == CAISoldierCoverFireAction::Raise);
        }
    }
    alternate.Finish(true);
    // ref254, standing actor near v2. Delay precedes path creation.
    wall->typeBits = 8;
    wall->typeParm = 1.4f;
    body.curPos = body.lodPos = {7.4f, 0, 0.5f};
    body.queue.front().idle = IDLE_STD_SIGHT;
    body.SetIdlePosture(IDLE_STD_SIGHT);
    viewer.UpdateCaches();
    CAISoldierUseCoverAction corner;
    CHECK(corner.Setup(viewer, {6, 1.25f, -15}));
    CHECK(corner.Update(0.02f) && corner.Update(0.02f));
    scene::Animation ready;
    auto shifted = std::make_unique<SoldierTables>();
    for (int idle : {IDLE_KNL_SIGHT_SHIFT_L, IDLE_STD_SIGHT_SHIFT_R}) shifted->shoot[idle].anim = &ready;
    using Corner = CAISoldierCornerFireAction;
    auto* action = corner.subs.empty() ? nullptr : dynamic_cast<Corner*>(corner.subs.front().get());
    for (int i = 0; i < 4; ++i) CHECK(corner.Update(0.02f));
    CHECK(action && !action->ready && Near(action->delay, 1.0f));
    CHECK(corner.Update(0.02f));
    CHECK(action && action->subs.empty() && Near(action->delay, 0.98f));
    if (action) {
        CHECK(corner.Update(0.99f) && body.reloadTrigger == 20);
        auto* path = action->subs.empty() ? nullptr : dynamic_cast<CAISoldierPathAction*>(action->subs.front().get());
        CHECK(path && path->move == MOVE_RSH && Near(path->dest.x, 8) && Near(path->dest.z, 1.5f));
        if (path) {
            body.curPos = body.lodPos = path->dest;
            path->Finish(false);
            CSoldier source;
            CWeapon equipped;
            CAISoldier opponent;
            opponent.body = opponent.human = &source;
            source.weapons[0] = &equipped;
            opponent.SetSide(1);
            viewer.threatTracker.Incoming(viewer, opponent, 2);
            CHECK(corner.Update(0.02f) && action->phase == Corner::BeginDuck);
            CHECK(corner.Update(0.02f) && action->phase == Corner::Duck);
            CHECK(corner.Update(1.01f) && body.GetIdlePosture() == IDLE_STD_SIGHT_PIN_R);
            body.queue.front().idle = IDLE_STD_SIGHT_PIN_R;
            CHECK(corner.Update(0.02f) && action->phase == Corner::Down);
            viewer.threatTracker.Clear(nullptr);
            // Update 0x258e90: two seconds more in cover when the suppression ends, then out from the corner
            CHECK(corner.Update(3.05f) && action->phase == Corner::Recover);
            CHECK(corner.Update(0.02f) && action->phase == Corner::Duck && Near(action->window, 2.0f));
            CHECK(corner.Update(1.01f) && body.GetIdlePosture() == IDLE_STD_SIGHT_OC_R);
            body.queue.front().idle = IDLE_STD_SIGHT_OC_R;
            CHECK(corner.Update(0.02f) && action->phase == Corner::Down);
            CHECK(corner.Update(1.0f) && action->phase == Corner::Down);
            CHECK(corner.Update(1.05f) && action->phase == Corner::BeginRaise);
            CHECK(corner.Update(0.02f) && action->phase == Corner::Raise);
            CHECK(corner.Update(0.51f) && body.GetIdlePosture() == IDLE_STD_SIGHT_SHIFT_R);
            body.queue.front().idle = IDLE_STD_SIGHT_SHIFT_R;
            CHECK(corner.Update(0.02f) && action->phase == Corner::Raise);  // not ready to shoot yet
            body.tables = shifted.get();
            CHECK(corner.Update(0.02f) && action->phase == Corner::BeginWatch);
            CHECK(corner.Update(0.02f) && action->phase == Corner::Watch);
            CHECK(corner.Update(0.55f) && action->phase == Corner::Watch);
            CHECK(body.GetIdlePosture() == IDLE_STD_SIGHT_SHIFT_R);
        }
    }
    corner.Finish(true);
    CHECK(body.reloadTrigger == -1 && !(viewer.flags98 & 0x8200));
    // Lesson 4, first slot. With no contact the kneeling idle shifts
    // left once, then remains shifted through the next watch update.
    Corner first;
    CHECK(first.Setup(viewer, {6, 1.25f, -15}));
    first.second = false;
    first.left = true;
    body.queue.front().idle = IDLE_KNL_SIGHT;
    body.SetIdlePosture(IDLE_KNL_SIGHT);
    first.waitUpdates = 0;
    first.flags |= CAIAction::kLateSetupDone;
    first.delay = 0;
    first.phase = Corner::BeginWatch;
    CHECK(first.Update(0.02f) && first.phase == Corner::Watch);
    CHECK(first.Update(0.02f) && first.phase == Corner::BeginRaise);
    CHECK(first.Update(0.02f) && first.phase == Corner::Raise);
    CHECK(first.Update(0.02f) && body.GetIdlePosture() == IDLE_KNL_SIGHT_SHIFT_L);
    body.queue.front().idle = IDLE_KNL_SIGHT_SHIFT_L;
    CHECK(first.Update(0.02f) && first.phase == Corner::BeginWatch);
    CHECK(first.Update(0.02f) && first.phase == Corner::Watch);
    CHECK(first.Update(0.02f) && first.phase == Corner::Watch);
    first.Finish(true);
    body.tables = nullptr;
    // A longer approach near v1 uses the other reload and a sideways rush.
    auto& limit = CAITuning::Get()->boundMaxcrabdistance;
    const float savedLimit = limit;
    limit = 5;
    body.curPos = body.lodPos = {3.6f, 0, 0.5f};
    body.queue.front().idle = IDLE_STD_SIGHT;
    body.SetIdlePosture(IDLE_STD_SIGHT);
    viewer.UpdateCaches();
    Corner otherSide;
    CHECK(otherSide.Setup(viewer, {4.6f, 1.25f, 4.1f}));
    for (int i = 0; i < 5; ++i) CHECK(otherSide.Update(1.01f) && !otherSide.ready);
    CHECK(otherSide.Update(1.01f) && body.reloadTrigger == 17);
    auto* path = otherSide.subs.empty() ? nullptr : dynamic_cast<CAISoldierPathAction*>(otherSide.subs.back().get());
    auto* point = otherSide.subs.size() == 2 ? dynamic_cast<CAISoldierPointFireAction*>(otherSide.subs.front().get()) : nullptr;
    CHECK(point && (point->bits & 0x1e) == 0x12 && point->bullet == 1);
    CHECK(path && Near(path->dest.x, 0) && Near(path->dest.z, 1.5f));
    CHECK(path && path->move == MOVE_RSH90);
    if (path && point) {
        body.curPos = body.lodPos = path->dest;
        path->Finish(false);
        otherSide.phase = Corner::Moving;
        CHECK(otherSide.Update(0.02f) && point->Finished() && otherSide.phase == Corner::Approach);
    }
    otherSide.Finish(true);
    // 0x255bd0, role 3. A 1.2 by 0.5 offset puts the actor at radius 1.3.
    // The aligned slot uses a clip instead of creating a path.
    auto clips = std::make_unique<SoldierTables>();
    scene::Animation clip;
    clip.duration = 1;
    clips->cornerFire[2].anim = &clip;
    clips->cornerFireIdle[2] = IDLE_STD_SIGHT;
    body.tables = clips.get();
    body.curPos = body.lodPos = {6.8f, 0, 0.5f};
    body.curAngle = 0.4636476f;
    body.queue.front().idle = IDLE_KNL_SIGHT;
    body.SetIdlePosture(IDLE_KNL_SIGHT);
    viewer.UpdateCaches();
    Corner aligned;
    CHECK(aligned.Setup(viewer, {8, 1.25f, -15}));
    for (int i = 0; i < 5; ++i) CHECK(aligned.Update(1.01f) && !aligned.ready);
    CHECK(aligned.Update(1.01f) && aligned.subs.empty());
    CHECK(Near(aligned.position.destination.x, 6.8f) && Near(aligned.position.destination.z, 0.5f));
    body.SkipIdles();
    CHECK(body.queue.front().mode == HumanAnim::CUSTOM && body.queue.front().anim.anim == &clip);
    CHECK(aligned.Update(0.02f) && aligned.phase == Corner::Moving);
    aligned.Finish(true);
    // The first member (radius 0.64, along the wall) stays kneeling with his own clip: the second one's carries him
    // 1.2 m out of his slot, where the order ends without a shot (Lesson 2, the last man).
    scene::Animation kneeling;
    kneeling.duration = 1;
    clips->cornerFire[0].anim = &kneeling;
    clips->cornerFireIdle[0] = IDLE_KNL_SIGHT;
    const int savedRole = viewer.role;
    viewer.role = 4;
    body.SkipIdles();
    while (body.queue.size() > 1) body.RemoveAnim();
    body.queue.front().mode = HumanAnim::IDLE;
    body.curPos = body.lodPos = {7.6f, 0, 0.5f};
    body.curAngle = 1.5707964f;
    body.queue.front().idle = IDLE_KNL_SIGHT;
    body.SetIdlePosture(IDLE_KNL_SIGHT);
    viewer.UpdateCaches();
    viewer.cacheEdge = aligned.cornerEdge;  // (this small room has another wall 0.4 m beside him)
    viewer.cacheEdgeDist = 0.5f;
    Corner kneeler;
    CornerFormation ordered;
    ordered.edge = aligned.cornerEdge;
    ordered.left = aligned.left;
    CHECK(kneeler.Setup(viewer, {8, 1.25f, -15}, &ordered));
    kneeler.second = false;
    for (int i = 0; i < 6; ++i) CHECK(kneeler.Update(1.01f));
    CHECK(kneeler.subs.empty());
    body.SkipIdles();
    CHECK(body.queue.front().mode == HumanAnim::CUSTOM && body.queue.front().anim.anim == &kneeling);
    CHECK(body.queue.front().idle == IDLE_KNL_SIGHT);
    kneeler.Finish(true);
    viewer.role = savedRole;
    body.tables = nullptr;
    limit = savedLimit;
    CAIVOManager::Get()->Reset();
    rules = savedRules;
    random->SetSeed(seed);
    map.Reset();
}

// Take Cover (hold Circle) in open ground with no threat known: no search (0x266c08 forces it off without a chosen
// threat). Each member keeps his own point and goes prone facing his current heading; one with no room to lie
// down (a teammate's body or reserved point within the 1.8 m line ahead) kneels instead.
static void testTakeCoverOpenGround() {
    auto& map = *CAICellmap::Get();
    auto& tuning = *CAITuning::Get();
    const auto oldTuning = tuning;
    const auto data = MakeCellFile({TestCell{{{0, 0}, {20, 0}, {20, 20}, {0, 20}}}});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    map.BuildCoverZones();
    tuning.formationLineformationspacing = 0.8f;
    tuning.formationEdgeselectionsnapdistance = 0.35f;
    tuning.takecoverSearchdistance = 5;
    CSoldier leader, other, third;
    CAISoldier a, b, c;
    CAITeam team;
    a.human = &leader;
    a.body = &leader;
    b.human = &other;
    b.body = &other;
    c.human = &third;
    c.body = &third;
    leader.curPos = leader.lodPos = {5, 0, 5};
    other.curPos = other.lodPos = {7, 0, 5};
    third.curPos = third.lodPos = {7, 0, 6};  // in front of b
    team.AddSoldier(a, true);
    team.AddSoldier(b, false);
    team.AddSoldier(c, false);
    CAITeamTakeCoverAction order;
    CHECK(order.Setup(team) && order.subs.size() == 3);
    for (const auto& child : order.subs) {
        const auto& paths = static_cast<const CAICompoundAction&>(*child).subs;
        CHECK(paths.size() == 1);
        if (paths.empty()) continue;
        const auto& path = static_cast<const CAISoldierPathAction&>(*paths.front());
        const auto feet = path.soldier->GetFeetPos();
        CHECK(Near(path.dest.x, feet.x) && Near(path.dest.z, feet.z));
        const auto heading = path.soldier->GetStopFacing();
        CHECK(Near(path.facing.x, heading.x) && Near(path.facing.z, heading.z));
        CHECK(path.move == 1 && path.idle == (path.soldier == &b ? IDLE_KNL_SIGHT : IDLE_PRN));
    }
    order.Finish(true);
    tuning = oldTuning;
    map.Reset();
}

// CAITeamFallbackAction 0x26f790: FALLBACK_DIST back along the direction from the leader's feet (FindFallbackPos
// 0x26f558), then CAITeamTakeCoverAction 0x27bf88 with the centre and query: no search, each member to his slot of
// an open-ground formation (type 4) around the centre (the leader's), refitted around the leader's point for the
// others, facing from the centre toward the leader; prone where there is room.
static void testFallback() {
    auto& map = *CAICellmap::Get();
    auto& tuning = *CAITuning::Get();
    const auto oldTuning = tuning;
    const auto data = MakeCellFile({TestCell{{{0, 0}, {40, 0}, {40, 40}, {0, 40}}}});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    map.BuildCoverZones();
    tuning.formationLineformationspacing = 0.8f;
    tuning.formationEdgeselectionsnapdistance = 0.35f;
    tuning.takecoverSearchdistance = 5;
    tuning.fallbackDist = 10;
    CSoldier leader, other, third;
    CAISoldier a, b, c;
    CAITeam team;
    a.human = &leader;
    a.body = &leader;
    b.human = &other;
    b.body = &other;
    c.human = &third;
    c.body = &third;
    leader.curPos = leader.lodPos = {20, 0, 30};
    other.curPos = other.lodPos = {22, 0, 30};
    third.curPos = third.lodPos = {18, 0, 30};
    team.AddSoldier(a, true);
    team.AddSoldier(b, false);
    team.AddSoldier(c, false);
    a.slot = 0;
    b.slot = 1;
    c.slot = 2;
    CAITeamFallbackAction fallback;
    CHECK(fallback.Setup(team, {0, 0, -1}));
    scene::Vec3 pos;
    CHECK(fallback.FindFallbackPos(pos) && Near(pos.x, 20) && Near(pos.z, 20));
    // a direction leading off the map shortens until the point is on it
    fallback.direction = {0, 0, 1};
    CHECK(fallback.FindFallbackPos(pos) && pos.z < 39.7f && pos.z > 39.4f);
    fallback.direction = {0, 0, -1};
    fallback.LateSetup();
    CHECK(fallback.subs.size() == 1);
    if (fallback.subs.size() == 1) {
        const auto& cover = static_cast<const CAITeamTakeCoverAction&>(*fallback.subs.front());
        CHECK(cover.subs.size() == 3);
        scene::Vec3 leaderDest;
        for (const auto& child : cover.subs) {
            const auto& paths = static_cast<const CAICompoundAction&>(*child).subs;
            CHECK(paths.size() == 1);
            if (paths.empty()) continue;
            const auto& path = static_cast<const CAISoldierPathAction&>(*paths.front());
            CHECK(path.idle == IDLE_PRN);
            if (path.soldier == &a) leaderDest = path.dest;
        }
        // the leader: his type-4 slot around the centre, the formation facing +z (from the centre to the leader)
        const auto slot = CAIFormationManager::GetStandardOffset(4, a.slot, {0, 0, 1}, false);
        CHECK(Near(leaderDest.x, 20 + slot.x) && Near(leaderDest.z, 20 + slot.z));
        for (const auto& child : cover.subs) {
            const auto& paths = static_cast<const CAICompoundAction&>(*child).subs;
            if (paths.empty()) continue;
            const auto& path = static_cast<const CAISoldierPathAction&>(*paths.front());
            if (path.soldier == &a) continue;
            // the others: their slots of the formation refitted around the leader's point, nowhere near the start
            CHECK(path.dest.z < 25 && std::abs(path.dest.x - leaderDest.x) + std::abs(path.dest.z - leaderDest.z) < 6);
        }
    }
    fallback.Finish(true);
    // MTakeCoverOrder's form is unchanged: no centre, every member on his own feet
    CAITeamTakeCoverAction order;
    CHECK(order.Setup(team) && order.subs.size() == 3);
    order.Finish(true);
    tuning = oldTuning;
    map.Reset();
}

static void testTakeCover() {
    auto& map = *CAICellmap::Get();
    auto& tuning = *CAITuning::Get();
    auto& rules = *CRulesManager::Get();
    const auto oldTuning = tuning;
    const auto oldRules = rules;
    const auto data = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0, 0, 0x40, 0});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    map.BuildCoverZones();
    tuning.formationLineformationspacing = 0.8f;
    tuning.formationEdgeselectionsnapdistance = 0.35f;
    rules.coverProtectionDepth = rules.coverProximitythreshold = 1;
    CSoldier leader, other, opponent;
    CAISoldier a, b, enemy;
    CAITeam team;
    a.human = &leader;
    a.body = &leader;
    b.human = &other;
    b.body = &other;
    enemy.human = &opponent;
    enemy.body = &opponent;
    enemy.SetSide(1);
    enemy.actorFlags |= 2;
    opponent.curPos = opponent.lodPos = {2, 0, 20};
    leader.curPos = leader.lodPos = {2, 0, 2};
    other.curPos = other.lodPos = {3, 0, 2};
    team.AddSoldier(a, true);
    team.AddSoldier(b, false);
    for (auto* s : team.soldiers) {
        s->scanDir = {0, 0, 1};
        s->scanFov = 100;
    }
    for (auto* s : team.soldiers) {
        s->threatTracker.Search(*s, {&enemy});
    }
    CHECK(a.threatTracker.ChooseThreat() && b.threatTracker.ChooseThreat());
    CAITeam buddy;
    buddy.soldiers = {&b};
    buddy.leader = &b;
    b.buddy = &buddy;
    buddy.threatPool.Resync(buddy);
    team.threatPool.Resync(team);
    auto refs = [](const CAITeam& t) {
        const auto& contacts = t.threatPool.Contacts();
        return contacts.size() == 1 ? contacts.front().references : 0u;
    };
    CHECK(refs(buddy) == 1 && refs(team) == 1);
    b.buddy = nullptr;
    team.threatPool.Resync(team);
    CHECK(refs(team) == 2);
    CWeapon equipped;
    equipped.typeCrc = 0x215dff0fu;
    opponent.weapons[0] = &equipped;
    CHECK(a.threatTracker.FireStatus() == 0);
    a.flags98 |= 1ull << 21;
    CHECK(!IsUnderSuppressionDeep(team));
    a.threatTracker.Incoming(a, enemy, 1);
    CHECK(IsUnderSuppressionDeep(team));
    a.flags98 &= ~(1ull << 21);
    CHECK(!IsUnderSuppressionDeep(team));
    CHECK(a.threatTracker.FireStatus() == 1);
    opponent.attackScoreModifier = 0.75f;
    CHECK(Near(a.threatTracker.GetPressure().score, 2.75f) && a.threatTracker.FireStatus() == 1);
    opponent.attackScoreModifier = 1;
    CHECK(a.threatTracker.FireStatus() == 2);
    opponent.attackScoreModifier = 0;
    a.threatTracker.Incoming(a, enemy, 2);
    CHECK(a.threatTracker.FireStatus() == 3);
    CHECK(IsUnderSuppressionDeep(team));
    {
        // MGrenadeOrder 0x29f110: a pinned-down team (IsUnderSuppressionDeep) refuses the throw.
        const auto before = CAIManager::Get()->Actions().size();
        const auto flags = team.flags200;
        team.flags200 |= 0x200;
        CHECK(!CAIManager::Get()->HandleGrenadeOrder(a, {2, 0, 10}, 1, 4, {0, 5, 5}));
        team.flags200 &= ~0x200u;
        CHECK(!CAIManager::Get()->HandleGrenadeOrder(b, {2, 0, 10}, 1, 4, {0, 5, 5}));
        CHECK(CAIManager::Get()->Actions().size() == before);
        team.flags200 = flags;
    }
    CHECK(Near(a.threatTracker.GetPressure().score, 2));
    opponent.weapons[0] = nullptr;
    CHECK(rules.GetTotalCoverage(a, nullptr, {&enemy}) == 0);
    enemy.scanFov = 100;
    const float range = rules.rangeShort;
    rules.rangeShort = 25;
    enemy.threatTracker.Search(enemy, {&a});
    CHECK(rules.GetTotalCoverage(a, nullptr, {&enemy}) == 1);
    CHECK(rules.GetTotalCoverage(a, &team, {&enemy}) == 0);
    leader.curPos = leader.lodPos = {2, 0, 7.65f};
    CCoverZone* zone = nullptr;
    CHECK(rules.GetTotalCoverage(a, nullptr, {&enemy}, &zone) == 4 && zone && zone->health == 1);
    // 0x19e1d8: a destroyed degradable object leaves partial cover.
    zone->health = 0;
    CRulesCache::Get()->Flush();  // (else the rules cache answers the same query with the earlier rating)
    CCoverZone* broken = nullptr;
    CHECK(rules.GetTotalCoverage(a, nullptr, {&enemy}, &broken) == 3 && broken == zone);
    zone->health = 1;
    zone->ApplyDamage(10, {});  // no attached object: only the time of the hit
    CHECK(zone->health == 1);
    {
        const auto& edges = map.Cells().front()->edges;
        CCoverZone split;
        CHECK(!split.GetEdge(leader.curPos));
        split.edges = {edges[0], edges[2]};
        CHECK(split.GetEdge(leader.curPos) == edges[2]);
        CHECK(split.GetEdge({4, 0, 4}) == edges[0]);
        CHECK(zone && zone->GetEdge(leader.curPos) == edges[2]);

        auto* manager = CAIManager::Get();
        auto pending = std::make_unique<CAIAction>();
        CHECK(pending->Setup({nullptr, &team}, 0, 0));
        pending->flags |= CAIAction::kWaitLateSetup;
        auto* setup = pending.get();
        CHECK(manager->AddAction(std::move(pending), true));
        // A busy partner keeps both reaction paths individual.
        auto partner = std::make_unique<CAIAction>();
        CHECK(partner->Setup({&b, nullptr}, 0, 0));
        manager->allowSelfPreservation = true;
        // PAL Lesson 2, tick 2562. STRESS_DECAY is five units per second.
        auto& decay = CAITuning::Get()->stressDecay;
        const float savedDecay = decay;
        decay = 5;
        a.stress = 1;
        a.Idle(0.02f);
        CHECK(Near(a.stress, 0.9f));
        decay = savedDecay;
        a.stress = 0;
        CHECK(a.actions.empty());
        setup->LateSetup();
        {
            // In a bound his team is his half of it: its next fire order, not yet handed to the men, holds him too, or
            // the reaction ends the run that the order starts (Lesson 4: a man stayed behind and the lesson with him)
            CAITeam half;
            CAIAction order;
            CHECK(order.Setup({nullptr, &half}, 0, 0));
            order.flags |= CAIAction::kWaitLateSetup;
            a.buddy = &half;
            a.Idle(0.02f);
            CHECK(a.actions.empty());
            a.buddy = nullptr;
        }
        const auto bits = edges[2]->typeBits;
        edges[2]->typeBits = 8;
        a.Idle(0.02f);
        CHECK(a.actions.empty());
        edges[2]->typeBits = bits;
        a.Idle(0.02f);
        CHECK(a.actions.size() == 1);
        auto* reaction = a.actions.empty() ? nullptr : dynamic_cast<CAISoldierSelfPreservationAction*>(a.actions.front());
        CHECK(reaction && reaction->delay >= 0 && reaction->delay < 0.5f);
        if (reaction) {
            CHECK(reaction->Update(0.51f) && reaction->phase == reaction->Choose);
            CHECK(reaction->Update(0.02f) && reaction->phase == reaction->TakingCover);
            CHECK(reaction->subs.size() == 1);
            CHECK(reaction->Update(1.51f) && reaction->phase == reaction->Reposition);
            CHECK(reaction->Update(0.02f) && reaction->phase == reaction->Engage);
            reaction->Finish(true);
            CHECK(reaction->subs.empty());
        }
        CAISoldierSelfPreservationAction move;
        const auto savedFlags = team.flags200;
        team.flags200 |= 8;
        CHECK(move.Setup(a));
        CHECK(move.Update(0.51f) && move.phase == move.Choose);
        CHECK(move.Update(0.02f) && move.phase == move.Reposition);
        CHECK(move.Update(0.02f) && move.phase == move.Moving);
        auto* los = move.subs.empty() ? nullptr : dynamic_cast<CAISoldierGetLOSAction*>(move.subs.front().get());
        CHECK(los && los->soldier == &a && los->movePosture == 12 && los->bits == 0x801);
        move.Finish(true);
        team.flags200 = savedFlags;
        partner.reset();
        // A live reaction qualifies even while its delay is running.
        // An atomic action in a buddy team still prevents the handoff.
        CAISoldierSelfPreservationAction firstReaction, delayed;
        CHECK(firstReaction.Setup(a) && delayed.Setup(b));
        CHECK(firstReaction.Update(0.51f) && firstReaction.phase == firstReaction.Choose);
        auto atomic = std::make_unique<CAIAction>();
        CHECK(atomic->Setup({nullptr, &buddy}, 0, 0));
        atomic->flags |= CAIAction::kAtomic;
        auto* block = atomic.get();
        CHECK(manager->AddAction(std::move(atomic), true));
        b.buddy = &buddy;
        CHECK(firstReaction.Update(0.02f) && firstReaction.phase == firstReaction.TakingCover);
        block->flags &= ~CAIAction::kAtomic;
        CHECK(!firstReaction.Update(0.02f));
        CHECK(firstReaction.Finished() && delayed.Finished());
        auto* collective = dynamic_cast<CAITeamFireAction*>(manager->Actions().front().get());
        CHECK(collective && collective->team == &team && collective->bits == 0x37a08);
        CHECK(collective && collective->pos.z == 20 && collective->cosine == -1.5f);
        CHECK(collective && collective->box.pos.z == leader.lodPos.z);
        b.buddy = nullptr;
        if (collective) {
            // Keep the sequence live independently of the contact count.
            collective->CAIAction::LateSetup();
            collective->cflags |= 2;
            CHECK(collective->Update(0.02f));
            team.threatPool.Remove(&enemy);
            team.threatPool.Remove(&enemy);
            team.flags200 |= 0x10;
            CHECK(!collective->Update(0.02f));
            CHECK(collective->Finished() && !(team.flags200 & 0x10));
            CHECK(!(a.flags98 & 0x20000) && !(b.flags98 & 0x20000));
            team.threatPool.Resync(team);
        }
        // A man's return fire that a scene ends leaves the lock the scene has set on the player's teams, as the team's
        // own actions do: the leader's row in Chapter 4's C_ChapterFour_TankDestroyed must finish.
        for (const bool scene : {true, false})
            for (const uint32_t crc : {0x61404271u, 1u}) {
                const uint32_t teamCrc = team.crc;
                team.crc = crc;
                CAISoldierPointFireAction point;
                PointFireArgs args;
                args.bit15 = true;
                CHECK(point.Setup(a, {0, 1, 20}, 0, args));
                point.LateSetup();
                CCinematicManager::Get()->cineractive = scene;
                a.flags98 |= 0x20000;
                point.Finish(true);
                CHECK(((a.flags98 & 0x20000) != 0) == (scene && crc != 1) && (a.flags98 & 0x10000));
                CCinematicManager::Get()->cineractive = false;
                a.flags98 &= ~uint64_t(0x20000);
                team.crc = teamCrc;
            }
        team.flags200 = savedFlags;
        CHECK(!a.HaveRoomForProne({0, 0, 1}));
        CHECK(a.HaveRoomForProne({0, 0, -1}));
        b.squadDestination = scene::Vec3{2, 0, 6};
        CHECK(!a.HaveRoomForProne({0, 0, -1}));
        b.squadDestination.reset();
        manager->Reset();
    }
    {
        CWeapon first, second;
        leader.weapons[0] = &first;
        other.weapons[0] = &second;
        CTargetBoxInfo box{};
        box.dir = {0, 0, 1};
        box.cosine = 0.95f;
        for (bool moving : {false, true}) {
            CAITeamFireAction order;
            CHECK(order.Setup(team, false, 0, box, false));
            order.bits |= moving ? 0x28 : 8;
            order.pos = {2, 1, 20};
            order.pos110 = leader.curPos;
            order.LateSetup();
            int walls = 0, points = 0;
            for (auto& child : order.subs) {
                if (dynamic_cast<CAISoldierPointFireAction*>(child.get())) ++points;
                auto* wall = dynamic_cast<CAISoldierCoverFireAction*>(child.get());
                if (!wall) continue;
                ++walls;
                CHECK((wall->flags & CAIAction::kNoStep) && (wall->flags & CAIAction::kSuspended));
                wall->Signal(1);
                wall->LateSetup();
                if (moving) CHECK(wall->phase == CAISoldierCoverFireAction::StartWindow);
                CHECK(wall->Update(0.02f));
                if (moving) {
                    auto& body = *wall->actor.soldier->human;
                    body.queue.emplace_front();
                    body.queue.front().mode = HumanAnim::MOVE;
                    for (auto phase : {CAISoldierCoverFireAction::Down, CAISoldierCoverFireAction::Duck,
                                       CAISoldierCoverFireAction::Raise}) {
                        wall->phase = phase;
                        wall->delay = 0;
                        CHECK(wall->Update(0.02f) && wall->phase == CAISoldierCoverFireAction::StartWindow);
                        CHECK(wall->Update(0.02f) && wall->phase == CAISoldierCoverFireAction::Watch);
                    }
                    body.queue.pop_front();
                }
                CHECK(wall->actor.soldier->coneOn && Near(wall->actor.soldier->coneCos, 0.95f));
            }
            CHECK(walls == (moving ? 2 : 1) && points == (moving ? 0 : 1));
            order.Finish(true);
            CHECK(!a.coneOn && !b.coneOn);
        }
        leader.weapons[0] = other.weapons[0] = nullptr;
    }
    // The first candidate is at x=0.4. The other soldier reserves it
    // while stationary and releases it when heading to a different slot.
    {
        CWeapon weapon;
        leader.weapons[0] = &weapon;
        leader.curPos = leader.lodPos = {2, 0, 4};
        other.curPos = other.lodPos = {0.4f, 0, 7.65f};
        other.path = {{{1.2f, 0, 7.65f}, {}, 0}, {{0.4f, 0, 7.65f}, {}, 0}};
        for (int waypoint : {-1, 0, 1}) {
            other.curWaypoint = waypoint;
            CAISoldierFireAction fire;
            CHECK(fire.Setup(a, {2, 1, 20}, 0.94f, false));
            CHECK(fire.Update(0.02f));
            CHECK(fire.subs.size() == 2);
            if (fire.subs.size() == 2) {
                auto* cover = dynamic_cast<CAICompoundAction*>(fire.subs.back().get());
                CHECK(cover && cover->subs.size() == 1);
                if (cover && !cover->subs.empty()) {
                    auto* path = dynamic_cast<CAISoldierPathAction*>(cover->subs.front().get());
                    CHECK(path && Near(path->dest.x, waypoint == 0 ? 0.4f : 1.2f));
                }
            }
            fire.Finish(true);
        }
        other.curWaypoint = -1;
        other.path.clear();
        other.curPos = other.lodPos = {3, 0, 2};
        leader.weapons[0] = nullptr;
    }
    leader.curPos = leader.lodPos = {2, 0, 2};
    rules.rangeShort = range;
    tuning.takecoverSearchdistance = 5;
    // No cover within the search distance: each member stays on his feet's point and goes prone there
    // (0x266f14 with the team's own-position fallback and prone allowed).
    CAITeamTakeCoverAction shortSearch;
    CHECK(shortSearch.Setup(team) && shortSearch.subs.size() == 2);
    for (const auto& child : shortSearch.subs) {
        const auto& paths = static_cast<const CAICompoundAction&>(*child).subs;
        CHECK(paths.size() == 1);
        if (paths.empty()) continue;
        const auto& path = static_cast<const CAISoldierPathAction&>(*paths.front());
        const auto feet = path.soldier->GetFeetPos();
        CHECK(Near(path.dest.x, feet.x) && Near(path.dest.z, feet.z));
        CHECK(path.move == 1 && path.idle == IDLE_PRN);
        // facing the chosen threat (the enemy at 2, 20)
        const auto toward = scene::Normalize(scene::Vec3{2 - feet.x, 0, 20 - feet.z});
        CHECK(Near(path.facing.z, toward.z) && Near(path.facing.x, toward.x));
    }
    tuning.takecoverSearchdistance = 10;
    CAITeamTakeCoverAction order;
    CHECK(order.Setup(team) && order.subs.size() == 2);
    for (const auto& child : order.subs) {
        const auto& paths = static_cast<const CAICompoundAction&>(*child).subs;
        CHECK(paths.size() == 1);
        if (paths.empty()) continue;
        const auto& path = static_cast<const CAISoldierPathAction&>(*paths.front());
        CHECK(Near(path.dest.z, 7.65f));
        CHECK(Near(path.dest.x, path.soldier == &a ? 0.4f : 1.2f));
        CHECK(path.move == 1 && path.idle == 3);
    }
    // An existing contact in the original cone redirects the arrival box only.
    CAITeamMoveFormationAction bound;
    bound.CAISequenceAction::Setup({nullptr, &team}, 0, 0);
    bound.team = &team;
    bound.leader = &a;
    bound.bound = true;
    bound.mflags = 0x30;
    bound.pos = {5, 0, 4};
    bound.target.box.pos = {2, 1, 2};
    bound.target.box.dir = {0, 0, 1};
    bound.target.box.cosine = 0.9f;
    bound.LateSetup();
    CHECK(Near(bound.target.box.viewerPos.x, 2.25f));
    CHECK(Near(bound.arrival.pos.x, 4.75f));
    CHECK(bound.target.box.dir.x == 0 && bound.arrival.dir.x < 0);
    CHECK(Near(scene::Dot(bound.arrival.dir, bound.arrival.dir), 1.0f));
    bound.Finish(true);
    map.Reset();
    rules = oldRules;
    tuning = oldTuning;
}

// Private MOUT4 capture at 16286. Alpha members in pool traversal order
// 7,3,2,0 with scores 1,1,4,1. Contact indices below correspond to 29..32.
static void testThreatAssignments() {
    CAITeam team;
    CSoldier bodies[8];
    CAISoldier member[4], enemy[4];
    CWeapon equipment[4];
    const scene::Vec3 positions[] = {
        {-86.757f, 1.053f, -5.398f}, {-85.143f, .613f, -5.670f},
        {-86.058f, 1.053f, -6.199f}, {-86.758f, .613f, -6.199f},
        {-86.936f, .769f, -21.982f}, {-91.302f, .619f, -21.712f},
        {-97.126f, .769f, -21.184f}, {-92.408f, .619f, -21.607f}};
    const scene::Vec3 known[] = {
        {-86.937f, 1.90f, -21.592f}, {-91.287f, 1.75f, -21.474f},
        {-96.952f, 1.90f, -20.836f}, {-92.303f, 1.75f, -21.231f}};
    for (int i = 0; i < 8; ++i) bodies[i].curPos = bodies[i].lodPos = positions[i];
    for (int i = 3; i >= 0; --i) {
        member[i].human = &bodies[i];
        member[i].body = &bodies[i];
        equipment[i].typeCrc = i == 2 ? 0xab99537cu : 0x8dea7abau;
        bodies[i].weapons[0] = &equipment[i];
        team.AddSoldier(member[i], i == 3);
        enemy[i].human = &bodies[i + 4];
        enemy[i].body = &bodies[i + 4];
        enemy[i].SetSide(1);
        enemy[i].actorFlags |= 2;
    }
    bodies[3].requestedDir = -3.137f;
    team.threatArc = {true, .944f, {-.313f, -.120f, -.942f}, {-86.663f, 1.9f, -6.133f}};
    auto& pool = team.threatPool;
    for (int i : {0, 1, 3, 2}) pool.Add({&enemy[i], known[i], known[i]});
    pool.AssignThreats(team, true);
    const int expected[] = {3, 1, 2, 0};
    for (int i = 0; i < 4; ++i) {
        const auto* t = member[i].threatTracker.ChooseThreatInArcFromPool(1, member[i], false);
        CHECK(t && t->target == &enemy[expected[i]]);
    }
    // CSoldier slot 27 adds the record's fractional score before sorting.
    bodies[3].attackScoreModifier = 3.25f;
    pool.AssignThreats(team, true);
    CHECK(pool.GetAssignedThreat(member[3]) && pool.GetAssignedThreat(member[3])->target == &enemy[2]);
    equipment[3].clipEmpty = true;
    pool.AssignThreats(team, true);
    CHECK(pool.GetAssignedThreat(member[2]) && pool.GetAssignedThreat(member[2])->target == &enemy[2]);
    equipment[3].clipEmpty = false;
    bodies[3].attackScoreModifier = 0;
    pool.AssignThreats(team, true);
    CAISoldierGetLOSAction find;
    find.soldier = &member[0];
    find.bits = 0x40;
    find.MidSetup();
    CHECK(find.target.x == known[3].x && find.target.z == known[3].z);
    for (int i : {0, 1, 3}) pool.Remove(&enemy[i]);
    CHECK(!pool.GetAssignedThreat(member[0]));
    team.flags13c |= 4;
    pool.Update(team);
    CHECK(!pool.GetAssignedThreat(member[0]));
    team.flags13c &= ~4u;
    pool.Update(team);
    for (auto& actor : member) {
        const auto* t = pool.GetAssignedThreat(actor);
        CHECK(t && t->target == &enemy[2]);
    }
    const float oldRange = CRulesManager::Get()->rangeShort;
    CRulesManager::Get()->rangeShort = 4;
    bodies[4].curPos = bodies[4].lodPos = positions[0] + scene::Vec3{0, 0, 1};
    auto& tracker = member[0].threatTracker;
    tracker.Search(member[0], {&enemy[0]});
    const auto* close = tracker.ChooseThreatFromPool(member[0]);
    CHECK(close && close->target == &enemy[0]);
    CRulesManager::Get()->rangeShort = oldRange;
}

static void testCornerDiscovery() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier other;
    other.curPos = other.lodPos = {0, 0, 20};
    auto* opponent = ai.NewSoldier(1, &other, 4, 1);
    ai.AddSoldier(opponent, 0);
    for (bool second : {false, true}) {
        CSoldier bodies[3];
        CAISoldier members[3];
        CAITeam team;
        CWeapon weapon;
        for (int i = 0; i < 3; ++i) {
            auto& member = members[i];
            member.role = 4 - i;
            member.body = member.human = &bodies[i];
            member.scanDir = {0, 0, 1};
            member.scanFov = 100;
            member.experience = 0;  // Disable sharing to isolate the two direct searches.
            team.AddSoldier(member, i == 0);
        }
        CAICellEdge edge{};
        CornerFormation corner;
        corner.edge = &edge;
        CAISoldierCornerFireAction action;
        bodies[second].weapons[0] = &weapon;
        CHECK(action.Setup(members[second], other.curPos, &corner));
        action.second = second;
        action.delay = 1;
        for (int i = 0; i < 5; ++i) CHECK(action.Update(0.02f));
        for (const auto& member : members) CHECK(!member.threatTracker.Knows(*opponent));
        CHECK(action.Update(0.02f) && Near(action.delay, 0.98f));
        CHECK(members[0].threatTracker.Knows(*opponent));
        CHECK(members[1].threatTracker.Knows(*opponent));
        CHECK(!members[2].threatTracker.Knows(*opponent));
        action.Finish(true);
    }
    ai.Reset();
}

// CAIThreat::Evaluate 0x23dd38 asks the target's IsHostileTo 0x24a640: its side in the observer's hostile mask. A US
// soldier whose behaviour set the mask to TF_SOLDIERS (SetThreatMask 0x2e1f60, SoldiersUnderFire's NPCSoldier4)
// does not discover OPFOR; the default mask of side 0 does.
static void testThreatMaskDiscovery() {
    CSoldier body, other;
    CAISoldier observer, opponent;
    observer.body = observer.human = &body;
    opponent.body = opponent.human = &other;
    opponent.SetSide(1);
    opponent.actorFlags |= 2;
    other.curPos = {0, 0, 20};
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    observer.hostileSides = 1;
    observer.threatTracker.Search(observer, {&opponent});
    CHECK(!observer.threatTracker.Knows(opponent));
    observer.SetSide(0);
    observer.threatTracker.Search(observer, {&opponent});
    CHECK(observer.threatTracker.Knows(opponent));
}

// CAIThreat::Evaluate 0x23dd38: an OPFOR observer rates a target on the move without its weapon raised x100000, so
// a nearer running soldier sorts behind a farther one that stands (SoldiersUnderFire's courtyard OPFOR keep firing at
// NPCSoldier2 while the player's team runs in)
static void testMovingTargetRating() {
    CSoldier body, runnerBody, standerBody;
    CAISoldier observer, runner, stander;
    observer.body = observer.human = &body;
    runner.body = runner.human = &runnerBody;
    stander.body = stander.human = &standerBody;
    observer.SetSide(1);
    observer.hostileSides = 1;
    for (auto* target : {&runner, &stander}) {
        target->SetSide(0);
        target->hostileSides = 2;
        target->actorFlags |= 2;
    }
    runnerBody.curPos = runnerBody.lodPos = {0, 0, 20};
    standerBody.curPos = standerBody.lodPos = {0, 0, 30};
    runnerBody.moveReq = MOVE_RUN;
    runnerBody.QueueAnim(HumanAnim::MOVE, IDLE_STD, 0, 0, {}, {}, 0, 1, 1);
    observer.scanFov = 100;
    observer.threatTracker.Search(observer, {&runner, &stander});
    CHECK(runnerBody.IsMoving() && !runnerBody.IsSighted());
    const auto* head = observer.threatTracker.ChooseThreat();
    CHECK(head && head->target == &stander);
    const auto& contacts = observer.threatTracker.Contacts();
    CHECK(contacts.size() == 2 && contacts.back().target == &runner &&
          contacts.back().rating > contacts.front().rating * 1000.0f);
    // the same target standing: rated by distance and cover only
    runnerBody.queue.clear();
    CAISoldier observer2;
    CSoldier body2;
    observer2.body = observer2.human = &body2;
    observer2.SetSide(1);
    observer2.hostileSides = 1;
    observer2.scanFov = 100;
    observer2.threatTracker.Search(observer2, {&runner, &stander});
    const auto* near = observer2.threatTracker.ChooseThreat();
    CHECK(near && near->target == &runner);
    // Two cached entries between updates. Only the ordinary query stops
    // at a rejected head. A glance is rejected only for self-preservation.
    auto& tracker = observer2.threatTracker;
    auto* first = tracker.FindThreatByActor(&runner, nullptr);
    const auto* second = tracker.FindThreatByActor(&stander, nullptr);
    CHECK(first && second);
    if (!first || !second) return;
    first->peeking = true;
    CHECK(tracker.ChooseThreat() == first && tracker.ChooseThreatNoPeeking() == second);
    first->peeking = false;
    first->unselectable = true;
    CHECK(!tracker.ChooseThreat() && tracker.ChooseThreatNoPeeking() == second);
    CHECK(tracker.ChooseThreatInArc(0.5f, {0, 0, 1}, {}) == second);
}

// CAIThreat::Evaluate 0x23dd38 for an OPFOR soldier holding a corner (+0x58 bit 3, CAISoldierCornerFireAction::LateSetup
// 0x257540): the rating is the corner normal (+0x4c) dotted with the flat direction to the contact, not its distance
static void testCornerFireRating() {
    CSoldier body, nearBody, farBody;
    CAISoldier observer, nearer, farther;
    observer.body = observer.human = &body;
    nearer.body = nearer.human = &nearBody;
    farther.body = farther.human = &farBody;
    observer.SetSide(1);
    observer.hostileSides = 1;
    observer.scanFov = 100;
    for (auto* target : {&nearer, &farther}) {
        target->SetSide(0);
        target->hostileSides = 2;
        target->actorFlags |= 2;
    }
    nearBody.curPos = nearBody.lodPos = {5, 0, 20};
    farBody.curPos = farBody.lodPos = {-5, 0, 30};
    observer.cornerRating = true;
    observer.cornerNormal = {1, -0.0f, 0};
    observer.threatTracker.Search(observer, {&nearer, &farther});
    const auto* head = observer.threatTracker.ChooseThreat();
    CHECK(head && head->target == &farther && head->rating < 0);
    CAISoldier plain;
    CSoldier plainBody;
    plain.body = plain.human = &plainBody;
    plain.SetSide(1);
    plain.hostileSides = 1;
    plain.scanFov = 100;
    plain.threatTracker.Search(plain, {&nearer, &farther});
    const auto* first = plain.threatTracker.ChooseThreat();
    CHECK(first && first->target == &nearer);
}

// CAIThreat::Evaluate 0x23dd38 on a contact that went out of sight: the first update keeps it selectable with a
// finite rating (just lost, +0x60 bit 0); later updates rate it 1e20 and pass over it (+0x60 bit 1) while the target
// stands in the open against the observer (coverage 1) or its last known position is out of view; the lost timer
// (THREAT_TIMETOTRACKLOSTTARGET) then drops it
static void testLostContactRating() {
    CSoldier body, other;
    CAISoldier observer, opponent;
    observer.body = observer.human = &body;
    opponent.body = opponent.human = &other;
    observer.SetSide(1);
    observer.hostileSides = 1;
    opponent.SetSide(0);
    opponent.hostileSides = 2;
    opponent.actorFlags |= 2;
    other.curPos = other.lodPos = {0, 0, 20};
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    observer.threatTracker.Search(observer, {&opponent});
    CHECK(observer.threatTracker.Knows(opponent));
    // behind the observer, out of his field of view
    other.curPos = other.lodPos = {0, 0, -20};
    auto& tuning = *CAITuning::Get();
    const float keep = tuning.threatTimetotracklosttarget;
    tuning.threatTimetotracklosttarget = 6;
    observer.threatTracker.Update(observer, 0.02f);
    const auto& contacts = observer.threatTracker.Contacts();
    CHECK(contacts.size() == 1 && contacts.front().lost && !contacts.front().unselectable &&
          contacts.front().rating < 1e6f);
    CHECK(observer.threatTracker.ChooseThreat() == &contacts.front());
    CHECK(observer.threatTracker.ChooseThreatNoPeeking() == &contacts.front());
    observer.threatTracker.Update(observer, 0.02f);
    CHECK(contacts.size() == 1 && contacts.front().lost && contacts.front().unselectable &&
          contacts.front().rating == 1e20f);
    CHECK(!observer.threatTracker.ChooseThreat());
    const float remaining = contacts.front().timeLeft;
    for (int i = 0; i < 30; ++i) observer.threatTracker.Update(observer, i % 3 == 2 ? .034f : .033f);
    CHECK(!contacts.empty() && Near(contacts.front().timeLeft, remaining - 1.0f));
    observer.threatTracker.Update(observer, contacts.front().timeLeft);
    CHECK(observer.threatTracker.Contacts().empty());
    tuning.threatTimetotracklosttarget = keep;
}

static void testCornerContactUpdate() {
    CSoldier body, other;
    CAISoldier observer, opponent;
    CWeapon weapon;
    body.weapons[0] = &weapon;
    observer.body = observer.human = &body;
    opponent.body = opponent.human = &other;
    opponent.SetSide(1);
    opponent.actorFlags |= 2;
    other.curPos = other.lodPos = {0, 0, 20};  // (GetTargetPos measures from the world positions)
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    observer.threatTracker.Search(observer, {&opponent});
    const auto* threat = observer.threatTracker.ChooseThreat();
    CHECK(threat);
    if (!threat) return;
    CAICellEdge edge{};
    CornerFormation corner;
    corner.edge = &edge;
    CAISoldierCornerFireAction action;
    CHECK(action.Setup(observer, threat->lastKnown, &corner));
    action.second = false;
    action.waitUpdates = 0;
    action.flags |= CAIAction::kLateSetupDone;
    action.phase = CAISoldierCornerFireAction::Down;
    action.window = 10;
    body.QueueAnim(HumanAnim::IDLE, IDLE_KNL_SIGHT, 0, 0, {}, {}, 0, 1, 1);
    action.lastContact.x += 0.009f;
    CHECK(action.Update(0.02f) && Near(action.recheckDelay, 0));
    action.lastContact.x += 0.011f;
    body.curWaypoint = 0;
    CHECK(action.Update(0.02f) && Near(action.recheckDelay, 0));
    body.curWaypoint = -1;
    CHECK(action.Update(0.02f) && Near(action.recheckDelay, 1));
    CHECK(Near(action.lastContact.x, threat->lastKnown.x) && Near(observer.GetStopFacing().z, 1));
    // Slot 3, updates +8 and +9 after a 2 cm offset in the reference.
    CHECK(action.Update(0.021f) && Near(action.recheckDelay, 0.979f));
    action.lastContact.z -= 1;
    CHECK(action.Update(0.479f) && Near(action.recheckDelay, 0.5f));
    CHECK(action.Update(0.501f) && Near(action.recheckDelay, 1));
    // The second slot remembers the contact even if its ray misses.
    action.second = true;
    action.position.scanStart = {2, 0, 2};
    action.position.scanEnd = {3, 0, 2};
    action.lastContact.y += 0.02f;
    CHECK(action.Update(1.01f) && Near(action.recheckDelay, 1));
    CHECK(Near(action.lastContact.y, threat->lastKnown.y) && body.curWaypoint == -1);
    action.Finish(true);
}

// CAIThreat's constructor 0x23d928 / Update 0x23daa8: the contact's position is the target's GetTargetPos 0x24a938
// from the observer's world position: the body centre within RANGE_SHORT, the eye (feet + 1.9) beyond
static void testThreatTargetPos() {
    CSoldier body, other;
    CAISoldier observer, opponent;
    observer.body = observer.human = &body;
    opponent.body = opponent.human = &other;
    opponent.SetSide(1);
    opponent.actorFlags |= 2;
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    auto& range = CRulesManager::Get()->rangeShort;
    const float savedRange = range;
    range = 6;
    other.curPos = {0, 0, 4};
    other.lodPos = {0, 1, 4};
    observer.threatTracker.Search(observer, {&opponent});
    const auto* threat = observer.threatTracker.ChooseThreat();
    CHECK(threat && Near(threat->current.y, 1) && Near(threat->lastKnown.y, 1));
    other.curPos = {0, 0, 10};
    other.lodPos = {0, 1, 10};
    observer.threatTracker.Update(observer, 0.02f);
    threat = observer.threatTracker.ChooseThreat();
    CHECK(threat && Near(threat->current.y, 1.9f) && Near(threat->current.z, 10) && Near(threat->lastKnown.z, 10));
    range = savedRange;
}

static void testCloseDiscovery() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier body, other;
    auto* observer = ai.NewSoldier(1, &body, 4, 0);
    auto* opponent = ai.NewSoldier(2, &other, 1, 1);
    ai.AddSoldier(observer, 0);
    ai.AddSoldier(opponent, 0);
    body.lodPos = {};
    other.lodPos = {0, 6, 0};
    CHECK(!ai.IsAnyEnemyWithinRadius(*observer, 35.99f));
    CHECK(ai.IsAnyEnemyWithinRadius(*observer, 36));
    CHECK(ai.IsAnyEnemyWithinRadius(*observer, 36.01f));
    opponent->hostileSides = 0;
    CHECK(!ai.IsAnyEnemyWithinRadius(*observer, 36));
    opponent->hostileSides = 1;
    opponent->actorFlags &= ~2u;
    CHECK(!ai.IsAnyEnemyWithinRadius(*observer, 36));
    opponent->actorFlags |= 2;
    // No team or scheduled grant. A nearby opponent still forces
    // discovery before the self-preservation enable check.
    auto& range = CRulesManager::Get()->rangeShort;
    const float savedRange = range;
    range = 6;
    other.curPos = other.lodPos = {0, 0, 7};
    observer->Idle(0.02f);
    CHECK(!observer->threatTracker.Knows(*opponent));
    other.curPos = other.lodPos = {0, 0, 3};
    observer->Idle(0.02f);
    CHECK(observer->threatTracker.Knows(*opponent));
    range = savedRange;
    other.bodyState = 4;
    CHECK(!ai.IsAnyEnemyWithinRadius(*observer, 36));
    ZeroWorld world;
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject();
    ai.AddVehicle(&vehicle);
    CHECK(!ai.IsAnyEnemyWithinRadius(*observer, 36));
    vehicle.side = 1;
    CHECK(ai.IsAnyEnemyWithinRadius(*observer, 36));
    vehicle.out = true;
    CHECK(!ai.IsAnyEnemyWithinRadius(*observer, 36));
    ai.Reset();
}

// CAIThreat for a vehicle (target null): an OPFOR soldier rates it FLT_MAX after its soldiers; alone, it is chosen.
static void testVehicleContacts() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier observerBody, opponentBody;
    CAISoldier observer, opponent;
    observer.body = observer.human = &observerBody;
    opponent.body = opponent.human = &opponentBody;
    observer.SetSide(1);
    opponentBody.curPos = opponentBody.lodPos = {0, 0, 12};
    ZeroWorld world;
    CVehicle vehicle;
    vehicle.world = &world;
    vehicle.node = world.NewObject();
    scene::Mat4 place;
    place.m[3][2] = 10;
    world.SetLocal(vehicle.node, place);
    ai.AddVehicle(&vehicle);
    auto& tracker = observer.threatTracker;
    tracker.Search(observer, {&opponent});
    const auto& contacts = tracker.Contacts();
    CHECK(contacts.size() == 2 && contacts.front().target == &opponent && !contacts.back().target &&
          contacts.back().vehicle == &vehicle && contacts.back().rating == FLT_MAX &&
          contacts.back().current.y == 2 && contacts.back().current.z == 10);
    CHECK(tracker.ChooseThreat() == &contacts.front());
    opponent.actorFlags &= ~2u;
    tracker.Update(observer, 0.02f);
    CHECK(contacts.size() == 1 && tracker.ChooseThreat() && tracker.ChooseThreat()->vehicle == &vehicle);
    vehicle.out = true;
    tracker.Update(observer, 0.02f);
    CHECK(contacts.empty());
    // US soldiers keep vehicles out of the rated list (m_vehicles)
    vehicle.out = false;
    vehicle.side = 1;
    opponent.SetSide(0);
    opponent.actorFlags |= 2;
    CAISoldier us;
    CSoldier usBody;
    us.body = us.human = &usBody;
    us.threatTracker.Search(us, {});
    CHECK(us.threatTracker.Contacts().empty());
    ai.Reset();
}

static void testThreats() {
    CSoldier observerBody, opponentBody;
    CAISoldier observer, opponent;
    observer.human = &observerBody;
    observer.body = &observerBody;
    opponent.human = &opponentBody;
    opponent.body = &opponentBody;
    observer.scanDir = {0, 0, 1};
    observer.scanFov = 100;
    opponent.SetSide(1);
    opponent.actorFlags &= ~2u;
    opponentBody.curPos = opponentBody.lodPos = {0, 0, 20};  // (GetTargetPos measures from the world positions)
    CAITeam team;
    team.AddSoldier(observer, true);
    auto& tracker = observer.threatTracker;
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().empty() && team.threatPool.Contacts().empty());

    opponent.actorFlags |= 2;
    const auto oldDot = CAITuning::Get()->scanningFovdot;
    CAITuning::Get()->scanningFovdot = 0.5f;
    observer.scanDir = {0, 0, -1};
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().empty());
    tracker.GlanceFromPos(observer, {&opponent}, {1, 1, 0}, {0, 0, 1});
    CHECK(tracker.ChooseThreat() && observer.scanDir.z == -1);
    CHECK(!tracker.ChooseThreatNoPeeking());
    CAITuning::Get()->scanningFovdot = oldDot;
    observer.scanDir = {0, 0, 1};
    tracker.Search(observer, {&opponent});
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().size() == 1 && team.threatPool.Contacts().size() == 1);
    const CAIThreat* contact = tracker.ChooseThreat();
    CHECK(contact && contact->target == &opponent && contact->directLOS);
    CHECK(tracker.ChooseThreatInArc(0.5f, {0, 0, 1}, {}) == contact);
    CHECK(!tracker.ChooseThreatInArc(0.5f, {0, 0, -1}, {}));
    opponent.actorFlags &= ~2u;
    // Queries see the cached contact until the next Update removes it.
    CHECK(tracker.ChooseThreat() == contact);
    CHECK(tracker.ChooseThreatInArc(0.5f, {0, 0, 1}, {}) == contact);
    tracker.Update(observer, 0.02f);
    CHECK(tracker.Contacts().empty() && team.threatPool.Contacts().empty());

    opponent.actorFlags |= 2;
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().size() == 1 && team.threatPool.Contacts().size() == 1);
    CSoldier backupBody;
    CAISoldier backup;
    backup.human = &backupBody;
    backup.body = &backupBody;
    backup.SetSide(1);
    backup.actorFlags |= 2;
    backupBody.curPos = backupBody.lodPos = {0, 0, 25};
    tracker.Search(observer, {&opponent, &backup});
    CHECK(tracker.Contacts().size() == 2 && tracker.Contacts().front().target == &opponent);
    opponentBody.bodyState = 6;
    contact = tracker.ChooseThreat();
    CHECK(contact && contact->target == &opponent);
    CHECK(tracker.ChooseThreatInArc(0.5f, {0, 0, 1}, {}) == contact);
    tracker.Update(observer, 0.02f);
    contact = tracker.ChooseThreat();
    CHECK(contact && contact->target == &backup);
    CHECK(tracker.ChooseThreatInArc(0.5f, {0, 0, 1}, {}) == contact);
    backup.actorFlags &= ~2u;
    tracker.Update(observer, 0.02f);
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().empty() && team.threatPool.Contacts().empty());

    opponentBody.bodyState = 0;
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().size() == 1 && team.threatPool.Contacts().size() == 1);
    observerBody.bodyState = 4;
    observer.Idle(0.02f);
    tracker.Search(observer, {&opponent});
    CHECK(tracker.Contacts().empty() && team.threatPool.Contacts().empty());
}

static void testSquadLeaderFormation() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier bodies[5];
    CAIFormation formation;
    std::vector<uint16_t> slots;
    auto* leader = ai.NewSoldier(1, &bodies[0], 5, 0);
    ai.AddUSSoldier(leader, kTeam0);
    formation.team = leader->team;
    const auto& members = formation.team->soldiers;
    for (int i = 0; i < 5; ++i) {
        if (i) ai.AddUSSoldier(ai.NewSoldier(i + 1, &bodies[i], 5 - i, 0), kTeam0);
        formation.AssignRole(members, &slots);
        CHECK(slots.back() == (i == 4 ? 4 : 3 - i));
        CHECK(formation.taken[slots.back()] && formation.taken[4] == (i == 4));
        CHECK(formation.GetRearFormationPos() == 4);
    }
    CAITeam buddy;
    buddy.buddyParent = formation.team;
    buddy.soldiers = {leader, members.front()};
    leader->buddy = &buddy;
    CHECK(formation.GetRearFormationPos() == -1);
    formation.team = &buddy;
    formation.AssignRole(buddy.soldiers, &slots);
    CHECK(slots.front() == 4 && formation.taken[4] && !formation.taken[3]);
    CHECK(formation.GetRearFormationPos() == 4);
    leader->buddy = nullptr;
    CHECK(formation.GetRearFormationPos() == 2);
    ai.Reset();
}

static void testSquadDestination() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier body;
    auto* member = ai.NewSoldier(1, &body, 4, 0);
    ai.AddUSSoldier(member, kTeam0);
    auto& spacing = CAITuning::Get()->formationLineformationspacing;
    const float saved = spacing;
    spacing = 0.75f;
    CAIFormation formation;
    formation.team = member->team;
    CAICellEdge edge;
    edge.v1 = {};
    edge.v2 = {1, 0, 0};
    const scene::Vec3 point{3, 0, 4};
    for (bool cancel : {true, false}) {
        CAISoldierPathAction path;
        CHECK(path.Setup(1, *member, point, {}, 1, 3, 0, 0, false, nullptr, 0));
        CHECK(!body.moving && body.path.empty());
        CHECK(Near(formation.CalculateLocalFitment(&edge, point), 0.8f));
        path.Finish(cancel);
        CHECK(Near(formation.CalculateLocalFitment(&edge, point), 0));
    }
    CAISoldier other;
    for (int side : {0, 1}) {
        other.SetSide(side);
        other.team = side ? member->team : nullptr;
        CAISoldierPathAction path;
        CHECK(path.Setup(0, other, point, {}, 1, 3, 0, 0, false, nullptr, 0));
        CHECK(!other.squadDestination);
        path.Finish(true);
    }
    spacing = saved;
    ai.Reset();
}

static void testSuppressedOrders() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    CSoldier leader, partner, opponent;
    CWeapon equipped;
    equipped.typeCrc = 0x215dff0fu;
    opponent.weapons[0] = &equipped;
    auto* first = ai.NewSoldier(1, &leader, 4, 0);
    auto* second = ai.NewSoldier(2, &partner, 1, 0);
    auto* source = ai.NewSoldier(3, &opponent, 4, 1);
    ai.AddUSSoldier(first, kTeam0);
    ai.AddUSSoldier(second, kTeam0);
    first->team->flags200 |= 0x200;
    second->threatTracker.Incoming(*second, *source, 2);
    CHECK(IsUnderSuppressionDeep(*first->team));
    ai.HandleTurnInPlaceOrder(1, {1, 0, 0});
    CHECK(ai.Actions().empty());
    MFireOrder order;
    order.team = 1;
    order.type = 1;
    ai.HandleFireOrder(order);
    CHECK(ai.Actions().empty() && !ai.HaveQueuedFireAction(*first->team));
    opponent.bodyState = 4;
    CHECK(!IsUnderSuppressionDeep(*first->team));
    {
        CAIAction atomic;
        CHECK(atomic.Setup({nullptr, first->team}, 0, 0));
        atomic.flags |= CAIAction::kAtomic;
        ai.HandleFireOrder(order);
        CHECK(ai.Actions().empty() && !atomic.Finished());
    }
    ai.HandleTurnInPlaceOrder(1, {1, 0, 0});
    CHECK(ai.Actions().size() == 1 && dynamic_cast<CAITeamTurnAction*>(ai.Actions().front().get()));
    ai.Reset();
}

static void testSuppressionHalt() {
    auto& ai = *CAIManager::Get();
    ai.Reset();
    auto& map = *CAICellmap::Get();
    const auto data = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0, 0, 0, 0});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    map.BuildCoverZones();
    auto& tuning = *CAITuning::Get();
    const auto saved = tuning;
    tuning.formationLineformationspacing = 0.8f;
    tuning.formationEdgeselectionsnapdistance = 0.35f;
    auto& sync = CRulesManager::Get()->syncTime;
    const auto oldSync = sync;
    sync = 1.0f;
    for (bool fallback : {false, true}) {
        CSoldier bodies[4];
        CAISoldier members[4];
        CAITeam team;
        for (int i = 0; i < 4; ++i) {
            bodies[i].curPos = bodies[i].lodPos = {5.5f - i * 0.5f, 0, 4};
            members[i].human = &bodies[i];
            members[i].body = &bodies[i];
            members[i].role = i + 1;
            team.AddSoldier(members[i], i == 3);
        }
        bodies[0].requestedDir = 1.5707964f;
        auto order = std::make_unique<CAITeamFireAction>();
        auto* fire = order.get();
        CHECK(fire->Setup(team, true, 0, {}, true));
        CHECK((fire->bits & 0x100) && fire->savedFormation.valid[3] && !fire->savedFormation.valid[4]);
        CHECK(Near(fire->savedFormation.offsets[0].x, 1.5f));
        if (fallback) fire->bits &= ~0x100u;
        CHECK(ai.AddAction(std::move(order), true));
        bodies[3].curPos.x = 3;
        bodies[0].requestedDir = 0;
        auto cancel = std::make_unique<CAITeamHaltAction>();
        auto* halt = cancel.get();
        CHECK(halt->Setup({nullptr, &team}, 0, 0));
        CAITeamHaltAction duplicate;
        CHECK(!duplicate.Setup({nullptr, &team}, 0, 0));
        CHECK(!duplicate.actor.team);
        CHECK(ai.AddAction(std::move(cancel), true));
        CHECK(halt->Update(0.02f));
        CHECK(fire->Finished() && halt->subs.size() == 1);
        if (!halt->subs.empty()) {
            auto* child = halt->subs.front().get();
            if (fallback) {
                CHECK(dynamic_cast<CAITeamTakeCoverAction*>(child));
            } else {
                auto* move = dynamic_cast<CAITeamMoveFormationAction*>(child);
                CHECK(move && move->formation.type == 8 && Near(move->formation.anchor.x, 4));
                CHECK(move && move->formation.valid[3] && !move->formation.valid[4]);
                CHECK(move && !Near(move->formation.offsets[0].x, 1.5f));
                CHECK(move && Near(move->formation.offsets[0].y, 0.25f));
                CHECK(move && Near(move->formation.facings[0].x, 1));
            }
        }
        halt->Finish(true);
        ai.Reset();
    }
    sync = oldSync;
    tuning = saved;
    map.Reset();
}

static void testBoundReadiness() {
    CAITeam group;
    CAISoldier leader, partner;
    group.AddSoldier(leader, true);
    group.AddSoldier(partner, false);
    for (bool complete : {false, true}) {
        CAITeamFireAction fire;
        CHECK(fire.Setup(group, false, 3, {}, true));
        CHECK(!fire.InPosition());
        fire.Signal(3);
        leader.gestureState = CAISoldier::GestureState::Playing;
        CHECK(fire.Update(0.02f));
        CHECK(!(fire.flags & CAIAction::kLateSetupDone) && fire.subs.empty());
        CHECK(!fire.InPosition());
        leader.gestureState = CAISoldier::GestureState::Idle;
        auto los = std::make_unique<CAITeamGetLOSAction>();
        los->team = &group;
        los->CAISequenceAction::Setup({nullptr, &group}, 1, 0);
        fire.losAction = los.get();
        fire.AddSubAction(std::move(los));
        CHECK(!fire.InPosition());
        if (complete) {
            fire.losAction->Finish(true);
            CHECK(fire.InPosition() && !fire.Finished());
        }
        fire.Finish(complete);
        CHECK(fire.Finished() && !fire.losAction);
        CHECK(fire.InPosition() == complete);
    }
}

static void testBoundPosture() {
    CAITeamFireAction fire;
    auto& limit = CAITuning::Get()->boundMaxcrabdistance;
    const float saved = limit;
    // Lesson 4 PCSX2. Same destination with two directions, both groups.
    limit = 25;
    fire.bits = 0x82b0;
    fire.pos110 = {-71.409f, 1.0567f, -9.7508f};
    fire.box.dir = {-0.728f, -0.0002f, -0.6856f};
    CHECK(fire.ChooseMovePosture({-65.2475f, -0.0772f, -2.301f}) == MOVE_RSH);
    CHECK(fire.ChooseMovePosture({-66.0499f, -0.0654f, -3.4002f}) == MOVE_RSH);
    fire.box.dir = {-0.9897f, -0.0002f, 0.1429f};
    CHECK(fire.ChooseMovePosture({-65.6641f, -0.0784f, -3.3218f}) == MOVE_RSH60);
    CHECK(fire.ChooseMovePosture({-62.3226f, -0.0108f, -0.2458f}) == MOVE_RSH60);
    limit = 5;
    fire.bits = 0x8020;
    fire.box.dir = {1, 0, 0};
    const Vec3 feet{};
    for (auto [angle, expected] : std::initializer_list<std::pair<float, int>>{
             {0, MOVE_RSH}, {1, MOVE_RSH60}, {1.6f, MOVE_RSH90}, {2, MOVE_RSH120},
             {3, MOVE_RSH180}, {4, MOVE_RSH240}, {4.7f, MOVE_RSH300}, {6, MOVE_RSH}}) {
        fire.pos110 = {4 * std::cos(angle), 0, 4 * std::sin(angle)};
        CHECK(fire.ChooseMovePosture(feet) == expected);
    }
    fire.pos110 = {0, 5, 3};
    CHECK(fire.ChooseMovePosture(feet) == MOVE_RSH);
    fire.pos110 = {0, 3, 4};
    CHECK(fire.ChooseMovePosture(feet) == MOVE_RSH90);
    fire.pos110.y = 3.1f;
    CHECK(fire.ChooseMovePosture(feet) == MOVE_RUN);
    fire.bits = 0x20;
    fire.pos110.y = 0;
    fire.points[0] = {-1, 0, 0};
    CHECK(fire.ChooseMovePosture(feet) == MOVE_RSH300);
    fire.bits = 0;
    CHECK(fire.ChooseMovePosture(feet) == MOVE_RSH);
    fire.bits = 4;
    CHECK(fire.ChooseMovePosture(feet) == MOVE_RUN);
    limit = saved;
}

static void testBoundHandover(bool repeat, int interruptAt, bool redirect = false) {
    CAITeam team;
    CAISoldier members[4];
    team.flags200 = 0x381;
    for (int i = 0; i < 4; ++i) {
        members[i].role = i + 1;
        team.AddSoldier(members[i], i == 3);
    }
    CAITeamMoveFormationAction action;
    action.CAISequenceAction::Setup({nullptr, &team}, 0, 0);
    action.team = &team;
    action.leader = team.leader;
    action.bound = true;
    action.target.suppress = repeat;
    action.pos = {-81.7f, 0.3f, -3.4f};
    action.formation.anchor = action.pos;
    action.formation.offsets[2] = {0.9f, 0, 0};
    action.target.box.pos = {1, 2, 3};
    action.target.box.dir = {-1, 0, 0};
    action.target.box.cosine = 0.984f;
    team.moveActionDepth = 1;
    action.flags |= CAIAction::kWaitLateSetup;
    action.Suspend();
    CHECK(!action.Update(0.02f) && !action.groups && action.step == 0);
    action.Resume();
    CHECK(action.Update(0.02f) && action.step == 0 && (action.flags & CAIAction::kLateSetupDone));
    CHECK(action.subs.size() == 3 && action.pathActions.empty());
    CHECK(Near(action.arrival.pos.x, -80.7f) && Near(action.arrival.pos.y, 2.3f));
    CHECK(Near(action.arrival.viewerPos.z, -3.4f) && Near(action.arrival.pos.z, -0.4f));
    CHECK(action.arrival.dir.x == -1 && action.arrival.cosine == 0.984f);
    if (action.subs.size() != 3) return;
    CAITeamFireAction* fire[3]{};
    for (int i = 0; i < 3; ++i) {
        auto* child = dynamic_cast<CAITeamFireAction*>(action.subs[2 - i].get());
        CHECK(child && child->start == i + 3 && (child->flags & CAIAction::kSuspended));
        if (!child) return;
        fire[i] = child;
        CHECK(!child->IsSuppress());
        CHECK(child->team->soldiers.size() == 2 && child->bulletType == 2);
        CHECK(child->team->leader == &members[i == 1 ? 3 : 1]);
        if (i) {
            CHECK(child->bits == (i == 1 ? 0x82b0u : 0x82a0u));
            CHECK(Near(child->box.pos.y, 1.3f) && Near(child->box.viewerPos.x, -81.7f));
            CHECK(Near(child->formation.offsets[2].x, 0.9f));
        }
        // Simulate the independent LOS completions while point actions remain live.
        child->CAIAction::LateSetup();
        auto los = std::make_unique<CAIAction>();
        los->Setup({nullptr, child->team}, 1, 0);
        child->losAction = los.get();
        child->AddSubAction(std::move(los));
        auto active = std::make_unique<CAIAction>();
        active->Setup({nullptr, child->team}, 1, 0);
        child->AddSubAction(std::move(active));
    }
    CHECK(fire[0]->team == fire[2]->team && fire[0]->team != fire[1]->team);
    fire[1]->team->DeltaMoveActionDepth(2);
    CHECK(team.moveActionDepth == 3 && fire[1]->team->moveActionDepth == 0);
    fire[0]->team->DeltaMoveActionDepth(-1);
    CHECK(team.moveActionDepth == 2 && fire[0]->team->moveActionDepth == 0);
    fire[0]->team->SetMoveActionDepth(1);
    CHECK(team.moveActionDepth == 1 && fire[0]->team->moveActionDepth == 0);
    CHECK(!action.SetNewArrivalTeamFireOrder({}, false));
    CHECK(team.flags200 == 0x385);
    CHECK(team.GetSoldierCount(false) == 0 && team.GetSoldierCount(true) == 4);
    CHECK(team.threatPool.Contacts().empty());
    for (int i = 0; i < 4; ++i) {
        auto* group = fire[i / 2]->team;
        CHECK(group->flags200 == 0x389);
        CHECK(group->soldiers[i % 2] == &members[i]);
        CHECK(members[i].ActiveTeam() == group && members[i].team == &team);
    }
    constexpr uint64_t scan = 1ull << 11;
    for (auto& member : members) CHECK(member.flags98 & scan);
    auto* hud = CHUDCmd::Get();
    auto* previousView = hud->viewed;
    hud->viewed = team.leader;
    for (int i = 0; i < 3; ++i) CHECK(action.Update(0.02f));
    for (int i = 0; i < 3; ++i) {
        CHECK(action.Update(0.02f) && action.step == 3 + i);
        CHECK(!(fire[i]->flags & CAIAction::kSuspended));
        if (i < 2) CHECK(fire[i + 1]->flags & CAIAction::kSuspended);
        if (redirect && i == 2) {
            CTargetBoxInfo box{};
            box.pos.x = 17;
            box.dir.z = 1;
            CHECK(action.SetNewArrivalTeamFireOrder(box, repeat));
            CHECK(action.target.box.pos.x == 17 && Near(action.arrival.pos.x, -80.7f));
            CHECK(fire[1]->Finished() && !fire[2]->Finished() && !action.Finished());
            auto* changed = GetFireActionPtr(fire[1]->team);
            CHECK(changed && changed != fire[1] && changed->bits == (repeat ? 0x10794u : 0x10690u));
            CHECK(changed && changed->flags == 0x321 && changed->start == 0 && changed->bulletType == 2);
            if (changed) {
                CHECK(changed->box.pos.x == 17 && changed->formation.team == fire[1]->team);
                changed->CAIAction::LateSetup();
                auto pending = std::make_unique<CAIAction>();
                pending->Setup({nullptr, changed->team}, 1, 0);
                changed->AddSubAction(std::move(pending));
            }
            fire[2]->losAction->Finish(true);
            CHECK(!action.SetNewArrivalTeamFireOrder(box, false));
            CHECK(action.Update(0.02f));
            CHECK(action.IsMovingBound() == repeat);
            CHECK(fire[2]->Finished() == !repeat);
            if (!repeat) {
                auto* last = GetFireActionPtr(fire[2]->team);
                CHECK(last && last != fire[2] && last->bits == 0x690 && last->box.pos.x == 17);
            }
            break;
        }
        if (i == interruptAt) break;
        if (i == 1) hud->viewed = &members[0];
        fire[i]->losAction->Finish(true);
        CHECK(action.Update(0.02f));
        CHECK(team.moveActionDepth == (i == 0 ? 1 : 0));
        CHECK(fire[0]->Finished() == (i >= 1));
        for (int j = 0; j < 4; ++j)
            CHECK(bool(members[j].flags98 & scan) == (i == 0 || j < 2));
    }
    for (auto& member : members) member.slot = 4;
    if (redirect) {
        action.Finish(false);
    } else if (interruptAt < 3) {
        CHECK(action.IsMovingBound());
        CHECK(action.IsMove() && !action.IsFire());
        action.Finish(false);
    } else {
        CHECK(!action.IsMovingBound());
        CHECK(!action.IsMove() && action.IsFire());
        CHECK(action.step == 5 && !fire[1]->Finished() && !fire[2]->Finished());
        CHECK((fire[1]->team->flags13c & fire[2]->team->flags13c & 1) != 0);
        fire[1]->Finish(true);
        fire[2]->Finish(true);
        CHECK(!action.Update(0.02f));
    }
    hud->viewed = previousView;
    CHECK(action.Finished() && team.moveActionDepth == 0);
    CHECK(action.subs.empty() && !action.groups);
    for (const auto& member : members) CHECK(member.slot == member.role - 1);
    CHECK(team.flags13c & 1);
    team.flags13c |= 6;
    team.threatPool.Update(team);
    CHECK(team.flags13c == 7);
    team.flags13c &= ~4u;
    team.threatPool.Update(team);
    CHECK(team.flags13c == 2);
    CHECK(team.flags200 == 0x381);
    CHECK(team.GetSoldierCount(false) == 4);
    for (const auto& member : members) CHECK(member.ActiveTeam() == &team);
    for (auto& member : members) CHECK(member.team == &team && !(member.flags98 & 0x20800));
}

static void testBoundGroups() {
    CAITeam team;
    CAISoldier leader, partner, third, fourth;
    CSoldier carrier, casualty;
    leader.role = 4;
    partner.role = 3;
    third.role = 2;
    fourth.role = 1;
    third.human = &carrier;
    team.AddSoldier(leader, true);
    team.AddSoldier(partner, false);
    CHECK(team.BoundsWithLeader(leader));
    CHECK(!team.BoundsWithLeader(partner));
    team.AddSoldier(third, false);
    CHECK(team.BoundsWithLeader(partner));
    CHECK(!team.BoundsWithLeader(third));
    carrier.carried = &casualty;
    CHECK(!team.BoundsWithLeader(partner));
    team.AddSoldier(fourth, false);
    CHECK(team.BoundsWithLeader(partner));
    CHECK(!team.BoundsWithLeader(fourth));
    team.leader = &partner;
    CHECK(team.BoundsWithLeader(partner));
    CHECK(!team.BoundsWithLeader(leader));
}

// SetupAction_ChooseTravelPosture 0x29b240: a team that carries somebody goes at the low rush wherever it would have run,
// but a bound's rush and the indoor one come first
static void testCarryingPace() {
    CAITeam team;
    CAISoldier leader, third;
    CSoldier carrier, casualty;
    leader.role = 4;
    third.role = 2;
    third.human = &carrier;
    team.AddSoldier(leader, true);
    team.AddSoldier(third, false);
    CAIManager manager;
    auto posture = [&](int code, int distance, uint32_t flags, int one = 0) {
        CAIManager::ActionData order;
        order.posCode = code, order.distClass = distance, order.flags = flags, order.one = one;
        return manager.SetupAction_ChooseTravelPosture(&team, &order);
    };
    for (int code : {0, 1, 2, 3, 4}) {
        carrier.carried = nullptr;
        CHECK(posture(code, 2, 0) == MOVE_RUN);
        carrier.carried = &casualty;
        CHECK(posture(code, 2, 0) == MOVE_RSH_LOW);
        CHECK(posture(code, 1, 1) == MOVE_RSH_LOW);
        CHECK(posture(code, 2, 0, 1) == MOVE_RSH);
        CHECK(posture(code, 2, 4) == MOVE_RSH_SLOW);
    }
}

// A call that must return: the test fails (instead of hanging ctest) when it does not within 10 s
class Watchdog {
public:
    explicit Watchdog(const char* what)
        : thread([this, what] {
              for (int i = 0; i < 200 && !done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
              if (done) return;
              std::fprintf(stderr, "FAIL: %s did not return\n", what);
              std::_Exit(1);
          }) {}
    ~Watchdog() {
        done = true;
        thread.join();
    }

private:
    std::atomic<bool> done{false};
    std::thread thread;
};

static void testPickup() {
    CAITeam team;
    CAISoldier leader, rifleman, wounded;
    CSoldier first, second, driver;
    leader.human = &first;
    leader.body = &first;
    leader.role = 4;
    rifleman.human = &second;
    rifleman.body = &second;
    rifleman.role = 1;
    wounded.human = &driver;
    wounded.body = &driver;
    team.soldiers = {&leader, &rifleman};
    CHECK(team.ChooseCarrier(false) == &rifleman);
    CHECK(!team.ChooseCarrier(true));
    second.bodyState = 4;
    CHECK(team.ChooseCarrier(false) == &leader);
    second.bodyState = 0;
    second.carried = &driver;
    driver.carrier = &second;
    CHECK(team.ChooseCarrier(true) == &rifleman);
    CHECK(team.ChooseCarrier(false) == &leader);
    auto& map = *CAICellmap::Get();
    const auto data = MakeCellFile({TestCell{{{0, 0}, {8, 0}, {8, 8}, {0, 8}}}}, {0x40, 0x40, 0x40, 0x40});
    CHECK(map.Load(data.data(), data.size()) == 0);
    map.Setup();
    driver.curPos = driver.lodPos = {4, 0, 4};
    driver.QueueAnim(HumanAnim::IDLE, IDLE_PRN, 0, 0, {}, {}, 0, 1, 1);
    driver.headCacheIdle = IDLE_PRN;
    driver.headCache = {4, 0.4f, 5};
    team.leader = &leader;
    team.soldiers = {&leader};
    driver.carrier = nullptr;
    driver.bodyState = 4;
    scene::Vec3 dest, facing;
    CAIFormation pickup;
    CSoldier::Approach direction{};
    const auto stage = [&] {
        CAITeamPickupAction action;
        CHECK(action.Setup(team, wounded));
        CHECK(action.Update(0.02f));
        pickup = action.formation;
        direction = action.approach;
        CHECK(pickup.valid[3]);
        dest = pickup.anchor + pickup.offsets[3];
        facing = pickup.facings[3];
        CHECK(action.Update(0.02f));
        CHECK(action.Update(0.02f));
        auto* move = dynamic_cast<CAITeamMoveFormationAction*>(action.subs.front().get());
        auto* path = move ? move->GetPathAction(&leader) : nullptr;
        CHECK(path && Near(path->facing.x, facing.x) && Near(path->facing.z, facing.z));
        CHECK(path && Near(path->dest.x, dest.x) && Near(path->dest.z, dest.z));
        action.Finish(false);
        CHECK(team.moveActionDepth == 0 && !(leader.flags98 & 0x2c000));
    };
    const CSoldier::Approach expected[] = {CSoldier::Approach::East, CSoldier::Approach::West,
                                          CSoldier::Approach::North, CSoldier::Approach::South};
    int i = 0;
    for (auto offset : {scene::Vec3{-1.1423f, 0, 0}, scene::Vec3{1.09474f, 0, 0},
                        scene::Vec3{0, 0, 1.32771f}, scene::Vec3{0, 0, -1.73495f}}) {
        first.curPos = driver.curPos + offset * 1.5f;
        stage();
        CHECK(direction == expected[i++]);
        CHECK(Near(dest.x, 4 + offset.x) && Near(dest.z, 4 + offset.z));
        CHECK(Near(scene::Dot(facing, scene::Normalize(offset)), -1));
    }
    // Staged PAL SetupFormation, translated into this open cell. The
    // initial (0.13219, -0.99122) points past the selected approach.
    first.curPos = {4 - 1.65598f, -0.15f, 4 + 12.41716f};
    driver.headCache = driver.curPos + scene::Vec3{0.999114f, 0, -0.042082f};
    stage();
    CHECK(direction == CSoldier::Approach::East);
    CHECK(Near(dest.x, 4.048069f) && Near(dest.z, 5.141281f));
    CHECK(Near(facing.x, -0.042082f) && Near(facing.z, -0.999114f));
    driver.headCache = {4, 0.4f, 5};
    // The rear slot starts 0.8 m out, inside the carrier's clearance.
    auto& spacing = CAITuning::Get()->formationLineformationspacing;
    const float previousSpacing = spacing;
    spacing = 0.8f;
    first.curPos = {6, 0, 4};
    stage();
    CHECK(pickup.valid[3]);
    dest = pickup.anchor + pickup.offsets[3];
    CHECK(Near(dest.x, 5.09474f) && Near(dest.z, 4));
    CHECK(!CAISoldier::CloseToPoint(pickup.anchor + pickup.offsets[1], dest, spacing - 0.05f));
    spacing = previousSpacing;
    driver.curPos = driver.lodPos = {1.5f, 0, 4};
    driver.headCache = {1.5f, 0, 5};
    first.curPos = {0.2f, 0, 4};
    stage();
    CHECK(Near(dest.x, 1.5f) && Near(dest.z, 5.32771f));
    CHECK(direction == CSoldier::Approach::North);
    CHECK(Near(pickup.facings[3].x, 0) && Near(pickup.facings[3].z, -1));
    CHECK(Near(pickup.offsets[3].x, 0) && Near(pickup.offsets[3].z, 1.32771f));
    // ComputeLiveFormation 0x2999b8 with the cursor over the casualty: the
    // live markers show the pickup line-up, the carrier at his approach.
    const auto preview = CAIManager::Get()->PreviewFormation(&team, driver.curPos, nullptr, false, &wounded);
    CHECK(preview.occupied[3] && Near(preview.positions[3].x, dest.x) && Near(preview.positions[3].z, dest.z));
    CHECK(!(wounded.flags98 & 0x80) && !(leader.flags98 & 0x20000) && team.moveActionDepth == 0);
    map.Reset();
    stage();
    CHECK(Near(dest.x, 1.5f) && Near(dest.z, 4));
    CHECK(Near(pickup.facings[3].x, 0) && Near(pickup.facings[3].z, 0));
    // CAISoldierSelfPreservationAction's KillTeamActions (contact during a firefight) while the carrier holds the
    // casualty: Finish 0x276a00 refuses and the pickup stays; KillActions 0x28f7c0 walks its list once and goes on
    // (the port's kill looped on the refused action: Chapter1_1, the driver's pickup under fire froze the game)
    {
        CAITeamPickupAction action;
        CHECK(action.Setup(team, wounded));
        CHECK(action.Update(0.02f));
        for (auto* s : team.soldiers) s->flags98 |= 0x80000000u;  // the lift has started (+0x98 bit 31)
        {
            const Watchdog watchdog("KillTeamActions with a refused pickup cancel");
            CAIManager::Get()->KillTeamActions(&team);
        }
        CHECK(!action.Finished());
        CHECK(std::find(team.actions.begin(), team.actions.end(), &action) != team.actions.end());
        for (auto* s : team.soldiers) s->flags98 &= ~uint64_t(0x80000000u);
        action.Finish(false);
        CHECK(action.Finished() && team.moveActionDepth == 0);
    }
    // The carrier's +0x98 bit 35 and CAISoldier::Idle 0x249240's micro event 0xb3108d2e ("Carrying"): the lift
    // (Update 0x277ba0, state 4) clears the bit, Finish 0x276a00 sets it on every finish it does not refuse, and Idle
    // raises the event only while the soldier carries with the bit set
    {
        constexpr uint64_t kBit35 = 1ull << 35;
        CHECK(CalcLowerCRC("Carrying") == 0xb3108d2eu);
        auto* voice = CAIVOManager::Get();
        CHECK(voice->Load("MACROEVENT,SIZE,DECAY,DELAY,PRIORITY,PROB,FLAGS,MICROEVENTS\n"
                          "CarryTest,1,0,0,5,100,0,Carrying:1\n"
                          "SUBSCRIBER,MACROEVENT,ANIMATION,CUE,PRI MOD,PROB MOD,FLAGS,CINEMATIC,MAXDIST,PREDELAY,CHAIN\n"
                          "*Soldier,CarryTest,none,Carry,0,0,0,none,0,0,\n"));
        const uint32_t carryTest = CalcLowerCRC("CarryTest");
        const auto carryEvents = [&] {
            return std::count_if(voice->PendingMessages().begin(), voice->PendingMessages().end(),
                                 [&](const MVOMacroEvent& e) { return e.type == carryTest && e.soldier == &leader; });
        };
        // a cancel before the lift: the bit is set (it was clear, as after an earlier lift)
        leader.flags98 &= ~kBit35;
        {
            CAITeamPickupAction action;
            CHECK(action.Setup(team, wounded));
            CHECK(action.Update(0.02f));
            action.Finish(false);
            CHECK(action.Finished() && (leader.flags98 & kBit35));
        }
        // the lift cleared it: a refused cancel keeps it clear, the finish after the lift sets it
        {
            CAITeamPickupAction action;
            CHECK(action.Setup(team, wounded));
            CHECK(action.Update(0.02f));
            leader.flags98 = (leader.flags98 & ~kBit35) | 0x80000000u;
            action.Finish(false);
            CHECK(!action.Finished() && !(leader.flags98 & kBit35));
            leader.flags98 &= ~uint64_t(0x80000000u);
            action.Finish(true);
            CHECK(action.Finished() && (leader.flags98 & kBit35) && !(leader.flags98 & 0x80000000u));
        }
        // Idle: carrying with the bit raises the micro event (the bucket's threshold 1 activates at once); carrying
        // without it, or the bit without a body, does not
        CSoldier* const wasCarried = first.carried;
        first.carried = &driver;
        leader.flags98 &= ~kBit35;
        leader.Idle(0.02f);
        CHECK(carryEvents() == 0);
        leader.flags98 |= kBit35;
        leader.Idle(0.02f);
        CHECK(carryEvents() == 1);
        first.carried = nullptr;
        leader.Idle(0.02f);
        CHECK(carryEvents() == 1);
        first.carried = wasCarried;
        voice->Reset();
    }
    driver.carrier = &second;
    CAITeamPickupAction invalid;
    CHECK(!invalid.Setup(team, wounded));
}

int main(int argc, char** argv) {
    if (argc > 3 && std::string(argv[1]) == "--route") return routeTest(argv[2], argv[3], argc > 4 ? argv[4] : nullptr);
    if (argc > 2 && std::string(argv[1]) == "--orders") return ordersTest(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--cursortrace") return cursortraceTest(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--cells") return cellsTest(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--tuning") return tuningTest(argv[2]);
    if (argc > 2 && std::string(argv[1]) == "--threats") return threatTraceTest(argv[2]);
    testSquadLeaderFormation();
    testSquadDestination();
    testSuppressedOrders();
    testSuppressionHalt();
    testBoundReadiness();
    testBoundGroups();
    testCarryingPace();
    testBoundPosture();
    testBoundHandover(false, 3, true);
    testBoundHandover(true, 3, true);
    for (bool repeat : {false, true})
        for (int interruptAt = 0; interruptAt <= 3; ++interruptAt)
            testBoundHandover(repeat, interruptAt);
    testPickup();
    testCells();
    testMoveCellEdges();
    testIndividualCarryMove();
    testKeptPathGraph();
    testPathfinding();
    testTransitionOrders();
    testFormationAroundWallEnd();
    testStopPosture();
    testFinishFacings();
    testDepartureOrder();
    testFormationOrientation();
    testFire();
    testLos();
    testThreatMaskDiscovery();
    testMovingTargetRating();
    testLostContactRating();
    testCornerFireRating();
    testCornerContactUpdate();
    testThreatTargetPos();
    testCornerDiscovery();
    testCloseDiscovery();
    testThreats();
    testThreatAssignments();
    testDeviateOffset();
    testCornerFirePosition();
    testSandbagOrder();
    testTakeCover();
    testTakeCoverOpenGround();
    testFallback();
    testProjectileWarning();
    testIdleReactions();
    testPanic();
    testSoldierScanTurn(0);
    testSoldierScanTurn(1);
    testNeutralScanTurn(false);
    testNeutralScanTurn(true);
    testCivilianLook();
    testCivilianIdleTurn();
    testCivilianGesture();
    testCivilianBounds();
    testCivilianShortPath();
    testCuriosity();
    testCharacterRoundRules();
    testFiringRounds();
    testRulesCache();
    testDirtyCoverZones();
    testPinnedCover();
    testRoundsAtCover();
    testOccupiedCover();
    testGetLOSLowWall();
    testPathAfterDynamicCellChange();
    testVehicleContacts();
    std::printf("ai_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
