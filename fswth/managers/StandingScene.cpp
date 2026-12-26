#include "fswth/managers/StandingScene.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>
#include <limits>
#include <tuple>
#include <typeinfo>
#include <utility>

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/split_screen.h"
#include "engine/platform/log.h"

namespace fswth {

using namespace fsw;

namespace {
// What Render asks of a node, and whether it shines into the bloom (XBVideo::Glows)
constexpr uint32_t ASKED = ZeroObject::FLAGS_INVISIBLE | ZeroObject::FLAG_SKIPPED | ZeroObject::FLAG_HIDDEN_CHANGED |
                           ZeroObject::FLAG_PALETTE_MESH | ZeroObject::FLAG_REFLECT | 0x100000;
constexpr uint32_t RENDER_MIRRORED = 0x10;  // ZeroObject::Render: hidden or not
constexpr size_t MOST_NODES = 512;

// At the beginning of every object, whatever the compiler
const void *TypeOf(const ZeroObject &object) {
    const void *type;
    std::memcpy(&type, static_cast<const void *>(&object), sizeof type);
    return type;
}

template <typename T> bool AreSame(const T &a, const T &b) { return !std::memcmp(&a, &b, sizeof a); }

uint32_t Bits(ZeroColor c) { return static_cast<uint32_t>(c); }
}  // namespace

void FreeStandingThing::operator()(StandingThing *pThing) const {
    delete pThing;
}

StandingThing::~StandingThing() {
    _Scene.Leave(*this);
}

uint32_t StandingScene::AskedFlags() const {
    return _bMirror ? ASKED & ~(uint32_t{ZeroObject::FLAGS_INVISIBLE} | 0x100000) : ASKED;
}

// What this and the nodes below it draw. False: something isn't for this
bool StandingScene::LookAt(StandingThing &Thing, ZeroObject &Object, bool bRoot) const {
    if (Thing._Nodes.size() == MOST_NODES || Object._Flags & ZeroObject::FLAG_PALETTE_MESH)
        return false;
    const uint32_t asked = Object._Flags & AskedFlags();
    const size_t number = Thing._Nodes.size();
    Thing._Links.push_back({&Object, Object.child, bRoot ? nullptr : Object.sibling, Object._pMesh, asked});
    StandingThing::Node &node = Thing._Nodes.emplace_back();
    node.type = TypeOf(Object);
    node.fades = nullptr;
    node.parts = 0;
    // (Skipped is a child with a turn of its own: there it is the root)
    const uint32_t hides = ZeroObject::FLAGS_INVISIBLE | (bRoot ? 0u : uint32_t{ZeroObject::FLAG_SKIPPED});
    if (asked & hides || Object.id == CRC(static_cast<int>(0xc571c529)))
        return true;  // nothing of it is drawn
    const std::type_info &type = typeid(Object);
    if (type == typeid(CLODObject) || (bRoot && type == typeid(CProp)))
        node.fades = static_cast<const CLODObject *>(&Object);
    else if (type != typeid(ZeroObject) && type != typeid(CGameObject) && !(bRoot && type == typeid(CAnimProp)))
        return false;
    if (Object._pMesh && !(Object._pMesh->_Flags & 1)) {
        if (typeid(*Object._pMesh) != typeid(ZeroMesh))
            return false;
        node.parts = Object._pMesh->_paMaterials.GetCount();
        node.size = Object._LocalMtx.size;
        node.offset = Object._LocalMtx.offset;
        node.world = Object._WorldMtx;
    }
    if (Thing._bMarks && (node.parts || node.fades)) {
        Thing._Links[number].flags |= MovedFlag();
        Object.AddMark(MovedFlag());
    }
    for (ZeroObject *object = Object.GetChild(); object; object = object->GetSibling())
        if (!LookAt(Thing, *object, false))
            return false;
    return true;
}

bool StandingScene::Look(StandingThing &Thing, ZeroObject &Object) const {
    Thing._Links.clear();
    Thing._Nodes.clear();
    Thing._pPaint = nullptr;
    if (typeid(Object) == typeid(CProp))
        Thing._pPaint = &static_cast<const CProp &>(Object)._kMaterialPaint;
    else if (typeid(Object) == typeid(CAnimProp))
        Thing._pPaint = &static_cast<const CAnimProp &>(Object)._kMaterialColor;
    Thing._Paint = Thing._pPaint ? *Thing._pPaint : ZeroVideo::GetVideo()->_MtlPaintOverride;
    return LookAt(Thing, Object, true) && std::ranges::any_of(Thing._Nodes, [](const auto &n) { return n.parts; });
}

bool StandingScene::IsSame(const StandingThing &Thing, size_t nNode) const {
    const StandingThing::Node &node = Thing._Nodes[nNode];
    const ZeroObject &object = *Thing._Links[nNode].object;
    return TypeOf(object) == node.type && !(node.fades && node.fades->IsSeenThrough()) &&
           (!node.parts || (AreSame(object._LocalMtx.size, node.size) && AreSame(object._LocalMtx.offset, node.offset) &&
                                   AreSame(object._WorldMtx, node.world)));
}

// Up to a node all links are the ones that led to it when it was looked at, so it is there
bool StandingScene::IsSame(const StandingThing &Thing, const ZeroObject &Object) {
    static constexpr std::ptrdiff_t AHEAD = 6;
    const uint32_t moved = MovedFlag(), asked = AskedFlags() | (Thing._bMarks ? moved : 0);
    const StandingThing::Link *const first = Thing._Links.data(), *const end = first + Thing._Links.size();
    if (first->object != &Object)
        return false;
    for (const StandingThing::Link *link = first; link != end; link++) {
        if (end - link > AHEAD)
            __builtin_prefetch(link[AHEAD].object);
        ZeroObject &object = *link->object;
        if (object.child != link->child || (link != first && object.sibling != link->sibling) || object._pMesh != link->mesh)
            return false;
        const uint32_t other = (object._Flags & asked) ^ link->flags;
        if (!other && Thing._bMarks)
            continue;
        if (link != first && link->flags & object._Flags & ZeroObject::FLAG_SKIPPED)
            continue;  // nothing of it was looked at: it has a turn of its own, and comes and goes by itself
        if (other & ~moved || !IsSame(Thing, static_cast<size_t>(link - first)))
            return false;
        _nCompared++;
        if (Thing._bMarks)
            object.AddMark(moved);
    }
    return true;
}

// A mesh of some thing has changed or gone: whether these still are what they were
bool StandingScene::HasSameMeshes(StandingThing &Thing) {
    const auto same = [&](const ZeroObject &object, short prim, const XBMaterial *material, const ZeroRenderDescriptor *desc) {
        const ZeroMesh &mesh = *object._pMesh;
        return prim < mesh._paMaterials.GetCount() && mesh._paMaterials[prim] == material && mesh.GetPrimitive(prim) == desc;
    };
    for (size_t i = 0; i < Thing._Nodes.size(); i++)
        if (const short parts = Thing._Nodes[i].parts) {
            const ZeroMesh &mesh = *Thing._Links[i].mesh;
            if (typeid(mesh) != typeid(ZeroMesh) || mesh._Flags & 1 || mesh._paMaterials.GetCount() != parts)
                return false;
        }
    for (uint16_t part : Thing._Parts) {
        const ZeroRenderItem &item = _Items[part];
        if (!same(*item._pObject, item._nPrim, item._pMaterial, item._pDesc))
            return false;
    }
    for (size_t i = 0; i < Thing._Nodes.size(); i++)
        if (Thing._Nodes[i].parts)
            Thing._Links[i].mesh->_Standing.Set();
    Thing._nMeshes = StandingMark::Version();
    return true;
}

// All that its draws and parts are made of is as it was in the picture before
bool StandingScene::IsStill(StandingThing &Thing, const ZeroObject &Object) {
    if (Thing._nSame != _nPicture && !IsSame(Thing, Object))
        return false;
    return !IsTaken(Thing) || Thing._nMeshes == StandingMark::Version() || HasSameMeshes(Thing);
}

// It moves, or it can't stand: looked at again after two pictures, four, ... up to 32
void StandingScene::Fail(StandingThing &Thing) {
    if (IsTaken(Thing) && _nPicture - Thing._nSince > 64)
        Thing._nFailed = 0;
    Leave(Thing);
    Thing._bLooked = false;
    Thing._nFailed = static_cast<uint8_t>(std::min(Thing._nFailed + 1, 5));
    Thing._nNext = _nPicture + (1u << Thing._nFailed);
}

void StandingScene::Leave(StandingThing &Thing) {
    if (IsTaken(Thing)) {
        for (uint16_t part : Thing._Parts) {
            uint16_t *at = &_Heads[HashOf(_Infos[part].desc)];
            while (*at != part)
                at = &_Infos[*at].next;
            *at = _Infos[part].next;
            _Infos[part].thing = NONE;
            _GoneParts.push_back(part);
        }
        _GoneThings.push_back(Thing._nThing);
        _Shown[Thing._nThing] = 0;
        _nLeft++;
    }
    Thing._bTaken = false;
}

void StandingScene::SetGroup(uint16_t nPart, unsigned short nLighting) {
    for (int pass = FIRST; pass < MIRROR && !_bMirror; pass++)
        XBKnownDraws::SetGroup(DrawOf(nPart, static_cast<TPass>(pass)), nLighting);
}

// What it just submitted is the same in the pictures to come
void StandingScene::Take(StandingThing &Thing, unsigned short nLighting) {
    if (!_Taken.whole)
        return Fail(Thing);
    const auto itemOf = [](const TakenParts::Part &part) -> const ZeroRenderItem & { return ZeroBucket::s_Items[static_cast<int>(part.item)]; };
    const auto stands = [&](const TakenParts::Part &part) {
        const ZeroRenderItem &item = itemOf(part);
        return STANDING >> part.own & 1 && item._pDesc && item._pMaterial->GetOwnRender() == XBMaterial::RENDER_DRAW &&
               item._pMaterial->MarkKnown(true) && static_cast<XBRenderCookie *>(item._pDesc->cookie)->MarkKnown();
    };
    const auto numberOf = [](std::vector<uint16_t> &free, size_t count) {
        if (free.empty())
            return static_cast<uint16_t>(count);
        const uint16_t number = free.back();
        free.pop_back();
        return number;
    };
    Thing._Parts.clear();
    Thing._Again.clear();
    Thing._Walls.clear();
    if (_Infos.size() + _Taken.parts.size() > MOST_PARTS)
        return;
    const uint16_t thing = numberOf(_FreeThings, _Shown.size());
    if (thing == _Shown.size()) {
        _Shown.push_back(0);
        _Arounds.emplace_back();
    }
    const ZeroObject *object = nullptr;
    const occlusion::LevelNode *level = nullptr;
    uint16_t place = NONE;
    for (const TakenParts::Part &taken : _Taken.parts) {
        const ZeroRenderItem &item = itemOf(taken);
        if (!stands(taken)) {
            Thing._Again.push_back({item._pObject, item._nPrim});
            continue;
        }
        const uint16_t part = numberOf(_FreeParts, _Infos.size());
        if (part == _Infos.size()) {
            _Infos.emplace_back();
            _Draws.resize(_Draws.size() + _nPasses);
            _Drawn.push_back(0);
            _Layers.emplace_back();
            _Items.emplace_back();
            _Spheres.emplace_back();
            _Boxes.emplace_back();
            _InWater.push_back(0);
        }
        if (item._pObject != object) {
            object = item._pObject;
            place = part;
            const ZeroVector3 centre = object->GetSpherePosition();
            _Spheres[part].Set(centre.x, centre.y, centre.z, object->_LocalMtx.size.w);
            if (!occlusion::GetBounds(*object, _Boxes[part]))
                _Boxes[part].half.Set(-1.0f, 0.0f, 0.0f);
            _InWater[part] = 0;
            level = _bMirror ? nullptr : occlusion::FindLevelNode(*object);
            if (level && level->walls != occlusion::LevelNode::NONE)
                Thing._Walls.push_back(level->walls);
        }
        if (level && !_pRooms) {
            _pRooms = std::make_unique<occlusion::Room[]>(MOST_PARTS);
            _pHidden = std::make_unique<uint8_t[]>(MOST_PARTS);
        }
        if (_pRooms)
            _pRooms[part] = occlusion::Room(level ? level->parts[item._nPrim] : _Boxes[place]);
        uint16_t &head = _Heads[HashOf(item._pDesc)];
        // One that a lamp is on now stands as it is without it, at that place in the order, and has a turn of its own while that
        // shines (_Lamps)
        const bool lamp = !_bMirror && item._nLighting != nLighting;
        uint32_t key = taken.key;
        if (lamp) {
            ZeroVideo &video = *ZeroVideo::GetVideo();
            const auto now = std::exchange(video._nLighting, nLighting);
            unsigned int bucket;
            key = item._pMaterial->GetRenderPriority(*item._pObject, bucket, item._pDesc->_Order != 0);
            video._nLighting = now;
        }
        _Infos[part] = {lamp ? taken.order & ~ZeroVideo::ORDER_LAMP : taken.order, item._pDesc, key, head, thing, place, taken.bucket,
                static_cast<uint8_t>((XBVideo::Blends(item) ? PART_BLENDS : 0) | (XBVideo::Glows(item) ? PART_GLOWS : 0) |
                                     (XBVideo::IsMirrored(item) ? PART_MIRRORED : 0) |
                                     (taken.bucket == DECALS && XBVideo::IsSolidDecal(item) ? PART_SOLID : 0))};
        head = part;
        std::fill_n(&DrawOf(part, FIRST), _nPasses, gpu::KeptDraw{});
        _Drawn[part] = 0;
        _Layers[part] = {};
        _Items[part] = item;
        _Items[part]._pKnown = nullptr;
        if (lamp)
            _Items[part]._nLighting = nLighting;
        Thing._Parts.push_back(part);
        _New.push_back(part);
    }
    Thing._nThing = thing;
    Thing._nEpoch = _nEpoch;
    Thing._nSince = _nPicture;
    Thing._nLighting = nLighting;
    Thing._bTaken = true;
    Thing._nAsked = 0;
    _nTakenOver++;
    if (Thing._Parts.empty() || !HasSameMeshes(Thing))
        Fail(Thing);
}

// Something that the draws or the parts are made from has changed: all is taken over anew
void StandingScene::Drop() {
    _nEpoch++;
    _nVersion = KnownMark::Version();
    for (List &list : _Lists)
        list.keys.clear(), list.orders.clear(), list.parts.clear(), list.things.clear();
    for (std::vector<uint16_t> *numbers : {&_New, &_GoneParts, &_GoneThings, &_FreeParts, &_FreeThings})
        numbers->clear();
    _Infos.clear(), _Draws.clear(), _Drawn.clear(), _Layers.clear(), _Items.clear(), _Spheres.clear(), _Boxes.clear(), _InWater.clear();
    _Shown.clear(), _Arounds.clear();
    _Heads.fill(NONE);
}

template <typename... T> static void GiveBack(T &...All) {
    ((All = T()), ...);
}

// The level goes. The next one has other numbers of everything, and wants the memory while it loads
void StandingScene::Clear() {
    occlusion::EndAhead();
    Drop();
    GiveBack(_Infos, _Draws, _Drawn, _Layers, _Items, _Spheres, _Boxes, _InWater, _pRooms, _pHidden, _Shown, _Arounds, _New, _GoneParts, _GoneThings,
            _FreeParts, _FreeThings, _LampDescs, _Lamps, _Splits, _Walls, _Asked, _Pieces, _Open, _Taken.parts);
    for (List &list : _Lists)
        list = List();
    _bOn = false;
}

// The new parts get their places in the order of the buckets; those that are gone leave them
void StandingScene::Arrange() {
    if (_New.empty() && _GoneThings.size() < 64)
        return;
    if (!_GoneParts.empty()) {
        for (List &list : _Lists) {
            size_t count = 0;
            for (size_t i = 0; i < list.parts.size(); i++)
                if (_Infos[list.parts[i]].thing != NONE) {
                    list.keys[count] = list.keys[i];
                    list.orders[count] = list.orders[i];
                    list.parts[count] = list.parts[i];
                    list.things[count++] = list.things[i];
                }
            list.keys.resize(count), list.orders.resize(count), list.parts.resize(count), list.things.resize(count);
        }
        std::erase_if(_New, [&](uint16_t part) { return _Infos[part].thing == NONE; });
        _FreeParts.insert(_FreeParts.end(), _GoneParts.begin(), _GoneParts.end());
        _GoneParts.clear();
    }
    _FreeThings.insert(_FreeThings.end(), _GoneThings.begin(), _GoneThings.end());
    _GoneThings.clear();
    std::ranges::sort(_New, {}, [&](uint16_t part) {
        const Info &info = _Infos[part];
        return std::tuple(info.bucket, info.key, info.order);
    });
    // From behind, so that nothing is written over before it was moved
    for (size_t end = _New.size(); end;) {
        const uint8_t bucket = _Infos[_New[end - 1]].bucket;
        size_t first = end;
        while (first && _Infos[_New[first - 1]].bucket == bucket)
            first--;
        List &list = _Lists[bucket];
        size_t old = list.parts.size(), to = old + end - first;
        list.keys.resize(to), list.orders.resize(to), list.parts.resize(to), list.things.resize(to);
        while (end != first) {
            const Info &info = _Infos[_New[end - 1]];
            if (old && (list.keys[old - 1] != info.key ? info.key < list.keys[old - 1] : info.order < list.orders[old - 1])) {
                to--, old--;
                list.keys[to] = list.keys[old];
                list.orders[to] = list.orders[old];
                list.parts[to] = list.parts[old];
                list.things[to] = list.things[old];
                continue;
            }
            to--, end--;
            list.keys[to] = info.key;
            list.orders[to] = info.order;
            list.parts[to] = _New[end];
            list.things[to] = info.thing;
        }
    }
    _New.clear();
    CountLayers();
}

void StandingScene::CountLayers() {
    const std::vector<uint16_t> &parts = _Lists[DECALS].parts;
    Layer last = {};
    for (size_t i = 0; i < parts.size(); i++) {
        const bool solid = _Infos[parts[i]].flags & PART_SOLID;
        const bool begins = solid && !last.solid;
        last = {static_cast<uint16_t>(i), static_cast<uint8_t>(last.number + (begins && last.number <= MOST_LAYERS ? 1 : 0)), solid};
        _Layers[parts[i]] = last;
    }
}

bool StandingScene::FindLayers(ZeroBucket &Bucket) {
    const short count = Bucket.GetCount();
    _Splits.clear();
    for (short i = 0; i < count; i++)
        Bucket[i]._nLayer = 0;
    if (!_bOn)
        return false;
    const std::vector<uint16_t> &parts = _Lists[DECALS].parts;
    const auto numberOf = [&](size_t place) { return place < parts.size() && _Layers[parts[place]].solid ? _Layers[parts[place]].number : 0; };
    bool solid = false;
    if (count) {
        const std::vector<uint16_t> &places = Merge(Bucket, DECALS, false).places;
        for (short i = 0; i < count; i++) {
            ZeroRenderItem &item = Bucket[i];
            const uint16_t place = places[static_cast<size_t>(i)];
            if (item._nStanding == ZeroRenderItem::NOT_STANDING && place && numberOf(place) && numberOf(place) == numberOf(place - size_t{1}) &&
                    (_Splits.empty() || _Splits.back() != place))
                _Splits.push_back(place);
        }
        for (short i = 0; i < count; i++) {
            ZeroRenderItem &item = Bucket[i];
            const uint16_t place = places[static_cast<size_t>(i)];
            const int layer = item._nStanding != ZeroRenderItem::NOT_STANDING ? GetLayer(item._nStanding) : !place ? 0 :
                              GetLayer(parts[place - size_t{1}]);
            item._nLayer = static_cast<uint8_t>(std::min(layer, MOST_LAYERS));
            solid |= item._nStanding != ZeroRenderItem::NOT_STANDING && IsSolid(item._nStanding);
        }
    }
    return solid || (Count(DECALS) && std::ranges::any_of(Seen(DECALS, false).seen, [&](uint16_t at) { return IsSolid(parts[at]); }));
}

bool StandingScene::Begin() {
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    if (!_bMirror)
        _nAhead = occlusion::EndAhead();
    _nPicture++;
    _nLooked = _nTaken = 0;
    for (List &list : _Lists)
        list.counted = list.camera.listed = list.camera.merged = list.mirror.listed = list.mirror.merged = false;
    _Lamps.clear();
    _Walls.clear();
    _Asked.clear();
    _Pieces.clear();
    _Open.clear();
    _bOn = picture::g_Options.standing && picture::g_Options.onePass && !split_screen::IsActive() && XBKnownDraws::Get().BeginItems() &&
           !video._Lighting[0]._nLights && !video._Lighting[1]._nLights && !video._EnableGfx[GFX_ENABLE_CPUMESHPALETTE] &&
           video._bOverrideBucket == _bMirror;
    _bChecking = _bOn && XBKnownDraws::Get()._bCheck;
    if (_bOn) {
        if (_nVersion != KnownMark::Version())
            Drop();
        Arrange();
        std::ranges::fill(_Shown, uint8_t{0});
        std::ranges::fill(_InWater, uint8_t{0});
        for (const ZeroRenderDescriptor *desc : _LampDescs)
            for (uint16_t part = _Heads[HashOf(desc)]; part != NONE; part = _Infos[part].next)
                if (_Infos[part].desc == desc)
                    _Lamps.push_back({part, _Infos[part].thing});
    }
    _LampDescs.clear();
    return _bOn;
}

std::span<const uint16_t> StandingScene::FindWalls(std::span<LitObject *const> Things) {
    for (const LitObject *lit : Things) {
        StandingThing *thing = lit->_Standing.get();
        if (!_bOn || !thing || !IsTaken(*thing) || thing->_Walls.empty() || !IsStill(*thing, *lit->_pObject))
            continue;
        thing->_nSame = _nPicture;
        _Walls.insert(_Walls.end(), thing->_Walls.begin(), thing->_Walls.end());
        const std::vector<uint16_t> &parts = thing->_Parts;
        const bool bFresh = thing->_nAsked != _nPicture - 1;
        uint32_t before = thing->_nPiece;
        thing->_nAsked = _nPicture;
        thing->_nPiece = static_cast<uint32_t>(_Pieces.size());
        for (size_t i = 0; i < parts.size(); i += MOST_ASKED, before++)
            _Pieces.push_back({static_cast<uint32_t>(_Asked.size() + i), static_cast<uint16_t>(std::min(parts.size() - i, MOST_ASKED)), !bFresh && before < _nAhead, bFresh});
        _Asked.insert(_Asked.end(), parts.begin(), parts.end());
    }
    return _Walls;
}

uint32_t StandingScene::FindOpen(bool bHolds) {
    for (size_t i = 0; i < _Pieces.size(); i++)
        if (!bHolds || !_Pieces[i].known)
            _Open.push_back(static_cast<uint16_t>(i));
        else if (_bChecking)
            CheckAhead(_Pieces[i]);
    return GetNumOpen();
}

void StandingScene::FindHidden(uint32_t nOpen, int nCore) {
    const Piece &piece = _Pieces[_Open[nOpen]];
    occlusion::FindHiddenParts(_pRooms.get(), {&_Asked[piece.first], piece.count}, _pHidden.get(), nCore,
            piece.fresh || !picture::g_Options.askAhead ? occlusion::ASK_ALL : static_cast<int>(_nPicture & 0xffff));
}

void StandingScene::AskAhead() {
    if (!picture::g_Options.ahead || !picture::g_Options.askAhead || _Pieces.empty())
        return;
    occlusion::AskAhead([](void *self, uint32_t n) {
        const StandingScene &scene = *static_cast<StandingScene *>(self);
        const Piece &piece = scene._Pieces[n];
        occlusion::FindHiddenParts(scene._pRooms.get(), {&scene._Asked[piece.first], piece.count}, scene._pHidden.get(), 1,
                static_cast<int>((scene._nPicture + 1) & 0xffff));
    }, this, static_cast<uint32_t>(_Pieces.size()));
}

void StandingScene::Submit(LitObject &Lit, ZeroObject &Object) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    // Into the mirror no light goes
    const unsigned short lighting = _bMirror ? 1 : Lit._nLighting;
    const uint32_t flags = _bMirror ? RENDER_MIRRORED : 0;
    auto &own = _bMirror ? Lit._Mirrored : Lit._Standing;
    StandingThing *thing = own.get();
    if (!thing || !thing->_bLooked) {
        Object.Render(flags);
        if (_nLooked == (_bMirror ? MOST_MIRRORED : MOST_LOOKED) || (thing && static_cast<int32_t>(_nPicture - thing->_nNext) < 0))
            return;
        _nLooked++;
        if (!thing)
            own.reset(thing = new StandingThing(*this));
        // Only one thing in the scene may mark an object: what another one has for the distance has a turn of its own as well
        thing->_bMarks = &Object == Lit._pObject;
        thing->_bLooked = Look(*thing, Object);
        if (!thing->_bLooked)
            Fail(*thing);
        return;
    }
    // It comes or goes with the distance: for a while it is seen through, and then what it was
    if (const CLODObject *fades = thing->_Nodes.front().fades; fades && fades->IsSeenThrough()) {
        Object.Render(flags);
        return;
    }
    // Near a lamp, or on its way between the sun and a shadow: all of it has a turn of its own, but what stands of it hides
    const bool lit = lighting > 1;
    if (Bits(video._TweakColor) != 0xffffffff) {
        Object.Render(flags);
        return;
    }
    const bool taken = IsTaken(*thing);
    if (Bits(thing->_pPaint ? *thing->_pPaint : video._MtlPaintOverride) != Bits(thing->_Paint) || !IsStill(*thing, Object)) {
        Object.Render(flags);
        Fail(*thing);
        return;
    }
    if (taken && lit) {
        Object.Render(flags);
        return;
    }
    if (_bChecking)
        CheckPlaces(*thing);
    if (!taken || _bChecking) {
        if (!taken && _nTaken == (_bMirror ? MOST_MIRRORED : MOST_TAKEN)) {
            Object.Render(flags);
            return;
        }
        _Taken.parts.clear();
        _Taken.whole = true;
        video._pTaken = &_Taken;
        Object.Render(flags);
        video._pTaken = nullptr;
        if (taken) {
            Compare(*thing, lighting);
        } else {
            _nTaken++;
            Take(*thing, lit ? 1 : lighting);
            if (!_bMirror)
                Lit._bWalls = !thing->_Walls.empty();
        }
        return;
    }
    _nStood++;
    _Shown[thing->_nThing] = thing->_nSame == _nPicture ? SHOWN_BY_PARTS : SHOWN_WHOLE;
    _Arounds[thing->_nThing] = {video._DmgBlend[3], video._scrollingOverride};
    if (thing->_nLighting != lighting) {
        thing->_nLighting = lighting;
        for (uint16_t part : thing->_Parts) {
            _Items[part]._nLighting = lighting;
            SetGroup(part, lighting);
        }
    }
    if (thing->_Again.empty() && _Lamps.empty())
        return;
    const ZeroColor paint = video._MtlPaintOverride;
    video._MtlPaintOverride = thing->_Paint;
    for (const StandingThing::Part &part : thing->_Again)
        video.Submit(*part.object, part.prim);
    for (const Lamp &lamp : _Lamps)
        if (lamp.thing == thing->_nThing)
            video.Submit(*_Items[lamp.part]._pObject, _Items[lamp.part]._nPrim);
    video._MtlPaintOverride = paint;
}

// As near as to be seen, and in the view. Of two that take turns with the distance, the one for near
static void SetSeen(ZeroObject &object, std::vector<std::pair<ZeroObject *, uint32_t>> &before) {
    constexpr uint32_t culled = ZeroObject::FLAG_LOD_CULLED | ZeroObject::FLAG_GPU_CULLED;
    before.emplace_back(&object, object._Flags & culled);
    object._Flags &= ~culled;
    for (ZeroObject *child = object.GetChild(); child; child = child->GetSibling())
        SetSeen(*child, before);
}

size_t StandingScene::TakeUnseen(LitObject &Lit) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    ZeroObject &object = *Lit._pObject;
    if (Lit._Standing || object._Flags & (ZeroObject::FLAG_HIDDEN | ZeroObject::FLAG_PARENT_HIDDEN | ZeroObject::FLAG_HIDDEN_CHANGED))
        return 0;
    std::vector<std::pair<ZeroObject *, uint32_t>> before;
    SetSeen(object, before);
    std::unique_ptr<StandingThing, FreeStandingThing> thing(new StandingThing(*this));
    thing->_bMarks = true;
    thing->_bLooked = Look(*thing, object);
    _Taken.parts.clear();
    _Taken.whole = true;
    video._pTaken = &_Taken;
    object.Render(0);
    video._pTaken = nullptr;
    if (thing->_bLooked)
        Take(*thing, 1);
    if (IsTaken(*thing)) {
        Lit._bWalls = !thing->_Walls.empty();
        Lit._Standing = std::move(thing);
    }
    for (const auto &[node, flags] : before)
        node->_Flags |= flags;
    return _Taken.parts.size();
}

void StandingScene::Show(std::span<LitObject *const> Things) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    std::vector<std::pair<ZeroObject *, uint32_t>> before;
    for (const LitObject *lit : Things) {
        if (!lit->_Standing) {
            before.clear();
            SetSeen(*lit->_pObject, before);
            lit->_pObject->Render(0);
            for (const auto &[node, flags] : before)
                node->_Flags |= flags;
            continue;
        }
        const StandingThing &thing = *lit->_Standing;
        _Shown[thing._nThing] = SHOWN_WHOLE;
        _Arounds[thing._nThing] = {video._DmgBlend[3], video._scrollingOverride};
        const ZeroColor paint = video._MtlPaintOverride;
        video._MtlPaintOverride = thing._Paint;
        for (const StandingThing::Part &part : thing._Again)
            video.Submit(*part.object, part.prim);
        video._MtlPaintOverride = paint;
    }
}

// Hidden in this picture. (One that a lamp is on is drawn all the same, but not as a part that stands)
bool StandingScene::IsLeftOut(uint16_t nThing, uint16_t nPart) const {
    return _Shown[nThing] == SHOWN_BY_PARTS && _pHidden[nPart] && std::ranges::none_of(_Lamps, [&](const Lamp &lamp) { return lamp.part == nPart; });
}

size_t StandingScene::CountShown(int nBucket) {
    List &list = _Lists[nBucket];
    if (!list.counted) {
        list.counted = true;
        list.shown = static_cast<size_t>(std::ranges::count_if(list.things, [&](uint16_t thing) { return _Shown[thing] != SHOWN_NOT; }));
        for (const Lamp &lamp : _Lamps)
            list.shown -= _Infos[lamp.part].bucket == nBucket && _Shown[lamp.thing] != SHOWN_NOT;
    }
    return list.shown;
}

StandingScene::View &StandingScene::Seen(int nBucket, bool bMirror) {
    List &list = _Lists[nBucket];
    View &view = bMirror && !_Pieces.empty() ? list.mirror : list.camera;
    if (!view.listed) {
        view.listed = true;
        view.seen.clear();
        view.clear.clear();
        for (size_t i = 0; i < list.things.size(); i++) {
            const uint8_t shown = _Shown[list.things[i]];
            if (shown == SHOWN_WHOLE || (shown == SHOWN_BY_PARTS && (bMirror || !_pHidden[list.parts[i]])))
                view.seen.push_back(static_cast<uint16_t>(i));
        }
        for (const Lamp &lamp : _Lamps)
            if (_Infos[lamp.part].bucket == nBucket)
                std::erase_if(view.seen, [&](uint16_t at) { return list.parts[at] == lamp.part; });
    }
    return view;
}

// Most fogs begin at the eye. Where one begins at a distance, what lies wholly before it needs no fog: a few steps less for each of its
// pixels. A metre is left, for the boxes are rounded
static float GetFarthest(const occlusion::Bounds &Box, const float (&Depth)[4]) {
    const auto &[centre, half] = Box;
    if (half.x < 0.0f)
        return std::numeric_limits<float>::max();  // nobody knows how large it is
    return Depth[0] * centre.x + Depth[1] * centre.y + Depth[2] * centre.z + Depth[3] + std::abs(Depth[0]) * half.x + std::abs(Depth[1]) * half.y +
           std::abs(Depth[2]) * half.z;
}

const uint8_t *StandingScene::FindClear(View &View, const List &List, const XBVideo &Video) const {
    const XBKnownDraws::Fog fog = XBKnownDraws::GetFog(Video);
    if (fog.start <= 1.0f || !picture::g_Options.clearFog)
        return nullptr;
    const bool same = View.clear.size() == View.seen.size() && View.fog.start == fog.start && std::ranges::equal(View.fog.depth, fog.depth);
    View.fog = fog;
    if (!same) {
        View.clear.resize(View.seen.size());
        for (size_t i = 0; i < View.seen.size(); i++)
            View.clear[i] = GetFarthest(GetBox(List.parts[View.seen[i]]), fog.depth) < fog.start - 1.0f;
    }
    return View.clear.data();
}

StandingScene::View &StandingScene::Merge(ZeroBucket &Bucket, int nBucket, bool bMirror) {
    const List &list = _Lists[nBucket];
    View &view = Seen(nBucket, bMirror);
    if (!view.merged) {
        view.merged = true;
        view.before.clear();
        view.places.clear();
        size_t place = 0;
        auto at = view.seen.begin();
        for (short i = 0; i < Bucket.GetCount(); i++) {
            const ZeroBucket::BucketKey &key = Bucket._Keys[i];
            const auto first = list.keys.begin();
            place = static_cast<size_t>(std::partition_point(first + static_cast<std::ptrdiff_t>(place), list.keys.end(), [&](const uint32_t &other) {
                return other != key._Key ? other < key._Key : list.orders[static_cast<size_t>(&other - list.keys.data())] < key._Order;
            }) - first);
            at = std::lower_bound(at, view.seen.end(), place);
            view.before.push_back(static_cast<uint16_t>(at - view.seen.begin()));
            view.places.push_back(static_cast<uint16_t>(place));
        }
    }
    return view;
}

// With what was set when its thing was submitted
ZeroRenderItem &StandingScene::GetItem(uint16_t nPart) {
    ZeroRenderItem &item = _Items[nPart];
    const Around &around = _Arounds[_Infos[nPart].thing];
    item._DmgValue = around.damage;
    item._ScrollingOverride = around.scrolling;
    return item;
}

void StandingScene::DrawAsEver(XBVideo &Video, uint16_t nPart, TPass nPass) {
    XBKnownDraws &known = XBKnownDraws::Get();
    ZeroRenderItem &item = GetItem(nPart);
    item._nPlace = XBKnownDraws::NO_PLACE;
    item._pKnown = known.Find(item);
    if (nPass == MIRROR)
        Video.RenderReflectItem(item);
    else
        Video.RenderItem(item, 0);
    known.MakeLasting(Video, item, DrawOf(nPart, nPass));
    SetDrawn(nPart, nPass);
    _nAsEver++;
}

void StandingScene::Dissolve() {
    if (!_bOn)
        return;
    ZeroVideo &video = *ZeroVideo::GetVideo();
    for (int bucket = 0; bucket < BUCKETS; bucket++)
        for (uint16_t at : Seen(bucket, true).seen) {  // (for the mirror as well)
            const List &list = _Lists[bucket];
            ZeroRenderItem &item = video._Buckets[bucket].Add(list.keys[at], list.orders[at]);
            item = GetItem(list.parts[at]);
            item._nPlace = XBKnownDraws::NO_PLACE;
            item._pKnown = XBKnownDraws::Get().Find(item);
        }
    _bOn = false;
}

void StandingScene::Wrong(const char *pWhat, const ZeroRenderItem &Item) {
    if (_nWrong++ < 20)
        log::print("%s: other %s, picture %u, pass %d, object %u, part %d", _bMirror ? "standing in the mirror" : "standing scene", pWhat, _nPicture, _nPass,
                Item._pObject->_nNumber, Item._nPrim);
}

// What a thing just submitted against what it has
void StandingScene::Compare(const StandingThing &Thing, unsigned short nLighting) {
    size_t part = 0, again = 0;
    _nChecked++;
    for (const TakenParts::Part &taken : _Taken.parts) {
        ZeroRenderItem &item = ZeroBucket::s_Items[static_cast<int>(taken.item)];
        if (again < Thing._Again.size() && Thing._Again[again].object == item._pObject && Thing._Again[again].prim == item._nPrim) {
            again++;
            continue;
        }
        if (part == Thing._Parts.size())
            return Wrong("number of parts", item);
        const uint16_t number = Thing._Parts[part++];
        const Info &info = _Infos[number];
        const ZeroRenderItem &kept = _Items[number];
        if (item._pObject != kept._pObject || item._nPrim != kept._nPrim || item._pDesc != kept._pDesc || item._pMaterial != kept._pMaterial)
            return Wrong("part", item);
        const bool lamp = std::ranges::any_of(_Lamps, [&](const Lamp &l) { return l.part == number; });
        if (lamp && !_bMirror)
            continue;
        if (item._nLighting != nLighting && !lamp && !_bMirror)
            Wrong("light", item);
        if (taken.bucket != info.bucket || taken.key != info.key || taken.order != info.order)
            Wrong("place in the order", item);
        if (Bits(item._MtlPaint) != Bits(kept._MtlPaint) || Bits(item._Color) != Bits(kept._Color))
            Wrong("colour", item);
        if (XBVideo::Blends(item) != Blends(number) || XBVideo::Glows(item) != Glows(number) || XBVideo::IsMirrored(item) != IsMirrored(number) ||
                (info.bucket == DECALS && XBVideo::IsSolidDecal(item)) != ((info.flags & PART_SOLID) != 0))
            Wrong("kind", item);
        const ZeroVector3 centre = item._pObject->GetSpherePosition();
        const ZeroVector4 &sphere = GetSphere(number);
        if (centre.x != sphere.x || centre.y != sphere.y || centre.z != sphere.z || item._pObject->_LocalMtx.size.w != sphere.w)
            Wrong("sphere", item);
        item._nStanding = number;
        SetGroup(number, nLighting);
    }
    if (!_Taken.whole || part != Thing._Parts.size() || again != Thing._Again.size())
        Wrong("number of parts", _Items[Thing._Parts[0]]);
}

// That nobody moved a node without saying so
void StandingScene::CheckPlaces(const StandingThing &Thing) {
    for (size_t i = 0; i < Thing._Nodes.size(); i++)
        if (!IsSame(Thing, i) && _nWrong++ < 20)
            log::print("%s: object %u was moved unnoticed, picture %u", _bMirror ? "standing in the mirror" : "standing scene",
                    Thing._Links[i].object->_nNumber, _nPicture);
}

void StandingScene::CheckCentre(const ZeroObject &Object) {
    if (!(Object._Flags & ZeroObject::FLAG_CENTRED))
        return;  // nobody has asked for it
    const ZeroVector3 centre = Object.GetSpherePosition();
    const ZeroVector4 &kept = Object._Centre;
    if ((centre.x != kept.x || centre.y != kept.y || centre.z != kept.z || Object._LocalMtx.size.w != kept.w) && _nWrong++ < 20)
        log::print("the centre of object %u is another one, picture %u", Object._nNumber, _nPicture);
}

// What the other core found before the picture's turn: nothing is hidden there that can be seen
void StandingScene::CheckAhead(const Piece &Asked) {
    static std::vector<uint8_t> s_Hidden(MOST_PARTS);
    const std::span<const uint16_t> parts(&_Asked[Asked.first], Asked.count);
    occlusion::FindHiddenParts(_pRooms.get(), parts, s_Hidden.data(), 0);
    for (uint16_t part : parts)
        if (_pHidden[part] && !s_Hidden[part])
            Wrong("part that is hidden", _Items[part]);
}

void StandingScene::CheckChoice(const ZeroRenderItem &Item, bool bSame) {
    if (!bSame)
        Wrong("choice", Item);
}

void StandingScene::CheckDraw(XBVideo &Video, ZeroRenderItem &Item) {
    const std::string wrong = XBKnownDraws::Get().CheckLasting(Video, Item, DrawOf(Item._nStanding, _nPass));
    SetDrawn(Item._nStanding, _nPass);
    _nDrawn++;
    if (!wrong.empty())
        Wrong(("draw: " + wrong).c_str(), Item);
}

bool StandingScene::Report() const {
    const auto number = [](uint64_t n) { return static_cast<unsigned long long>(n); };
    if (_nTakenOver)
        log::print("%s: %llu times a thing stood, %llu nodes compared, %llu taken over, %llu left, %llu parts drawn as ever, %u times anew; %u parts now; "
                   "checked: %llu things, %llu draws, %llu wrong",
                _bMirror ? "standing in the mirror" : "standing scene", number(_nStood), number(_nCompared), number(_nTakenOver),
                number(_nLeft), number(_nAsEver), _nEpoch, static_cast<unsigned>(_Infos.size()), number(_nChecked), number(_nDrawn),
                number(_nWrong));
    return !_nWrong;
}

}  // namespace fswth
