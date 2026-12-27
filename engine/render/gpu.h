#pragma once
// A small recorder for games that bring their own materials and shaders: resources (textures, vertex and index buffers,
// programs), and one frame as a list of targets, clears, copies and indexed draws with packed pipeline states. The
// game fills it on its own thread, a backend (platform/vk_gpu.cpp) uploads what is new and replays the finished frame.
// Nothing here knows an API: without a device the lists are dropped, tests read them.
//
// Static data lives in GPU buffers from its creation on; what changes by the frame (uniforms, dynamic vertices) goes
// into two byte streams of the frame. A draw is a small fixed record, so a backend can replay a list more than once
// (two eyes) or cut it into tiles.
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "platform/this_thread.h"

namespace fsw::vita {
struct Texture;
}

namespace fsw::gpu {

using Handle = uint32_t;  // 0: none
constexpr Handle kStream = 0xffffffff;  // vertex / index buffer of a draw: the frame's vertex stream

// Film: a picture's Y, Cb and Cr one after the other, the colours in half the size; for the PS Vita's backend alone, whose
// texture unit makes the colours
enum class Format : uint8_t { RGBA8, BGRA8, BC1, BC2, BC3, Depth, Film };
enum class Shape : uint8_t { Flat, Cube, Volume };

struct TextureInfo {
    int width = 1, height = 1, depth = 1, levels = 1;
    Format format = Format::RGBA8;
    Shape shape = Shape::Flat;
    bool target = false;  // can be drawn to
    bool scene = false;   // a target of the world's picture or its depth: with several samples when the display wants that
    bool operator==(const TextureInfo&) const = default;
};
// Bytes of one mip level (all slices of a volume, one face of a cube).
size_t LevelSize(const TextureInfo& info, int level);
size_t TextureSize(const TextureInfo& info);  // faces after each other, each with its levels
// A block compressed texture as RGBA8, for devices without these formats.
std::vector<uint8_t> ExpandBlocks(const TextureInfo& info, const uint8_t* blocks);

enum class Attribute : uint8_t {
    Float1, Float2, Float3, Float4,
    Unorm8x4, Unorm8x4Bgra, Snorm8x4, Uint8x4,
    Snorm16x2, Snorm16x4,
};
struct VertexLayout {
    struct Input {
        uint8_t location = 0, stream = 0;
        Attribute format = Attribute::Float4;
        uint8_t offset = 0;
        bool operator==(const Input&) const = default;
    };
    std::array<uint8_t, 2> stride{};
    uint8_t count = 0;
    std::array<Input, 16> input{};
    void Add(int location, int stream, Attribute format, int offset) {
        input[count++] = {uint8_t(location), uint8_t(stream), format, uint8_t(offset)};
    }
    bool operator==(const VertexLayout&) const = default;
};

// What a vertex input gets that the layout does not have.
enum class Missing : uint8_t { Zero, One, Integer };
// The specialisation constant for ProgramInfo::perSample: the stage with the copy of the screen, or -1
constexpr uint32_t kScreenStageConstant = 31;
struct ProgramInfo {
    std::string name;
    const uint32_t* vertex = nullptr;  // SPIR-V; stays valid
    size_t vertexBytes = 0;
    const uint32_t* fragment = nullptr;
    size_t fragmentBytes = 0;
    // Null, or the fragment shader in place of the other with several samples: it runs for each of them, and finds those of
    // the last Copy with `samples` in set 2, binding 0
    const uint32_t* perSample = nullptr;
    size_t perSampleBytes = 0;
    std::vector<int32_t> constants;    // specialisation constants 0.. of both stages
    std::vector<Missing> inputs;       // by location: every input the vertex shader declares
};

enum class Compare : uint8_t { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class Factor : uint8_t {
    Zero, One, SrcColour, InvSrcColour, DstColour, InvDstColour, SrcAlpha, InvSrcAlpha, DstAlpha, InvDstAlpha,
    Constant, InvConstant, ConstantAlpha, InvConstantAlpha, SrcAlphaSaturate,
};
enum class BlendOp : uint8_t { Add, Subtract, ReverseSubtract, Min, Max };
enum class StencilOp : uint8_t { Keep, Zero, Replace, IncrementClamp, DecrementClamp, Invert, IncrementWrap, DecrementWrap };
enum class Topology : uint8_t { Points, Lines, LineStrip, Triangles, Strip, Fan, Quads };
// How many of so many corners make whole primitives. A rest shows nothing anywhere, but the PS Vita's graphics chip waits for the
// other half of a line for ever, and the console stops.
constexpr uint32_t Whole(Topology t, uint32_t corners) {
    switch (t) {
    case Topology::Points: break;
    case Topology::Lines: return corners & ~1u;
    case Topology::LineStrip: return corners < 2 ? 0 : corners;
    case Topology::Triangles: return corners - corners % 3;
    case Topology::Strip:
    case Topology::Fan: return corners < 3 ? 0 : corners;
    case Topology::Quads: return corners & ~3u;
    }
    return corners;
}
// The winding on the screen that is left out. Count: none, and where the stencil counts up for what Clockwise draws, it counts
// down for the other winding, and the other way round: both sides of a shadow volume in one draw.
enum class Cull : uint8_t { None, Clockwise, CounterClockwise, Count };
constexpr StencilOp Opposite(StencilOp op) {
    switch (op) {
    case StencilOp::IncrementClamp: return StencilOp::DecrementClamp;
    case StencilOp::DecrementClamp: return StencilOp::IncrementClamp;
    case StencilOp::IncrementWrap: return StencilOp::DecrementWrap;
    case StencilOp::DecrementWrap: return StencilOp::IncrementWrap;
    default: return op;
    }
}

// All bytes, no padding: compared and hashed as a block.
struct State {
    uint8_t blend = 0;
    Factor source = Factor::One, destination = Factor::Zero;
    BlendOp blendOp = BlendOp::Add;
    uint8_t writeMask = 15;  // R 1, G 2, B 4, A 8
    uint8_t depthTest = 1, depthWrite = 1;
    Compare depthFunc = Compare::LessEqual;
    Cull cull = Cull::CounterClockwise;
    uint8_t stencil = 0;
    Compare stencilFunc = Compare::Always;
    StencilOp stencilFail = StencilOp::Keep, stencilDepthFail = StencilOp::Keep, stencilPass = StencilOp::Keep;
    uint8_t stencilKeep = 0;  // the bits of the stencil that no test looks at and no operation changes
    Topology topology = Topology::Triangles;
    bool operator==(const State& o) const { return !std::memcmp(this, &o, sizeof *this); }
};
static_assert(sizeof(State) == 16);

enum class Address : uint8_t { Wrap, Mirror, Clamp, Border };
enum class Filter : uint8_t { None, Point, Linear, Anisotropic };
struct Sampler {
    Address u = Address::Wrap, v = Address::Wrap, w = Address::Wrap;
    Filter minify = Filter::Linear, magnify = Filter::Linear, mip = Filter::Linear;
    uint8_t anisotropy = 1;
    int8_t lodBias = 0;  // sixteenths
    uint8_t firstLevel = 0;
    uint8_t whiteBorder = 0;
    uint32_t Key() const {
        return uint32_t(u) | uint32_t(v) << 2 | uint32_t(w) << 4 | uint32_t(minify) << 6 | uint32_t(magnify) << 8 |
               uint32_t(mip) << 10 | uint32_t(anisotropy & 31) << 12 | uint32_t(firstLevel & 15) << 17 |
               uint32_t(whiteBorder & 1) << 21 | uint32_t(uint8_t(lodBias)) << 22;
    }
    static Sampler FromKey(uint32_t key);
};

constexpr int kUniformBlocks = 4, kTextures = 5;  // texture 4 is a cube

struct Rect { int x = 0, y = 0, w = 0, h = 0; bool operator==(const Rect&) const = default; };

// What a draw sets up. For draws that come again in every picture it has a number (Device::Keep)
struct Setup {
    State state;
    Handle program = 0;
    uint8_t alphaReference = 0, stencilReference = 0;
    int8_t own = -1;                       // the stage whose texture each kept draw brings itself, -1: none
    uint8_t unused = 0;
    std::array<Handle, kTextures> texture{};
    std::array<uint32_t, kTextures> sampler{};       // Sampler::Key
    float depthBias = 0, slopeBias = 0;
    uint32_t blendColour = 0;              // RGBA8
    bool operator==(const Setup&) const = default;
};
// Where its vertices are
struct Source {
    std::array<Handle, 2> vertices{};      // kStream: the offset is into the frame's vertex stream
    std::array<uint32_t, 2> vertexOffset{};
    Handle indices = 0;                    // 16 bit; none: vertices one after the other
    uint16_t layout = 0, unused = 0;
    bool operator==(const Source&) const = default;
};
struct Draw : Setup, Source {
    uint32_t first = 0, count = 0;         // indices (or vertices)
    std::array<uint32_t, kUniformBlocks> uniform{};  // byte offsets into the frame's uniforms
    bool operator==(const Draw&) const = default;
};
// One line of the PS Vita's cache in place of a Draw
struct KeptDraw {
    uint16_t setup = 0, source = 0;        // their numbers
    uint32_t first = 0, count = 0;
    std::array<uint32_t, kUniformBlocks> uniform{};  // with kLasting: into the constants that last
    Handle texture = 0;                    // for Setup::own
};
static_assert(sizeof(KeptDraw) == 32);
constexpr uint32_t kLasting = 0x80000000;
constexpr size_t kLastingBytes = 1 << 20;  // so many of them at most

struct Command {
    enum Kind : uint8_t { SetTarget, Clear, Copy, Viewport, DrawIndexed, DrawKept, BeginQuery, EndQuery, Turn } kind;  // (Turn: never
                               // in a finished frame, see Device::Split)
    uint8_t mask = 0;          // Clear: 1 colour, 2 depth, 4 stencil
    uint8_t stencil = 0;
    bool sharp = false;        // Copy: made larger with FSR 1
    bool samples = false;      // Copy: each sample besides, for ProgramInfo::perSample
    uint32_t index = 0;        // DrawIndexed: into draws; DrawKept: into kept; queries: the number
    uint32_t count = 0;        // DrawKept: so many
    Handle colour = 0, depth = 0;      // SetTarget; Copy: from, to
    Rect rect;                 // Viewport; Clear and Copy: empty for all
    Rect source;               // Copy; Viewport: nothing is drawn outside of it, empty: all
    float clearDepth = 1;
    uint32_t clearColour = 0;  // RGBA8
};

// Data of a frame that belongs to something that moves: `key` is the same in the next frame. See render/gpu_blend.h.
struct Moving {
    enum Kind : uint8_t {
        View,      // four rows of view * projection and the eye
        Rigid,     // three rows of a matrix: turned, not only pushed
        Skin,      // the same of many bones
        Values,    // floats; `inputs` vectors of four from `group` on are scrolls and go round at 1
        Vertices,
    };
    static constexpr uint32_t kNoIds = 0xffffffff;
    uint64_t key = 0;
    Kind kind = Values;
    uint8_t inputs = 0;          // Vertices: the locations that move, a bit each; 0 is the place
    uint8_t group = 1;           // Vertices with ids: so many for each id
    uint16_t layout = 0, stride = 0;
    uint32_t at = 0, bytes = 0;  // in the frame's uniforms or vertices
    uint32_t ids = kNoIds;       // into Frame::ids: particles come and go, each has its number
    float limit = 1e9f;          // what goes farther from one frame to the next did not move there
    float leap = 1e9f;           // nor what goes farther than this and three times as far as in the frame before
    bool main = false;           // View: the player's own, not a mirror's or a light's
    bool grows = false;          // Vertices with ids: a line that got longer during the step, its newest element first
};

// Vertices on the screen (x and y in pixels) that mark a place in the world. They are made for the frame's camera; when
// the picture gets a later one (Device::SetLate) they go with their place.
struct Anchor {
    uint32_t at = 0;             // in the frame's vertices
    uint16_t stride = 0, count = 0;
    bool matrix = false;         // instead: in the frame's uniforms, x and four floats further y of a matrix' place
    float place[3]{}, half[2]{};  // half: of the screen, in the vertices' pixels
};

// A thing the player holds with the mouse: three rows of a matrix in the frame's uniforms
struct Held {
    enum Kind : uint8_t { None, Cursor, Aim } kind = None;
    uint32_t at = 0;
};
// Where such things are when a picture is drawn, later than the frame was made (Device::SetHand)
struct Hand {
    bool cursor = false, aim = false;
    bool follows = false;  // the cursor lies on the ground under `pointer`, a point of the picture: -1..1, to the right and
    float pointer[2]{};    // up. Else at `place`
    float place[3]{}, normal[3]{0, 1, 0}, reach = 0;  // the ground at the cursor's place in the frame, and how far it goes on
    float beside[3]{};   // and so far from that point
    float rows[12]{};    // the aim: its axes, and its place as seen from the camera
};

// Bytes that are not set to 0 when there come more of them: all are written right after
template <class T> struct Unset : std::allocator<T> {
    template <class U> struct rebind { using other = Unset<U>; };
    template <class U> void construct(U* at) { ::new (static_cast<void*>(at)) U; }
    template <class U, class... A> void construct(U* at, A&&... a) { ::new (static_cast<void*>(at)) U(std::forward<A>(a)...); }
};
using Bytes = std::vector<uint8_t, Unset<uint8_t>>;

struct Frame {
    std::vector<Command> commands;
    std::vector<Draw> draws;
    std::vector<KeptDraw> kept;
    Bytes uniforms, vertices;
    std::vector<Moving> moving;
    std::vector<uint64_t> ids;
    std::vector<Anchor> anchors;
    std::vector<Held> held;
    bool cut = false;    // another scene or another place of the camera: nothing leads here from the frame before
    Handle present = 0;  // the texture that goes to the display
    uint64_t number = 0;
    // What a second thread recorded of it (Device::Split), until Join puts it between the rest
    std::unique_ptr<Frame> beside;
    bool apart = false;
    uint32_t alignment = 16;       // of the places of constants
    std::vector<Command> joined;   // room for Join
    void Join();
    void Reset();
};

struct Stats { uint32_t draws = 0, triangles = 0, targets = 0, copies = 0; size_t uniformBytes = 0, vertexBytes = 0; };

// What the kept draws have in common, by number
struct Tables {
    std::vector<Setup> setups{1};
    std::vector<Source> sources{1};
    Bytes constants;             // that last
    uint32_t generation = 0;     // another one: the numbers stand for other things now, else there are only more
};
// Kept draws as whole ones, one after the other. `constants`: how far those that last are behind the frame's
class Unfold {
public:
    Unfold(const Tables& tables, uint32_t constants) : tables_(tables), constants_(constants) {}
    const Draw& operator()(const KeptDraw& kept) {
        if (setup_ != kept.setup) static_cast<Setup&>(draw_) = tables_.setups[setup_ = kept.setup];
        if (source_ != kept.source) static_cast<Source&>(draw_) = tables_.sources[source_ = kept.source];
        draw_.first = kept.first, draw_.count = kept.count;
        for (size_t i = 0; i < kUniformBlocks; ++i)
            draw_.uniform[i] = kept.uniform[i] & kLasting ? constants_ + (kept.uniform[i] & ~kLasting) : kept.uniform[i];
        if (draw_.own >= 0) draw_.texture[size_t(draw_.own)] = kept.texture;
        return draw_;
    }

private:
    const Tables& tables_;
    Draw draw_;
    uint32_t constants_, setup_ = 0, source_ = 0;
};

class Blend;

// The games' side.
class Device {
public:
    // `pixels`: TextureSize(info) bytes, or null (undefined content).
    Handle CreateTexture(const TextureInfo& info, const void* pixels, std::string name = {});
    // Texels the launcher put into the PS Vita's own order (platform/vita_formats.h), for its backend alone
    Handle CreateNative(const TextureInfo& info, const vita::Texture& head, const void* texels);
    void UpdateTexture(Handle texture, const void* pixels);
    TextureInfo Info(Handle texture) const;
    Handle CreateBuffer(const void* data, size_t bytes, bool indices);
    void UpdateBuffer(Handle buffer, const void* data, size_t bytes);  // the size stays or shrinks
    void DestroyBufferLater(Handle buffer);  // the frame being recorded may have draws of it
    Handle CreateProgram(ProgramInfo info);
    uint16_t Layout(const VertexLayout& layout);  // the same number for the same layout
    void DestroyTexture(Handle texture);
    void DestroyBuffer(Handle buffer);

    // One frame. Uniform and vertex data is copied; the offsets stay valid for the frame.
    void Begin();
    void SetTarget(Handle colour, Handle depth);
    void SetViewport(const Rect& rect, const Rect& part = {});
    void Clear(uint8_t mask, uint32_t colour, float depth, uint8_t stencil, const Rect& rect = {});
    // Whole depth buffers too, but no parts of them
    void Copy(Handle from, Handle to, const Rect& source = {}, const Rect& destination = {}, bool sharp = false, bool samples = false);
    uint32_t Uniform(const void* data, size_t bytes);
    uint8_t* Vertices(size_t bytes, size_t stride, uint32_t& offset);  // valid until the next call
    void Add(const Draw& draw);
    const uint8_t* Uniforms() const { return Recording().uniforms.data(); }  // of this frame, until more come
    size_t CountDraws() const { return Recording().draws.size() + Recording().kept.size(); }  // that the calling thread has recorded of it

    // Draws that come again in every picture. What they have in common gets a number, and constants that never change a
    // place for KeptDraw::uniform: the same things the same one. 0: there is no room for more
    uint16_t Keep(const Setup& setup);
    uint16_t Keep(const Source& source);
    uint32_t KeepUniform(const void* data, size_t bytes);
    // `joins`: a list of whole triangles with indices, which can become one draw with those before it
    void Add(const KeptDraw& draw, bool joins);
    // All numbers and places are free again once no frame with them is drawn any more. Until then nothing can be kept, and
    // none of them is to be used again
    void ForgetKept();
    bool CanKeep() const;
    const Tables& Kept() const { return tables_; }
    // The same while two threads record
    bool HasOwnTexture(uint16_t setup) const;
    Setup GetSetup(uint16_t setup) const;
    ProgramInfo GetProgram(Handle program) const;
    void GetKept(uint32_t uniform, void* data, size_t bytes) const;

    void BeginQuery(uint32_t number);
    void EndQuery(uint32_t number);
    void End(Handle present);  // the frame is complete: it is the shown one from now on
    // Two threads record one frame: the one that began it, and a second one. The frame is cut into turns; in each comes first what
    // the second one records and then what the first one does, and each of them says for itself when its next one begins. Until Join
    // both have a list and streams of their own, so that nobody waits. Textures, buffers and numbers (Keep) are there for both; all
    // that is about the frame as a whole is for the first one. A target that a turn sets although it is set already counts for
    // nothing: neither can know what the other one left.
    void Split();
    void NextTurn();
    void Join();  // the second one is through with its last turn
    // End makes one list of the two, unless whoever reads the frame has a thread of his own for that: then he calls Frame::Join
    // before anything else
    void SetJoinsLater(bool on) { joinsLater_ = on; }
    Frame& ShownToJoin() { return *shown_; }
    // What the calling thread records in between as the second one (Second) is for nobody. Not while two threads record
    void BeginUnseen();
    void EndUnseen();
    // As long as it lives the calling thread is the second one. That can be the first one itself: then it does one part after the other
    class Second {
    public:
        Second() { who_.store(ThisThread(), std::memory_order_relaxed); }
        ~Second() { who_.store(0, std::memory_order_relaxed); }
        Second(const Second&) = delete;
        Second& operator=(const Second&) = delete;
        static bool IsThis() {
            const uintptr_t who = who_.load(std::memory_order_relaxed);
            return who && who == ThisThread();
        }

    private:
        inline static std::atomic<uintptr_t> who_ = 0;
    };

    // `record` makes a whole frame of its own, from Begin to End, that has nothing to do with the game's; the one being recorded
    // goes on after it
    template <class F>
    void Between(F&& record) {
        std::swap(recording_, held_);
        const bool following = std::exchange(following_, false);
        record();
        following_ = following;
        std::swap(recording_, held_);
    }

    // Pictures between two frames (render/gpu_blend.h). Off: nothing is kept for them.
    void SetFollowing(bool on) { following_ = on; }
    bool Following() const { return following_; }
    void Follow(const Moving& moving) { if (following_) recording_->moving.push_back(moving); }
    uint32_t FollowIds(const uint64_t* ids, size_t count);
    void Follow(const Anchor& anchor) { if (following_) recording_->anchors.push_back(anchor); }
    void Follow(const Held& held) { if (following_) recording_->held.push_back(held); }
    void Cut() { recording_->cut = true; }
    uint64_t FrameNumber() const { return frame_; }  // of the frame being recorded
    Stats LastStats() const;  // of the shown frame
    size_t HalfPrimitives() const { return halves_.size(); }  // kinds of draws that ended with one
    // The samples a query of a finished frame passed; false: not known yet.
    bool QueryResult(uint32_t number, uint64_t& samples) const;

    // The backend's side.
    // Contents on their way to the graphics chip. `= {}` and clear() keep a list's memory: with that everything a level has on
    // the chip stayed in the heap a second time, and after the level's end, too. Only what gets new contents now and then
    // (films, moving vertices) keeps it.
    struct Contents : std::vector<uint8_t> {
        using std::vector<uint8_t>::vector;
        using std::vector<uint8_t>::operator=;
        bool again = false;
        void Taken() { if (again) clear(); else GiveBack(); }
        void GiveBack() { std::vector<uint8_t>().swap(*this); }
    };
    struct TextureSlot {
        TextureInfo info;
        std::string name;
        Contents pixels;
        std::shared_ptr<const vita::Texture> native;
        bool alive = false, dirty = false;
    };
    struct BufferSlot { Contents data; size_t bytes = 0; bool indices = false, alive = false, dirty = false; };
    const Frame& Shown() const { return *shown_; }
    // The moment the next picture shows: 1 the shown frame, less: on the way to it from the one before
    void SetFraction(float fraction) { fraction_ = fraction; }
    // The player turned the camera since the shown frame was made: for the next pictures the world moves by this under
    // its camera instead (three rows of four: a turn and a way). Null: it did not.
    void SetLate(const float* moved);
    // What the player holds is there by now, for the next pictures. Null: where the frames have it.
    void SetHand(const Hand* hand) { hand_ = hand ? *hand : Hand(); }
    // Where the last picture had the cursor; false: it had none
    bool ShownCursor(float (&place)[3]) const;
    // Over copies of the shown frame's streams
    void BlendInto(uint8_t* uniforms, uint8_t* vertices);
    size_t BlendCount() const;
    std::vector<TextureSlot>& Textures() { return textures_; }
    std::vector<BufferSlot>& Buffers() { return buffers_; }
    const std::vector<ProgramInfo>& Programs() const { return programs_; }
    const std::vector<VertexLayout>& Layouts() const { return layouts_; }
    std::vector<Handle> TakeDirtyTextures(), TakeDirtyBuffers();
    std::vector<Handle> TakeDeadTextures(), TakeDeadBuffers();
    void SetQueryResult(uint32_t number, uint64_t samples);
    void SetUniformAlignment(uint32_t bytes) { uniformAlignment_ = bytes; }
    // A pixel program of this device can read the pixel it is about to change: no copy of the picture is needed for that.
    void SetReadsPicture(bool on) { readsPicture_ = on; }
    bool ReadsPicture() const { return readsPicture_; }
    // After the device was lost or replaced nothing is on the GPU; textures and buffers keep no copy, so the game has
    // to load again.
    void Reset();

private:
    // While two threads record, making something is for one after the other
    struct Lock : std::mutex {
        Lock() = default;
        Lock(Lock&&) noexcept {}
        Lock& operator=(Lock&&) noexcept { return *this; }
    };
    class Making {
    public:
        explicit Making(const Device& device) : lock_(device.split_ ? &device.lock_ : nullptr) { if (lock_) lock_->lock(); }
        ~Making() { if (lock_) lock_->unlock(); }
        Making(const Making&) = delete;
        Making& operator=(const Making&) = delete;

    private:
        Lock* lock_;
    };
    Handle NewTexture(const TextureInfo& info, const void* pixels, size_t bytes, std::string name);
    Frame& Recording() const { return Second::IsThis() ? *recording_->beside : *recording_; }
    uint32_t WholeOnly(Handle program, Topology topology, uint32_t corners);

    std::vector<TextureSlot> textures_{1};
    std::vector<BufferSlot> buffers_{1};
    std::vector<ProgramInfo> programs_{1};
    std::vector<VertexLayout> layouts_{1};
    std::vector<Handle> freeTextures_, freeBuffers_, dirtyTextures_, dirtyBuffers_, deadTextures_, deadBuffers_, dyingBuffers_;
    std::unique_ptr<Frame> recording_ = std::make_unique<Frame>(), shown_ = std::make_unique<Frame>();
    std::unique_ptr<Frame> older_ = std::make_unique<Frame>(), held_ = std::make_unique<Frame>();
    mutable Lock lock_;
    bool split_ = false;  // changes only while the second thread has nothing to do
    std::shared_ptr<Blend> blend_;
    bool following_ = false, prepared_ = false, late_ = false, readsPicture_ = false, joinsLater_ = false;
    float fraction_ = 1;
    float moved_[12]{};
    Hand hand_;
    float cursor_[3]{};
    bool showsCursor_ = false;
    std::vector<uint64_t> queries_;
    uint32_t uniformAlignment_ = 256;
    uint64_t frame_ = 0;
    Tables tables_;
    std::unordered_multimap<uint32_t, uint32_t> setupsByHash_, sourcesByHash_, constantsByHash_;
    uint64_t forgetAt_ = 0;  // the frame that clears them
    std::set<std::tuple<Handle, Topology, uint32_t>> halves_;
};
Device& Get();

}  // namespace fsw::gpu
