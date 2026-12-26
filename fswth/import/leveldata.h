#pragma once
// The parts of a level pak that are not geometry: the AI's cells, occluders, the sound map, vehicle streams, particle
// effects and the props' footprints.
#include <string>
#include <vector>

#include "import/records.h"
#include "import/wld.h"
#include "scene/light_tree.h"

namespace fswth::import {
// "level.cell" (CAICellmap::Load 0x7058c0): "CEL\0", s16 cells, s16 edges; per cell {name[32], s16 flags, f32 plane};
// then per cell s8 edges and per edge {s16 other cell or -1, u16 flags, f32 parameter, f32 x1, z1, x2, z2}. Cells wind
// clockwise seen from above and lie flat at their plane's height.
struct CellMap {
    enum CellFlags : uint16_t {
        kGraphDirty = 1, kIndoor = 2, kDoorsill = 4, kCellStairs = 8, kDebugDrew = 16, kVisited = 32, kBlocked = 64,
        kCursorOk = 128, kCubbySpawn = 256, kWeak = 512
    };
    enum EdgeFlags : uint16_t {
        kDoorway = 1, kCubbyhole = 2, kDoorClosed = 4, kHumanBlocked = 8, kDoorExit = 16, kWindow = 32, kCover = 64,
        kBreachable = 128, kStairs = 256, kWorldEdge = 512, kCornerHigh = 1024, kCornerLow = 2048, kNoOrder = 4096,
        kCornerLink = 8192, kCornerNotHigh = 16384, kCornerNotLow = 32768
    };
    struct Edge {
        int cell;  // the cell on the other side, -1: closed
        uint16_t flags;
        float parameter;
        Vec2 a, b;  // x, z
    };
    struct Cell {
        std::string name;
        uint16_t flags;
        float plane;
        std::vector<Edge> edges;
    };
    std::vector<Cell> cells;
    bool read(Bytes file, std::string* error = nullptr);
};

// "level.occ" (CSceneManager::LoadOccluders 0x670de0): "OCC2", index and vertex counts, their offsets; one triangle strip.
struct Occluders {
    std::vector<uint16_t> strip;
    std::vector<Vec3> vertices;
    bool read(Bytes file, std::string* error = nullptr);
};

// "level.smp" (CSoundMap::Load 0x5bcc90): "SMP2", s16 nodes {x, z}, s16 rooms {s8 environment, s16 walls {s16 node,
// s16 node, s16 room behind or -1}}.
struct SoundMap {
    struct Wall { int a, b, room; };
    struct Room { int environment; std::vector<Wall> walls; };
    std::vector<Vec2> nodes;  // x, z
    std::vector<Room> rooms;
    bool read(Bytes file, std::string* error = nullptr);
};

// "level.ltr" (CLightTree::Load 0x604480), the layout of FSW's PC version. A segment's mesh is the index of its
// ZERO_RENDER_DESCRIPTOR here (prim 0); LevelScene knows where that descriptor went.
bool ReadLightTree(const WldPak& pak, fsw::scene::LightTree& out, std::string* error = nullptr);

// "*.stream" (CPhysicalVehicleStreamPlayer::ReadFrame 0x63cfc0): a recorded drive. Big-endian bits: "4RTS", "3RTS" or
// "FVST" and 16 unused bits, then frames; each value has a bit in front that says whether it changed. Version 4 adds a
// sound cue per frame, version 2 has the steering as a float. Without a magic: version 1, whole frames of 68 bytes
// (Old Town's ot_vh_hmmva is one).
struct VehicleStream {
    struct Frame {
        float steer = 0;   // -1..1
        int throttle = 0;  // -32..31; versions 3 and 4
        bool turbo = false, handbrake = false;
        Vec3 position{};
        Vec4 rotation{0, 0, 0, 1};
        uint32_t sound = 0;  // CRC
    };
    int version = 0;
    std::vector<Frame> frames;
    bool read(Bytes file, std::string* error = nullptr);
};

// PSE_DESCRIPTOR and PSE_STATE: particle effects. Links are indices into the same lists, -1 for none.
struct ParticleEffects {
    struct Desc { CParticleDesc record; int chained, nested, firstState; };
    struct State { CParticleState record; int next; };
    std::vector<Desc> descs;
    std::vector<State> states;
    const Desc* find(uint32_t nameCrc) const;
    // The emitters of a smoke grenade, by their number: its smoke stops sight, so it is part of the simulation
    std::vector<uint32_t> smoke() const;
    bool read(const WldPak& pak, std::string* error = nullptr);
};

// DYNAMIC_CELL_DESCRIPTOR: the footprint a kind of prop leaves in the cell map.
struct DynamicCells {
    struct Cell { uint32_t nameCrc; std::vector<CAIDynamicCellPrototype::CEdge> edges; };
    std::vector<Cell> cells;
    bool read(const WldPak& pak, std::string* error = nullptr);
};
// STATIC_PROP_DESCRIPTOR; `object`: index of the prop's ZERO_OBJECT-derived record in ObjectTree's order of offsets.
struct StaticProp { StaticPropDescriptor record; uint32_t objectOffset; };
bool ReadStaticProps(const WldPak& pak, std::vector<StaticProp>& out, std::string* error = nullptr);
}  // namespace fswth::import
