// The effects' motion: winds on particles, streaks, insects; the rings of the decals. No game data and no picture
// needed.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include "fswth/effects/CBulletStreak.h"
#include "fswth/effects/CDecalBuffer.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CFly.h"
#include "fswth/effects/CVoxel.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/flags/CFlag.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/runtime/ahead.h"
#include "fswth/utility/Noise.h"

using namespace fswth;
using namespace std::chrono_literals;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static bool Near(const ZeroVector3 &a, const ZeroVector3 &b) {
    return (a - b).GetLength() < 1e-4f;
}

static ZeroVector3 Blown(const CParticleWind &wind, const ZeroVector3 &position, float size = 1.0f, int alone = 0) {
    CParticle particle;
    std::memset(static_cast<void *>(&particle), 0, sizeof particle);
    particle._kPosition = position;
    particle._fSize = size;
    particle._bNonInteractive = alone;
    wind.UpdateParticle(&particle, 1.0f);
    return particle._kExternalVelocity;
}

static void Winds() {
    const ZeroVector3 none(0.0f, 0.0f, 0.0f);
    CHECK(std::fabs(CParticleAmbientWind::GetAngleDiff(1.0f, 0.5f) - 0.5f) < 1e-5f);
    CHECK(std::fabs(CParticleAmbientWind::GetAngleDiff(4.0f, 0.0f) - 2.2831855f) < 1e-5f);
    CHECK(Near(Blown(CParticleDirectionalWind(ZeroVector3(1.0f, 2.0f, 3.0f)), none), ZeroVector3(1.0f, 2.0f, 3.0f)));

    // An explosion pushes away, less with the distance and with its age
    CParticleExplosionWind explosion(none, 10.0f, 2.0f);
    CHECK(Near(Blown(explosion, ZeroVector3(5.0f, 0.0f, 0.0f)), ZeroVector3(1.0f, 0.0f, 0.0f)));
    CHECK(Near(Blown(explosion, ZeroVector3(5.0f, 0.0f, 0.0f), 1.0f, -1), none));
    CHECK(Near(Blown(explosion, ZeroVector3(11.0f, 0.0f, 0.0f)), none));
    CHECK(explosion.Update(1.0f) && explosion.Update(1.0f));
    CHECK(Near(Blown(explosion, ZeroVector3(0.0f, 3.0f, 0.0f)), ZeroVector3(0.0f, 0.4f, 0.0f)));
    CHECK(!explosion.Update(1.0f));

    // A tunnel's wind blows along its direction, strongest on the axis, nowhere beyond the ends
    const ZeroVector3 end(0.0f, 0.0f, 10.0f), way(0.0f, 0.0f, 5.0f);
    CParticleTunnelWind simple(none, end, 2.0f, way, 0.0f, 1.0f, CParticleTunnelWind::MODE_SIMPLE);
    CHECK(Near(Blown(simple, ZeroVector3(1.0f, 0.0f, 5.0f)), ZeroVector3(0.0f, 0.0f, 0.5f)));
    CHECK(Near(Blown(simple, ZeroVector3(0.0f, 0.0f, 11.0f)), none));
    CHECK(Near(Blown(simple, ZeroVector3(3.0f, 0.0f, 5.0f)), none));
    CParticleTunnelWind in(none, end, 2.0f, way, 0.0f, 1.0f, CParticleTunnelWind::MODE_ATTRACT);
    CHECK(Near(Blown(in, ZeroVector3(1.0f, 0.0f, 5.0f)), ZeroVector3(-0.1f, 0.0f, 0.5f)));
    CParticleTunnelWind out(none, end, 2.0f, way, 0.0f, 1.0f, CParticleTunnelWind::MODE_REPELL);
    CHECK(Near(Blown(out, ZeroVector3(1.0f, 0.0f, 5.0f)), ZeroVector3(0.1f, 0.0f, 0.5f)));
    CHECK(simple.Update(0.5f) && simple.Update(0.6f) && !simple.Update(0.1f));

    // Below a helicopter: outwards near the ground, inwards outside in the upper half, big particles stay
    CParticleHelicopterWind rotor(ZeroVector3(0.0f, 10.0f, 0.0f), none, 5.0f);
    rotor.AddRef();
    rotor.AddRef();
    CHECK(rotor.Update(0.1f) && Near(rotor._kDirection, ZeroVector3(0.0f, -1.0f, 0.0f)));
    CHECK(Blown(rotor, ZeroVector3(2.0f, 1.0f, 0.0f)).x > 0.0f);
    CHECK(Near(Blown(rotor, ZeroVector3(4.5f, 6.0f, 0.0f)), ZeroVector3(-2.0f, 0.0f, 0.0f)));
    CHECK(Near(Blown(rotor, ZeroVector3(1.0f, 8.0f, 0.0f)), ZeroVector3(0.0f, -8.0f, 0.0f)));
    CHECK(Near(Blown(rotor, ZeroVector3(1.0f, 8.0f, 0.0f), 11.0f), none));
}

static void Small() {
    CBulletStreak streak(ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(100.0f, 0.0f, 0.0f));
    int steps = 0;
    while (streak.Update(1.0f / 30.0f) && steps < 1000)
        steps++;
    CHECK(steps > 0 && steps < 60);
    // an insect turns but keeps its length, and is never smaller than a line of the original's picture
    ZeroVector3 d(1.0f, 0.0f, 0.0f);
    for (int i = 0; i < 100; i++)
        InsectSwarm::Turn(d, 0.033f);
    CHECK(std::fabs(d.GetLength() - 1.0f) < 1e-3f);
    CHECK(std::fabs(InsectSwarm::DotSize(48.0f, 48.0f * 48.0f, 2.0f) - 0.1f) < 1e-6f);
    CHECK(InsectSwarm::DotSize(1.0f, 0.0f, 1.0f) > InsectSwarm::DotSize(1.0f, 1.0f, 1.0f));
}

static uint32_t Put(CDecalBuffer &buffer, float x, const ZeroVector2 &from = ZeroVector2(0.25f, 0.5f),
        const ZeroVector2 &to = ZeroVector2(0.5f, 0.75f), ZeroObject *on = nullptr) {
    // a square of 2 m on the ground, looked at from above
    const ZeroVector3 corners[4] = {ZeroVector3(x - 1.0f, 0.0f, -1.0f), ZeroVector3(x + 1.0f, 0.0f, -1.0f),
            ZeroVector3(x + 1.0f, 0.0f, 1.0f), ZeroVector3(x - 1.0f, 0.0f, 1.0f)};
    unsigned short indices[6] = {0, 1, 2, 0, 2, 3};
    const ZeroMatrix box(ZeroVector4(0.0f, -1.0f, 0.0f, 0.0f), ZeroVector4(1.0f, 0.0f, 0.0f, 0.0f),
            ZeroVector4(0.0f, 0.0f, 1.0f, 0.0f), ZeroVector4(x, 0.0f, 0.0f, 1.0f));
    return buffer.PutDecalTriangles(on, on ? on->_WorldMtx : GetIdentityMatrix(), corners, 4, indices, 6, from, to, box,
            ZeroVector3(1.0f, 1.0f, 1.0f), ZeroVector3(0.0f, 1.0f, 0.0f));
}

static void Decals() {
    CDecalBuffer buffer(4, 8, 14, 0.5f, 1);  // room for 24 indices and 14 vertices: three squares
    CHECK(Put(buffer, 0.0f) == 0 && Put(buffer, 10.0f) == 1);
    CHECK(Near(buffer._pVertices[0]._pos, ZeroVector3(-1.0f, 0.5f, -1.0f)));
    // the picture's place in 1/2048, 15 pictures on: to the left where the box's right is
    CHECK(buffer._pVertices[0]._texCoord.x == 0x7800 + 1023 && buffer._pVertices[0]._texCoord.y == 1023);
    CHECK(buffer._pVertices[2]._texCoord.x == 0x7800 + 511 && buffer._pVertices[2]._texCoord.y == 1535);
    CHECK(!buffer.IsGoodSpotForDecal(ZeroVector3(1.05f, 0.5f, 0.0f), 0.0f));
    CHECK(buffer.IsGoodSpotForDecal(ZeroVector3(1.2f, 0.5f, 0.0f), 0.0f));
    CHECK(Put(buffer, 20.0f) == 2 && buffer.GetNumberOfUsedDecals() == 3);
    // the fourth: 16 vertices are too many, so the first one goes and its vertices go round the end
    CHECK(Put(buffer, 30.0f) == 3 && buffer.GetNumberOfUsedDecals() == 3 && buffer.GetNumberOfUsedVertices() == 12);
    CHECK(!buffer._pDecals[0].IsUsed() && buffer._iVertexWrite == 2);
    CHECK(Near(buffer._pVertices[1]._pos, ZeroVector3(29.0f, 0.5f, 1.0f)));
    // 12 of 14 vertices, 18 of 24 indices: nothing fades yet; four decals of four do
    buffer.Update(0.034f);
    CHECK(buffer._pVertices[4]._texCoord.x == 0x7800 + 1023);
    CDecalBuffer full(2, 100, 100, 0.0f, 1);
    Put(full, 0.0f), Put(full, 10.0f);
    for (int i = 0; i < 40; i++)
        full.Update(0.034f);
    CHECK(full._pVertices[0]._texCoord.x == 1023 - 0x8000 && full._pVertices[4]._texCoord.x == 0x7800 + 1023);
    // the newest is hidden, not removed; the one that would be overwritten next is
    full.RemoveDecal(1u);
    CHECK(full.GetNumberOfUsedDecals() == 2 && full._pVertices[4]._pos.x == 10000.0f);
    full.RemoveDecal(0u);
    CHECK(full.GetNumberOfUsedDecals() == 1);
    CHECK(Put(full, 0.0f) == 2);
    full.RemoveDecal(0u);  // gone long ago
    CHECK(full.GetNumberOfUsedDecals() == 2);

    // One triangle seen from the side, two that share an edge
    const ZeroVector3 corners[9] = {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 1.0f, 0.0f),
            ZeroVector3(1.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(1.0f, 0.0f, 0.0f),
            ZeroVector3(1.0f, 0.0f, 1.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(1.0f, 0.0f, 1.001f),
            ZeroVector3(0.0f, 0.0f, 1.0f)};
    ZeroVector3 vertices[9];
    unsigned short indices[9];
    int nIndices, nVertices;
    ZeroMatrix down = GetIdentityMatrix();
    down.front___ = ZeroVector4(0.0f, -1.0f, 0.0f, 0.0f);
    CDecalManager::Get().MakeIndexedArrays(down, corners, 9, vertices, 9, indices, 9, nIndices, nVertices);
    const unsigned short expected[6] = {0, 1, 2, 0, 2, 3};
    CHECK(nIndices == 6 && nVertices == 4 && !std::memcmp(indices, expected, sizeof expected));
}

// Decals on things that move, hide, come back and hang on each other. The original asks every decal in every picture; here only the
// things are asked, and what was written is kept: it has to be what the original would have written
static void DecalsOnThings() {
    static ZeroObject things[4];
    things[1].Attach(&things[0]);
    CDecalBuffer buffer(24, 400, 120, 0.0f, 1);
    std::vector<bool> hidden(3000);
    struct {
        ZeroVector3 position;
        short uv[2];
    } written[120] = {};
    unsigned short indices[1200] = {};
    ZeroRandom random(7);
    const auto below = [&random](int n) { return std::min(static_cast<int>(random.GetRandFloat() * static_cast<float>(n)), n - 1); };
    int wrong = 0, needless = 0, renders = 0, quiet = 0;
    for (int picture = 0; picture < 3000; picture++) {
        const int what = below(16);
        ZeroObject &thing = things[below(4)];
        if (what < 3)
            Put(buffer, static_cast<float>(picture % 50) * 3.0f, ZeroVector2(0.25f, 0.5f), ZeroVector2(0.5f, 0.75f), what ? &thing : nullptr);
        else if (what == 3)
            thing._Flags ^= ZeroObject::FLAG_HIDDEN;
        else if (what == 4)
            thing.ChangeWorld().posit___.x += 1.0f;
        else if (what == 5)
            buffer.RemoveDecal(static_cast<uint32_t>(below(static_cast<int>(buffer._lastDecalID) + 1)));
        quiet = what > 5 ? quiet + 1 : 0;
        for (int i = 0; i < buffer._decalBufferSize; i++)
            for (const ZeroObject *object = buffer._pDecals[i].IsUsed() ? buffer._pDecals[i]._pParentObj : nullptr; object; object = object->GetParent())
                if (object->_Flags & ZeroObject::FLAG_HIDDEN)
                    hidden[buffer._pDecals[i]._ID] = true;
        buffer.PreRender();
        if (buffer.IsChanged()) {
            ZeroVertexRecord rec;
            rec.position.pFloats = &written[0].position.x, rec.uv[0].pShorts = written[0].uv;
            rec.position.Stride = rec.uv[0].Stride = sizeof written[0];
            rec.indexArray = indices;
            int iIndex = 0, iVertex = 0;
            buffer.Render(rec, iIndex, iVertex);
            buffer._bChanged = false;
            renders++;
            needless += quiet > 2;
        }
        const auto *now = written;
        for (int n = 0, i = static_cast<int>(buffer._lastDecalID) % buffer._decalBufferSize; n < buffer._decalBufferSize; n++, i = (i + 1) % buffer._decalBufferSize) {
            const CDecal &decal = buffer._pDecals[i];
            for (int v = 0; decal.IsUsed() && v < decal._numVertices; v++, now++) {
                const int at = (decal._iFirstVertex + v) % buffer._vertexBufferSize;
                const ZeroVector3 &local = buffer._pLocalVertices[at]._pos;
                if (local.x == 10000.0f) {  // hidden for good, by its thing or by RemoveDecal
                    wrong += now->position.x < 9000.0f;
                    continue;
                }
                const ZeroVector3 place = decal._pParentObj ? decal._pParentObj->_WorldMtx.TransformVector(local) : buffer._pVertices[at]._pos;
                wrong += hidden[decal._ID] || std::memcmp(&now->position, &place, sizeof place) != 0;
            }
        }
    }
    CHECK(wrong == 0);
    CHECK(needless == 0 && renders > 500 && renders < 1800);
}

// Smoke with a volume over a square of 4 m: no level has any, so only the numbers can be checked
static void Voxels() {
    VoxelCorner corners[4];
    const float places[4][2] = {{0.0f, 0.0f}, {4.0f, 0.0f}, {4.0f, 4.0f}, {0.0f, 4.0f}};
    for (int i = 0; i < 4; i++) {
        corners[i].position.Set(places[i][0], 1.0f, places[i][1]);
        corners[i].normal.Set(0.0f, 1.0f, 0.0f);
        corners[i].uv.Set(places[i][0] * 0.25f + 2.0f, places[i][1] * 0.25f + 2.0f);
    }
    MoveVoxelUVs(corners);
    CHECK(corners[0].uv.u == 0.0f && corners[2].uv.v == 1.0f);
    XBVoxelParms parms = {};
    parms.dwNumShells = 2, parms.dwNumFins = 3, parms.extrusionLen = 10.0f;
    parms.baseAlpha = 65.0f * 0.003921569f;
    struct Vertex {
        ZeroVector3 position, normal;
        ZeroColor colour;
        float uv[2], noise[3];
    } vertices[4 * (2 + 4 * 3) + 1] = {};
    unsigned short indices[6 * (2 + 4 * 3) + 1] = {};
    ZeroVertexRecord rec;
    rec.position.pFloats = &vertices[0].position.x, rec.normal.pFloats = &vertices[0].normal.x;
    rec.diffuse.pColors = &vertices[0].colour, rec.uv[0].pFloats = vertices[0].uv,
            rec.uv[1].pFloats = vertices[0].noise;
    for (ZeroStridedArray *array : {&rec.position, &rec.normal, &rec.diffuse, &rec.uv[0], &rec.uv[1]})
        array->Stride = sizeof(Vertex);
    rec.indexArray = indices;
    ZeroRandom random(1);
    AddVoxelShells(rec, corners, parms);
    CHECK(rec.position.pFloats == &vertices[8].position.x && rec.indexArray == indices + 12);
    AddVoxelFins(rec, corners, parms, random);
    CHECK(rec.position.pFloats == &vertices[56].position.x && rec.indexArray == indices + 84);
    CHECK(Near(vertices[4].position, ZeroVector3(0.0f, 6.0f, 0.0f)));
    CHECK(vertices[0].colour.a == 65 && vertices[4].colour.a == 33 && vertices[4].noise[2] == 0.025f);
    CHECK(indices[6] == 4 && indices[11] == 7 && indices[12] == 8 && indices[13] == 11 && indices[83] == 53);
    // the first fin stands on the sides, the second in the middle, the third on the sides across
    CHECK(Near(vertices[8].position, corners[0].position) && Near(vertices[10].position, ZeroVector3(4.0f, 11.0f,
            0.0f)));
    CHECK(Near(vertices[24].position, ZeroVector3(0.0f, 1.0f, 2.0f)) && Near(vertices[40].position,
            corners[3].position));
    CHECK(vertices[8].colour.a == 65 && vertices[10].colour.a == 0);
    CHECK(Near(vertices[8].normal, ZeroVector3(0.0f, 0.0f, -1.0f)) || Near(vertices[8].normal, ZeroVector3(0.0f, 0.0f,
            1.0f)));
    for (int i = 8; i < 56; i++)
        CHECK(std::fabs(vertices[i].noise[2] - 0.05f) < 0.3f);
}

// A thread of three points hangs from the first; the next two and the last make a corner, the sixth copies the
// third
static void Cloth() {
    CPointMass masses[7];
    for (int i = 0; i < 7; i++)
        masses[i].Setup(ZeroVector3(0.0f, -0.25f * static_cast<float>(i), 0.0f), 10.0f, 0.99f, false, false, false);
    ZeroVector3 anchor(0.0f, 0.0f, 0.0f), origin(5.0f, 5.0f, 5.0f);
    masses[0].SetAnchor(&anchor);
    masses[0].Connect(&masses[1], 50.0f);
    masses[1].Connect(&masses[2], 50.0f);
    CHECK(masses[0]._Links.count == 1 && masses[1]._Links.count == 2);
    CHECK(masses[1]._Links.GetFirst()->info._pOther == &masses[2] && masses[1]._Links.GetFirst()->info._d == 0.25f);
    masses[4]._Pos.Set(1.0f, -0.75f, 0.0f), masses[4]._VirtualPos = masses[4]._Pos;
    masses[6]._Pos.Set(0.0f, -0.5f, 0.0f), masses[6]._VirtualPos = masses[6]._Pos;
    masses[3].Connect(&masses[4], 50.0f);
    masses[3].Connect(&masses[6], 50.0f);
    masses[3].Update_Normal(2.0f);
    CHECK(Near(masses[3]._Normal, ZeroVector3(0.0f, 0.0f, -1.0f)));
    CRandomManager::Get()._effectsRand.SetSeed(1);

    // Threads pull and don't push
    masses[2]._Pos.y = -0.3f;
    masses[2].Update_Forces(ZeroVector3(0.0f, 0.0f, 0.0f));
    CHECK(masses[2]._NetForce.y == 0.0f);
    masses[2]._Pos.y = -0.75f;
    masses[2].Update_Forces(ZeroVector3(0.0f, 0.0f, 0.0f));
    CHECK(std::fabs(masses[2]._NetForce.y - 12.5f) < 1e-4f);

    masses[5].SetInstance(&masses[2]);
    for (int step = 0; step < 600; step++) {
        for (int i : {0, 1, 2, 5})
            masses[i].Update_Forces(ZeroVector3(0.0f, -5.0f, 0.0f));
        for (int i : {0, 1, 2, 5})
            masses[i].Update_Position(1.0f / 30.0f, false, origin);
    }
    CHECK(Near(masses[0]._VirtualPos, anchor));
    CHECK(masses[2]._VirtualPos.y < -0.5f && masses[2]._VirtualPos.y > -0.6f);
    bool found = false;  // the copy is where its master was within the last second
    for (const ZeroVector3 &was : masses[2]._History)
        found |= Near(was, masses[5]._VirtualPos);
    CHECK(found);

    // The wind turns by the time and not by the pictures
    CFlagManager &manager = CFlagManager::Get();
    ZeroVector3 wind[2];
    int run = 0;
    for (int rate : {32, 256}) {
        manager.Setup();
        manager._fStepTime = 0.0f;
        for (int i = 0; i < rate * 5 + rate / 32; i++)
            manager.Update(1.0f / static_cast<float>(rate));
        wind[run++] = manager._CurWind;
    }
    CHECK(Near(wind[0], wind[1]) && wind[0].z != 0.0f);
}

// Each octave has its corners' values at the corners and repeats nowhere near
static void Dust() {
    CHECK((NoiseStep<5, 31, 31, 2>(0, 0) == 0));
    CHECK((NoiseStep<5, 31, 31, 2>(32, 0) == (0xb57u % 255 & 31)));
    CHECK((NoiseStep<6, 63, 63, 4>(0, 64) == (0x9c7u % 255 & 63)));
    CHECK((NoiseStep<7, 127, 127, 6>(128, 128) == ((0x9c7u ^ 0xb57u) % 255 & 127)));
    uint32_t most = 0;
    for (int i = -500; i < 500; i++)
        most = std::max(most, NoiseStep<7, 127, 127, 6>(i, 3 * i));
    CHECK(most > 64 && most < 128);
}

// Every piece of a picture is made once, by one of the two cores, and is there when its turn has come, however the second one comes
// and goes: it is often just about to leave when the next row is opened
static void Pieces() {
    struct Row {
        std::atomic<int> begun[24], made[24];

        static void Make(void *self, uint32_t n) {
            static_cast<Row *>(self)->begun[n]++;
            static_cast<Row *>(self)->made[n]++;
        }
    };
    static Row sheets, turns;
    Ahead &ahead = Ahead::Get();
    int missing = 0, twice = 0;
    const auto take = [&](Ahead::Row which, Row &row, uint32_t n) {
        if (!ahead.Take(which, n))
            Row::Make(&row, n);
        missing += !row.made[n];
    };
    for (int round = 0; round < 30000; round++) {
        for (Row *row : {&sheets, &turns})
            for (int n = 0; n < 24; n++)
                row->begun[n] = row->made[n] = 0;
        ahead.Open(Ahead::SHEETS, Row::Make, &sheets, 2);
        const auto begin = std::chrono::steady_clock::now();
        while (!sheets.made[1] && std::chrono::steady_clock::now() - begin < 1ms) {}
        for (volatile int i = 0; i < round % 30; i = i + 1) {}
        ahead.Open(Ahead::TURNS, Row::Make, &turns, 24);
        for (uint32_t n = 0; n < 24; n++)
            take(Ahead::TURNS, turns, n);
        for (uint32_t n = 0; n < 2; n++)
            take(Ahead::SHEETS, sheets, n);
        ahead.Close();
        for (const Row *row : {&sheets, &turns})
            for (const auto &n : row->begun)
                twice += n > 1;
        std::this_thread::sleep_for(20us);  // the other core gets to its rest
    }
    CHECK(!missing);
    CHECK(!twice);
    if (missing || twice)
        std::printf("pieces: %d missing, %d made twice\n", missing, twice);
}

int main() {
    Dust();
    Winds();
    Small();
    Decals();
    DecalsOnThings();
    Voxels();
    Cloth();
    Pieces();
    std::printf("effects_tests: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
