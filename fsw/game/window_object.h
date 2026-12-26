#pragma once
// The vehicles' breakable windows (fsw/gameobject/windowobject.cpp) and the shard physics they use
// (fsw/physics/dynamics/cmasspart.cpp; SLES_531.14).
//
//   CWindows (0xb0, a CGameObject: the pak's object table +0xb8 / +0x130; every PAL one is a "p_windows" child of a
//   vehicle prop or of a building's prop object)
//     SetupBreakable 0x30a0b8    every child with a mesh is a pane: its vertices' bounding box in the pane's frame
//                                (the type 4 / 5 descriptors), 0.1 larger on each side, appended to the list (+0xa4
//                                tail, +0xa8 head, +0xa0 count; 0x24-byte entries {pane, min, max, next, prev}); the
//                                sibling whose name ends in "p_ground_locator" is the ground (+0xac, hidden)
//     TakeHitInternal 0x309d30   killed = GetAbsHealth <= damage. Each pane: the point in the pane's frame; killed or
//                                strictly inside the box: the pane hidden, a CWindowObject made (ground y: the
//                                locator's world y, 0 without one; the point only when killed); not killed: that entry
//                                dropped and done (no sound); killed: "weapons::wpn_bullet_hits_glass" at the point
//                                (CSoundEngine::GetTemp3DSource + Play(-1, true)) for each pane, the list emptied
//     LoadSave 0x30a5b0          the remaining panes' name CRCs; loading hides the panes not in it
//   CWindowObject (0x28, a CEffect of CEffectsManager's +0xc list: RenderBuffered submits it)
//     CWindowObject 0x308618     (pane, ground y, hit point or null) a new ZeroObject at the pane's world matrix
//                                holds the shards: each triangle of the pane's type 4 descriptors (+0x18 indices) cut
//                                by Tesselate 0x308088 into pieces no edge longer than 0.4; a COriMassParticle (mass 1,
//                                type 2) per piece at its world centroid with an impulse (below); the material
//                                {CalcStrID("mtl"), 0x10521, the surface CalcStrCRC("VH_win_shatter")}; the group
//                                added to CPhysicalWorld
//     Update 0x309ae0            timer (10 s) - dt, 1 s once every shard is still; then the alpha (1) - dt; gone below 0
//     Render 0x309b60            the shard vertices into the descriptor (format 0x104); ZeroObject::Render(obj, 0)
//                                with ZeroVideo +0x127 = alpha x 255 while the alpha is below 1
//   CWindowParticleGroup (0x48: a CMassParticleGroup of type 2 for the shard object, +0x40 the ground y)
//     Evolve 0x307668            (CPhysicalWorld::Evolve 0x30fa70, after the characters) the particles in list order
//                                (the last added first), the object's bounds, then each moving particle's path from
//                                its last position against the ground plane (CastRay 0x307560): pushed out, bounced
//                                with (1 + 0.4) x the momentum into the plane, rubbed along it
//   CMassParticle 0x30b7e0 / COriMassParticle 0x30bf88 (the shards; see the .cpp)
#include <cstdint>
#include <list>
#include <memory>
#include <vector>

#include "effects/ambient.h"
#include "scene/scene.h"

namespace fsw::game {

class ZeroWorld;

// CMassParticle (0x64; vtable +0x60) and COriMassParticle (0xd0), type 2: three vertices of the shard mesh
class COriMassParticle {
public:
    struct Vertex {  // CWindowObject::Vertex (0x20): position, normal (Evolve's), u, v
        scene::Vec3 pos, normal;
        float u = 0, v = 0;
    };
    explicit COriMassParticle(Vertex* v0, Vertex* v1, Vertex* v2, float mass = 1.0f);
    void Evolve(float dt);                        // 0x30bff8 (CMassParticle::Evolve 0x30b8c8 first)
    void AddImpulse(const scene::Vec3& impulse);  // 0x30c3b8
    void UpdateVisualObj(const scene::Mat4* objectWorld);  // 0x30c5c8

    float mass = 1, invMass = 1;     // +0x08 / +0x0c
    float restitution = 0.4f;        // +0x10
    float delay = 0;                 // +0x14 (no impulse / force before it runs out)
    float restSpeed = 0.5f;          // +0x18
    scene::Vec3 lastPos, pos, vel;   // +0x1c / +0x28 / +0x34
    scene::Vec3 momentum, force;     // +0x40 / +0x4c
    bool settled = false;            // +0x58
    bool onGround = false;           // +0x59
    Vertex* verts[3] = {};           // +0x5c
    scene::Vec3 spin, angle;         // +0x64 / +0x70
    float spinDamping = 1.0f;        // +0x7c
    scene::Mat4 rotation;            // +0x80 (rows 0..2; row 3 zero, w 1)
    float spinScale = 0.02f;         // +0xc0

private:
    void BaseEvolve(float dt);                        // CMassParticle::Evolve 0x30b8c8
    void BaseAddImpulse(const scene::Vec3& impulse);  // CMassParticle::AddImpulse 0x30be70
    void AddForce(const scene::Vec3& f);              // 0x30be00
};

// CWindowParticleGroup (CMassParticleGroup type 2 + the ground y)
class CWindowParticleGroup {
public:
    CWindowParticleGroup(ZeroWorld& world, int object, float groundY) : world(&world), object(object), groundY(groundY) {}
    void Evolve(float dt);  // 0x307668
    // 0x307560: the segment against the plane y = ground (start on or above it, end below)
    bool CastRay(const scene::Vec3& from, const scene::Vec3& to, scene::Vec3* hit, scene::Vec3* normal) const;

    ZeroWorld* world;
    int object;                     // +0x2c
    float groundY;                  // +0x40
    scene::Vec3 position;           // +0x00
    float timeScale = 1.0f;         // +0x24
    bool settled = false;           // +0x44 (every particle still after the last Evolve)
    std::vector<std::unique_ptr<COriMassParticle>> particles;  // +0x10 (AddMassParticle prepends: stepped back to front)
};

// CWindowObject
class CWindowObject : public effects::AmbientEffect {
public:
    CWindowObject(ZeroWorld& world, int pane, float groundY, const scene::Vec3* hit);
    ~CWindowObject() override;
    bool Update(float dt, const scene::Mat4& camera) override;  // 0x309ae0
    void Render(scene::Scene& scene, const scene::Mat4& camera,
                const std::function<bool(const scene::Vec3&, const scene::Vec3&)>& visible) override;  // 0x309b60
    int Object() const { return m_object; }
    size_t VertexCount() const { return m_verts.size(); }
    const CWindowParticleGroup* Group() const { return m_group.get(); }

    // the shards' pieces of one pane triangle (Tesselate 0x308088): appended to `out`, three vertices each
    static void Tesselate(const scene::Vec3& a, const scene::Vec3& b, const scene::Vec3& c,
                          std::vector<COriMassParticle::Vertex>* out);

private:
    float m_alpha = 1.0f;   // +0x04
    float m_timer = 10.0f;  // +0x08
    std::unique_ptr<CWindowParticleGroup> m_group;  // +0x0c
    std::vector<COriMassParticle::Vertex> m_verts;  // +0x10 (+0x1c the count)
    std::shared_ptr<scene::XBoxMesh> m_mesh;        // +0x20 / +0x24: the descriptor (format 0x104) and material
    int m_object = -1;
    render::Thing m_which;  // (the port: render::PoseId::which)
};

// The CPhysicalWorld particle groups (AddParticleGroup / RemoveParticleGroup): CPhysicalWorld::Evolve steps them
void EvolveParticleGroups(float dt);

// CWindows
class CWindows {
public:
    void SetupBreakable(ZeroWorld& world, int node);  // 0x30a0b8
    void TakeHitInternal(int damage, const scene::Vec3& point);  // 0x309d30
    // CGameObject::GetAbsHealth (vtable +0xa4): +0x90, or the maximum (+0x92) when it is negative
    int GetAbsHealth() const { return health < 0 ? maxHealth : health; }
    // LoadSave 0x30a5b0: the panes still in place (their name CRCs) / hide the ones not in `kept`
    std::vector<uint32_t> SavePanes() const;
    void LoadPanes(const std::vector<uint32_t>& kept);

    ZeroWorld* world = nullptr;
    int node = -1;
    int health = 0, maxHealth = 0;  // +0x90 / +0x92 (the pak's)
    int ground = -1;                // +0xac
    struct Window {
        int pane = -1;
        scene::Vec3 min, max;
    };
    std::list<Window> panes;  // +0xa8 head .. +0xa4 tail
    size_t initialPanes = 0;  // (the count SetupBreakable left: the checkpoint writes only windows that changed)
};

}  // namespace fsw::game
