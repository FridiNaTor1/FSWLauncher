#pragma once
// What CEffectsManager leaves behind on the level (C:/FSW/FSW/Managers/CEffectsManager.cpp and the CEffect classes
// after Effects/CBirdEmitter.cpp, Effects/PS2/CParticleStorm.cpp, fsw/effects/cshellcase.cpp; SLES_531.14):
//
//   SetupScorchmarks 0x1815c8     21 decal objects (+0x4bb0): for i = 0..20 the texture "<base i / 3><1..3>" (the
//                                 bases "decal_metal", "decal_wall_light", "decal_wall_dark", "decal_wall_yellowish",
//                                 "decal_wall_reddish", "decal_marble", "decal_wood", 0x20 apart at 0x6c62d8) by
//                                 ZeroVideo vtable +0x74 (CalcStrID); when it exists, the material {CalcStrID
//                                 ("Scorchmark"), 0x10a34, 0, 1 surface} and a ZeroRenderDescriptor (type 3, FVF
//                                 0x114, 4 vertices, primitive 6 = a triangle fan) in the plane x = 0: (0, .08,
//                                 -.08), (0, .08, .08), (0, -.08, .08), (0, -.08, -.08), normal (1, 0, 0), colour
//                                 0xb0505050, uv (0,0) (1,0) (1,1) (0,1); RenderXBoxMesh, a ZeroMesh, a ZeroObject
//                                 "Scorch". Ring index +0x4c08 = 199.
//   CreateScorchMark 0x181b90     (object, hit, normal, CMATERIAL_POLY) from BulletHit when the hit is no Havok
//                                 body (CHavokUtils::_pLastHitObject null): an effects random r, decal = (int)(r x
//                                 2.9) + the material's group (1 / 2 metal 0, 0 / 4 / 0xc light wall 3, 5 / 0xd dark
//                                 6, 7 yellowish 9, 6 reddish 12, 10 marble 15, 8 / 9 wood 18; 3 and 0xb none); the
//                                 next of the 200 CScorchmark slots (+0xb0 + i x 0x60) gets time 5, active and
//                                 fading, the decal object and the matrix: rows normalize(normal), c x n, c, hit,
//                                 with c the normal's side made from three more randoms (below); on an object it is
//                                 kept relative to it (x the inverse of the object's world matrix)
//   CScorchmark::Update 0x2c2530  active and fading: time -= dt; at 0 both cleared (every mark fades out in 5 s)
//   CreateShell 0x183030          (position, direction, velocity, speed; CWeapon::ReleaseShell) when the level has
//                                 the "shell_case" mesh (Setup's LoadMesh, +0x4c10): a CShellCase (0xc0) appended to
//                                 +0x4c14..+0x4c1c
//   CShellCase                    ctor 0x2c3b98, NewRotations 0x2c41b0, OnImpulse 0x2c4250, Evolve 0x2c4308, Update
//                                 0x2c4838, Render 0x2c4c10 (below)
//   CreateBloodpool 0x182d70      (position; CSoldier / CCivilian die complete) a CBloodpool (angle 2 pi r, size
//                                 0.25 r + 0.5, the "bloodpool01" texture of Setup) on the CEffect list; its Update
//                                 0x2b3180 counts to 30 s and keeps it, its Render 0x2b31e0 draws nothing
//   RenderBuffered 0x180290       the scorch slots (alpha byte ZeroVideo +0x127 = (fading ? time / 5 : 1) x 255;
//                                 the decal object's RenderDynamic with the slot matrix, x the object's world matrix
//                                 for a mark on a visible object), then every shell (CShellCase::Render)
#include <cstdint>
#include <functional>
#include <vector>

#include "scene/scene.h"

namespace fsw::effects {

// CScorchmark (0x60 in CEffectsManager +0xb0)
struct Scorchmark {
    scene::Mat4 matrix;  // +0x00 (relative to `node` when it is set)
    int node = -1;       // +0x40 the ZeroObject it is on (a scene node), -1: the world
    float time = 0;      // +0x44
    bool active = false, fading = false;  // +0x48, +0x49
    int decal = -1;      // +0x4c the decal object (a scene node)
    uint32_t which = 0;  // (the port: render::PoseId::which of a mark on an object, which can move)
    bool Update(float dt);  // 0x2c2530
};

// CShellCase (0xc0)
class ShellCase {
public:
    // (position, direction, velocity, speed): the effects stream gives 4 + 3 randoms
    ShellCase(const scene::Vec3& pos, const scene::Vec3& dir, const scene::Vec3& vel, float speed);
    // `rayTick` (the port's saving, owner 2026-12-17; the original casts every tick): a shell at rest moves and casts
    // its ray only on its ray ticks (every 4th, EffectsManager), with the time of the ticks it skipped. Shells are
    // cosmetic (the effects random stream), and the ticks are the same on every platform.
    bool Update(float dt, bool ageing, bool rayTick = true);  // 0x2c4838 (false: remove)
    bool Evolve(float dt, bool rayTick = true);               // 0x2c4308
    // For how many updates of its flight a case looks ahead with one ray (1: the original's ray in every update). The
    // bounce comes in the same update either way. Above 1 a lying case also rests anew after every look at its ground.
    static inline int updatesPerRay = 1;
    void NewRotations(float f);          // 0x2c41b0
    void OnImpulse();                    // 0x2c4250
    // Render 0x2c4c10: alpha byte min(life, 1) x 255, the shell mesh's RenderDynamic with the matrix
    uint8_t Alpha() const;
    scene::Mat4 matrix;      // +0x20
    scene::Vec3 pos;         // +0x80
    scene::Vec3 vel;         // +0x8c
    scene::Vec3 impulse;     // +0x98
    bool airborne = true;    // +0xa4 bit 0 (not bounced yet)
    bool resting = false;    // +0xa4 bit 1
    uint8_t restCount = 0;   // +0xa5
    float life = 2.0f;       // +0xa8
    float spin[3] = {0, 0, 0};  // +0xac, +0xb0, +0xb4
    uint8_t rayPhase = 0;    // (the port: which tick of four is this shell's ray tick, EffectsManager::CreateShell)
    float skipped = 0;       // (the port: the resting time of the ticks without a ray since the last one)
    render::Thing which;     // (the port: render::PoseId::which)

private:
    void Fly(float dt);
    void Bounce(const scene::Vec3& old, const scene::Vec3& hit, const scene::Vec3& n);
    void LookAhead(float dt);
    float known = 0;         // (the port, updatesPerRay: how long the way ahead is known,
    bool meets = false;      //  whether it ends at a surface, and where that is)
    scene::Vec3 surface, normal;
};

// The decal bases of SetupScorchmarks (0x6c62d8) and the group of a CMATERIAL_POLY (-1: none)
const char* ScorchmarkBase(int i);
int ScorchmarkGroup(int material);
// SetupScorchmarks' surface of decal object i (0..20): ZeroVideo vtable +0x74 with CalcStrID("<base i / 3><i % 3 + 1>")
// over the level's surfaces; -1 when the level has none
int ScorchmarkSurface(const scene::Scene& scene, int i);
// The general 4 x 4 inverse CreateScorchMark writes inline (identity when |det| < FLT_EPSILON)
scene::Mat4 Inverse4(const scene::Mat4& m);

}  // namespace fsw::effects
