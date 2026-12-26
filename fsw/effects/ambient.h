#pragma once
// The level's ambient mesh emitters (C:/FSW/FSW/Effects/CLeaves.cpp, SLES_531.14): leaves and newspapers that blow
// about near the camera, made from the world file's EMT2 records (GameSimWorld::LoadAll -> CEmitter::ParseAndCreate
// 0x2b61b0) and kept in CEffectsManager's second CEffect list (+0xc..+0x14: updated in CEffectsManager::Update,
// drawn in RenderBuffered before the scene's own objects).
//
//   WLDEmitter (EMT2, 0x170)      +0x30 position, +0x40 name CRC, +0x44 type CRC (0xab143d32 birds, 0x965fe14b
//                                 paper, 0xc8459f07 leaves, 0xe847f01e flies), +0x48 / +0x4c / +0x50 the area's
//                                 half width / height / half depth, +0x54 mesh scale, +0x58 the mesh names
//                                 ("a;b,c": strtok ",;"), +0x158 particle count, +0x15c emission interval, +0x160..
//                                 +0x16c R G B A (0..1)
//   CMshEmitter (CEffect)         ctor 0x2bcff8, Setup 0x2bd0f8 (LoadMesh of every name, the CMshParticle array),
//                                 Render 0x2bd278 (only within 30 m of the area's centre and when its ZeroSphere is
//                                 visible: every live particle's mesh by ZeroObject::Render(scale x rotation at its
//                                 position) with ZeroVideo +0x124 = the record's RGB and its alpha x particle alpha;
//                                 +0x80 says whether it was drawn, which the next Update needs), UpdateEmitter
//                                 0x2bd5a0 (one more particle every interval x random s until the count is
//                                 reached), UpdateParticle 0x2bd640 (alpha fades in by g_MshEmitterFadeIn 1.0 / s
//                                 while +0x40 is set, else out by g_MshEmitterFadeOut 0.1 / s; at 0 the last
//                                 particle takes its slot)
//   CLeafEmitter (0xd0)           Setup 0x2bd890, SetupParticle 0x2bda68, Update 0x2bddf0 (every wind moves the
//                                 leaf, gravity 8, drag, spin about y while above the ground)
//   CPaperEmitter (0x110)         Setup 0x2be3d8 (every particle made at once), SetupParticle 0x2be6e0, UpdateWind
//                                 0x2beb80 (the winds' push and the gust timer), UpdateParticleBoundary 0x2bee90
//                                 (the area's walls and the ground), UpdateParticleGust 0x2bf110, Update 0x2bf408
//                                 (a paper the camera sees from within 20 m stays where it is until it is behind
//                                 the camera or far away)
//   CMshParticle (0x58)           +0 mesh, +4 position, +0x10 velocity, +0x1c rotation (quaternion x y z w), +0x2c,
//                                 +0x30, +0x34 per-kind values (below), +0x38 alpha, +0x3c, +0x40 fading in, +0x41
//                                 active, +0x44 / +0x48 the paper's flip and spin angles, +0x4c / +0x54 its flip axis
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "scene/anim.h"
#include "scene/scene.h"

namespace fsw::effects {

// WLDEmitter as the effects need it (the importer copies the record's fields)
struct EmitterRecord {
    scene::Vec3 pos;           // +0x30
    uint32_t nameCrc = 0;      // +0x40
    uint32_t type = 0;         // +0x44
    float dims[3] = {0, 0, 0}; // +0x48
    float scale = 1.0f;        // +0x54
    std::string meshes;        // +0x58
    int count = 0;             // +0x158
    float interval = 0;        // +0x15c
    float rgba[4] = {1, 1, 1, 1};  // +0x160
};
constexpr uint32_t kEmitterBirds = 0xab143d32u, kEmitterPaper = 0x965fe14bu, kEmitterLeaves = 0xc8459f07u,
                   kEmitterFlies = 0xe847f01eu;

struct MshParticle {
    int mesh = -1;           // +0x00 (a scene node: LoadMesh's object)
    scene::Vec3 pos;         // +0x04
    scene::Vec3 vel;         // +0x10
    scene::Quat rot;         // +0x1c
    float f2c = 0;           // +0x2c leaf: spin speed; paper: its clock
    float f30 = 0;           // +0x30 leaf: drag (negative); paper: (set, unused)
    float f34 = 0;           // +0x34 how much the winds move it
    float alpha = 0;         // +0x38
    float f3c = 0;           // +0x3c paper: the time left to lie on the ground after touching a wall
    bool fadingIn = false;   // +0x40
    bool active = false;     // +0x41
    float flip = 0;          // +0x44 paper
    float spin = 0;          // +0x48 paper
    float axis[3] = {1, 0, 0};  // +0x4c / +0x50 / +0x54 paper: flip axis (-+0x54, 0, +0x4c)
    uint32_t which = 0;      // (the port: render::PoseId::which)
};

// CEffect (CEffectsManager's +0xc list: Update(dt) false = remove; Render in RenderBuffered)
class AmbientEffect {
public:
    virtual ~AmbientEffect() = default;
    // `camera`: the current camera's world matrix (the paper asks CCameraManager for it)
    virtual bool Update(float dt, const scene::Mat4& camera) = 0;
    // `camera`: the video camera's world matrix. `visible` tests the emitter's box against its frustum.
    virtual void Render(scene::Scene& scene, const scene::Mat4& camera,
                        const std::function<bool(const scene::Vec3&, const scene::Vec3&)>& visible) = 0;
};

class MshEmitter : public AmbientEffect {
public:
    void Render(scene::Scene& scene, const scene::Mat4& camera,
                const std::function<bool(const scene::Vec3&, const scene::Vec3&)>& visible) override;  // 0x2bd278
    bool Setup(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh);       // 0x2bd0f8
    virtual void SetupParticle(MshParticle& p) = 0;  // vtable +0x24
    std::vector<MshParticle> particles;  // +0xa8 (max +0x88)
    int alive = 0;          // +0x84
    std::vector<int> meshes;  // +0x04.. (count +0x2c)
    bool drawn = false;     // +0x80
    int maxCount = 10;      // +0x88
    float timer = 0;        // +0x8c
    float interval = 5.0f;  // +0x90
    float scale = 1.0f;     // +0x94
    float rgba[4] = {1, 1, 1, 1};  // +0x98..+0xa4
    scene::Vec3 centre;     // +0x60 (the ZeroSphere's position)
    float sphereDims[3] = {0, 0, 0};  // +0x70

protected:
    void UpdateEmitter(float dt);                    // 0x2bd5a0
    bool UpdateParticle(MshParticle& p, float dt);   // 0x2bd640 (false: removed, the last one in its slot)
    void SetSphere(const scene::Vec3& centre, float x, float y, float z);
};

class LeafEmitter : public MshEmitter {
public:
    bool Setup(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh);  // 0x2bd890
    void SetupParticle(MshParticle& p) override;                                       // 0x2bda68
    bool Update(float dt, const scene::Mat4& camera) override;                         // 0x2bddf0
    scene::Vec3 origin;     // +0xb0
    float radius = 3.0f;    // +0xbc
    float height = 2.0f;    // +0xc0
};

class PaperEmitter : public MshEmitter {
public:
    bool Setup(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh);  // 0x2be3d8
    void SetupParticle(MshParticle& p) override { SetupParticle(p, false); }           // 0x4a0f18
    void SetupParticle(MshParticle& p, bool atWindSide);                               // 0x2be6e0
    bool Update(float dt, const scene::Mat4& camera) override;                         // 0x2bf408
    void UpdateWind(float dt);                                                         // 0x2beb80
    bool UpdateParticleBoundary(MshParticle& p, float dt);                             // 0x2bee90
    void UpdateParticleGust(MshParticle& p, float dt);                                 // 0x2bf110
    scene::Vec3 boxMin, boxMax;   // +0xb0 / +0xbc
    float sizeX = 0, sizeZ = 0;   // +0xc8 / +0xcc
    float gustTimer = 0;          // +0xd0
    scene::Vec3 push;             // +0xd4 the type-1 winds' push of one second
    scene::Vec3 drift;            // +0xe0 all winds' push x dt
    scene::Vec3 gustScale;        // +0xec
    scene::Vec3 gustCentre;       // +0xf8
    float gustRadius = 0;         // +0x104
};

// CEmitter::ParseAndCreate for the mesh kinds (leaves, paper); nullptr for others or when no mesh loads
std::unique_ptr<AmbientEffect> CreateMeshEmitter(const EmitterRecord& r, const std::function<int(uint32_t)>& loadMesh);

// The globals the emitters read (data / static initialisers): g_MshEmitterFadeIn 0x70f17c, g_MshEmitterFadeOut
// 0x70f180, the first particle Render draws gp-0x696c, the boundary's soft width gp-0x6968, the paper's pause flag
// gp-0x6964, g_PaperWind 0x72c4e0 and its two neighbours (FUN_002bfcb0: 3.0, 2.5, 3.0)
struct AmbientTuning {
    float fadeIn = 1.0f, fadeOut = 0.1f;
    int firstDrawn = 0;
    float boundary = 1.0f;
    bool paperPaused = false;
    float paperWind = 3.0f, paperLift = 2.5f, paperSide = 3.0f;
};
AmbientTuning& Tuning();

}  // namespace fsw::effects
