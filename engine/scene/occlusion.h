#pragma once
// A small depth buffer of the level's walls, floors and roofs, drawn by a CPU core while the main thread still culls and
// lights: a mesh whose box lies behind it reaches no pixel and is not submitted ([vita] occlusion_buffer). In a street
// half of the draws are behind a house; the GPU would transform them all before it finds out.
//
// It errs to one side only. A cell (8 x 8 pixels) is covered by a face when its centre lies on the face and, at the
// face's outline, when the whole cell does; it holds the distance of the face's farthest point in it. A box is hidden
// when it stays behind every cell it touches even 30 cm nearer than it is.
//
// The faces come from meshes that never move and are drawn solid: add() for each, finish() once. Triangles that share an
// edge and a plane become one convex quad, small ones are left out, and every edge knows the face on its other side,
// whichever mesh that belongs to: where that mesh is in the picture as well and its face is seen from the same side, the
// edge is no outline.
//
// A picture goes from front to back: begin(), the boxes of the houses, present() for every mesh in the view, and then for
// one after the other covered(), and draw() if it is not. Most walls of a town stand behind another one.
//
// Of the five thousand faces that a street's picture goes through, some thirty hide everything that is hidden, and from
// picture to picture they are the same ones. So in a series of pictures draw() takes all faces of a mesh only when it comes
// into the view, and after that every face once in eight pictures, some of them in each, and notes which of them hide
// something. In between it takes only those. That may find less, never more, and what is hidden has no pixel: the picture is
// the same. The turns come faster when the camera flies, and after a jump all of them at once. A mesh that is not presented
// and drawn in a picture hides nothing in it, whatever it hid before.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "scene/float4.h"
#include "scene/scene_math.h"
#include "scene/viewport.h"

namespace fsw::scene {

struct ViewportState;

// The faces of the level that can hide something. Any number of buffers draw the same ones.
class OcclusionLevel {
public:
    // The sides a triangle is drawn from: Front when its corners run counter-clockwise on the screen (render::CullMode)
    enum Side : uint8_t { Front = 1, Back = 2 };
    struct Triangle {
        Vec3 p[3];
        uint8_t sides;
    };
    // The faces of one mesh of the level, the largest first
    struct Piece {
        uint32_t firstFace = 0, faces = 0;
    };
    // A box: its centre and its three half axes in world space
    struct Box {
        Vec3 centre, axis[3] = {};
        Box() = default;
        Box(const Vec3& c, const Vec3& half, const Mat4& world)
            : centre(TransformPoint(c, world)), axis{world.Row(0) * half.x, world.Row(1) * half.y, world.Row(2) * half.z} {}
    };

    // The next piece. Its index counts up from 0 with every call, also when none of its triangles is large enough. `group`: the
    // thing it belongs to, if there are pieces of things that take turns (a house and what stands for it in the distance): then an
    // edge goes on in the same piece, else in the same thing, before it goes on in any other one.
    size_t add(std::span<const Triangle> triangles, uint16_t group = 0);
    // No more pieces. Faces below kArea are left out, and the smallest beyond `limit`.
    void finish(size_t limit = 16000);
    const std::vector<Piece>& pieces() const { return m_pieces; }
    size_t faces() const { return m_faces.size(); }
    size_t bytes() const { return m_pieces.capacity() * sizeof(Piece) + m_faces.capacity() * sizeof(Face); }
    std::vector<Box> boxes;  // per piece the box of its whole mesh, where somebody asks for it (render/behind_walls.h)

private:
    template<int, int, int>
    friend class OcclusionView;
    static constexpr float kArea = .25f;  // square metres
    static constexpr uint16_t kNone = 0xffff;
    // Two cache lines of the Vita. A triangle repeats its last corner.
    struct alignas(32) Face {
        float x[4], y[4], z[4];
        uint16_t next[4];  // per edge, from corner k to the next: the face on the other side
        float area;
        uint16_t piece;
        uint8_t sides;
        bool triangle;
    };
    static_assert(sizeof(Face) == 64);

    std::vector<Triangle> m_triangles;     // from add() to finish()
    std::vector<uint32_t> m_from;          // the piece of each triangle
    std::vector<uint16_t> m_groups;        // of each piece
    std::vector<Piece> m_pieces;
    std::vector<Face> m_faces;
};

// The buffer of one camera, Width x Height cells.
//
// Strip: rows around the horizon that have finer cells besides, for a headset. Seen by a man who lies or crouches everything
// between the next wall's foot and the end of the town stands within a row or two of it, and in one of them the wall covers no
// whole cell: he would see through every wall just above the ground. The rows are level with the horizon however the head is
// tilted. To a man who stands they are of no use, and they take as long as all the rest: a series of pictures has them only while
// they hide something. They are tried for a round about once a second, and at once when the eye has risen, sunk or jumped.
template<int Width, int Height, int Strip = 0>
class OcclusionView {
public:
    static constexpr int kWidth = Width, kHeight = Height;
    static constexpr bool kFine = Strip > 0;
    static constexpr int kAcross = 2, kDown = 12;  // finer cells side by side and one above the other in one of the others
    using Box = OcclusionLevel::Box;

    // Before the first begin()
    void of(std::shared_ptr<const OcclusionLevel> level);

    // An empty buffer for this camera (`hExtend`: how much wider than 4:3 the picture is). Not `all`: this is the next
    // picture of a series, and draw() may leave out faces that hid nothing in the last ones.
    void begin(const ViewportState& view, float hExtend, bool all = true);
    // The same for a camera by its view matrix (z: the distance) and the tangents at the picture's edges
    void begin(const Mat4& view, float left, float right, float up, float down, float nearZ, bool all);
    // The same for a camera given by its clip space: clip[k] = the x, y and w of a world position's (x, y, z, 1), w its
    // distance ahead in metres, y upwards
    void begin(const float (&clip)[3][4], const Vec3& eye, float nearZ, bool all = true);
    // May any part of the box be in the picture? `nearest`: how far its nearest point is ahead of the camera
    bool inView(const Box& box, float* nearest) const;
    // The cells that a box in the view touches, the last ones included. False: it reaches too close to the camera to say
    struct Cells { int left, right, top, bottom; };
    bool cellsOf(const Box& box, Cells* cells) const;
    // Is a box that is in the view behind what has been drawn? `nearer`: added to every 1 / distance (a depth bias).
    // `asker`: a series of pictures notes which faces hid something. kAtOnce: here and now, for a picture whose pieces are drawn
    // and asked for in turn. Else below kAskers: when the next picture begins, and as many threads as there are askers may ask at
    // the same time, each under its own number (without the finer cells).
    static constexpr int kAtOnce = -1, kAskers = 2;
    bool covered(const Box& box, float nearer = 0, int asker = kAtOnce);
    enum class Result : uint8_t { Visible, Outside, Hidden };
    Result test(const Box& box, float nearer = 0, int asker = kAtOnce) {
        float nearest;
        return !inView(box, &nearest) ? Result::Outside : covered(box, nearer, asker) ? Result::Hidden : Result::Visible;
    }
    // A ball around a thing: the centre and the radius
    struct Ball { float x, y, z, radius; };
    // Four of them at once, each a bit of the answer: those that no pixel can come from, for they lie beside the picture or
    // behind what has been drawn. Of the others a box may say more. Without the finer cells.
    unsigned gone(const Ball* four, int asker = 0);

    // The picture draws this piece's mesh. For all of them before the first draw().
    void present(size_t piece) { m_present[piece] = m_picture; }
    // Draws its faces down to those that would not fill kLeast cells at the distance `nearest`.
    void draw(size_t piece, float nearest);
    // A box that a building fills (the level's own occluder records). Its sides may stick out of the walls, so it hides
    // only what lies past its far end.
    void block(const Box& box);

    // All of this picture is drawn, what follows are questions with an asker. Most things are far behind a wall that covers all
    // around them: for these the least of each kBlock x kBlock cells is enough. The answers are the same without it.
    void close();

    // Tests and tools
    int always = 0;  // the strip in every picture of a series (1) or in none (-1), not as it is worth it
    uint16_t cell(int x, int y) const { return m_cells[y][x]; }
    const uint16_t* row(int y) const { return m_cells[y]; }
    uint16_t fineCell(int x, int y) const { return m_fine[y][x]; }
    int fineTop() const { return m_fineTop; }  // the strip's first row; below 0: the horizon is not in the picture
    unsigned drawnFaces() const { return m_drawn; }
    unsigned finerBoxes() const { return m_finer; }  // hidden by nothing but the finer cells

protected:
    size_t stateBytes() const {
        return (m_present.capacity() + m_state.capacity() + m_passed.capacity() + m_keeps.capacity()) * sizeof(uint16_t) + m_worth.capacity();
    }

private:
    using Face = OcclusionLevel::Face;
    using Piece = OcclusionLevel::Piece;
    // What a face is good for in this picture: the side it is seen from, Cut: it reaches past the near plane, Coarse / Finer:
    // it may cover one of those cells
    enum : uint8_t { Front = OcclusionLevel::Front, Back = OcclusionLevel::Back, Sides = 3, Coarse = 4, Finer = 8, Cut = 16 };
    static constexpr float kLeast = 2;    // cells: smaller faces never hid a mesh of the game's levels
    // How far from an edge the picture's pixels may be off, in cells. The game's own frame: a pixel and a little, where the
    // output's pixels lie within it. A headset's eye is drawn as it is asked for here: half a pixel.
    static constexpr float kPixel = kFine ? .05f : .15f;
    static constexpr int kAbove = Strip / 2;  // rows of the strip above the horizon
    static constexpr unsigned kPays = 20;  // boxes that nothing but the strip hides: with fewer it is not worth its time
    static constexpr int kRest = 90;       // pictures of a series without it until it is tried again
    static constexpr uint16_t kNone = OcclusionLevel::kNone;
    static constexpr unsigned kRound = 8;  // turns of a series in which every face comes once
    static constexpr unsigned kShare = 32; // faces of a piece that have the same turn
    static constexpr float kTurn = .5f;    // metres of the camera's way that are a turn more
    static constexpr uint8_t kKept = 4;    // so many rounds a face is kept after it hid something
    struct Corners { F4 x, y, q; };        // on the screen, in cells; q = 1 / distance
    struct Eye { float x, y, w; };         // x and y times the distance w
    struct Frame {                         // world position -> Eye
        float m[4][3]{};
        alignas(16) float offset[3][4]{};  // its last row, for the centre of a box only
    };
    struct Eyes { F4 x, y, w; };           // of a box: the centre and the half axes

    bool strip(const Vec3& eye);
    static void set(Frame& frame, const Mat4& view, const Vec3 (&axis)[3], const float (&offset)[3]);
    void start(const Vec3& eye, float nearZ, float cellArea, bool all);
    static float area(const Corners& c);
    static bool thin(const F4& x, const F4& y, float area, bool triangle);
    Eye project(const Vec3& p) const;
    static Eyes eyes(const Box& box, const Frame& frame);
    struct Place { float x0, x1, y0, y1; };  // in cells, cut off at the picture's edges
    static Place placeOf(const Eyes& e);
    uint8_t look(const Face& face, Corners* out, float* area) const;
    uint8_t side(size_t face);
    void clipped(const Face& face);
    void fillCells(const Corners& c, unsigned outline, float area);
    void fillFine(const Corners& c, unsigned outline, float area);
    template<int W, int H, int Across, int Down>
    void fill(uint16_t (*into)[W + 8], uint16_t (*names)[W + 8], const Corners& c, unsigned outline, float area);
    template<int W>
    static bool behind(const uint16_t (*cells)[W + 8], int first, int count, int row, int last, int32_t q);
    bool behindBlocks(int first, int end, int row, int last, int32_t q) const;
    template<int W>
    void keep(const uint16_t (*names)[W + 8], int first, int count, int row, int last);
    void keep(uint16_t face);
    void note(int asker, int first, int end, int row, int last);
    void keepBehind();

    std::shared_ptr<const OcclusionLevel> m_level;
    const Face* m_faces = nullptr;         // the level's
    const Piece* m_pieces = nullptr;

    Frame m_frame;                         // the cells
    Frame m_edges;                         // kFine: the picture as it is, whose edges the tilted head's cells stick out of
    int m_fineTop = -1;
    int m_tries = kRound;                  // pictures of the series that still have the strip; below 0: so many had none
    Vec3 m_tried;                          // the eye in the last one that had it
    float m_near = .1f;
    float m_cellArea = 1;                  // the square metres that fill a cell at 1 m
    Vec3 m_eye;
    uint16_t m_picture = 1;                // counts up; 12 bits
    std::vector<uint16_t> m_present;       // per piece: its last picture
    std::vector<uint16_t> m_state;         // per face: the last picture that looked at it * 16 + what it is good for
    unsigned m_drawn = 0, m_finer = 0;
    alignas(16) uint16_t m_cells[kHeight][kWidth + 8]{};
    static constexpr int kBlock = 8, kBlocks = (kWidth + kBlock - 1) / kBlock, kBlockRows = (kHeight + kBlock - 1) / kBlock;
    bool m_closed = false;
    alignas(16) uint16_t m_least[kBlockRows][(kBlocks + 7) / 8 * 8 + 8]{};

    bool m_all = true;                     // not in a series
    uint16_t m_turn = 0;                   // of the series, the last of this picture's
    unsigned m_turns = 0;                  // the picture's turns
    std::vector<uint16_t> m_passed;        // per piece: the last turn that drew it
    std::vector<uint16_t> m_kept;          // the faces that hid something lately
    std::vector<uint8_t> m_worth;          // per face: how many rounds it still stays among them
    std::vector<uint16_t> m_keeps;         // per piece: how many of its faces are among them
    uint16_t m_face = kNone;               // the one being drawn, if it is to be noted
    alignas(16) uint16_t m_by[kHeight][kWidth + 8]{};  // per covered cell of a series: the face to note whose distance it holds
    static constexpr int kWords = (kWidth + 31) / 32;
    uint32_t m_behind[kAskers][kHeight][kWords]{};  // a bit for each cell that something was behind: their faces are noted before the next picture
    float m_size[3]{}, m_edge[4]{};        // of a ball with the radius 1: how far it reaches in x, y and w, and across the picture's edges
    static constexpr int kFineRows = kFine ? Strip * kDown : 1, kFineWidth = kFine ? kWidth * kAcross : 8;
    alignas(16) uint16_t m_fine[kFineRows][kFineWidth + 8]{}, m_fineBy[kFineRows][kFineWidth + 8]{};
};

// The game's camera: a level of its own and its picture
class OcclusionBuffer : public OcclusionView<120, 68> {
public:
    using Side = OcclusionLevel::Side;
    using Triangle = OcclusionLevel::Triangle;
    using Piece = OcclusionLevel::Piece;
    static constexpr Side Front = OcclusionLevel::Front, Back = OcclusionLevel::Back;
    size_t add(std::span<const Triangle> triangles, uint16_t group = 0) { return m_own->add(triangles, group); }
    void finish(size_t limit = 16000) {
        m_own->finish(limit);
        of(m_own);
    }
    const std::vector<Piece>& pieces() const { return m_own->pieces(); }
    size_t faces() const { return m_own->faces(); }
    size_t bytes() const { return m_own->bytes() + stateBytes(); }
    const std::shared_ptr<OcclusionLevel>& level() const { return m_own; }

private:
    std::shared_ptr<OcclusionLevel> m_own = std::make_shared<OcclusionLevel>();
};

}  // namespace fsw::scene
