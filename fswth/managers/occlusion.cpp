#include "fswth/managers/occlusion.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <typeinfo>
#include <vector>

#include "engine/platform/log.h"
#include "fswth/libraries/graphic/graphicxb/WorldTriangles.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroPaletteMesh.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/beside.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/split_screen.h"
#include "scene/occlusion.h"

namespace fswth::occlusion {

using fsw::scene::F4;
using fsw::scene::OcclusionBuffer;
using fsw::scene::Vec3;

// A man's box goes from hand to hand (CHuman::UpdateBound): what he holds reaches this far beyond it. Whatever else has bones needs less
static constexpr float HELD = 0.8f;
static constexpr float CORNER = 1.7321f;  // of a cube

struct View {
    float clip[3][4];
    ZeroVector3 eye;
    float nearPlane;
};

static View GetView() {
    const XBVideo &video = *XBVideo::GetVideo();
    const ZeroCamera &camera = *video._pCamera;
    static constexpr int ROWS[3] = {0, 1, 3};
    View view;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++)
            view.clip[i][k] = video._ViewProjMatrix[ROWS[i]][k];
    view.eye = camera._WorldMtx.posit___;
    // (a wall that is still nearer may be cut away in the picture: CSceneManager::RenderAll)
    view.nearPlane = std::max(camera.viewport.nearPlane, s__nearPlane);
    return view;
}

static std::unique_ptr<OcclusionBuffer> g_pWalls;  // the depth picture of what the level draws itself
static constexpr size_t MOST_FACES = 24000;        // of its walls, the largest ones: 1.5 MiB. With all of mission 5's 54,000 it hides one part in 25 more
static bool g_bFinished, g_bReady;
static uint32_t g_nFaces;
static std::atomic<uint32_t> g_nAsked, g_nHidden, g_nParts, g_nHiddenParts;  // two cores ask
static uint64_t g_nAll[4];                                                   // the same of all pictures before
static uint32_t g_nPictures;
static Beside g_Beside;
static std::optional<View> g_Prepared;
static View g_View;  // of the picture that is there
static bool g_bCut;  // the camera is somewhere else than in the picture before
// Prepare's job goes on with the questions if they are there when it has drawn, else they are a job of their own
enum TStage { DRAWING, DRAWN, ASKED };
static std::atomic<int> g_nStage = DRAWN;
static struct {
    void (*pAsk)(void *, uint32_t);
    void *pData;
    uint32_t count, done;
    std::atomic<bool> bEnd;
    bool bTaken;  // the job was taken back: nobody is at it, and there is nothing to wait for
} g_Ahead;

// What the level draws
struct Level {
    struct Node : LevelNode {
        ZeroMatrix world;
        uint32_t first;  // of its parts
        uint16_t count, solid;
    };
    std::vector<Node> nodes;      // once all are there, by the address of their object
    std::vector<Bounds> parts;    // half.x < 0: nobody knows it
    std::vector<OcclusionBuffer::Box> walls;  // the box around each piece
    std::vector<uint8_t> marks;   // for each piece
    uint16_t things = 0;
};
static Level g_Level;
static std::vector<uint16_t> g_Given;   // that Prepare has been given
static std::vector<uint16_t> g_Hiding;  // those that have something in the depth picture

struct Water {
    static constexpr int WIDTH = OcclusionBuffer::kWidth, HEIGHT = OcclusionBuffer::kHeight;
    struct Row {  // a bit for each cell
        uint64_t low = 0, high = 0;
        explicit operator bool() const { return low | high; }
        // The first and the last cell that has one
        int GetFirst() const { return low ? std::countr_zero(low) : 64 + std::countr_zero(high); }
        int GetLast() const { return high ? 127 - std::countl_zero(high) : 63 - std::countl_zero(low); }
        void Spread(int cells);
    };

    bool any = false, all = false;  // something is seen in it, and nobody knows what
    float clip = 0.0f;              // the height at which it mirrors
    float place[4][3] = {};         // a place in the world -> x and y in cells, times the distance, and the distance
    Row rows[HEIGHT];               // where somebody looks into the mirror's picture
    float left = 0.0f, right = WIDTH, top = 0.0f, bottom = HEIGHT;  // all of these cells lie in there
    // The planes through the eye and those four sides as they are for a thing that stands above the water, of the length 1 and
    // facing in: a line for each part of the plane
    alignas(16) float sides[4][4] = {};
};
static Water g_Water;

void Open() {
    Clear();
    g_pWalls = std::make_unique<OcclusionBuffer>();
}

void Clear() {
    EndAhead();
    g_Prepared.reset();
    g_pWalls.reset();
    g_bFinished = g_bReady = false;
    g_Water = {};
    g_Level = {};
    g_Given.clear();
    g_Hiding.clear();
}

// Drawn solid and with no holes
static bool IsSolid(const ZeroMaterial &material) {
    static constexpr uint32_t HOLES = 0x200;
    switch (material._Attrib.type) {
    case MTL_TYPE_NORMAL:
    case MTL_TYPE_SPEC:
    case MTL_TYPE_BUMP:
    case MTL_TYPE_BUMPSPEC:
        return !(material._Attrib.flags & (MTL_FLAG_TRANSLUCENT | MTL_FLAG_DISABLEZWRITE)) && !(material._AttribFlags & HOLES) &&
               static_cast<const XBMaterial &>(material).GetOwnRender() == XBMaterial::RENDER_DRAW;
    default:
        return false;
    }
}

// The sides it is drawn from. (What runs clockwise on the screen isn't: XBMaterials.cpp.) Whole houses are drawn from both
static uint8_t GetSides(const ZeroMaterial &material) {
    return material._Attrib.flags & MTL_FLAG_DOUBLESIDED ? OcclusionBuffer::Front | OcclusionBuffer::Back : OcclusionBuffer::Front;
}

static uint16_t CountSolid(const ZeroMesh &mesh) {
    uint16_t count = 0;
    for (short i = 0; i < mesh._paMaterials.GetCount(); i++)
        count = static_cast<uint16_t>(count + IsSolid(*mesh._paMaterials[i]));
    return count;
}

namespace {
struct Extent {
    ZeroVector3 low, high;
    bool any = false;
    void Add(const ZeroVector3 &p) {
        if (!any)
            low = high = p, any = true;
        low.Set(std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z));
        high.Set(std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z));
    }
    Bounds GetBounds() const { return any ? Bounds{(low + high) * 0.5f, (high - low) * 0.5f} : Bounds{ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(-1.0f, 0.0f, 0.0f)}; }
};
}  // namespace

static OcclusionBuffer::Box ToBox(const Bounds &bounds, float fMore) {
    OcclusionBuffer::Box box;
    box.centre = {bounds.centre.x, bounds.centre.y, bounds.centre.z};
    box.axis[0].x = bounds.half.x + fMore;
    box.axis[1].y = bounds.half.y + fMore;
    box.axis[2].z = bounds.half.z + fMore;
    return box;
}

static void AddNode(ZeroObject &object, uint16_t thing) {
    ZeroMesh *mesh = object._pMesh;
    if (mesh && !(mesh->_Flags & 1) && typeid(*mesh) == typeid(ZeroMesh) && mesh->_paMaterials.GetCount() > 0) {
        static WorldTriangles s_Drawn;
        static std::vector<OcclusionBuffer::Triangle> s_Walls;
        s_Walls.clear();
        Extent walls;
        const uint32_t first = static_cast<uint32_t>(g_Level.parts.size());
        const short count = mesh->_paMaterials.GetCount();
        for (short i = 0; i < count; i++) {
            const ZeroRenderDescriptor *desc = mesh->GetPrimitive(i);
            Extent part;
            if (desc && s_Drawn.Read(*desc, object._WorldMtx)) {
                const auto &places = s_Drawn.places;
                const auto &corners = s_Drawn.corners;
                for (uint16_t corner : corners)
                    part.Add(places[corner]);
                for (size_t k = 0; IsSolid(*mesh->_paMaterials[i]) && k < corners.size(); k += 3) {
                    OcclusionBuffer::Triangle &triangle = s_Walls.emplace_back();
                    triangle.sides = GetSides(*mesh->_paMaterials[i]);
                    for (size_t c = 0; c < 3; c++) {
                        const ZeroVector3 &p = places[corners[k + c]];
                        triangle.p[c] = {p.x, p.y, p.z};
                        walls.Add(p);
                    }
                }
            }
            g_Level.parts.push_back(part.GetBounds());
        }
        uint16_t piece = LevelNode::NONE;
        if (!s_Walls.empty() && g_Level.walls.size() < LevelNode::NONE) {
            piece = static_cast<uint16_t>(g_pWalls->add(s_Walls, thing));
            g_Level.walls.push_back(ToBox(walls.GetBounds(), 0.0f));
        }
        g_Level.nodes.push_back({{&object, mesh, nullptr, piece}, object._WorldMtx, first, static_cast<uint16_t>(count), CountSolid(*mesh)});
        mesh->_Standing.SetMeasured();
    }
    for (ZeroObject *child = object.GetChild(); child; child = child->GetSibling())
        AddNode(*child, thing);
}

void AddLevel(ZeroObject &Root) {
    if (g_pWalls && !g_bFinished)
        AddNode(Root, ++g_Level.things);
}

void Finish() {
    if (!g_pWalls || g_bFinished)
        return;
    g_pWalls->finish(MOST_FACES);
    g_bFinished = true;
    g_Level.parts.shrink_to_fit();
    g_Level.nodes.shrink_to_fit();
    g_Level.marks.assign(g_Level.walls.size(), 0);
    std::ranges::sort(g_Level.nodes, std::less<>(), &Level::Node::object);
    for (Level::Node &node : g_Level.nodes)
        node.parts = &g_Level.parts[node.first];
}

const LevelNode *FindLevelNode(const ZeroObject &Object) {
    const auto node = std::ranges::lower_bound(g_Level.nodes, &Object, std::less<>(), &Level::Node::object);
    if (!g_bFinished || node == g_Level.nodes.end() || node->object != &Object)
        return nullptr;
    const ZeroMesh *mesh = Object._pMesh;
    const bool bSame = mesh == node->mesh && mesh->_Standing.IsMeasured() && mesh->_paMaterials.GetCount() == node->count && CountSolid(*mesh) == node->solid &&
                       !std::memcmp(&Object._WorldMtx, &node->world, sizeof node->world);
    return bSame ? &*node : nullptr;
}

static void Draw(const View &view, std::span<const uint16_t> walls) {
    OcclusionBuffer &buffer = *g_pWalls;
    // One window's pictures are a series, several windows take turns with cameras of their own
    buffer.begin(view.clip, {view.eye.x, view.eye.y, view.eye.z}, view.nearPlane, split_screen::IsActive());
    for (uint16_t piece : walls)
        buffer.present(piece);
    g_Hiding.clear();
    for (uint16_t piece : walls) {
        float nearest;
        if (!buffer.inView(g_Level.walls[piece], &nearest))
            continue;
        const unsigned before = buffer.drawnFaces();
        buffer.draw(piece, nearest);
        if (buffer.drawnFaces() != before)
            g_Hiding.push_back(piece);
    }
    buffer.close();
}

static bool IsCut(const View &from, const View &to) {
    const ZeroVector3 way = to.eye - from.eye;
    const float *a = from.clip[2], *b = to.clip[2];  // the distance ahead: its axis is where the camera looks
    return way.Dot(way) > 1.0f || a[0] * b[0] + a[1] * b[1] + a[2] * b[2] < 0.98f;
}

static void GoAhead() {
    for (; g_Ahead.done < g_Ahead.count && !g_Ahead.bEnd.load(std::memory_order_relaxed); g_Ahead.done++)
        g_Ahead.pAsk(g_Ahead.pData, g_Ahead.done);
}

void Prepare(std::span<const uint16_t> walls) {
    if (!g_pWalls || !picture::g_Options.occlusion || !picture::g_Options.beside)
        return;
    EndAhead();
    Finish();
    g_Prepared = GetView();
    g_bCut = !g_bReady || IsCut(g_View, *g_Prepared);
    g_Given.assign(walls.begin(), walls.end());
    g_nStage.store(DRAWING, std::memory_order_relaxed);
    g_Ahead.bTaken = false;
    g_Beside.Start([](void *) {
        Draw(*g_Prepared, g_Given);
        int stage = DRAWING;
        if (!g_nStage.compare_exchange_strong(stage, DRAWN, std::memory_order_acq_rel))
            GoAhead();
    });
}

void AskAhead(void (*pAsk)(void *pData, uint32_t nPiece), void *pData, uint32_t nPieces) {
    if (!g_Prepared || !g_bReady || !nPieces)
        return;
    g_Ahead.pAsk = pAsk;
    g_Ahead.pData = pData;
    g_Ahead.count = nPieces;
    int stage = DRAWING;
    if (!g_nStage.compare_exchange_strong(stage, ASKED, std::memory_order_acq_rel))
        g_Beside.Start([](void *) { GoAhead(); });
}

uint32_t EndAhead() {
    if (!g_Ahead.count) {
        if (!g_Ahead.bTaken)
            g_Beside.Wait();
        return 0;
    }
    g_Ahead.bEnd.store(true, std::memory_order_relaxed);
    g_Ahead.bTaken = g_Beside.TakeBack();
    if (g_Ahead.bTaken && g_nStage.load(std::memory_order_relaxed) != DRAWN)
        g_Prepared.reset();  // that core had no time: nobody has drawn it
    g_Ahead.bEnd.store(false, std::memory_order_relaxed);
    g_Ahead.count = 0;
    return std::exchange(g_Ahead.done, 0);
}

// Whether all that hides something in the prepared picture is in this one
static bool AreThere(std::span<const uint16_t> walls) {
    if (g_Hiding.empty())
        return true;
    for (uint16_t piece : walls)
        g_Level.marks[piece] = 1;
    const bool bAll = std::ranges::all_of(g_Hiding, [](uint16_t piece) { return g_Level.marks[piece]; });
    for (uint16_t piece : walls)
        g_Level.marks[piece] = 0;
    return bAll;
}

static void AddUp() {
    int i = 0;
    for (std::atomic<uint32_t> *count : {&g_nAsked, &g_nHidden, &g_nParts, &g_nHiddenParts})
        g_nAll[i++] += count->exchange(0, std::memory_order_relaxed);
}

bool Begin(std::span<const uint16_t> walls) {
    EndAhead();
    g_nFaces = 0;
    AddUp();
    bool bHolds = false;
    if (g_pWalls && picture::g_Options.occlusion) {
        Finish();
        const View view = GetView();
        bHolds = g_Prepared && !std::memcmp(&view, &*g_Prepared, sizeof(View)) && AreThere(walls);
        if (!bHolds) {
            g_bCut = !g_bReady || IsCut(g_View, view);
            Draw(view, walls);
        }
        g_View = view;
        g_nFaces = g_pWalls->drawnFaces();
        g_nPictures++;
        g_bReady = true;
    } else {
        g_bReady = false;
    }
    g_Prepared.reset();
    return bHolds;
}

Room::Room(const Bounds &bounds) : x(bounds.centre.x), y(bounds.centre.y), z(bounds.centre.z), half{bounds.half.x, bounds.half.y, bounds.half.z}, none(0.0f) {
    const ZeroVector3 &h = bounds.half;
    radius = h.x < 0.0f ? -1.0f : std::sqrt(h.x * h.x + h.y * h.y + h.z * h.z) * 1.0001f + 0.001f;
}

void FindHiddenParts(const Room *rooms, std::span<const uint16_t> parts, uint8_t *hidden, int nAsker, int nTurn) {
    static_assert(sizeof(Room) == 32 && offsetof(Room, half) == sizeof(OcclusionBuffer::Ball));
    if (!g_bReady) {
        for (uint16_t part : parts)
            hidden[part] = 0;
        return;
    }
    static constexpr int ROUND = 4;
    uint32_t count = 0;
    for (size_t i = 0; i < parts.size();) {
        // The next four that are to be asked about
        uint16_t asked[4];
        alignas(16) OcclusionBuffer::Ball balls[4];
        size_t some = 0;
        for (; i < parts.size() && some < 4; i++) {
            const uint16_t part = parts[i];
            if (nTurn != ASK_ALL && !g_bCut && !hidden[part] && (part + nTurn) % ROUND)
                continue;
            asked[some] = part;
            std::memcpy(&balls[some++], &rooms[part], sizeof balls[0]);
        }
        if (!some)
            break;
        for (size_t k = some; k < 4; k++)
            balls[k] = balls[0];
        const unsigned gone = g_pWalls->gone(balls, nAsker);
        for (size_t k = 0; k < some; k++) {
            const uint16_t part = asked[k];
            const Room &room = rooms[part];
            bool bHidden = false;
            if (room.radius > 0.0f) {  // (else nobody has measured it)
                OcclusionBuffer::Box box;
                box.centre = {room.x, room.y, room.z};
                box.axis[0].x = room.half[0], box.axis[1].y = room.half[1], box.axis[2].z = room.half[2];
                bHidden = gone >> k & 1 || g_pWalls->test(box, 0.0f, nAsker) != OcclusionBuffer::Result::Visible;
            }
            hidden[part] = bHidden;
            count += bHidden;
        }
    }
    g_nParts.fetch_add(static_cast<uint32_t>(parts.size()), std::memory_order_relaxed);
    g_nHiddenParts.fetch_add(count, std::memory_order_relaxed);
}

static bool IsHidden(const ZeroObject &object, const OcclusionBuffer::Ball &centre, float fMore, int nAsker) {
    const ZeroVector4 &size = object._LocalMtx.size;
    const ZeroMatrix &world = object._WorldMtx;
    OcclusionBuffer::Box box;
    box.centre = {centre.x, centre.y, centre.z};
    box.axis[0] = Vec3{world.front___.x, world.front___.y, world.front___.z} * (size.x + fMore);
    box.axis[1] = Vec3{world.up___.x, world.up___.y, world.up___.z} * (size.y + fMore);
    box.axis[2] = Vec3{world.right___.x, world.right___.y, world.right___.z} * (size.z + fMore);
    return g_pWalls->test(box, 0.0f, nAsker) != OcclusionBuffer::Result::Visible;
}

// First all of them by the balls around them, which lie in one line of the memory: that is enough for most. The boxes of the
// others are on their way meanwhile
uint32_t FindHidden(const ZeroObject *const *papObjects, int nCount, uint32_t nReaching, uint32_t &nNew, int nAsker) {
    nNew = 0;
    if (!g_bReady)
        return 0;
    alignas(16) OcclusionBuffer::Ball balls[MOST_ASKED + 3];
    uint32_t known = 0, round = 0, hidden = 0;
    for (int i = 0; i < nCount; i++) {
        const ZeroObject &object = *papObjects[i];
        const uint32_t flags = object.ReadFlags();
        const bool kept = (flags & ZeroObject::FLAG_CENTRED) != 0;
        bool isRound = (flags & ZeroObject::FLAG_ROUND) != 0;
        const ZeroVector4 centre = kept ? object._Centre : object.FindCentre(isRound);
        balls[i] = {centre.x, centre.y, centre.z, nReaching >> i & 1 ? centre.w + HELD * CORNER : centre.w};
        known |= static_cast<uint32_t>(centre.w > 0.0f) << i;  // else nobody has measured it
        round |= static_cast<uint32_t>(isRound) << i;
        nNew |= static_cast<uint32_t>(!kept) << i;
    }
    for (int i = nCount; i & 3; i++)
        balls[i] = balls[i - 1];
    for (int i = 0; i < nCount; i += 4)
        hidden |= static_cast<uint32_t>(g_pWalls->gone(&balls[i], nAsker)) << i;
    hidden &= known & round;
    const uint32_t open = known & ~hidden;
    for (uint32_t rest = open; rest; rest &= rest - 1) {
        const ZeroObject &object = *papObjects[std::countr_zero(rest)];
        __builtin_prefetch(&object._LocalMtx.size);
        __builtin_prefetch(&object._WorldMtx);
        __builtin_prefetch(&object._WorldMtx.right___);
    }
    for (uint32_t rest = open; rest; rest &= rest - 1) {
        const int i = std::countr_zero(rest);
        if (IsHidden(*papObjects[i], balls[i], nReaching >> i & 1 ? HELD : 0.0f, nAsker))
            hidden |= 1u << i;
    }
    g_nAsked.fetch_add(static_cast<uint32_t>(nCount), std::memory_order_relaxed);
    g_nHidden.fetch_add(static_cast<uint32_t>(std::popcount(hidden)), std::memory_order_relaxed);
    return hidden;
}

bool GetBounds(const ZeroObject &object, Bounds &bounds, bool bReaches) {
    const ZeroVector4 &size = object._LocalMtx.size;
    if (size.w <= 0.0f)
        return false;
    const CRC mesh = object._pMesh ? object._pMesh->GetTypeID() : CRC();
    bReaches |= mesh == ZeroPaletteMesh::rtti.typeId || mesh == ZeroSkinMesh::rtti.typeId || object.IsTypeID(CHuman::rtti.typeId);
    const float more = bReaches ? HELD : 0.0f, x = size.x + more, y = size.y + more, z = size.z + more;
    const ZeroMatrix &world = object._WorldMtx;
    const auto half = [&](float front, float up, float right) { return std::fabs(front) * x + std::fabs(up) * y + std::fabs(right) * z; };
    bounds.centre = object.GetSpherePosition();
    bounds.half.Set(half(world.front___.x, world.up___.x, world.right___.x), half(world.front___.y, world.up___.y, world.right___.y),
            half(world.front___.z, world.up___.z, world.right___.z));
    return true;
}

bool IsSeen(const Bounds &bounds, float fMore) {
    return !g_bReady || g_pWalls->test(ToBox(bounds, fMore), 0.0f, 0) == OcclusionBuffer::Result::Visible;
}

void Water::Row::Spread(int cells) {
    for (int done = 0, step = 1; done < cells; done += step, step = std::min({2 * step, cells - done, 32})) {
        const uint64_t l = low, h = high;
        low |= l << step | l >> step | h << (64 - step);
        high |= h << step | h >> step | l >> (64 - step);
    }
}

void BeginWater(float fClipHeight) {
    g_Water = {};
    g_Water.clip = fClipHeight;
    g_Water.all = !g_bReady;
    const auto &clip = g_View.clip;
    for (int i = 0; i < 4 && g_bReady; i++) {
        g_Water.place[i][0] = Water::WIDTH * 0.5f * (clip[0][i] + clip[2][i]);
        g_Water.place[i][1] = Water::HEIGHT * 0.5f * (clip[2][i] - clip[1][i]);
        g_Water.place[i][2] = clip[2][i];
    }
}

void AddUnknownWater() {
    g_Water.any = g_Water.all = true;
}

// The bits below this one, of a row's low or high half
static uint64_t Below(int cell) {
    return cell >= 64 ? ~uint64_t{0} : cell <= 0 ? 0 : (uint64_t{1} << cell) - 1;
}

bool AddWater(std::span<const Bounds> parts, float fWaves, float fTop, float fShift) {
    // The mirror's picture has 256 points each way, and the water takes the four nearest to a place
    static constexpr float POINT = 1.5f / 256.0f;
    Water &water = g_Water;
    if (water.all) {
        const bool seen = std::ranges::any_of(parts, [&](const Bounds &part) { return IsSeen(part, fWaves); });
        water.any |= seen;
        return seen;
    }
    // The cells that the parts in the picture touch
    Water::Row touched[Water::HEIGHT];
    int above = Water::HEIGHT, below = -1;
    for (const Bounds &part : parts) {
        if (!IsSeen(part, fWaves))
            continue;
        OcclusionBuffer::Cells cells = {0, Water::WIDTH - 1, 0, Water::HEIGHT - 1};
        g_pWalls->cellsOf(ToBox(part, fWaves), &cells);
        const uint64_t low = Below(cells.right + 1) & ~Below(cells.left), high = Below(cells.right - 63) & ~Below(cells.left - 64);
        for (int y = cells.top; y <= cells.bottom; y++) {
            touched[y].low |= low;
            touched[y].high |= high;
        }
        above = std::min(above, cells.top);
        below = std::max(below, cells.bottom);
    }
    if (below < 0)
        return false;
    water.any = true;
    // 1 / distance of a plane is linear on the screen: the normal of the two axes along it, in the screen's measures
    const auto &m = water.place;
    float normal[3], scale = 0.0f;
    for (int k = 0; k < 3; k++) {
        const int a = (k + 1) % 3, b = (k + 2) % 3;
        normal[k] = m[0][a] * m[2][b] - m[0][b] * m[2][a];
        scale += normal[k] * (m[1][k] * fTop + m[3][k]);
    }
    // In the units of the depth picture's cells, which have the farthest point of what covers them. Here it is a cell's nearest
    const float right = normal[0] / scale * 65536.0f, down = normal[1] / scale * 65536.0f;
    if (!(g_View.eye.y > fTop + 0.01f) || !(std::fabs(scale) > 1e-6f) || !(std::fabs(right) < 3e4f)) {
        water.all = true;
        return true;
    }
    const float corner = normal[2] / scale * 65536.0f + std::max(right, 0.0f) + std::max(down, 0.0f);
    // The same in whole numbers, 256 for each unit. What the steps along a row are off by is less than one
    const auto whole = [](float units) { return static_cast<int32_t>(std::clamp(units, -4e6f, 4e6f) * 256.0f); };
    const int32_t step = whole(right);
    for (int y = above; y <= below; y++) {
        Water::Row row = touched[y];
        const float begin = corner + down * static_cast<float>(y), nearest = std::max(begin, begin + right * (Water::WIDTH - 1));
        if (!row || !(nearest > 0.0f))
            continue;
        // Where it lies before the eye and before what covers the cell
        const uint16_t *const cells = g_pWalls->row(y);
        const int first = row.GetFirst(), last = row.GetLast();
        uint32_t open[4] = {};
        int32_t here = whole(begin + right * static_cast<float>(first)) + 256;
        for (int x = first; x <= last; x++, here += step)
            open[x >> 5] |= static_cast<uint32_t>((here > 0) & (cells[x] * 256 <= here + 256)) << (x & 31);
        row.low &= open[0] | uint64_t{open[1]} << 32;
        row.high &= open[2] | uint64_t{open[3]} << 32;
        if (!row)
            continue;
        const float reach = std::min(fShift * nearest / 65536.0f + POINT, 1.0f);
        row.Spread(static_cast<int>(reach * Water::WIDTH) + 1);
        const int up = static_cast<int>(reach * Water::HEIGHT) + 1;
        for (int to = std::max(y - up, 0); to <= std::min(y + up, Water::HEIGHT - 1); to++) {
            water.rows[to].low |= row.low;
            water.rows[to].high |= row.high;
        }
    }
    return true;
}

// How far a pixel may be off a cell's edge, in cells
static constexpr float EDGE = 0.15f;

// Those were all: the sides of what is looked at. Most of what could be mirrored lies beyond them
void EndWater() {
    Water &water = g_Water;
    if (!water.any || water.all)
        return;
    Water::Row all;
    int above = Water::HEIGHT, below = -1;
    for (int y = 0; y < Water::HEIGHT; y++) {
        const Water::Row &row = water.rows[y];
        if (!row)
            continue;
        all.low |= row.low;
        all.high |= row.high;
        above = std::min(above, y);
        below = y;
    }
    if (below < 0)
        return;
    water.left = static_cast<float>(all.GetFirst()) - EDGE;
    water.right = static_cast<float>(all.GetLast() + 1) + EDGE;
    water.top = static_cast<float>(above) - EDGE;
    water.bottom = static_cast<float>(below + 1) + EDGE;
    const auto &m = water.place;
    const auto set = [&](int plane, int axis, float along, float before) {
        float side[4];
        for (int i = 0; i < 4; i++)
            side[i] = along * m[i][axis] + before * m[i][2];
        // The mirror's things have their heights the other way round
        side[3] += 2.0f * water.clip * side[1];
        side[1] = -side[1];
        const float length = std::sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        for (int i = 0; i < 4; i++)
            water.sides[i][plane] = side[i] / length;
    };
    set(0, 0, 1.0f, -water.left);
    set(1, 0, -1.0f, water.right);
    set(2, 1, 1.0f, -water.top);
    set(3, 1, -1.0f, water.bottom);
}

bool HasWater() {
    return g_Water.any;
}

bool IsInWater(const Bounds &bounds) {
    const Water &water = g_Water;
    if (!water.any || water.all)
        return water.any;
    // What is below the water isn't drawn into the mirror
    const float low = std::max(bounds.centre.y - bounds.half.y, water.clip - 0.05f), high = bounds.centre.y + bounds.half.y;
    if (high < low)
        return false;
    const auto &m = water.place;
    const float centre[3] = {bounds.centre.x, 2.0f * water.clip - 0.5f * (low + high), bounds.centre.z};
    const float half[3] = {bounds.half.x, 0.5f * (high - low), bounds.half.z};
    float at[3];
    for (int k = 0; k < 3; k++)
        at[k] = centre[0] * m[0][k] + centre[1] * m[1][k] + centre[2] * m[2][k] + m[3][k];
    // The farthest that it comes into the picture by one of its sides (x or y, from 0 to so many cells), and before the eye
    const auto most = [&](float along, int side, float before) {
        const auto of = [&](const float (&row)[3]) { return along * (side < 0 ? 0.0f : row[side]) + before * row[2]; };
        return along * (side < 0 ? 0.0f : at[side]) + before * at[2] + std::fabs(half[0] * of(m[0])) + std::fabs(half[1] * of(m[1])) + std::fabs(half[2] * of(m[2]));
    };
    if (most(0.0f, -1, 1.0f) < 0.0f || most(1.0f, 0, -water.left) < 0.0f || most(-1.0f, 0, water.right) < 0.0f || most(1.0f, 1, -water.top) < 0.0f ||
            most(-1.0f, 1, water.bottom) < 0.0f)
        return false;
    if (!(at[2] - std::fabs(half[0] * m[0][2]) - std::fabs(half[1] * m[1][2]) - std::fabs(half[2] * m[2][2]) > 0.1f))
        return true;
    // Its eight corners: four on either side
    alignas(16) static constexpr float ONE[4] = {-1.0f, 1.0f, -1.0f, 1.0f}, TWO[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
    const F4 one = F4::load(ONE), two = F4::load(TWO);
    const auto corners = [&](int k, float side) {
        return F4::all(at[k] + side * half[0] * m[0][k]) + one * (half[1] * m[1][k]) + two * (half[2] * m[2][k]);
    };
    const F4 a = corners(2, -1.0f).inverse(), b = corners(2, 1.0f).inverse();
    const F4 xa = corners(0, -1.0f) * a, xb = corners(0, 1.0f) * b, ya = corners(1, -1.0f) * a, yb = corners(1, 1.0f) * b;
    const float x0 = std::max(Min(xa, xb).least() - EDGE, 0.0f), x1 = std::min(Max(xa, xb).most() + EDGE, Water::WIDTH - 0.01f);
    const float y0 = std::max(Min(ya, yb).least() - EDGE, 0.0f), y1 = std::min(Max(ya, yb).most() + EDGE, Water::HEIGHT - 0.01f);
    if (!(x0 <= x1 && y0 <= y1))
        return false;
    const int left = static_cast<int>(x0), end = static_cast<int>(x1) + 1;
    const uint64_t lowest = Below(end) & ~Below(left), highest = Below(end - 64) & ~Below(left - 64);
    for (int y = static_cast<int>(y0); y <= static_cast<int>(y1); y++)
        if ((water.rows[y].low & lowest) | (water.rows[y].high & highest))
            return true;
    return false;
}

bool IsInWater(const ZeroObject &object, bool bReaches) {
    const Water &water = g_Water;
    if (!water.any || water.all)
        return water.any;
    static constexpr uint32_t KEPT = ZeroObject::FLAG_CENTRED | ZeroObject::FLAG_ROUND;
    if ((object.ReadFlags() & KEPT) == KEPT && object._Centre.w > 0.0f) {
        // The ball around it, with what a man holds in his hands
        const ZeroVector4 &ball = object._Centre;
        const float radius = ball.w + HELD * CORNER;
        const F4 inside = F4::load(water.sides[0]) * ball.x + F4::load(water.sides[1]) * ball.y + F4::load(water.sides[2]) * ball.z + F4::load(water.sides[3]);
        if (ball.y + radius < water.clip - 0.05f || inside.least() < -radius)
            return false;
    }
    Bounds bounds;
    return !GetBounds(object, bounds, bReaches) || IsInWater(bounds);
}

Count GetCount() {
    const auto number = [](const std::atomic<uint32_t> &count) { return count.load(std::memory_order_relaxed); };
    return {g_nFaces, number(g_nAsked), number(g_nHidden), number(g_nParts), number(g_nHiddenParts)};
}

void Report() {
    AddUp();
    if (g_nPictures)
        fsw::log::print("hidden: %llu of %llu things, %llu of %llu parts of the level in %u pictures\n", static_cast<unsigned long long>(g_nAll[1]),
                static_cast<unsigned long long>(g_nAll[0]), static_cast<unsigned long long>(g_nAll[3]), static_cast<unsigned long long>(g_nAll[2]), g_nPictures);
}

}  // namespace fswth::occlusion
