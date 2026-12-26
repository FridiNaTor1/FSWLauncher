#pragma once
// The 3D scene: the Zero object hierarchy, the scene manager's per-frame passes and XBVideo's draw path down to the
// VU1 programs, producing display-list draws.
//
// Original (FSW 2004 PS2):
//   CSceneManager::RenderAll 0x1a7750      SubmitLighting, Update, UpdateObjects (visibility of every scene object:
//                                          ZeroSphere::VisibilityTest 0x426e48 against the camera frustum, plus a
//                                          Havok ray cast to the sun for its sun colour), CLODObject::UpdateAll,
//                                          UpdateLights, SubmitObjects 0x1a75b0, Render_Xbox 0x1a83f0
//   ZeroObject (0x80): +0x0c parent, +0x10 child, +0x14 sibling, +0x18 ZeroMesh, +0x1c flags (bit 1 hidden, bits 0
//                     and 3 culled), +0x20 local matrix, +0x60..+0x6c bounding dimensions / radius, +0x70 world
//                     matrix (lazy: ZeroObject::UpdateWorldMatrix 0x428a00, world = local x parent's world)
//   ZeroObject::Render 0x429d08            the mesh's primitives (ZeroMesh::Render -> ZeroVideo::Submit 0x431810 per
//                                          ZeroRenderDescriptor) then the children
//   ZeroVideo::Submit                      the material's GetRenderPriority 0x40c160 gives the bucket (video+0x49ec,
//                                          ten of them) and the sort key; the item keeps the object, the primitive
//                                          and the lighting set (the descriptor's when >= 3, else the object's)
//   CSceneManager::Render_Xbox             buckets 9, 0 (gfx mode 3), [shadows: bucket 2 in gfx mode 5 + STENCIL],
//                                          1 (gfx mode 4), 8 sorted (mode 0), 4 sorted / 5 (mode 4), FSBLOOM / FSBLUR,
//                                          effects, 6 sorted / 7 sorted (mode 0); bucket 3 (unlit, the sky's) is not
//                                          drawn here
//   XBVideo::RenderBucket 0x405ec0         ZeroBucket::Sort 0x42c038 (quick sort + insertion sort, ascending key)
//   XBVideo::RenderItem 0x406148 -> Update 0x404fd0 -> InternalUpdate 0x4051a0 -> RenderPrimitive 0x4091f8 ->
//   MMI::SHADER::Render -> MMI::MESH::Draw 0x4e12a0 -> FUN_004e0ea8 (the per-mesh parameters) -> the mesh program:
//                                          here one mesh draw per pass (render/display_list.h DrawKind::Mesh) with
//                                          the shading parameters (scene/mesh_shading.h has the programs' math)
//
// The game side (level loader, game objects) builds the scene through this API: nodes and meshes from an importer
// (fsw/import/ps2/scene_pak for the PS2 paks), objects registered with AddObject as CSceneManager::AddSceneObject
// does, their lighting set, the camera, the lights; then Render each frame. The scene holds only the engine's own
// forms (scene/mesh_data.h meshes, render-state materials, textures in the render store).
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "render/display_list.h"
#include "render/fs_effects.h"
#include "render/frame_layout.h"
#include "scene/anim.h"
#include "scene/light_manager.h"
#include "scene/material.h"
#include "scene/mesh_data.h"
#include "scene/occlusion.h"
#include "scene/pass_state.h"
#include "scene/shadow_floor.h"
#include "scene/shadow_volume.h"
#include "scene/shared_vector.h"
#include "scene/viewport.h"

namespace fsw::scene {

// A texture the renderer can bind (XBSurface's LAYER: the image and how the material samples it)
struct SceneTexture {
    // Each imported surface owns a store entry, including the level lightmap.
    SceneTexture() = default;
    ~SceneTexture();
    SceneTexture(SceneTexture&& other) noexcept;
    SceneTexture& operator=(SceneTexture&& other) noexcept;

    render::TextureId id = 0;
    int width = 0, height = 0;
    TextureSampling sampling;
};

// ZeroRenderDescriptor + XBRenderCookie + XBVertexBuffer: one drawable of a mesh, in the engine's form
enum class PrimitiveKind : uint8_t {
    None,          // nothing to draw (the importer could not read it: `error`)
    Static,        // geometry in model space
    Skinned,       // geometry in bind space, drawn through the node's skin matrices (ZeroSkinMesh)
    ShadowVolume,  // a skinned shadow volume (DrawSkinnedShadowVol): `shadow`, drawn into the stencil count
    Immediate,     // RenderXBoxMesh 0x4065a8's immediate path (XBRenderCookie +0xc set): `xbox`, a triangle list
};

struct XBoxMesh;
// The records below keep what a walk over the visible trees reads in their first 32 bytes, one cache line of the Vita:
// its cores wait about 270 ns for each line that is not in the cache (notes/VITA.md, What the memory costs).
struct alignas(32) Primitive {
    int material = -1;
    PrimitiveKind kind = PrimitiveKind::None;
    // ZeroRenderDescriptor+0x14 bits 17..30: 3 and above = the primitive's own lighting set (UpdateLights gives one to
    // static geometry a light reaches); ZeroVideo::Submit sets it back to 1 after each submission
    uint16_t lighting = 1;
    uint32_t descFlags = 0;           // ZeroRenderDescriptor+0xc (bit 0 ortho)
    std::shared_ptr<const MeshGeometry> geometry;
    std::shared_ptr<const MeshColours> colours;  // the mesh's own colours or the instance's colour stream
    std::shared_ptr<const ShadowVolumeGeometry> shadow;  // kind ShadowVolume
    std::shared_ptr<const XBoxMesh> xbox;                // kind Immediate
    std::string error;                // kind None
};

struct alignas(32) Mesh {
    uint32_t flags = 0;  // ZeroMesh+0x1c (bit 0: shadow volume mesh -> bucket 2)
    std::vector<Primitive> prims;
    // ZeroSkinMesh (0x30): +0x20 bone list (in the pak: the bones' depth-first indices from the root of the mesh's
    // object, ZeroSkinMesh::PostProcess), +0x24 count, +0x28 the bind matrices (mesh world x inverse bone world)
    bool skin = false;
    // a ZeroPaletteMesh (the PC importer's SkinMeshPC; bind = identity): RenderSetup 0x104023c0 gives a hidden palette
    // object (SkinMatrices: flag 2 on it or above it) the null matrix, so its part of the mesh is not drawn
    bool palette = false;
    std::vector<int> boneIndex;
    SharedVector<Mat4> bind;
};

struct alignas(32) Node {
    int parent = -1, child = -1, sibling = -1;
    int mesh = -1;
    uint32_t flags = 0;  // ZeroObject+0x1c: 2 hidden, 9 culled
    int distantNode = -1;
    float detailAlpha = 1;  // refreshed for each view before submission
    // a prop only the PC release's copy of the level has (fsw/game/pc_art.h): 1 scenery (drawn with Scene::pcProps),
    // 2 a gameplay prop the port's PS2 gameplay tables lack (never drawn)
    uint8_t pcOnly = 0;
    bool distantOnly = false;
    bool dirty = true;  // World() resolves `world`
    Mat4 local;
    Mat4 world;
    // a ZeroSkinMesh instance: its bone objects (node indices; Scene::BindSkin from the mesh's boneIndex) and, when
    // given (a capture of ZeroSkinMesh+0x2c), the skin matrices themselves
    SharedVector<int> bones;
    std::vector<Mat4> skinMatrices;
    uint32_t nameCrc = 0;
    float dims[3] = {0, 0, 0}, radius = 0;  // +0x60..+0x6c
    // the importer's object table (fsw BuildScene: 0 ZeroObject, 1 CGameObject 0xa0, 2 its 0xc0 kind, 3 CWindows, 4
    // CCSGLoc, 5 CCSGObject; a clone keeps its source's, as the class's copy constructor does) and, for tables 1..5,
    // CGameObject +0x90 / +0x92 (health, maximum)
    int16_t health = 0, maxHealth = 0;
    uint8_t objectTable = 0;
};

struct SceneMaterial {
    Material m;
    int surfaces[4] = {-1, -1, -1, -1};  // XBSurface indices (+0x44..) -> Scene::textures
    int surfaceCount = 0;
    render::TextureCombine combine = render::TextureCombine::Standard;
    bool fixedPipeline = false;   // no XBShader (the sky's custom materials): ChooseFixedShader
    // An "evm_" material's environment map (XBVideo::ConstructMaterial 0x403cc0 makes it an XBEnvMaterial; the
    // importers set it to the material's second surface, which both releases' paks give, e.g. EVM_texture_6_1): the
    // PC build draws base x environment at the reflection on top (FSW.dll PSH_T1_*_Env); the PS2 build draws nothing
    // of it. -1: none. Used when Scene::windowReflections is on.
    int envSurface = -1;
    bool particle = false;  // CParticleManager's: the PC draws them with programs of their own (RenderImmediatePolygons)
};

// video+0x1e0 + i * 0x24: one lighting set (ZeroVideo::SubmitLighting / CSceneManager::UpdateLights)
struct LightingSet {
    int count = 0;  // point lights
    Vec3 pointPos[4], pointColour[4];
    Vec3 sun;       // the sun colour this set sees (+0x14)
};

// LitObject (CSceneManager +0xa0 list): a root the scene manager culls and submits
struct SceneObject {
    int node = -1;
    Vec3 sunColour;          // +0x30
    uint16_t lighting = 0;   // +0x44
    bool active = true;
    bool visible = false;
    bool alwaysVisible = false;  // LitObject flag 0x10: no sphere test
    // the object's own Render (vtable 13) as the game sets it per frame: drawn at all (CHuman::Render 0x10a410: only
    // with alpha above 0) and the colour it puts into ZeroVideo +0x124 around ZeroObject::Render (0xAARRGGBB as
    // bytes r g b a; CHuman: alpha x 255 in the alpha byte below alpha 1), which ZeroVideo::Submit stores in each
    // item and XBVideo::InternalUpdate multiplies into the material colour
    bool drawn = true;
    uint32_t colour = 0xffffffffu;
};

struct RenderStats {
    // kicks: mesh draws (one per pass); failures: primitives without geometry (importer errors); skinnedSkipped:
    // skinned shadow volumes not drawn (a bone index past the skin matrices); unportedProgram: shaders whose VU1
    // program is not ported (stencil); shadowVolumes: volumes drawn into the stencil shadows' count
    int objects = 0, visibleObjects = 0, items = 0, kicks = 0, failures = 0, skinnedSkipped = 0, unportedProgram = 0;
    int shadowVolumes = 0;
    int skinned = 0, skinnedVertices = 0;
    int perBucket[10] = {};
    uint32_t triangles = 0;
    std::string firstError;
};

// A vertex of PS2VertexRecord (the immediate path's position / colour / UV arrays): a world position, the colour
// word 0xAARRGGBB (bytes 0..255) and the texture coordinates
struct ImmediateVertex {
    Vec3 pos;
    uint32_t colour = 0xffffffffu;
    float u = 0, v = 0;
};

// A mesh RenderXBoxMesh draws itself (the XB vertex buffers the importer does not turn into VIF packets: the vehicle
// windows' panes): the vertices in model space with RenderXBoxMesh's colour (0xffffffff without a diffuse stream,
// times the specular stream's bytes / 255) and first texture coordinates; `indices` the descriptor's (+0x18 count;
// none: the vertices in order). `type` is the descriptor's primitive type (+0x10: 4 triangle list, 5 strip).
struct XBoxMesh {
    std::vector<ImmediateVertex> vertices;
    std::vector<uint16_t> indices;
    uint32_t type = 4;
};

// Skinned shadow volumes as indexed draws (each projected endpoint once). The same triangles; off = the expanded
// corner lists as before (an A/B switch: [display] indexed_shadows=0 on the Vita, FSW_INDEXED_SHADOWS=0 elsewhere).
inline bool indexedShadowVolumes = [] {
    const char* value = std::getenv("FSW_INDEXED_SHADOWS");
    return !value || *value != '0';
}();

// Vita frozen views: copy the submitted nodes and meshes while the world builder still finishes the previous view
// (Scene::Snapshot::stage) instead of after joining it ([vita] stage_freeze, default on; the same copies).
inline bool stageFreeze = true;

// A tick that is not shown runs only the parts of Render that the simulation reads back: the callbacks' randoms, timers
// and view tests. No culling, submission or light sets ([vita] undrawn_upkeep, default on there).
inline bool undrawnUpkeep = false;
// Soldiers outside the view keep the simulation's pose in a picture ([vita] pose_in_view, default on there).
inline bool poseInView = false;

// A frozen view first draws the level's solid meshes into a small depth buffer and leaves out what is behind them
// (scene/occlusion.h). The picture stays the same. [vita] occlusion_buffer, default on there; elsewhere for tests.
inline bool occlusionBuffer = [] {
    const char* value = std::getenv("FSW_OCCLUSION_BUFFER");
    return value && *value == '1';
}();

// The boxes that the level's occluder records put into its buildings hide draws too, in the same depth buffer.
inline bool occludeRigidMeshes = false;

// The box around a skin in its current pose (MeshGeometry::reach). False when nothing is known about it.
bool SkinBox(const std::vector<Node>& nodes, const Node& node, const Mesh& mesh, const MeshGeometry& geometry,
             OcclusionBuffer::Box* box);
// The same from how far the points are from each bone. `shared`: its parts have triangles in common.
bool SkinBox(const std::vector<Node>& nodes, const Node& node, const std::vector<float>& reach, bool shared,
             OcclusionBuffer::Box* box);

class Scene {
public:
    Scene();
    ~Scene();
    std::vector<Node> nodes;
    std::vector<Mesh> meshes;
    std::vector<SceneMaterial> materials;
    std::vector<SceneTexture> textures;  // per XBSurface
    std::vector<uint32_t> surfaceNames;  // per XBSurface: its name ID (ZeroSurface +4)
    SceneTexture lightmap;               // DISPLAY::SetLightmapTexture (the level's .lm)
    std::vector<SceneObject> objects;
    std::vector<LightingSet> lightingSets;  // index 0 / 1: the defaults

    // XBVideo::SetAmbient 0x404ad0 / SetSun 0x404be0 (g_PS2ambientColor, the sun light's direction)
    Vec3 ambient{0.25f, 0.25f, 0.25f};
    Vec3 sunDirection{0, -1, 0};
    Vec3 sun2xColour{1, 1, 1};  // g_PS2sun2xColor: the sun colour x 2, DecalTL's first layer colour
    uint32_t renderFlags = 0xffff;  // CSceneManager+0x14
    // DISPLAY+0x88 (MMI::DISPLAY::UpdateHardwareSettings 0x4e24c0 writes VU row 1 = (0, ~f & 1, f >> 1 & 1, 0): the
    // mesh programs' light-only / additive colour combine; bit 4: fog): the value at the start of the frame (0x101 at
    // vsync in the savestates); XBVideo::InternalUpdate changes bit 1 per material as it draws (RenderItem). With bit
    // 1 set (lighting mode 2) the per-instance colour streams are light added to the vertex lighting.
    uint32_t displayFlags = 0x17;
    // the attenuation the four g_PS2pointLight / g_PS2point2xLight lights were created with (LIGHT +0x44..+0x4c)
    // (XBVideo's InitViewport makes them with LIGHTMANAGER::AddOmni(..., 0, 2, 0))
    float pointAtten[3] = {0.0f, 2.0f, 0.0f};
    float farPlane = 160.0f;        // g_PS2farPlane (the culling frustum's far distance)
    // High refresh presentation (render/pose_blend.h): the game's camera cut count, recorded with the camera of the
    // draws (a change snaps the frames between ticks to the newest)
    uint32_t cameraCuts = 0;
    // How far the view may turn after this frame is made (radians to each side, up and down): culling keeps what that
    // brings into the picture
    float turnMargin = 0, tiltMargin = 0;
    const Mat4& ListView() const { return m_vp.view; }
    // The camera the 3D draws are made with now, in `list` (DisplayList::useCamera)
    uint16_t ListCamera(render::DisplayList& list) const {
        return list.useCamera(m_number, m_vp.view.m, m_vp.proj.m, cameraCuts);
    }
    // The fog XBVideo keeps: SetPS2RenderState 0x15 g_FogColor (0xAARRGGBB), 0x17 g_FogStart, 0x18 g_FogEnd, 0x19
    // g_FogDensity (the sky's Build_Sky sets them); `denser`: g_TrainingLevel or g_ParticleStorm (RenderViewport takes
    // 1.6 x the density). `enable`: g_FogEnable (state 0x14, the last drawn material's fog state); `viewportFog` /
    // `linear`: the VIEWPORT's flag 0x10 and SetFogLinear's values (+0x164 / +0x168). The last three carry from draw
    // to draw and frame to frame as the original's globals (a capture can set them).
    struct Fog {
        uint32_t colour = 0;
        float start = 0, end = 0, density = 0;
        bool denser = false;
        bool enable = false, viewportFog = false;
        float linear[2] = {0, 0};
    } fog;
    std::vector<OcclusionBuffer::Box> drawOccluders;  // for this view's depth buffer only, never gameplay visibility
    bool cull = true;               // false: every active object counts as visible (comparisons with a capture)
    float cameraFov = 1.3962634f;   // ZeroCamera+0xa0 (horizontal)
    float cameraAspect = 4.0f / 3.0f;
    // The full-screen effects Render_Xbox draws after bucket 5 (render/fs_effects.h): FSBLOOM (MMI::gBloomEffect,
    // Create flags 1; g_Intensity / g_Brightness from the sky dome's build, g_IntensityScale from its DomeInfo: zero
    // until a sky sets them, which makes the final add 0) and FSBLUR (MMI::gDepthOfField, flags 3, shift 2,
    // Z 0x7ffff: Create(target, Z buffer, 2, 0x7ffff, 3)). flags 0 turns one off.
    render::BloomParams bloom;
    render::BlurParams blur;
    // The stencil shadows (bucket 2 between buckets 0 and 1): XBVideo+0x141, which ZeroVideo's constructor sets (and
    // nothing clears); g_ParticleStorm 0x70fd94 darkens them less (STENCIL::Draw's alpha 0x20 instead of 0x3c)
    bool shadows = true;
    // QoL options (fsw/game/pc_options.h; the defaults are the original): `levelFog` false gives RenderViewport's fog
    // row no fog (the level's linear fog off; the fog of war and the full-screen effects stay); `bloomEnabled` false
    // skips FSBLOOM (the PC version's Bloom off: CScreenBloom disabled)
    bool levelFog = true;
    bool bloomEnabled = true;
    bool ps2Picture = false;
    bool dynamicLights = true;
    // QoL "PC art" (fsw/game/pc_options.h): the PC build's environment-mapped windows (SceneMaterial::envSurface)
    bool windowReflections = false;
    bool pcProps = true;  // the PC-only scenery (Node::pcOnly 1)
    // g_ParticleStorm 0x70fd94 (CParticleStorm::enable): RenderViewport's fog density x 1.6 (as `fog.denser`) and
    // STENCIL::Draw's alpha 0x20
    bool particleStorm = false;
    // ZeroVideo +0x5a60: the Z write UpdateTweakAlpha 0x432198 gives an item drawn with colour alpha below 255 on an
    // opaque material (1 from ZeroVideo's constructor; CParticleStorm::enable(true) sets 0 and nothing sets it back)
    bool tweakZWrite = true;

    // CSceneManager::AddSceneObject 0x1a7960
    int AddObject(int node, uint16_t lighting = 0);
    void SetLocal(int node, const Mat4& m);
    // How often World has resolved the node: the same number, the same matrix
    uint32_t WorldVersion(int node) const {
        return size_t(node) < m_worldVersions.size() ? m_worldVersions[size_t(node)] : 0;
    }
    void ApplyPose(const std::vector<int>& bones, const std::vector<BonePose>& pose);
    // Once the meshes are loaded and nothing names a vertex by its number any more: vertices that a mesh repeats become one,
    // so that the vertex program runs once for all the triangles around it. Triangles and their order stay.
    void JoinVertices();
    void ClearNodes() {
        nodes.clear();
        m_boneSlots.clear();
        m_boneLocals.clear();
        m_trackLights = false;
        m_pendingLights.clear();
        m_indexedMeshes = 0;
        m_snapshot.reset(), m_spare.reset(), m_occluders.reset();
        m_floored.clear(), m_floor = std::make_shared<ShadowFloor>();
        m_number.renew(), m_panes.clear();
        TablesChanged();
    }
    // By what the display lists know the scene (PoseId::scene, ViewCamera::scene): as long as its nodes are the same ones
    uint32_t Number() const { return m_number; }
    // The node, with what hangs on it, is another thing from here on: one from a pool, whose last one has gone
    // (DisplayList::forget)
    void Forget(int node);
    // Once the mission is loaded: room for the nodes that play adds (birds, dropped weapons). Otherwise the first of
    // them moves the whole table, and then the two frozen copies': about 25 ms each on the Vita.
    void ReserveNodes(size_t more);
    // Opt in after loading the mission. Meshes can be appended. Assign
    // subsequent per-primitive overrides through SetPrimitiveLight.
    void TrackPrimitiveLights();
    void SetPrimitiveLight(size_t mesh, size_t prim, uint16_t set);
    // ZeroSkinMesh::PostProcess for an instance: the bone objects by their depth-first index from the root of
    // `node`'s tree (ZeroBaseNode::GetRoot + EnumDepthFirst<CBCollect>). False when an index is outside the tree.
    bool BindSkin(int node);
    // ZeroBaseNode::Find 0x4273b0: the node named `crc` in post order from `node`'s deepest first child (GetFirst /
    // GetNext), -1 if none
    int FindNode(int node, uint32_t crc) const;
    // ZeroMesh::FindTexture 0x427f48: true when one of the mesh's materials has a surface named `nameCrc`
    bool MeshHasTexture(int mesh, uint32_t nameCrc) const;
    // ZeroObject::ReplaceTexture 0x429f20 over `node`'s tree: in every mesh with a surface named `nameCrc`, that
    // surface becomes `surface` (an XBSurface index). Copy on write as in the original: a mesh used by another node
    // is cloned first (ZeroMesh vtable +0x44, AttachObject), a material used elsewhere too (ZeroMesh::ReplaceTexture
    // 0x427e18: material vtable +0xc, ReplaceMaterial), so only this object's drawing changes (ZeroMaterial::
    // ReplaceTexture 0x42fee8 rebuilds the texture group with the new surface).
    void ReplaceTexture(int node, uint32_t nameCrc, int surface);
    // ZeroSkinMesh::Render: the skin matrices of a skinned node (bind x bone world, or the given ones)
    void SkinMatrices(int node, std::vector<Mat4>* out);
    const Mat4& World(int node);
    void SetCamera(const ZeroCameraView& cam);
    const ViewportState& Viewport() const { return m_vp; }
    const ZeroCameraView& Camera() const { return m_cam; }

    // One frame: culling, submission, the buckets in Render_Xbox's order, into `list`.
    void Render(render::DisplayList& list, const render::FrameLayout& layout, RenderStats* stats, bool draw = true);
    // Opt in for one presented, single-view frame. Game callbacks must
    // submit immediate polygons, lines or points only (mission effects).
    // Minimum visible object count to justify capture. Negative disables it.
    int deferWorldFrom = -1;
    bool Drawing() const { return m_drawing; }

    // What the game submits before CSceneManager::RenderAll's own objects (CParticleManager::Render and the other
    // managers' Render calls in ProcessGame): called by Render after the buckets are cleared, before the scene
    // objects are submitted
    std::function<void()> preSubmit;
    // CSceneManager::RenderAll's lighting between UpdateObjects' culling and SubmitObjects (the rest of UpdateObjects
    // and UpdateLights): sets each object's `lighting`, the lighting sets and primitives' own sets from `visible`
    std::function<void()> updateLighting;
    // CEffectsManager::Render: Render_Xbox's call between FSBLUR and bucket 6
    std::function<void(render::DisplayList&, RenderStats*)> drawEffects;
    // ZeroVideo::SubmitCallback 0x431a68: an object whose RenderSetup draws it (XBVideo::RenderItem calls it) put into
    // a bucket with the given sort key
    using DrawCallback = std::function<void(render::DisplayList&, RenderStats*)>;
    void SubmitCallback(int bucket, uint32_t key, DrawCallback cb);
    // The depth sort key of bucket 6 (GetRenderPriority / CParticleEffect::Render): clamp(1 - z / w, 0, 0.9999) x
    // 2^31 in the Zero camera projection. Only materials take the absolute value of w.
    uint32_t DepthKey(const Vec3& worldPos, bool particle = false) const;
    // ZeroObject::RenderDynamic 0x429df8 (ZeroMesh::RenderDynamic 0x427fe8: the mesh on ZeroVideo's temporary object
    // with the given world matrix, ZeroMesh::Render -> ZeroVideo::Submit per primitive) for a submission during the
    // frame (preSubmit): `node`'s primitives with `world`, then its children with their local matrix x `world`; hidden
    // or culled (flags 2 / 9) objects are skipped. `colour` = ZeroVideo +0x124, `lighting` = +0x49e0 (the lighting set
    // of primitives below 3). `which`: PoseId::which (0: it stands still, or nobody needs to know it again).
    void SubmitDynamic(int node, const Mat4& world, uint32_t colour, uint16_t lighting, uint32_t which = 0);
    // PrepareBoundList for ordinary scene bounds.
    bool BoundVisible(const Vec3& centre, float radius) const;
    // Radius-only test for effects. Scene objects use BoxVisible with their world transform.
    bool SphereVisible(const Vec3& centre, float radius) const;
    bool AxisAlignedBoxVisible(const Vec3& centre, const Vec3& halfExtent) const;
    bool BoxVisible(const Mat4& world, const Vec3& halfExtent) const;
    // UpdateObjects' cull test of one entry of `objects` against the current camera
    bool ObjectVisible(const SceneObject& o) {
        return o.active && o.node >= 0 && size_t(o.node) < nodes.size() && (!cull || o.alwaysVisible || Visible(o));
    }
    // A material made at run time (XBVideo::CreateMaterial with a ZeroMaterialDesc): its index in `materials`
    int AddMaterial(const SceneMaterial& m);
    // To be called after any other change to `materials`, `textures` or the primitives in `meshes` once the scene has
    // been drawn, except for new entries, a primitive's lighting set and the contents of dynamic geometry: the
    // submission and the frozen views read an entry again only at its first use or after such a change.
    void TablesChanged() { ++m_tables; }
    // PS2VertexRecord::Render of a quad list (type 7) with world matrix identity: XBVideo::Update for the material,
    // MMI::RenderUsingMaterialStart (its first layer's texture and blend type) and MMI::RenderQuadList (triangles 0 1 2
    // and 1 2 3 of every four vertices; the colours x the layer colour x MMI::gColorStack x 128 / 255; fog from the
    // viewport's linear fog row when DISPLAY+0x88 bit 4 and the viewport's fog flag are set). `colour`: ZeroVideo
    // +0x124 at the draw (CParticleEffect::RenderSetup sets 0xffffffff).
    void RenderQuadList(int material, const ImmediateVertex* v, size_t count, render::DisplayList& list,
                        RenderStats* stats, uint32_t colour = 0xffffffffu);
    // Four corners and a centre per fan. UVs are offsets from the projected screen position.
    void RenderRefraction(const ImmediateVertex* v, size_t count, render::DisplayList& list, RenderStats* stats);
    void RenderTriList(int material, const ImmediateVertex* v, size_t count, render::DisplayList& list,
                       RenderStats* stats, uint32_t colour = 0xffffffffu);
    // WorldCLine 0x42ed48: a line list (PS2VertexRecord type 3) in world space with ZeroLine's "LineMtl" (state
    // group 0x70 over SRCBLEND 5 / DESTBLEND 6: alpha blended, Z tested, no fog) or "LineNoZMtl" (0xf0: no Z
    // write) drawn by MMI::RenderLineList 0x3dd7b8 (the colour word's bytes 2 1 0 as R G B, its alpha x 128 / 255).
    // The GS draws a line one frame pixel thick; at the output's resolution each segment is a quad one frame row
    // (FrameLayout::scaleY output pixels, at least one) wide, so it keeps the original's thickness on screen
    void RenderLineList(const ImmediateVertex* v, size_t count, bool noZ, render::DisplayList& list, RenderStats* stats);
    // A point list in world space (FSW.dll CFly::RenderAll 0x101d15f0: one vertex per fly, position + colour word,
    // drawn with a 0xf0 state group: alpha blended, Z tested, no Z write, no fog). The PC draws D3D points one screen
    // pixel wide; here each point is a square one frame row wide (RenderLineList's line width), so it keeps its size
    // on screen at any output resolution. The colour word's alpha x 128 / 255 as for lines.
    void RenderPointList(const ImmediateVertex* v, size_t count, render::DisplayList& list, RenderStats* stats);
    // PS2VertexRecord::Render of a vertex-coloured triangle strip (type 5) in world space (SetMatrices(identity)) with
    // a material made of ZeroStateGroup::Create(b5c, base) and the vertex colour texture stage: untextured, the colour
    // word's bytes 2 1 0 as R G B, its alpha x 128 / 255 (CLaserAim's "LaserMat")
    void RenderColourStrip(const ImmediateVertex* v, size_t count, uint8_t b5c, const StatePair* base, int baseCount,
                           render::DisplayList& list, RenderStats* stats);

    // Render_Xbox's first step (before bucket 9): the game's Draw_Sky (fsw/sky), with gfx mode 0. Draws through
    // RenderNow; empty: no sky.
    std::function<void(render::DisplayList&, RenderStats*)> drawSky;
    // ZeroObject::Render(4) 0x429d08 -> ZeroMesh::Render's flag 4 (SetMatrices + RenderNow 0x428118 -> XBVideo::Render
    // 0x406410): the node's primitives drawn at once, in order, then its children; not culled, no bucket. `colourMask`
    // (MMI::DISPLAY::SetFrameBufferWriteMask: 0xf all, 0x7 RGB without alpha) applies to every pass. `texMatrix`
    // (optional, two 4 x 4 row matrices, the layers' texture matrices: MMI::gTextureStack + PS2_DownloadMiscVectors)
    // replaces the identity texture transforms. `colour` is the modulation as 0xAARRGGBB. `which`: PoseId::which, for a
    // node that is drawn at several places. `lighting`: the lighting set of primitives below 3 (LightingOf a man for what he wears).
    void RenderNow(int node, render::DisplayList& list, RenderStats* stats, uint8_t colourMask = 0xf,
                   const Mat4* texMatrix = nullptr, uint32_t colour = 0xffffffffu, uint32_t which = 0, uint16_t lighting = 0);
    // The set that the object at `node` had when its light was last looked at, 0 (the shade's) without one
    uint16_t LightingOf(int node) const;
    // CFogOfWar::renderVolumes 0x2bb838 (fsw/effects/fog_of_war): ZBufferInvert, STENCIL::Activate (the count cleared
    // to 15), the volumes (`corners`: a world-space triangle list, SetMatrices(identity)) drawn twice through
    // "FOWVolumeMtl" with the state groups +0x4c (cull 3, source blend 0xe: StencilInc, count + 1) and +0x50 (cull 2,
    // 0xf: StencilDec, count - 1), Z tested against the inverted buffer and not written, then STENCIL::Draw(
    // gStencilBuffer, 0xffffff, 0x80000000): FBMSK 0xffffff writes only the frame's alpha, the count's bit 4 read back
    // (TEXA AEM) modulating RGBAQ alpha 0x80 with no alpha test: alpha 0x80 where a volume covers the pixel, 0
    // everywhere else. Inside a volume = seen by a soldier.
    void FogOfWarVolumes(const std::vector<Vec3>& corners, render::DisplayList& list, RenderStats* st);
    // ZeroCamera::SetZoom with only the far distance changed (cam+0xb8): the projection the following draws use
    float CameraFar() const { return m_cam.farZ; }
    void SetCameraFar(float farZ);

private:
    struct Snapshot;
    std::shared_ptr<Snapshot> m_snapshot, m_spare;
    static std::shared_ptr<Snapshot> NewView(const Snapshot* other);
    void PrepareViews();
    Snapshot* m_capture = nullptr;
    bool m_recorder = false;
    // A recorder view's materials, textures and lightmap change only in
    // Snapshot::freeze and the HUD exchange. Both advance this counter
    // whenever any of them differs from the previous contents.
    uint64_t m_inputRevision = 0;
    uint64_t m_tables = 1;  // TablesChanged
    std::vector<uint32_t> m_worldVersions;
    void RenderWorld(render::DisplayList& list, const render::FrameLayout& layout, RenderStats* st);
    // Keep the hot per-node lookup separate from the transforms and skin
    // vectors. Cloned and imported nodes never carry another node's slot.
    struct BoneSlot {
        uint16_t index = 0;  // one-based, zero until first animated
        bool valid = false;
    };
    std::vector<BoneSlot> m_boneSlots;
    std::vector<BonePose> m_boneLocals;
    struct LightRef { size_t mesh, prim; };
    std::vector<LightRef> m_pendingLights;
    size_t m_indexedMeshes = 0;
    bool m_trackLights = false;
    void IndexPrimitiveLights();
    bool m_drawing = true;
    class Batches;
    std::shared_ptr<Batches> m_batches;
    bool m_frozenMeshes[10]{};  // a frozen view's buckets of only preparable meshes (Render)
    struct Item {
        uint32_t key;
        int node, mesh, prim;
        uint16_t lighting;
        bool drawable = false;          // Batches::canPrepare
        bool posed = false;             // not a rigid mesh: may need the node's skeleton
        bool lit = false;               // sets the light rows and flags that an unlit item takes over
        enum : uint8_t { Untested, Seen, Covered };
        uint8_t seen = Untested;        // against the depth buffer, when it was submitted
        uint32_t colour = 0xffffffffu;  // ZeroVideo +0x124 at the submission
        int callback = -1;              // SubmitCallback: index into m_callbacks
        int world = -1;                 // SubmitDynamic: index into m_dynWorld (else the node's world matrix)
    };
    render::Thing m_number;
    struct Placed { Mat4 world; uint32_t which = 0; };
    std::vector<Placed> m_dynWorld;
    const Mat4& ItemWorld(const Item& it) { return it.world >= 0 ? m_dynWorld[size_t(it.world)].world : World(it.node); }
    uint32_t m_which = 0;  // RenderNow's while it draws
    uint16_t m_lighting = 0;
    uint32_t ItemWhich(const Item& it) const { return it.world >= 0 ? m_dynWorld[size_t(it.world)].which : m_which; }
    using Buckets = std::vector<Item>[10];
    // A node of the visible trees that has a mesh, in the order ZeroObject::Render reaches them
    struct Visited {
        int node, mesh;
        uint32_t colour;
        uint16_t lighting;  // the object's set
        bool moved;         // its world matrix was resolved for this submission
        int own;            // the first of its primitives' own sets in the list of OwnLight, -1 none
    };
    struct OwnLight {
        uint32_t visited, prim;
        uint16_t set;
    };
    std::vector<Visited> m_visited;
    std::vector<OwnLight> m_ownLights, m_dynamicLights;  // of m_visited; of the node SubmitDynamic is at
    void TakeOwnLights(Visited& v, uint32_t index, std::vector<OwnLight>& own);
    void VisitObjects();
    // `before`: called with the bucket of every item, and whether it is lit
    template<class Before>
    void SubmitPrims(const Visited& v, uint32_t index, const std::vector<OwnLight>& own, const Placed* dynWorld, Before&& before);
    void SubmitVisited();
    static int GfxMode(int bucket);
    static bool SetsLights(const SceneMaterial& sm, int bucket);
    // The buckets that are drawn in the order of the submission; the others are sorted by Item::key first.
    static bool InOrder(int bucket) { return bucket == 9 || bucket == 0 || bucket == 1 || bucket == 5; }
    void SetKey(Item& it, int bucket, int material, int mode, const Mat4& world) const;
    // FSW_DEV_ASSETTRACE: the node's subtree meshes and their surfaces as used (engine/assets/trace.h)
    void TraceUse(int node);
    std::vector<DrawCallback> m_callbacks;
    void MarkDirty(int node);
    unsigned bucketLanes() const;
    struct Occluders;
    std::shared_ptr<Occluders> m_occluders;
    const std::vector<uint32_t>* m_copiedWorlds = nullptr;  // a frozen view's versions (Snapshot::Held::worlds)
    void CullByDepth();
    // The last lit primitive of a bucket that was left out while the next unlit one may still need it
    struct LastLit {
        uint32_t visited = 0, prim = 0;
        uint16_t set = 0;
        bool open = false;
    };
    void SubmitSeen();
    bool Hidden(const Item& it);
    void DropHidden(std::vector<Item>& items);
    void RenderBucket(int bucket, bool sort, render::DisplayList& list, RenderStats* st);
    struct Prepared;
    void PrepareItem(const Item& it, int gfxMode, Prepared& out, size_t slot = size_t(-1));
    void RenderItem(const Item& it, int gfxMode, render::DisplayList& list, RenderStats* st, bool batch = false,
                    Prepared* prepared = nullptr);
    void RenderShadowItem(const Item& it, render::DisplayList& list, RenderStats* st);
    void StencilShadows(render::DisplayList& list, RenderStats* st);
    void RenderImmediatePolygons(int material, const ImmediateVertex* v, size_t count, bool quads,
                                 render::DisplayList& list, RenderStats* st, uint32_t colour);
    void RenderNowNode(int node, render::DisplayList& list, RenderStats* st, uint32_t colour);
    uint8_t m_colourMask = 0xf;         // RenderNow's write mask while it draws
    std::vector<ImmediateVertex> m_xboxWorld;  // RenderItem: an Immediate primitive's triangles in world space
    std::unordered_map<uint64_t, uint32_t> m_panes;  // by node and primitive, which thing each window pane is (render::newThing)
    const Mat4* m_texMatrix = nullptr;  // RenderNow's texture matrices while it draws
    bool Visible(const SceneObject& o);
    bool VisibleSphere(const Vec3& centre, float r, float hExtend) const;
    bool InsideSidePlanes(const Vec3& cameraPoint, float radius, float hExtend) const;

    ZeroCameraView m_cam;
    Mat4 m_viewProj;
    ViewportState m_vp;
    Buckets m_buckets;
    std::vector<Item> m_sorted;
    std::vector<uint32_t> m_keys;
    std::vector<int> m_order;
    struct ShadowJob {
        int node, prim;
        std::shared_ptr<const ShadowVolumeGeometry> geometry;
        std::shared_ptr<const ShadowFloor> floor;
        Vec3 light;
        Mat4 view;
        render::DrawState pass[2];
        std::vector<Mat4> matrices;
        std::vector<render::Vertex> vertices;  // indexed: the endpoints; otherwise the triangle corners
        std::vector<uint16_t> corners;          // indexed: per triangle corner its endpoint
        std::vector<render::VolumeStream::Row> rows;  // GXM extrusion
        bool valid, indexed;
        Vec3 box[2];  // the lowest and the highest corner of the whole volume
        render::LightColumn column;
        bool sided;   // `column` is known
        void build(const Mat4& projection);
    };
    std::vector<ShadowJob> m_jobs;
    size_t m_pending = 0;
    void FlushShadows(render::DisplayList& list, RenderStats* st);
    // What the shadows fall on (render::shortVolumes): each mesh is noted once, and again when it has moved
    struct Floored { int mesh = -1; uint32_t version = 0; };
    std::vector<Floored> m_floored;  // per node
    std::shared_ptr<ShadowFloor> m_floor = std::make_shared<ShadowFloor>();  // (a list of draws outlives its level)
    bool m_floorKnown = false;       // all that this picture's shadows fall on is noted
    void FindFloor();
    LightManager m_lm;
    Light m_sun2x, m_point[4], m_point2x[4];
    float m_hExtend = 1.0f;
    float CullWide() const;  // the culled view's width and height over the picture's own (turnMargin)
    float CullHigh() const;
    float m_scaleX = 1.0f;     // output pixels per frame column (FrameLayout::scaleX)
    float m_rowPixels = 1.0f;  // output pixels per frame row (FrameLayout::scaleY): RenderLineList's line width
    uint32_t m_displayFlags = 0;  // DISPLAY+0x88 as the frame's materials change it
    // XBVideo+0x66a8 (SetProjMatrix / SetViewMatrix): the next XBVideo::Update runs SetDirtyTransforms ->
    // RenderViewport (the fog row with the g_FogEnable of that moment)
    bool m_dirtyTransforms = true;
    void RenderViewport();
    // Render_Xbox's lock on render state 0x14 (XBVideo+0x4bf5 bit 0 with SetRenderState(0x14, 1): the materials'
    // state groups cannot change it): fog on for buckets 9 / 0, 1 / 8 / 4 / 5 and the effects with buckets 6 / 7, unlocked
    // after each group; -1: not locked
    int m_fogLock = -1;
    void LockFog();
    // Render_Xbox's lock on render state 7 (XBVideo+0x4af1 bit 0 with SetRenderState(7, 0), before FSBLOOM, unlocked
    // at its end): no Z write for buckets 6 / 7, whatever the material or UpdateTweakAlpha 0x432198 wants (a faded
    // human hides nothing behind it); -1: not locked. Read by the mesh item paths (PrepareItem / RenderItem)
    int m_zWriteLock = -1;
    bool ItemZWrite(bool tweakAlpha, const Material& m) const {
        return m_zWriteLock >= 0 ? m_zWriteLock != 0 : tweakAlpha ? tweakZWrite : m.states[RS_ZWRITE] != 0;
    }
    LightRows m_lightRows;        // what the last light upload left (an unlit upload keeps the rest)
};

// ZeroBucket::Sort (QuickSort 0x42bd18 for more than five items, then InsertSort 0x42bf20): ascending by key, in
// the original's order for equal keys. Exposed for tests.
void BucketSort(std::vector<uint32_t>& keys, std::vector<int>& order);

}  // namespace fsw::scene
