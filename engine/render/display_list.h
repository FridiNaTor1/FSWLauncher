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
#include <cstdint>
#include <memory>
#include <functional>
#include <span>
#include <vector>

#include "render/display_remap.h"
#include "render/draw_state.h"
#include "render/frame_layout.h"
#include "render/fs_effects.h"
#include "render/mesh_uniforms.h"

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
enum class TextureCombine : uint8_t { Standard, Dome, Clouds, Lightmap, Env };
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
};

// Effect: a full-screen effect's passes (render/fs_effects.h) over the frame drawn so far, at this point of the list
enum class DrawKind : uint8_t { Vertices, Mesh, Effect };

struct Draw {
    DrawState state;
    DrawKind kind = DrawKind::Vertices;
    Topology topology = Topology::Triangles;
    uint32_t first = 0, count = 0;  // vertices (kind Vertices)
    // Indexed triangles (kind Vertices, indexCount > 0): indexCount entries of indices() from firstIndex, each
    // relative to `first`; [first, first + count) is the vertex range they use
    uint32_t firstIndex = 0, indexCount = 0;
    MeshDrawRef mesh;               // kind Mesh
    uint32_t effect = 0;            // kind Effect: index into DisplayList::effects()
    // kind Vertices projected on the CPU with a scene camera (DisplayList::cameras() index + 1; 0: 2D or unknown):
    // the frames between ticks re-project them through the blended camera
    uint16_t camera = 0;
};

enum class PrimType : uint8_t { Points, Lines, LineStrip, Triangles, TriangleStrip, TriangleFan, Sprites };

// A stable scene primitive, independent of draw order and visibility. Dynamic
// submissions can reuse a node for different objects and have no stable key.
struct PoseId {
    const void* scene = nullptr;
    int node = -1, primitive = -1;
    MeshBufferId geometry = 0;
    int boneCount = 0;
    // High refresh presentation (render/pose_blend.h): the camera of the model-view (DisplayList::useCamera, 0 none)
    // and whether node / primitive identify the object from tick to tick (false: a dynamic submission, seen through
    // the blended camera but never matched)
    uint16_t camera = 0;
    bool stable = true;
};

// A camera the list's 3D draws were made with (high refresh presentation, render/pose_blend.h): the scene, its
// split view, the view and projection, and the game's camera cut count when it was drawn.
struct ViewCamera {
    const void* scene = nullptr;
    int view = 0;
    float viewMatrix[4][4]{}, proj[4][4]{};
    uint32_t cuts = 0;
};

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
    bool cinematicBorders = false;  // this frame includes the full-height, full-width pair
    bool split = false;
    SplitLayout splitLayout = SplitLayout::Automatic;
    void endSplit() { overlayStart = m_draws.size(); }
    size_t secondStart = size_t(-1), overlayStart = size_t(-1);
    float hudAspect = 0;  // maximum width / height of the edge anchors, 0 for full width
    // Primitives expanded to triangle / line lists: strips and fans are unrolled, a sprite (two vertices: corners,
    // the second's colour / Z / fog) becomes two triangles.
    void add(const DrawState& state, PrimType type, const Vertex* v, size_t n);
    // An indexed triangle list (n <= 65536 vertices, m indices < n); never merged with other draws
    void addIndexed(const DrawState& state, const Vertex* v, size_t n, const uint16_t* indices, size_t m);
    // The last draw's geometry again with another state (the second stencil pass of a shadow volume)
    void repeat(const DrawState& state);
    // A mesh draw with its parameters (copied); `bones` / `boneCount` row-vector 4 x 4 matrices for skinned meshes
    void addMesh(const DrawState& state, const MeshDrawRef& ref, const MeshUniforms& u, const float (*bones)[16] = nullptr,
                 int boneCount = 0);
    // Bone matrices shared by several mesh draws: returns their base for MeshUniforms::mode.w (pass no `bones` to
    // addMesh then)
    int32_t addBones(const float (*bones)[16], int boneCount, const float (*bind)[16] = nullptr);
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
    // outputs are only written, never read (they are usually mapped device memory, uncached for the CPU).
    void writePose(MeshUniforms* uniforms, float* bones, const DisplayList* previous, float fraction,
                   Vertex* vertices = nullptr) const;
    // The camera of the 3D draws that follow (1-based index for PoseId::camera / setVertexCamera; the same camera
    // again returns the same index). Not recorded on the Vita (no frames between ticks there).
    uint16_t useCamera(const void* scene, const float (&view)[4][4], const float (&proj)[4][4], uint32_t cuts);
    // Vertex draws added from now on were projected with camera `camera` (0: none, e.g. 2D)
    void setVertexCamera(uint16_t camera) { m_vertexCamera = camera; }
    uint16_t vertexCamera() const { return m_vertexCamera; }
    const std::vector<ViewCamera>& cameras() const { return m_cameras; }
    // Particle vertices just appended, keyed independently of depth sorting, births and deaths.
    void recordParticle(uint32_t first, uint32_t count, uint32_t slot, uint32_t sequence, float age);
    void addMeshDraw(const DrawState& state, const MeshDrawRef& ref);
    // One more object of a small mesh drawn whole (`ref`: firstIndex 0, indexCount all of its indices) after the
    // previous draw of the same mesh and state, whose uniform rows end where `ref.uniform` starts: the two become one
    // draw of `repeat` (`objects` copies of the mesh, copy j's vertices selecting transform slot j, its indices
    // after copy j - 1's). The triangles keep their order, so the picture is the same. False when the draws cannot
    // join (the caller adds `ref` as its own draw).
    bool extendMeshDraw(const DrawState& state, const MeshDrawRef& ref, MeshBufferId repeatGeometry,
                        MeshBufferId repeatColours, uint32_t limit);
    // A full-screen effect over what the frame holds now (ignored when it has no passes)
    void addEffect(FxSetup setup);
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
    std::vector<Vertex> m_vertices;
    std::vector<uint16_t> m_indices;
    std::vector<Draw> m_draws;
    struct Pose { PoseId id; uint32_t uniform; int view; };
    std::vector<Pose> m_poses;
    std::vector<ViewCamera> m_cameras;
    struct ParticlePose {
        uint32_t first, count, slot, sequence;
        float age;
        uint16_t camera;
    };
    std::vector<ParticlePose> m_particles;
    uint16_t m_vertexCamera = 0;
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
    bool uploadNow(TextureId id) { return m_uploader && m_uploader(id); }
#endif
    // Importers and setup callbacks have finished inspecting the pixels.
    void finishImport() { m_finished = true; }
    void prepareUploads(bool allowMipPacking);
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
    void trim() { m_building.trim(); m_shown.trim(); }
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
