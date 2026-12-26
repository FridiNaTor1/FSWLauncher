#pragma once
// CSceneManager (C:/FSW/FSW/Managers, inferred file after Effects/CSimpleShadow.cpp; SLES_531.14 0x1a2cd0..): the
// list of scene objects (LitObject) the renderer culls and submits, the level's lights, the world root.
//
//   Setup 0x1a3db0          default sun / ambient: XBVideo::SetAmbient((0.0987, 0.0987, 0.0987)), SetSun(+0x70
//                           colour (0.4475, 0.4506, 0.4033), direction (0.5257, -0.6877, 0.5007)), the default
//                           lights +0x60 / +0x80 (ZeroVideo::SetDefaultLighting), +0x14 = 0xffff
//   CreateLight 0x1a3380    (ZeroLightDescriptor) type 2 = the sun: +0x60 = -500 x direction, +0x70 = colour x 0.7,
//                           SetSun(+0x70, direction); type 4 = SetAmbient(colour); type 1 = CreateStaticLight
//   SetupLighting 0x16b780  (MissionHandler::Enter) the pak's lights (WldHeader+0xd0, 0x24 each, count +0x148: type 1),
//                           the ambient (WldHeader+0x19c, type 4), the sun (colour +0x1ac, direction +0x1bc, type
//                           2), g_PS2sun2xColor = sun colour x 2
//   AddSceneObject 0x1a7960 (object, flags): a LitObject (0x60) at the head of the list +0xa0 (next +0x50), count
//                           +0xa4; +0 object, +0x40 flags & ~0x700 (| 0x20 for the g_ForceSunLight names), +0x44
//                           lighting set 0, +4 the world position (flags bit 2: DAT_0070e104 instead);
//                           ScanForShadowVolumes; flags bit 1: CreateBound
//   InitBlock 0x1a81d8      (name, f): the first scene object whose name (InvertStrID) starts with "name|" and is a
//                           CLODObject gets +0xb0 = f
//   SetWorldRoot 0x1a3088   +0xc4 (per CBuilding::InitInstance)
//   RenderAll 0x1a7750      ... UpdateObjects (the culling: engine/scene; the lighting below), UpdateLights,
//                           SubmitObjects, Render_Xbox: Scene::Render calls UpdateLighting between its culling and
//                           its submission (Scene::updateLighting)
//   UpdateObjects 0x1a4ae8  per drawn LitObject: +0x40 | 0x100; without flag 4 (or not drawn) lighting set 1 and the
//                           sun (+0x70); flag 0x20 the same; else, when the object moved more than 0.1 since the last
//                           cast, CHavokUtils::CastRay(flags 1) from 1.5 above it 40 towards the sun sets / clears
//                           0x200 (in shadow) and the target colour is the ambient (video+0xf8) or the sun (+0x108):
//                           not drawn the frame before -> the target at once (set 0 in shadow, else 1), else the
//                           colour +0x30 moves 0.8 x dt towards it, set 0 / 1 once within 0.001 of the ambient / the
//                           sun, else 3 (its own set with the colour, UpdateLights); these objects go to list +0xa8
//   UpdateLights 0x1a4480   ZeroVideo::SetDefaultLighting(none), the set counter video+0x49e0 = 2, SubmitDefaultLighting
//                           (set 3, no lights); a new set for each +0xa8 object on set 3 (its +0x30 colour); then per
//                           CSceneLight (oldest first): CSceneLight::Update (dead lights leave the list and lose the
//                           list's reference), radius above 0.1: flag 63 -> CLightTree::CollectSphere: each primitive
//                           on set 0 / 1 gets a new set (the sun colour, ZeroRenderDescriptor+0x14), the light joins
//                           the primitive's set (at most 4); flag 62 -> each +0xa8 object neither hidden nor culled
//                           whose sphere touches the light's: a new set when it is on set 0 / 1 (its colour), the
//                           light joins it. New sets only below 0x1ff.
//   CreateLight 0x1a3270    (colour, object, position, radius, life): a CSceneLight at the end of the list (+0x48)
//   CreateDynamicLight 0x1a3188  flags 63 | 62 (the static geometry and the objects); CreateStaticLight 0x1a3200: 62,
//                           life -1; CreateAnimLight 0x1a30b0: dynamic with two colours and an animation (+0x40)
// The renderer side (UpdateObjects' culling, SubmitObjects, Render_Xbox) is engine/scene; SyncScene gives it the list
// in the original's order (head first).
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "game/level_data.h"
#include "game/zero_world.h"

namespace fsw::game {

// CSceneLight (C:/FSW/FSW/Managers/scenemanager.cpp, 0x70: a ZeroPointLight + its life)
//   ctor 0x1a21f8   position +0x20, object +0x2c (null), radius +0x38, life +0x30, time +0x34 = 0, flags 63..60
//                   set, references 1; colour +0x10 = +0x44 = the colour, +0x54 = (0, 0, 0, 1); Update(0)
//   Update 0x1a26c0 the position: the object's world matrix x +0x20, or +0x20 once (flag 60); the radius +0xc:
//                   life > 0: (1 - (t / life)^2) x radius, at least 0.01; else the radius once (flag 61); t += dt;
//                   animation 1 AnimFire 0x1a24c8 / 2 AnimBroken 0x1a2420 (the effects stream); alive while
//                   t < life or someone else holds a reference (life <= 0: only then)
struct CSceneLight {
    scene::Vec3 pos;                     // +0x00
    float radius = 0;                    // +0x0c (the current one)
    float colour[4] = {0, 0, 0, 0};      // +0x10
    scene::Vec3 place;                   // +0x20
    int object = -1;                     // +0x2c (scene node)
    float life = 0, time = 0;            // +0x30, +0x34
    float maxRadius = 0;                 // +0x38
    bool tree = true, objects = true;    // +0x3c bits 31 / 30 (flags 63 / 62 of the 64-bit word at +0x38)
    bool setRadius = true, setPos = true;  // bits 29 / 28
    int refs = 1;                        // bits 0..27
    int anim = 0;                        // +0x40
    float c1[4] = {0, 0, 0, 0};          // +0x44
    float c2[4] = {0, 0, 0, 1};          // +0x54
    bool Update(ZeroWorld* w, float dt);  // (w: for a light on an object)
    void AnimFire();
    void AnimBroken();
};

class CLightTree {  // CLightTree::Load 0x30b560 (the level's "level.ltr"), CollectSphere 0x30b4c0
public:
    void Set(const LevelLightTree* t) { m_tree = t; }
    bool Loaded() const { return m_tree && !m_tree->nodes.empty(); }
    // CLightNode::CollectSphere 0x30b200 from the root: the segments whose box touches the sphere (the box grown by
    // the radius), each primitive once, in the order found; true when a reached leaf has segments
    bool CollectSphere(const scene::Vec3& c, float r, std::vector<std::pair<int, int>>* prims) const;

private:
    bool Collect(int node, const scene::Vec3& c, float r, std::vector<std::pair<int, int>>* prims) const;
    const LevelLightTree* m_tree = nullptr;
};

class CSceneManager {
public:
    struct LitObject {
        int node = -1;
        uint32_t flags = 0;       // +0x40
        uint16_t lighting = 0;    // +0x44
        scene::Vec3 position;     // +0x04
        scene::Vec3 sun;          // +0x30 (the original's is uninitialised until the first lighting update)
    };
    static CSceneManager* Get();
    void Reset();
    void Setup(ZeroWorld& w);
    // the pak's ambient / sun (SetupLighting's types 4 and 2)
    void SetupLighting(ZeroWorld& w, const scene::Vec3& ambient, const scene::Vec3& sunColour, const scene::Vec3& sunDir);
    void AddSceneObject(ZeroWorld& w, int node, uint32_t flags);
    // RemoveObject 0x1a7ab8: the object's LitObject leaves the list (false: none)
    bool RemoveObject(ZeroWorld& w, int node);
    int AcquireClone(ZeroWorld& w, int model);
    void ReleaseClone(ZeroWorld& w, int model, int node);
    // a clone that was never a scene object (one attached to an object: an RPG round in a hand or on a muzzle)
    // back to the free list, detached and hidden. `goesOn`: what takes it at once is the same grenade on its way, which in
    // the pictures between two ticks starts from the hand. Any other that the pool gives out is a new thing (Scene::Forget).
    void ReturnClone(ZeroWorld& w, int model, int node, bool goesOn = false);
    bool InitBlock(ZeroWorld& w, const char* name, float f);
    // SetInactive 0x1a7c28 / SetActive 0x1a7c58: the object's LitObject (FindLitObject) +0x40 bit 0, which
    // UpdateObjects skips (neither culled nor drawn); nothing when the object has no LitObject
    void SetActive(ZeroWorld& w, int node, bool active);
    void SetWorldRoot(int node) { m_worldRoot = node; }
    int WorldRoot() const { return m_worldRoot; }
    float BlockValue(int node) const;  // CLODObject +0xb0 as InitBlock set it, 0 if none
    void MarkLOD(int node) { m_lod.try_emplace(node); }
    void CollectDetail(ZeroWorld& w, int root);
    void UpdateDetail(ZeroWorld& w, const scene::Mat4& camera, float zoom, bool high) const;
    // The objects in list order (head first) into the scene (Scene::objects).
    void SyncScene(ZeroWorld& w);
    const std::vector<LitObject>& Objects() const { return m_list; }  // head first

    // RenderAll's UpdateObjects (the lighting part, after the scene's culling of `w`'s objects) and UpdateLights;
    // `dt` = RenderAll's step (ProcessGame's frame time)
    void UpdateLighting(ZeroWorld& w, float dt);
    void UpdateObjects(ZeroWorld& w, float dt);
    void UpdateLights(ZeroWorld& w, float dt);
    // An undrawn tick: only the lights' own updates (their randoms, times and ends, in UpdateLights' order). The next
    // UpdateObjects makes up for the time the objects' sun blend missed.
    void AgeLights(ZeroWorld& w, float dt);
    CSceneLight* CreateLight(const float colour[4], int object, const scene::Vec3& pos, float radius, float life);
    CSceneLight* CreateDynamicLight(const float colour[4], const scene::Vec3& pos, float radius, float life);
    CSceneLight* CreateStaticLight(const float colour[4], const scene::Vec3& pos, float radius);
    CSceneLight* CreateAnimLight(int anim, const float c1[4], const float c2[4], const scene::Vec3& pos, float radius,
                                 float life);
    // a holder's reference (CWeapon +0x17c keeps its muzzle light: +1 when made, Release when the weapon is hidden)
    static void AddRef(CSceneLight* l) { if (l) ++l->refs; }
    static void Release(CSceneLight* l);
    // CWeapon::FireBulletFX with its light still held: the place = the muzzle, time 0, placed again (flag 60)
    static void Restart(CSceneLight* l, const scene::Vec3& pos);
    // changes when Reset (or the manager's end) deletes every light: a holder's pointer from before is gone
    static uint32_t LightGeneration();
    const std::vector<CSceneLight*>& Lights() const { return m_lights; }  // oldest first
    CLightTree& LightTree() { return m_tree; }
    // the lighting set counter (ZeroVideo +0x49e0) after UpdateLights
    int SetIndex() const { return m_setIndex; }

    // +0x10: CHuman::UpdateHuman shows every LOD object; +0x11: it multiplies the LOD distances by 1e6;
    // (the constructor 0x1a2cd0 clears both and no writer of either turned up in the decompile; the mout1 states: 0, 0)
    bool allLods = false, farLods = false;
    scene::Vec3 sunColour;     // +0x70 (colour x 0.7)
    scene::Vec3 sunDirection;
    uint32_t occlusionColour = 0xff000000;  // +0xc6
    scene::Vec3 ambient;

    ~CSceneManager();
    CSceneManager() = default;
    CSceneManager(const CSceneManager&) = delete;
    CSceneManager& operator=(const CSceneManager&) = delete;

private:
    int SubmitLighting(ZeroWorld& w);  // ZeroVideo::SubmitLighting with no lights: the next set, emptied
    float m_sunRest = 1;  // the part of the old sun colour AgeLights' ticks left
    std::vector<LitObject> m_list;
    std::unordered_map<int, std::vector<int>> m_freeClones;
    std::vector<int> m_dynamic;  // +0xa8: this frame's lit objects (list indices)
    std::vector<CSceneLight*> m_lights;
    CLightTree m_tree;
    int m_setIndex = 0;
    ZeroWorld* m_world = nullptr;  // the last UpdateLighting's (a light made on an object reads its matrix)
    struct Lod { float range = 0; int block = -1; };
    std::unordered_map<int, Lod> m_lod;  // CLODObjects and their +0xb0
    // Contiguous detail ranges per world block in the original visit order.
    struct Block { int root; size_t first, end; float range; int object = -1; };
    std::vector<Block> m_blocks;
    std::vector<int> m_detail;
    std::vector<std::pair<int, int>> m_litPrims;
    int m_worldRoot = -1;
};

}  // namespace fsw::game
