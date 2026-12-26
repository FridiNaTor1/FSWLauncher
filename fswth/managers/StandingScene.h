#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "engine/once.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroBucket.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/managers/occlusion.h"

namespace fswth {

struct LitObject;
class StandingScene;

// What an object submits while someone wants to know it (ZeroVideo::_pTaken)
struct TakenParts {
    struct Part {
        uint8_t bucket, own;  // where it lies, and where it would without ZeroVideo::OverrideBucket
        uint32_t key;
        uint64_t order;
        std::ptrdiff_t item;  // which one of ZeroBucket::s_Items
    };
    std::vector<Part> parts;
    bool whole;  // it was nothing else
};

// What stands still. The original goes through all that is seen for each picture, object by object and part by part, sorts the
// parts and sets up each of them in each pass. Nearly all of it is as it was in the picture before: houses, walls, fences,
// boxes. Such a thing is only asked here whether it still is the same one in the same place. Then its parts have kept their
// places in the order of the buckets, and their draws are whole but for the camera and the light (XBKnownDraws).
//
// A thing is a root of the scene (LitObject). It is looked at in one picture, taken over in the next one when it is the same
// still, and stands from the third one on. It is of the classes that draw nothing but the meshes of their nodes. What fades,
// bends or bleeds is submitted anew in each picture as ever; so is every thing in the picture in which something about it is
// another one, and of a thing that stands the parts that are sorted by their distance, move their texture or have a lamp on
// them. In the passes of the original, which draw all of it five times, nothing stands.
//
// What only the water shows, in its mirror, is a scene of its own: there a thing is drawn once, with all of its nodes, whether
// they are hidden or not, and all of it lies in one bucket. Who comes into the view stands anew.
//
// The level itself is a few such things, each of them with whole streets of parts. What of it is solid hides what is behind it
// (occlusion::AddLevel), and about its parts one by one is asked whether a pixel can come from them: most of a town stands
// behind its first walls. Those that are hidden have no draws in the picture; the mirror shows them as ever.
class StandingThing {
public:
    explicit StandingThing(StandingScene &Scene) : _Scene(Scene) {}
    ~StandingThing();
    StandingThing(const StandingThing &) = delete;

private:
    friend class StandingScene;
    // What is asked of a node in every picture: whether these are still the same. On the PS Vita they lie in one line of the
    // object, and whether it has moved too: that is one of the flags
    struct Link {
        ZeroObject *object;
        const ZeroBaseNode *child, *sibling;  // (none for the root)
        ZeroMesh *mesh;
        uint32_t flags;
    };
    // The rest of what Render reads of it, for when it was moved: often it is where it was after all
    struct Node {
        const void *type;                     // its virtual functions
        const CLODObject *fades;              // the same object, when it can
        short parts;                          // that its mesh draws
        ZeroVector4 size;
        ZeroVector3 offset;
        ZeroMatrix world;
    };
    struct Part {
        ZeroObject *object;
        short prim;
    };

    StandingScene &_Scene;
    std::vector<Link> _Links;      // each after the one that leads to it
    std::vector<Node> _Nodes;      // for each of these
    std::vector<uint16_t> _Parts;  // the numbers of those that stand
    std::vector<uint16_t> _Walls;  // its pieces of the depth picture, if it is of the level
    std::vector<Part> _Again;      // those that are submitted in each picture
    const ZeroColor *_pPaint = nullptr;  // the object's own
    ZeroColor _Paint;
    uint32_t _nMeshes = 0;         // StandingMark::Version when they were looked at
    uint32_t _nEpoch = 0;          // of the scene: in another one the numbers are of no worth
    uint32_t _nSince = 0, _nNext = 0;  // the picture in which it was taken over, and the one in which it is looked at again
    uint32_t _nSame = 0;           // the last one that began with a look at it: it was the same (FindWalls)
    uint32_t _nAsked = 0, _nPiece = 0;  // the last one in which its parts were asked about, and the first piece of them there
    uint16_t _nThing = 0, _nLighting = 0;
    uint8_t _nFailed = 0;
    bool _bLooked = false, _bTaken = false;
    bool _bMarks = false;  // MovedFlag is its own
};

class StandingScene {
public:
    // The passes of one part: in each it is another draw. The last one is the water's mirror. (Of decals, which have no shadow and no
    // shine: SOLID, MARK, UNMARK)
    enum TPass { FIRST, SHADE, SHINE, GLOW, COVERED, MIRROR, PASSES, SOLID = SHADE, MARK = SHINE, UNMARK = GLOW };

    // What is seen, and what only the water shows
    static StandingScene &Get() {
        // They never go: a thing can go later than anything else
        return fsw::Once([]() -> auto & {
            static StandingScene *s_pScene = new StandingScene(false);
            return *s_pScene;
        });
    }
    static StandingScene &GetMirrored() {
        return fsw::Once([]() -> auto & {
            static StandingScene *s_pScene = new StandingScene(true);
            return *s_pScene;
        });
    }
    // A lamp lights this part of the level in the next picture
    void SetLamp(const ZeroRenderDescriptor &Desc) { _LampDescs.push_back(&Desc); }
    // Before and after the objects of a picture come and are drawn. False: nothing stands in this one
    bool Begin();
    void End() { _bOn = false; }
    // Between Begin and the first Submit: the walls of what is in this picture as it stood in the one before (LitObject::_bWalls)
    std::span<const uint16_t> FindWalls(std::span<LitObject *const> Things);
    std::span<const uint16_t> GetWalls() const { return _Walls; }  // of the last picture
    // Then, with the depth picture of these: which of their parts are hidden, in so many pieces. Two cores may do them (nCore: 0
    // the game's thread, 1 the other one); all are done before anything is drawn. Those that hold already are none of them
    uint32_t FindOpen(bool bHolds);
    uint32_t GetNumOpen() const { return static_cast<uint32_t>(_Open.size()); }
    void FindHidden(uint32_t nOpen, int nCore);
    // Nearly all of them are the same in the next picture. So once its camera stands still the other core begins to ask about these
    // (occlusion::AskAhead). Begin and Clear end that: until then nothing here may be touched
    void AskAhead();
    // An object that is seen, the light's own one or what it has for the distance
    void Submit(LitObject &Lit, ZeroObject &Object);
    // Before a level's first picture, between Begin and the next one: a thing is taken over as if it were near and seen. What it submits
    // for that is for nobody. Returns how many parts it has; after that Begin they are in the picture with Show, whether they stand or not
    size_t TakeUnseen(LitObject &Lit);
    void Show(std::span<LitObject *const> Things);
    // The picture is drawn in the original's passes after all: what stands gets items like all others
    void Dissolve();
    void Clear();

    // The parts of a bucket whose things are seen, and what is true for one of them
    size_t Count(int nBucket) { return _bOn ? CountShown(nBucket) : 0; }
    bool Blends(uint16_t nPart) const { return _Infos[nPart].flags & PART_BLENDS; }
    bool Glows(uint16_t nPart) const { return _Infos[nPart].flags & PART_GLOWS; }
    bool IsMirrored(uint16_t nPart) const { return _Infos[nPart].flags & PART_MIRRORED; }
    // The decals (bucket 4) cover each other in their order. Those that hide all they lie on, with no other one between them, are a
    // layer. Each decal has the number of the last layer up to it: it may only cover that one and those before it. FindLayers comes
    // first, once in a picture, with the bucket in its order: what was submitted gets its number (ZeroRenderItem::_nLayer), and
    // where it comes between two of one layer these are two. False: nothing in the picture hides what it lies on
    static constexpr int MOST_LAYERS = 15;
    bool FindLayers(ZeroBucket &Bucket);
    int GetLayer(uint16_t nPart) const {
        const Layer &layer = _Layers[nPart];
        return layer.number + static_cast<int>(std::ranges::count_if(_Splits, [&](uint16_t place) { return place <= layer.place; }));
    }
    bool IsSolid(uint16_t nPart) const { return _Layers[nPart].solid && GetLayer(nPart) <= MOST_LAYERS; }
    // The sphere of its node in the world
    const ZeroVector4 &GetSphere(uint16_t nPart) const { return _Spheres[_Infos[nPart].place]; }
    // Its own box, or that of its node. half.x < 0: nobody knows it
    occlusion::Bounds GetBox(uint16_t nPart) const { return _pRooms ? _pRooms[nPart].GetBounds() : _Boxes[_Infos[nPart].place]; }
    bool IsInWater(uint16_t nPart) {
        const uint16_t place = _Infos[nPart].place;
        return Answer(_InWater[place], [&] { return _Boxes[place].half.x < 0.0f || occlusion::IsInWater(_Boxes[place]); });
    }

    // A sorted bucket in its order: fresh(item) for what was submitted, the parts that wanted(number) wants in between
    template <typename F, typename W> void Draw(ZeroBucket &Bucket, int nBucket, TPass nPass, F &&fresh, W &&wanted);

    // With XBKnownDraws::_bCheck all is submitted and drawn as ever, and compared with what stands
    bool IsChecking() const { return _bChecking; }
    void CheckChoice(const ZeroRenderItem &Item, bool bSame);
    void CheckDraw(XBVideo &Video, ZeroRenderItem &Item);
    void CheckCentre(const ZeroObject &Object);  // GetCentre's against its place now
    bool Report() const;
    uint64_t GetChecked() const { return _nChecked; }  // so many times a thing that stands was compared
    uint64_t GetTakenOver() const { return _nTakenOver; }  // so many times a thing began to stand

private:
    friend class StandingThing;
    enum PartFlags : uint8_t { PART_BLENDS = 1, PART_GLOWS = 2, PART_MIRRORED = 4, PART_SOLID = 8 };
    static constexpr int DECALS = 4;
    static constexpr uint16_t NONE = 0xffff;
    static constexpr int BUCKETS = 16;
    // The buckets whose parts stand: the others are sorted by the distance or draw in a way of their own
    static constexpr uint32_t STANDING = 1 << 0 | 1 << 1 | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 8 | 1 << 0xb | 1 << 0xd | 1 << 0xe;
    static constexpr size_t MOST_PARTS = 12288;
    // So many things are looked at and taken over in a picture, in each of the two: at a cut all of them are new at once
    static constexpr int MOST_LOOKED = 24, MOST_TAKEN = 24, MOST_MIRRORED = 12;
    static constexpr size_t MOST_ASKED = 64;  // parts of a piece

    // On the PS Vita a line of the cache
    struct Info {
        uint64_t order;
        const ZeroRenderDescriptor *desc;
        uint32_t key;
        uint16_t next;   // with a descriptor of the same hash
        uint16_t thing;  // NONE: it is gone
        uint16_t place;  // the first part of the same node
        uint8_t bucket, flags;
    };
    struct Around {
        float damage, scrolling;
    };
    // What a picture has of a bucket: the camera sees less of it than the mirror
    struct View {
        std::vector<uint16_t> seen;    // places in the list
        std::vector<uint16_t> before;  // for each item of the bucket: so many of the seen ones come before it
        std::vector<uint16_t> places;  // and that many of the whole list
        std::vector<uint8_t> clear;    // for each of the seen ones: it lies wholly before the fog (FindClear)
        XBKnownDraws::Fog fog{};       // when that was so
        bool listed = false, merged = false;
    };
    // The parts of a bucket in their order, whether they are seen or not
    struct List {
        std::vector<uint32_t> keys;
        std::vector<uint64_t> orders;
        std::vector<uint16_t> parts, things;
        View camera, mirror;
        size_t shown = 0;  // of things that are seen, hidden or not
        bool counted = false;
    };
    struct Layer {
        uint16_t place;  // in the list
        uint8_t number;
        bool solid;
    };
    // Parts to be asked about: their place in _Asked
    struct Piece {
        uint32_t first;
        uint16_t count;
        bool known;  // the other core has asked already
        bool fresh;  // nobody has asked in the last picture
    };
    struct Lamp {
        uint16_t part, thing;
    };

    explicit StandingScene(bool bMirror) : _bMirror(bMirror), _nPasses(bMirror ? 1 : PASSES) {}
    template <typename F> static bool Answer(uint8_t &known, F &&ask) {
        if (!known)
            known = ask() ? 2 : 1;
        return known == 2;
    }
    fsw::gpu::KeptDraw &DrawOf(uint16_t nPart, TPass nPass) { return _Draws[_bMirror ? nPart : size_t{nPart} * PASSES + nPass]; }
    void SetDrawn(uint16_t nPart, TPass nPass) {
        _Drawn[nPart] = static_cast<uint8_t>((_Drawn[nPart] & ~(1u << nPass)) | uint32_t{DrawOf(nPart, nPass).setup != 0} << nPass);
    }
    static size_t HashOf(const ZeroRenderDescriptor *pDesc) { return (reinterpret_cast<uintptr_t>(pDesc) >> 5) * 0x9e3779b1u >> 22 & 0x3ff; }
    bool IsLeftOut(uint16_t nThing, uint16_t nPart) const;
    size_t CountShown(int nBucket);
    View &Seen(int nBucket, bool bMirror);
    View &Merge(ZeroBucket &Bucket, int nBucket, bool bMirror);
    const uint8_t *FindClear(View &View, const List &List, const XBVideo &Video) const;
    uint32_t AskedFlags() const;
    bool Look(StandingThing &Thing, ZeroObject &Object) const;
    bool LookAt(StandingThing &Thing, ZeroObject &Object, bool bRoot) const;
    bool IsSame(const StandingThing &Thing, const ZeroObject &Object);
    bool IsSame(const StandingThing &Thing, size_t nNode) const;
    uint32_t MovedFlag() const { return _bMirror ? ZeroObject::FLAG_STANDS_MIRRORED : ZeroObject::FLAG_STANDS; }
    bool HasSameMeshes(StandingThing &Thing);
    bool IsStill(StandingThing &Thing, const ZeroObject &Object);
    bool IsTaken(const StandingThing &Thing) const { return Thing._bTaken && Thing._nEpoch == _nEpoch; }
    void Fail(StandingThing &Thing);
    void Leave(StandingThing &Thing);
    void Take(StandingThing &Thing, unsigned short nLighting);
    void SetGroup(uint16_t nPart, unsigned short nLighting);
    void Drop();
    void Arrange();
    void CountLayers();
    ZeroRenderItem &GetItem(uint16_t nPart);
    void DrawAsEver(XBVideo &Video, uint16_t nPart, TPass nPass);
    void Compare(const StandingThing &Thing, unsigned short nLighting);
    void CheckPlaces(const StandingThing &Thing);
    void CheckAhead(const Piece &Asked);
    void Wrong(const char *pWhat, const ZeroRenderItem &Item);

    const bool _bMirror;
    const size_t _nPasses;
    // By the number of the part
    std::vector<Info> _Infos;
    std::vector<fsw::gpu::KeptDraw> _Draws;  // DrawOf
    std::vector<uint8_t> _Drawn;             // a bit for each pass that it has one in
    std::vector<Layer> _Layers;              // of decals
    std::vector<ZeroRenderItem> _Items;
    std::vector<ZeroVector4> _Spheres;
    std::vector<occlusion::Bounds> _Boxes;  // half.x < 0: nobody knows it
    std::vector<uint8_t> _InWater;
    // The same, once there is a level with walls. They never move: the other core reads and writes there
    std::unique_ptr<occlusion::Room[]> _pRooms;
    std::unique_ptr<uint8_t[]> _pHidden;
    // By the number of the thing
    enum TShown : uint8_t { SHOWN_NOT, SHOWN_WHOLE, SHOWN_BY_PARTS };  // the last: without those that are hidden
    std::vector<uint8_t> _Shown;
    std::vector<Around> _Arounds;  // what was set when it was submitted

    List _Lists[BUCKETS];
    std::array<uint16_t, 0x400> _Heads;
    std::vector<uint16_t> _New;    // parts that have no place in the lists yet
    std::vector<uint16_t> _GoneParts, _GoneThings, _FreeParts, _FreeThings;
    std::vector<const ZeroRenderDescriptor *> _LampDescs;
    std::vector<Lamp> _Lamps;
    std::vector<uint16_t> _Splits;  // the places of decals before which one was submitted, in the middle of a layer
    std::vector<uint16_t> _Walls;
    std::vector<uint16_t> _Asked;   // the parts of all that has walls in the picture
    std::vector<Piece> _Pieces;
    std::vector<uint16_t> _Open;    // the pieces that nobody has asked about yet
    uint32_t _nAhead = 0;           // so many of the last picture's are through
    TakenParts _Taken;
    uint32_t _nPicture = 0, _nEpoch = 1, _nVersion = 0;
    int _nLooked = 0, _nTaken = 0;
    TPass _nPass = FIRST;
    bool _bOn = false, _bChecking = false;
    uint64_t _nStood = 0, _nCompared = 0, _nTakenOver = 0, _nLeft = 0, _nDrawn = 0, _nAsEver = 0, _nChecked = 0, _nWrong = 0;
};

template <typename F, typename W>
void StandingScene::Draw(ZeroBucket &Bucket, int nBucket, TPass nPass, F &&fresh, W &&wanted) {
    XBVideo &video = *XBVideo::GetVideo();
    const short count = Bucket.GetCount();
    const bool own = video.HasStanding();
    if (own)
        _nPass = nPass;
    if (!own || !Count(nBucket)) {
        for (short i = 0; i < count; i++)
            fresh(Bucket[i]);
        return;
    }
    XBKnownDraws &known = *video._pKnown;
    View &view = Merge(Bucket, nBucket, nPass == MIRROR);
    const std::vector<uint16_t> &before = view.before;
    const size_t seen = view.seen.size();
    const List &list = _Lists[nBucket];
    const uint8_t *clear = nullptr;
    const auto look = [&] {
        const XBKnownDraws::Around around = known.GetAround(video);
        clear = nPass != MIRROR ? FindClear(view, list, video) : nullptr;
        return around;
    };
    size_t at = 0, place = 0;  // of the seen ones, and of all in the list
    for (short i = 0; i <= count; i++) {
        const size_t to = i < count ? before[i] : seen;
        uint16_t last = NONE;
        if (at != to) {
            XBKnownDraws::Around around = look();
            for (; at != to; at++) {
                if (at + 4 < seen)
                    __builtin_prefetch(&DrawOf(list.parts[view.seen[at + 4]], nPass));
                const uint16_t part = list.parts[view.seen[at]];
                if (!wanted(part))
                    continue;
                place = view.seen[at] + size_t{1};
                if (!known.IsAround(video))
                    around = look();
                const XBKnownDraws::TDrawn drawn = known.Draw(video, DrawOf(part, nPass), around, clear && clear[at]);
                if (drawn == XBKnownDraws::DRAWN) {
                    last = part;
                } else if (drawn == XBKnownDraws::UNKNOWN) {
                    if (last != NONE && nPass != MIRROR)
                        known.SetLeft(GetItem(last));
                    last = NONE;
                    DrawAsEver(video, part, nPass);
                    around = look();
                }
            }
        }
        // What comes next finds what a hidden one would have left there, had it been drawn
        const size_t end = i < count ? view.places[i] : list.parts.size();
        for (size_t p = end; !_Pieces.empty() && nPass != MIRROR && p-- > place;)
            if (const uint16_t part = list.parts[p]; _Drawn[part] >> nPass & 1 && IsLeftOut(list.things[p], part) && wanted(part)) {
                last = part;
                break;
            }
        place = std::max(place, end);
        if (last != NONE && nPass != MIRROR)
            known.SetLeft(GetItem(last));
        if (i < count)
            fresh(Bucket[i]);
    }
}

}  // namespace fswth
