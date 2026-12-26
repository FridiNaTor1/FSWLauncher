#pragma once
// The renderer core's frame: what the original draws between DISPLAY::BeginFrame 0x3dd0b0 and DISPLAY::EndFrame
// 0x3dd328, kept as a display list of native draws (render/draw_state.h state + vertices, or a mesh of the MeshStore
// with its shading parameters) that the platform backend (engine/platform/vk_gs) replays on the native target, and
// the texture / mesh stores the draws read.
//
// Frame structure (DISPLAY::BeginFrame): every frame starts with the whole 640 x 448 frame as scissor, depth test
// "always" with the depth buffer cleared to the farthest value, colour clamping, the frame's dither matrix for the
// 16-bit output (display_remap.h). EndFrame hands the frame to the display (RGBREMAP::DoRemap: the 32-bit frame into
// the dithered 16-bit display); the shown frame stays on screen until the next EndFrame.
//
// Coordinates: vertices are in frame pixels (0..640, 0..448), Z normalised to [0, 1] (larger = nearer), colours as
// 8-bit values with 0x80 = 1.0 for alpha, texture coordinates S, T, Q (U = S / Q in [0, 1] of the texture). `Anchor`
// says how the backend maps x, y to the output (frame_layout.h): the 4:3 frame mapping, or a HUD edge anchor.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "render/display_remap.h"
#include "render/draw_state.h"
#include "render/eye_step.h"
#include "render/frame_layout.h"
#include "render/fs_effects.h"
#include "render/mesh_uniforms.h"
#include "render/stereo.h"
#include "render/thing.h"
#include "render/volume_stream.h"
#include "scene/scene_math.h"

namespace fsw::scene {
class OcclusionLevel;
class ShadowFloor;
struct ShadowVolumeGeometry;
}

namespace fsw::render {

struct Vertex {
    float x = 0, y = 0, z = 0;
    uint8_t r = 0x80, g = 0x80, b = 0x80, a = 0x80;
    float s = 0, t = 0, q = 1;
    uint8_t fog = 0xff;  // fog factor: 0xff = no fog, 0 = the fog colour
    // homogeneous position: x / y / z multiplied by w (the backend divides after clipping); 2D vertices: 1
    float w = 1.0f;
};

enum class Topology : uint8_t { Triangles, Lines };

using TextureId = uint32_t;  // 0 = none
// A read-only snapshot of this view at its first refractive draw. ST holds a displacement in view units.
inline constexpr TextureId kSceneColour = UINT32_MAX;
using MeshBufferId = uint32_t;  // 0 = none (MeshStore)

// The state of one draw (render/draw_state.h has the types and their meaning)
// Env: the PC build's environment-mapped windows (PSH_T1_*_Env: the base texture times the environment map at the
// reflection vector, added; engine/scene/scene.cpp RenderItem, gs.frag tfx 7)
// Prop: what a headset's player holds, with a picture of its own kind (shaders/prop.vert, prop.frag; Vulkan, in a VR session only)
enum class TextureCombine : uint8_t { Standard, Dome, Clouds, Lightmap, Env, Prop };
struct DrawState {
    // texturing (texture 0: untextured)
    TextureId texture = 0, secondTexture = 0;
    TextureCombine combine = TextureCombine::Standard;
    TexFunc texFunc = TexFunc::Modulate;
    bool texAlpha = false;  // the texel's alpha takes part (else the colour's alpha is kept)
    SamplerDesc sampler;
    float region[4] = {0, 0, 0, 0};  // region wraps: min u, max u, min v, max v (texels)
    MipLod lod;
    // fog: colour = f * c + (1 - f) * fogColour (f = the vertex fog / 255)
    bool fog = false;
    uint8_t fogColour[3] = {0, 0, 0};
    // tests, blending, writes
    CompareOp alphaTest = CompareOp::Always;
    uint8_t alphaRef = 0;
    AlphaFail alphaFail = AlphaFail::Keep;
    BlendDesc blend;
    CompareOp depthTest = CompareOp::Always;
    bool depthWrite = false;
    uint8_t colourMask = 0xf;  // R G B A written
    bool gouraud = true;       // false: a primitive takes its last vertex's colour
    CullMode cull = CullMode::None;
    StencilMode stencil = StencilMode::Off;
    ScissorRect scissor;
    Anchor anchor = Anchor::Centre;
    // drawn with the widened 3D projection (frame_layout.h hExtend): a full-width scissor reaches the output's edges.
    // 2D draws (false) stay clipped to the frame, i.e. inside the 4:3 rectangle (pillar-boxed).
    bool wide = false;
    // Surfaces in a headset's world (stereo::worldCamera): the depth test takes them for no farther from the eye than this
    // (metres; 0: for what they are), so that a tag stays whole where a wall stands in front of its man
    float reach = 0;
    bool operator==(const DrawState& o) const;
};

// A mesh draw: indexed triangles of a mesh in the MeshStore, shaded by engine/platform/shaders/mesh.vert with the
// per-draw parameters `uniform` (render/mesh_uniforms.h) and, for skinned meshes, the bone matrices from `bones`.
struct MeshDrawRef {
    MeshBufferId geometry = 0, colours = 0;
    uint32_t firstIndex = 0, indexCount = 0;
    uint32_t uniform = 0;  // index into DisplayList::meshUniforms()
    uint32_t objects = 1;  // consecutive uniforms from `uniform` the draw's vertices index (merged objects)
    uint32_t layer = 0;    // nonzero overrides mode.y when sharing the base uniform block
    // Nonzero: `objects` meshes of their own, one uniform row each, from DisplayList::meshParts()[parts - 1]. `geometry`
    // and `colours` are the first one's then, `indexCount` is the sum.
    uint32_t parts = 0;
    uint32_t boxed = 0;  // nonzero: it is DisplayList::boxed()[boxed - 1] (a draw with `parts`: theirs count)
};
// One object of such a draw
struct MeshPart {
    MeshBufferId geometry = 0, colours = 0;
    uint32_t firstIndex = 0, indexCount = 0;
    uint32_t boxed = 0;  // as MeshDrawRef::boxed
};
// An object with a box around it, by which a headset's picture finds out whether any of it can be seen (behind_walls.h)
struct BoxedObject {
    uint32_t box = 0;     // a piece of DisplayList::level; `moves`: one of movingBoxes()
    uint16_t camera = 0;  // PoseId::camera
    int16_t bias = 0;     // its depth bias
    bool moves = false;
    bool solid = false;   // the list draws all of the piece's triangles, and nothing behind them shines through
    uint32_t column = 0;  // nonzero: a shadow volume without a hole, whose sides are in the list (DisplayList::outside)
    uint32_t volume = 0;  // nonzero: this one of DisplayList::addVolume, whose sides are known when it is worked out
};
struct WorldBox { float low[3], high[3]; };
// The sides of a shadow volume, which lie along the light: across its way over the ground, and along that way at the height 0.
struct LightColumn {
    float way[2] = {1, 0};  // x and z of the light's way over the ground, to where it comes from
    float slope = 0;        // how far along it the light moves for each metre down
    float low[2] = {0, 0}, high[2] = {0, 0};
    // For light from `toLight` (any length), with nothing in it. False: it comes from too far down.
    bool from(float x, float y, float z) {
        const float side = std::sqrt(x * x + z * z);
        if (!(y > .03f * side)) return false;
        if (side > 0) way[0] = x / side, way[1] = z / side;
        else way[0] = 1, way[1] = 0;
        slope = side / y;
        low[0] = low[1] = std::numeric_limits<float>::max(), high[0] = high[1] = std::numeric_limits<float>::lowest();
        return true;
    }
    void place(float x, float y, float z, float (&at)[2]) const {
        at[0] = x * way[0] + z * way[1] - y * slope, at[1] = z * way[0] - x * way[1];
    }
    void add(float x, float y, float z) {
        float at[2];
        place(x, y, z, at);
        for (int k = 0; k < 2; ++k) low[k] = std::min(low[k], at[k]), high[k] = std::max(high[k], at[k]);
    }
    void add(const WorldBox& box) {
        for (int i = 0; i < 8; ++i) add(i & 1 ? box.high[0] : box.low[0], i & 2 ? box.high[1] : box.low[1], i & 4 ? box.high[2] : box.low[2]);
    }
    // How much a ball of that radius needs on each side
    float room(int k, float radius) const { return k ? radius : radius * (1 + slope); }
    // Whether a ball there touches nothing of the volume, which is also in `box`
    bool clearOf(const float (&eye)[3], float radius, const WorldBox& box) const {
        for (int k = 0; k < 3; ++k)
            if (eye[k] < box.low[k] - radius || eye[k] > box.high[k] + radius) return true;
        float at[2];
        place(eye[0], eye[1], eye[2], at);
        for (int k = 0; k < 2; ++k)
            if (at[k] < low[k] - room(k, radius) || at[k] > high[k] + room(k, radius)) return true;
        return false;
    }
};

// The shadow volume of a skin, which is worked out for each picture: where its bones are then (DisplayList::poseVolumes)
struct SkinnedVolume {
    std::shared_ptr<const scene::ShadowVolumeGeometry> geometry;
    std::shared_ptr<const scene::ShadowFloor> floor;  // what the shadow falls on; null: the volume keeps its length
    uint32_t scene = 0;                               // PoseId::scene
    int node = -1, primitive = -1;
    uint16_t camera = 0;                              // PoseId::camera
    scene::Vec3 toLight;
    int view = 0;                                     // from here on filled in by addVolume
    uint32_t bones = 0, boneCount = 0;
};
// What became of it in this picture: its part of the vertices and indices, and where it reaches
struct PosedVolume {
    uint32_t firstVertex = 0, firstIndex = 0, indexCount = 0;
    bool sided = false;  // `column` is known
    WorldBox box;
    LightColumn column;
};

// Effect: a full-screen effect's passes (render/fs_effects.h) over the frame drawn so far, at this point of the list
// Volume: `count` skinned shadow volumes from `first` on (addVolume; the Vita's have shadowRows() instead)
enum class DrawKind : uint8_t { Vertices, Mesh, Effect, Volume };

struct Draw {
    DrawState state;
    DrawKind kind = DrawKind::Vertices;
    Topology topology = Topology::Triangles;
    uint32_t first = 0, count = 0;  // vertices (kind Vertices)
    // Indexed triangles (kind Vertices, indexCount > 0): indexCount entries of indices() from firstIndex, each
    // relative to `first`; [first, first + count) is the vertex range they use
    uint32_t firstIndex = 0, indexCount = 0;
    uint32_t firstRow = 0;          // kind Volume: shadowRows(), with first/count in shadowCorners()
    MeshDrawRef mesh;               // kind Mesh
    uint32_t effect = 0;            // kind Effect: index into DisplayList::effects()
    // kind Vertices projected on the CPU with a scene camera (DisplayList::cameras() index + 1; 0: 2D or unknown):
    // the frames between ticks re-project them through the blended camera
    uint16_t camera = 0;
    bool quads = false;  // kind Vertices: WholeQuads (render/quad_cutout.h)
    uint32_t boxed = 0;  // kind Vertices: as MeshDrawRef::boxed
};

enum class PrimType : uint8_t { Points, Lines, LineStrip, Triangles, TriangleStrip, TriangleFan, Sprites };

// A stable scene primitive, independent of draw order and visibility. Dynamic
// submissions can reuse a node for different objects and have no stable key.
struct PoseId {
    uint32_t scene = 0;  // Scene::Number()
    int node = -1, primitive = -1;
    MeshBufferId geometry = 0;
    int boneCount = 0;
    // High refresh presentation (render/pose_blend.h): the camera of the model-view (DisplayList::useCamera, 0 none)
    // and whether node / primitive identify the object from tick to tick (false: a dynamic submission, seen through
    // the blended camera but never matched)
    uint16_t camera = 0;
    bool stable = true;
    // Not 0: which of the things it is that the node is drawn for, a paper in the wind or a shell case (newThing). It is
    // matched then in any case.
    uint32_t which = 0;
    // A headset's player has it on him (CarriedScope)
    bool carried = false;
    // It stands where a headset's player points (PointedScope)
    bool pointed = false;
};

// A camera the list's 3D draws were made with (high refresh presentation, render/pose_blend.h): the scene, its
// split view, the view and projection, and the game's camera cut count when it was drawn.
struct ViewCamera {
    uint32_t scene = 0;
    int view = 0;
    float viewMatrix[4][4]{}, proj[4][4]{};
    uint32_t cuts = 0;
};

// Stencil shadow volumes end below what their shadows can fall on (scene/shadow_floor.h) instead of 50 units from what
// casts them
inline bool shortVolumes = false;
// For a headset and for tile GPUs: each shadow volume is a draw of its own with a box, for DisplayList::outside()
inline bool volumesApart = false;
// The renderer works out the skins' volumes for each picture (DisplayList::poseVolumes), so that they move between two ticks
// as the skins do. Else they are in the list as vertices, or as the Vita's rows.
inline bool posedVolumes = false;

// Native Vita output can skip tiles under fully drawn cinematic bars.
inline bool clipCinematicTiles = false;

class DisplayList {
public:
    void clear();
    void trim();
    // A single-view backend may build the world after the rest of the
    // frame. Only draw order changes. All array references are absolute.
    using WorldPass = std::function<void(DisplayList&)>;
    void deferWorld(WorldPass pass);
    bool hasWorld() const { return bool(m_world); }
    void finishWorld();
    // Resolve against the actual render target after dynamic resolution scaling.
    void beginSplit(SplitLayout layout) { split = true; splitLayout = layout; }
    // First draw that needs this view's scene picture, or draws().size(). Share it across all emitters.
    size_t sceneCopyAt(bool second = false) const {
        if (second && !split) return m_draws.size();
        for (size_t i = second ? secondStart : 0; i < m_draws.size() && i < (second ? overlayStart : secondStart); ++i)
            if (m_draws[i].state.texture == kSceneColour) return i;
        return m_draws.size();
    }
    void secondView() { secondStart = m_draws.size(); }
    std::optional<size_t> cinematicBorders;  // first draw containing a fully extended border
    bool split = false;
    SplitLayout splitLayout = SplitLayout::Automatic;
    void endSplit() { overlayStart = m_draws.size(); }
    size_t secondStart = size_t(-1), overlayStart = size_t(-1);
    // The level's walls (null: nobody asks what they hide), the objects whose boxes are known (the return value:
    // MeshDrawRef::boxed) and the boxes of those that move: all of the way from the list before to this one
    std::shared_ptr<const scene::OcclusionLevel> level;
    uint32_t addBoxed(const BoxedObject& o) { return m_boxed.push_back(o), uint32_t(m_boxed.size()); }
    uint32_t addBoxed(BoxedObject o, const WorldBox& box, const LightColumn* column = nullptr) {
        o.box = uint32_t(m_movingBoxes.size()), o.moves = true;
        m_movingBoxes.push_back(box);
        if (column) m_columns.push_back(*column), o.column = uint32_t(m_columns.size());
        return addBoxed(o);
    }
    const std::vector<BoxedObject>& boxed() const { return m_boxed; }
    const std::vector<WorldBox>& movingBoxes() const { return m_movingBoxes; }
    // After writePose(): whether `boxed` is a shadow volume that no eye of the picture is in, nor touches with its near plane.
    // The volume's faces before what is seen then say as much as those behind it: along a line of sight a closed surface
    // is entered as often as it is left.
    bool outside(uint32_t boxed) const;
    float hudAspect = 0;  // maximum width / height of the edge anchors, 0 for full width
    // Primitives expanded to triangle / line lists: strips and fans are unrolled, a sprite (two vertices: corners,
    // the second's colour / Z / fog) becomes two triangles.
    void add(const DrawState& state, PrimType type, const Vertex* v, size_t n);
    // An indexed triangle list (n <= 65536 vertices, m indices < n); never merged with other draws. `boxed`: Draw::boxed
    void addIndexed(const DrawState& state, const Vertex* v, size_t n, const uint16_t* indices, size_t m, uint32_t boxed = 0);
    // Append to the last indexed draw, rebasing the new indices. Returns false if a new draw is needed.
    bool extendIndexed(std::span<const Vertex> vertices, std::span<const uint16_t> indices);
    // The last draw's geometry again with another state (the second stencil pass of a shadow volume)
    void repeat(const DrawState& state);
    // GXM skinned stencil pair. Both passes share the same posed points and face inputs.
    void addVolume(const DrawState (&pass)[2], const VolumeStream& stream, std::span<const VolumeStream::Row> rows);
    const auto& shadowRows() const { return m_shadowRows; }
    const auto& shadowCorners() const { return m_shadowCorners; }
    // A skin's volume, its matrices copied. `bind`: the bones' own places in the mesh (addBones; empty: not known). Returns
    // its number for drawVolume and BoxedObject::volume. drawVolume adds its two passes, or joins them to those of the volume
    // before unless it has a box.
    uint32_t addVolume(SkinnedVolume volume, std::span<const scene::Mat4> bones, std::span<const scene::Mat4> bind);
    void drawVolume(const DrawState (&pass)[2], uint32_t number, uint32_t boxed = 0);
    // The most vertices and indices that poseVolumes writes
    struct VolumeRoom { size_t vertices = 0, indices = 0; };
    const VolumeRoom& volumeRoom() const { return m_volumeRoom; }
    // After writePose() for the same picture: the volumes where their bones are between the two ticks, as writePose places
    // those of the skins. Hidden draws (`unseenDraws`) are left out. posed() then has a draw's part of what was written.
    void poseVolumes(const DisplayList* previous, Vertex* vertices, uint16_t* indices, const uint8_t* unseenDraws = nullptr) const;
    const PosedVolume& posed(const Draw& draw) const {
        static const PosedVolume none{};
        return draw.first < m_posed.size() ? m_posed[draw.first] : none;
    }
    // A mesh draw with its parameters (copied); `bones` / `boneCount` row-vector 4 x 4 matrices for skinned meshes
    void addMesh(const DrawState& state, const MeshDrawRef& ref, const MeshUniforms& u, const float (*bones)[16] = nullptr,
                 int boneCount = 0);
    // Bone matrices shared by several mesh draws: returns their base for MeshUniforms::mode.w (pass no `bones` to
    // addMesh then)
    int32_t addBones(const float (*bones)[16], int boneCount, const float (*bind)[16] = nullptr);
    // The matrices that a skinned draw's row uses from its mode.w on (0: not known)
    uint32_t paletteSize(uint32_t uniform) const;
    // Parameters shared by several mesh draws (the index for MeshDrawRef::uniform) and a mesh draw using them
    uint32_t addMeshUniforms(const MeshUniforms& u, PoseId id = {});
    // Record the order now and gather the large uniform blocks on the
    // recording thread. The scene appends to the source until handoff.
    // A nonzero revision identifies immutable bytes from ambient up to
    // mode across all banks. Camera rows and selectors can still change.
    using UniformBank = std::vector<MeshUniforms>;
    uint32_t addBatchUniforms(const std::shared_ptr<UniformBank>& bank, uint32_t object,
                              int pass, unsigned base, PoseId id, uint64_t revision = 0);
    size_t uniformCount() const { return m_meshUniforms.size() + m_pending.size() + m_tail.size(); }
    // A write-only upload needs just the shader selectors on the CPU.
    // source stays valid while the submitted list is held unchanged.
    struct MeshBinding {
        const MeshUniforms* source;
        int32_t mode[4], lights[4];
        void set(const MeshUniforms& u);
        // modelClip: the GXM programs' row head (render/mesh_clip.h)
        void write(MeshUniforms& dst, bool modelClip = false) const;
    };
    // Read a single row at upload without gathering the entire deferred list.
    MeshBinding meshBinding(size_t index) const;
    // Optional CPU mirror of revisions, one per destination row. The
    // owner clears it whenever the corresponding storage is overwritten.
    void writeMeshStream(MeshUniforms* dst, MeshBinding* bindings, uint64_t* revisions = nullptr,
                         bool modelClip = false) const;
    // Copy the current shader data. Below `fraction` 1 (a frame between two ticks, render/pose_blend.h): matching
    // poses blend from `previous`, the other 3D draws of a known camera are seen through the blended camera, and
    // `vertices` (when given: a copy of vertices()) gets the camera-projected vertex draws re-projected. The three
    // outputs are only written, never read (they are usually mapped device memory, uncached for the CPU). `held`: what
    // `uniforms` was last written from (contents()), so that only what moves is written again. `unseen`: per uniform row,
    // not 0: no draw of this picture reads it, and neither its transforms nor its bones are worked out. `unseenDraws`: per
    // draw, not 0: the picture leaves it out, and its vertices stay as they are.
    void writePose(MeshUniforms* uniforms, float* bones, const DisplayList* previous, float fraction,
                   Vertex* vertices = nullptr, uint64_t held = 0, const uint8_t* unseen = nullptr,
                   const uint8_t* unseenDraws = nullptr) const;
    // Another number for each list's contents (0: none), the same for as long as nothing is added
    uint64_t contents() const { return m_poses.empty() ? 0 : m_stamp.value + m_poses.size(); }
    // After writePose() with stereo::second set: from the left eye's picture of a draw to the right one's
    const stereo::EyeStep& eyeStep(const Draw& draw) const;
    // The camera of the 3D draws that follow (1-based index for PoseId::camera / setVertexCamera; the same camera
    // again returns the same index). Not recorded on the Vita (no frames between ticks there).
    uint16_t useCamera(uint32_t scene, const float (&view)[4][4], const float (&proj)[4][4], uint32_t cuts);
    // Vertex draws added from now on were projected with camera `camera` (0: none, e.g. 2D)
    void setVertexCamera(uint16_t camera) { m_vertexCamera = camera; }
    uint16_t vertexCamera() const { return m_vertexCamera; }
    // The surfaces of a headset's world (stereo::worldCamera, in metres) among the draws since `first`, on a flat page: as camera `camera` sees them
    void flatten(size_t first, uint16_t camera);
    const std::vector<ViewCamera>& cameras() const { return m_cameras; }
    // The node (PoseId::stable) is drawn for another thing in the lists to come: nothing goes on there from what this one has
    // of it.
    void forget(uint32_t scene, int node);
    // Particle vertices just appended, keyed independently of depth sorting, births and deaths. `slot`: where to look for the
    // particle `which` (newThing) in the list before.
    void recordParticle(uint32_t first, uint32_t count, uint32_t slot, uint32_t which);
    // The vertices from `first` on, projected with a camera, are the thing `which` (newThing). Between two ticks each is on
    // its way from where it was in the list before, if that has as many of them, to here. `at`: a point of something that can
    // also be put somewhere else. `lines` not 0: a trail of lines (Scene::RenderLineList), the newest first, that has had so
    // many so far. Its lines go along those behind them.
    void recordMoving(uint32_t first, uint32_t which, const scene::Vec3& at, uint32_t lines = 0);
    // A mesh that the game bends anew every tick (cloth): `geometry` is that of this tick, `id` the object, which leaves the
    // geometry out, so that it is known again. In the pictures between two ticks its vertices, too, are on their way
    // (poseCloth).
    void recordCloth(const PoseId& id, MeshBufferId geometry, std::span<const MeshVertex> vertices);
    struct Cloth {
        PoseId id;
        MeshBufferId geometry;
        uint32_t first, count;
    };
    const std::vector<Cloth>& cloth() const { return m_cloth; }
    // Its vertices at `fraction` of the way from the list before; false: they stay as they are
    bool poseCloth(const Cloth& cloth, const DisplayList* previous, float fraction, std::vector<MeshVertex>& out) const;
    // The vertices from `first` on are a flat marker drawn over the world point (x, y, z), projected with the marker camera:
    // they move with the point in the pictures between two ticks and in those whose camera is newer than the tick
    // (render/pose_blend.h's LateCamera). In a headset's world they stand at the point. Between two ticks that is where it
    // was then, found in the list before by its `key` (0: none, it stays where it is now; MarkerScope::key).
    void recordMarker(uint32_t first, float x, float y, float z, uint64_t key = 0);
    // The vertices from `first` on are a flat thing with a place of its own in the picture, which is on its way from where
    // it was in the list before in the pictures between two ticks.
    void recordFlat(uint32_t first, uint64_t key);
    // `count` vertices from `first`, in a headset's world, are on the player: between two ticks they go with his eyes
    void recordCarried(uint32_t first, uint32_t count) {
        if (count) m_carriedVertices.push_back({first, count});
    }
    bool carrying = false;  // CarriedScope
    // `count` vertices from `first`, in a headset's world, lie where the player points: `pointed`, moved on for each picture
    void recordPointed(uint32_t first, uint32_t count) {
        if (count) m_pointedVertices.push_back({first, count});
    }
    stereo::Pointed pointed;
    bool pointing = false;  // PointedScope
    // The `count` vertices from `first` on are a mark of a compass: it goes `perRadian` to the right as the marker camera turns
    void recordHeading(uint32_t first, uint32_t count, float perRadian, uint64_t key);
    // The scene's camera (useCamera) that the flat markers after this belong to
    void setMarkerCamera(uint16_t camera) { m_markerCamera = camera; }
    void addMeshDraw(const DrawState& state, const MeshDrawRef& ref);
    // Several objects for one draw (MeshDrawRef::parts, which is returned)
    uint32_t addMeshParts(std::span<const MeshPart> parts) {
        const auto first = uint32_t(m_parts.size()) + 1;
        m_parts.insert(m_parts.end(), parts.begin(), parts.end());
        return first;
    }
    const std::vector<MeshPart>& meshParts() const { return m_parts; }
    // One more object of a small mesh drawn whole (`ref`: firstIndex 0, indexCount all of its indices) after the
    // previous draw of the same mesh and state, whose uniform rows end where `ref.uniform` starts: the two become one
    // draw of `repeat` (`objects` copies of the mesh, copy j's vertices selecting transform slot j, its indices
    // after copy j - 1's). The triangles keep their order, so the picture is the same. False when the draws cannot
    // join (the caller adds `ref` as its own draw).
    bool extendMeshDraw(const DrawState& state, const MeshDrawRef& ref, MeshBufferId repeatGeometry,
                        MeshBufferId repeatColours, uint32_t limit);
    // Whether it would join, asked before the copies are made (0: not yet): most small meshes never follow themselves,
    // and a copy no draw uses stays in memory for the rest of the level.
    bool joinsLast(const DrawState& state, const MeshDrawRef& ref, MeshBufferId repeatGeometry,
                   MeshBufferId repeatColours, uint32_t limit) const;
    // A full-screen effect over what the frame holds now (ignored when it has no passes)
    void addEffect(FxSetup setup);
    // The draws of colour from `first` on leave the picture's alpha as it is.
    void keepAlpha(size_t first) {
        for (; first < m_draws.size(); ++first)
            if (auto& mask = m_draws[first].state.colourMask; mask & 7) mask &= 7;
    }
    const std::vector<Vertex>& vertices() const { return m_vertices; }
    const std::vector<uint16_t>& indices() const { return m_indices; }
    const std::vector<Draw>& draws() const { return m_draws; }
    // First access by the list owner resolves any deferred batches.
    const UniformBank& meshUniforms() const {
        if (!m_pending.empty()) gatherUniforms();
        return m_meshUniforms;
    }
    const std::vector<float>& boneMatrices() const { return m_bones; }  // 16 floats each
    const std::vector<FxSetup>& effects() const { return m_effects; }
    // how the frame reaches the screen (set by Display::EndFrame)
    FrameOutput output() const { return m_output; }
    void setOutput(FrameOutput o) { m_output = o; }

private:
    WorldPass m_world;
    size_t m_worldStart = 0;
    Draw& begin(const DrawState& state, Topology topo);
    std::vector<VolumeStream::Row> m_shadowRows;
    std::vector<VolumeStream::Corner> m_shadowCorners;
    std::vector<Vertex> m_vertices;
    std::vector<uint16_t> m_indices;
    std::vector<Draw> m_draws;
    std::vector<MeshPart> m_parts;
    std::vector<BoxedObject> m_boxed;
    std::vector<WorldBox> m_movingBoxes;
    std::vector<LightColumn> m_columns;
    std::vector<SkinnedVolume> m_volumes;
    std::vector<scene::Mat4> m_volumeBones;
    std::vector<scene::Vec3> m_volumePivots;  // their joints' places in the mesh
    VolumeRoom m_volumeRoom;
    mutable std::vector<PosedVolume> m_posed;  // one per volume; a draw's is that of its first
    struct Pose { PoseId id; uint32_t uniform; int view; };
    std::vector<Pose> m_poses;
    std::vector<ViewCamera> m_cameras;
    struct ParticlePose {
        uint32_t first, count, slot, which;
        uint16_t camera;
    };
    std::vector<ParticlePose> m_particles;
    struct Moving { uint32_t first, count, which; uint16_t camera; scene::Vec3 at; uint32_t lines; };
    std::vector<Moving> m_moving;
    std::vector<Cloth> m_cloth;
    std::vector<MeshVertex> m_clothVertices;
    // eyeStep(): one per camera (index 0: none), the camera of the spatial surfaces, and each uniform row's
    mutable std::vector<stereo::EyeStep> m_eyeSteps;
    mutable std::vector<uint16_t> m_rowCamera;
    mutable uint16_t m_surfaceCamera = 0;
    // outside(): where the eyes of each camera are in the picture, and how far away the corners of the near plane
    struct Viewpoint { float eye[2][3], reach; };
    static Viewpoint viewpoint(const double (&view)[4][4], const double (&other)[4][4], const double (&proj)[4][4]);
    mutable std::vector<Viewpoint> m_viewpoints;
    struct Marker {
        uint32_t first, count;
        float at[3];  // a Point's place, a Heading's units a radian
        int view;
        uint64_t key;
        uint16_t camera;
        enum : uint8_t { Point, Heading, Flat } kind = Point;
        // Where a camera has it in the picture (false: behind it). Only the way from one such place to another counts.
        bool place(double (&out)[2], const float (&at)[3], const double (&view)[4][4], const double (&proj)[4][4]) const;
    };
    std::vector<Marker> m_markers;
    struct Range { uint32_t first, count; };
    std::vector<Range> m_carriedVertices, m_pointedVertices;
    uint16_t m_vertexCamera = 0, m_markerCamera = 0;
    int viewIndex() const { return split ? (m_draws.size() < secondStart ? 1 : 2) : 0; }
    void gatherUniforms() const;
    template<class F> void visitPending(F emit) const;
    uint32_t recordPose(PoseId id);
    struct Pending {
        uint32_t destination, bank, object;
        int pass;
        unsigned base;
        uint64_t revision;
    };
    // Direct draws before the first batch are already in place. The
    // remaining direct draws are interleaved with the batches at gather.
    mutable UniformBank m_meshUniforms, m_tail;
    mutable std::vector<Pending> m_pending;
    mutable std::vector<std::shared_ptr<const UniformBank>> m_banks;
    std::vector<float> m_bones;
    struct Pivot { float x, y, z; };
    std::vector<Pivot> m_pivots;  // joint origins in mesh bind space
    bool m_over = false;  // trim(): its level has gone, and nothing goes on from there
    // contents(): a copy goes its own way, a moved list takes its number along
    struct Stamp {
        static uint64_t next() {
            static std::atomic<uint64_t> last{0};
            return last.fetch_add(uint64_t(1) << 32, std::memory_order_relaxed) + (uint64_t(1) << 32);
        }
        uint64_t value = next();
        Stamp() = default;
        Stamp(const Stamp&) : Stamp() {}
        Stamp(Stamp&& o) noexcept : value(std::exchange(o.value, next())) {}
        Stamp& operator=(const Stamp&) { return value = next(), *this; }
        Stamp& operator=(Stamp&& o) noexcept { return std::swap(value, o.value), *this; }
    } m_stamp;
    struct Between;
    const Between& between(const DisplayList& previous, const std::vector<const ViewCamera*>& oldCameras) const;
    std::vector<FxSetup> m_effects;
    FrameOutput m_output = FrameOutput::Remap16;
};

// While it lives, vertex draws added to `list` were projected on the CPU with camera `camera` (useCamera)
class VertexCameraScope {
public:
    VertexCameraScope(DisplayList& list, uint16_t camera) : m_list(list), m_saved(list.vertexCamera()) {
        list.setVertexCamera(camera);
    }
    ~VertexCameraScope() { m_list.setVertexCamera(m_saved); }
    VertexCameraScope(const VertexCameraScope&) = delete;
    VertexCameraScope& operator=(const VertexCameraScope&) = delete;

private:
    DisplayList& m_list;
    uint16_t m_saved;
};

// While it lives, the vertices added to `list` are the thing `which` (DisplayList::recordMoving)
class MovingScope {
public:
    MovingScope(DisplayList& list, uint32_t which, const scene::Vec3& at = {}, uint32_t lines = 0)
        : m_list(list), m_first(uint32_t(list.vertices().size())), m_which(which), m_lines(lines), m_at(at) {}
    ~MovingScope() { m_list.recordMoving(m_first, m_which, m_at, m_lines); }
    MovingScope(const MovingScope&) = delete;
    MovingScope& operator=(const MovingScope&) = delete;

private:
    DisplayList& m_list;
    uint32_t m_first, m_which, m_lines;
    scene::Vec3 m_at;
};

// While it lives, what is added to `list` is on the player who wears the headset, or stands at a fixed place before his
// eyes: where the soldier takes him between two ticks, it comes along (DisplayList::recordCarried, PoseId::carried)
class CarriedScope {
public:
    explicit CarriedScope(DisplayList& list) : m_list(list), m_first(uint32_t(list.vertices().size())), m_outer(list.carrying) {
        list.carrying = true;
    }
    ~CarriedScope() {
        m_list.carrying = m_outer;
        if (!m_outer) m_list.recordCarried(m_first, uint32_t(m_list.vertices().size()) - m_first);
    }
    CarriedScope(const CarriedScope&) = delete;
    CarriedScope& operator=(const CarriedScope&) = delete;

private:
    DisplayList& m_list;
    uint32_t m_first;
    bool m_outer;
};

// While it lives, what is added to `list` lies where the player who wears the headset points (DisplayList::pointed)
class PointedScope {
public:
    explicit PointedScope(DisplayList& list, bool on = true) : m_list(list), m_first(uint32_t(list.vertices().size())) {
        list.pointing = on;
    }
    ~PointedScope() {
        if (m_list.pointing) m_list.recordPointed(m_first, uint32_t(m_list.vertices().size()) - m_first);
        m_list.pointing = false;
    }
    PointedScope(const PointedScope&) = delete;
    PointedScope& operator=(const PointedScope&) = delete;

private:
    DisplayList& m_list;
    uint32_t m_first;
};

// While it lives, what is added to `list` is a flat marker over the world point (x, y, z) (DisplayList::recordMarker), or
// without a point one that has its own place in the picture (recordFlat)
class MarkerScope {
public:
    // `of` (a Thing), `kind`: whose marker, and which of those
    MarkerScope(DisplayList& list, float x, float y, float z, uint32_t of = 0, int kind = 0)
        : m_list(list), m_first(uint32_t(list.vertices().size())), m_at{x, y, z}, m_key(key(of, kind)) {}
    MarkerScope(DisplayList& list, uint32_t of, int kind)
        : m_list(list), m_first(uint32_t(list.vertices().size())), m_key(key(of, kind)), m_flat(true) {}
    ~MarkerScope() {
        if (m_flat) m_list.recordFlat(m_first, m_key);
        else m_list.recordMarker(m_first, m_at[0], m_at[1], m_at[2], m_key);
    }
    static uint64_t key(uint32_t of, int kind) { return of ? uint64_t(of) << 32 | uint32_t(kind) : 0; }
    MarkerScope(const MarkerScope&) = delete;
    MarkerScope& operator=(const MarkerScope&) = delete;

private:
    DisplayList& m_list;
    uint32_t m_first;
    float m_at[3]{};
    uint64_t m_key;
    bool m_flat = false;
};

// Textures the draws sample: RGBA texels with the GS's raw values (R | G << 8 | B << 16 | A << 24, alpha 0x80 = 1.0),
// mip levels optional. Static textures are created once (from TEXTURE via MMI::DecodeTexture); dynamic ones (render
// textures, video frames: the media task's IPU output) are updated in place, the backend re-uploads on a new version.
struct CompactTexture;
// Native upload bytes with an optional palette before the first row.
struct PreparedTexture {
    unsigned bits = 0, offset = 0;
    // 0: linear rows (gxm_texture.h); else a block format of platform/vita_formats.h (Texture::Format), already
    // in the GPU's swizzled order, with texel alpha 0..255 for 0..1 and `minAlpha` its lowest in GS units + 1.
    unsigned format = 0, minAlpha = 0;
    bool swizzled = false;  // static non-block texels already in GXM order
    std::vector<uint8_t> bytes;
};

struct TextureImage {
    int width = 0, height = 0;
    std::vector<std::vector<uint32_t>> levels;
    uint64_t version = 0;
    bool dynamic = false;
    std::shared_ptr<const CompactTexture> compact;
#ifdef __vita__
    std::shared_ptr<const PreparedTexture> prepared;
    std::vector<uint8_t> planes;  // createPlanes: Y, Cb and Cr instead of `levels`
#endif
    size_t owners = 1;  // identical immutable UI and scene surfaces share a handle
};

class TextureStore {
public:
    size_t residentBytes() const;
    TextureId retain(TextureId id);
#ifdef __vita__
    TextureId createPrepared(int width, int height, unsigned levels, PreparedTexture data);
    // Straight into the GPU's memory now (the GXM backend's uploader; it frees the prepared copy): a level's
    // textures leave the heap before the mission import needs it. False without an uploader (a trace without
    // presentation) or when the upload fails; the texture then uploads on first use as before.
    using Uploader = bool (*)(TextureId);
    void setUploader(Uploader uploader) { m_uploader = uploader; }
    // A film's picture as its decoder writes it: width * height luma bytes, then the quarter-size Cb and Cr planes
    // (4:2:0, sides in multiples of 16). The texture unit converts it while it draws. Dynamic, opaque.
    TextureId createPlanes(int width, int height);
    bool updatePlanes(TextureId id, const uint8_t* planes);
    bool uploadNow(TextureId id) { return m_uploader && m_uploader(id); }
#endif
    // Importers and setup callbacks have finished inspecting the pixels.
    void finishImport() { m_finished = true; }
    void prepareUploads(bool allowMipPacking);
    // Prepared palette and 1555 images keep one empty vector per mip.
    TextureId createPrepared(TextureImage image);
    TextureId create(int width, int height, std::vector<std::vector<uint32_t>> levels);
    // Dynamic texture API (video frames, render textures): create once, update every frame. `rgba` as above, `stride`
    // in pixels (0 = width). Returns 0 / false on a bad size or id.
    TextureId createDynamic(int width, int height);
    bool update(TextureId id, const uint32_t* rgba, int stride = 0);
    // A dynamic texture's texels written in place (a glyph cache adding a few cells: no second copy); nullptr for
    // any other id. touch() after the writes makes the backend upload the new version.
    uint32_t* texels(TextureId id);
    void touch(TextureId id);
    // Called only by the persistent device backend after staging succeeds.
    void uploaded(TextureId id);
    void destroy(TextureId id);
    const TextureImage* get(TextureId id) const;
    // ids destroyed since the last call (the backend frees their native images)
    std::vector<TextureId> takeDestroyed();

private:
#ifdef __vita__
    Uploader m_uploader = nullptr;
#endif
    bool m_finished = false;
    TextureId insert(int width, int height, std::vector<std::vector<uint32_t>> levels, bool dynamic);
    std::vector<std::unique_ptr<TextureImage>> m_images;  // index = id - 1
    std::vector<TextureId> m_free, m_destroyed;
    uint64_t m_version = 0;
};

// Mesh buffers the mesh draws read: vertex data (render/mesh_uniforms.h MeshVertex, or 32-bit vertex colours) and
// optional 32-bit indices, created once when a mesh is first drawn; the backend uploads them on first use.
// The resident batch owns the immutable sources until it destroys the
// buffer. A device may retain the spans in transform slot order to shade
// another instance of the same geometry while the handle is live.
struct RigidMeshPart {
    std::span<const MeshVertex> vertices;
    std::span<const uint32_t> indices;
    std::span<const uint32_t> colours{};
};
struct MeshBuffer {
    std::vector<RigidMeshPart> parts;
    std::vector<uint8_t> vertices;
    uint32_t stride = 0;
    std::vector<uint32_t> indices;
};
class MeshStore {
public:
    size_t residentBytes() const {
        size_t bytes = 0;
        for (const auto& buffer : m_buffers)
            if (buffer) bytes += buffer->vertices.capacity() + buffer->indices.capacity() * sizeof(uint32_t);
        return bytes;
    }
    MeshBufferId create(std::vector<uint8_t> vertices, uint32_t stride, std::vector<uint32_t> indices = {});
    MeshBufferId createRigidBatch(std::vector<RigidMeshPart> parts);
    void uploaded(MeshBufferId id);
    void destroy(MeshBufferId id);
    const MeshBuffer* get(MeshBufferId id) const;
    std::vector<MeshBufferId> takeDestroyed();

private:
    MeshBufferId insert(std::unique_ptr<MeshBuffer> buffer);
    std::vector<std::unique_ptr<MeshBuffer>> m_buffers;  // index = id - 1
    std::vector<MeshBufferId> m_free, m_destroyed;
};

// The display: BeginFrame / EndFrame and the frame shown.
class Display {
public:
    // DISPLAY::BeginFrame: a new frame; `defaults()` is the state the frame starts with.
    void BeginFrame();
    // Between levels: gives back what the lists keep beyond their present contents (they never shrink by themselves).
    void trim();
    void forget(uint32_t scene, int node);  // DisplayList::forget
    // DISPLAY::EndFrame: the frame becomes the one the display shows, through RGBREMAP (display_remap.h). `Direct`
    // for a picture written straight into the display buffer (SplashScreen), which no remap touches.
    void EndFrame(FrameOutput output = FrameOutput::Remap16);
    bool inFrame() const { return m_inFrame; }
    DisplayList& list() { return m_building; }
    // A backend without interpolation can take ownership of this serial
    // and recycle its previous submission's buffers without copying.
    void takeShown(DisplayList& storage) {
        std::swap(m_shown, storage);
        m_shown.clear();
    }
    void finishWorld() { m_shown.finishWorld(); }
    const DisplayList& shown() const { return m_shown; }
    const DisplayList* previous() const { return m_inFrame ? nullptr : &m_building; }
    uint64_t shownSerial() const { return m_serial; }
    static DrawState defaults();
    // A host -> local image transfer into the draw target (the splash's LoadImage, a movie frame): the texture's
    // texels replace the frame's pixels in the rectangle (no blending, no test), drawn in frame coordinates.
    void LoadImage(TextureId texture, int x, int y, int w, int h);

private:
    DisplayList m_building, m_shown;
    bool m_inFrame = false;
    uint64_t m_serial = 0;
};

// A producer that relinquishes the stores to a recorder must collect
// that recorder before touching them again. Other threads have no hook.
inline thread_local void (*acquireStores)() = nullptr;
// Display::trim for the backend: the lists it keeps for frames on their way to the GPU, and what the stores have let go
// but the GPU still held.
inline void (*trimRecorder)() = nullptr;
// Set only by the world builder while it builds (vita_submission.h): adding a mesh buffer needs no join with the
// previous recorder, which never reads the mesh store (it reads the device's own copies, prepared after the join).
// Destroying or uploading still joins first, through Meshes(), except a buffer no recording can still read (a
// frozen flag's replaced copy: it is never packed, and the list that drew it is already recorded).
inline thread_local bool createMeshesUnfenced = false;
TextureStore& Textures();
MeshStore& Meshes();
// Meshes() for MeshStore::create / createRigidBatch, and destroy of an unpacked buffer no recording reads.
MeshStore& MeshesForCreate();
Display& GetDisplay();

}  // namespace fsw::render
