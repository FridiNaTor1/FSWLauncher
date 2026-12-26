#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>

#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/runtime/picture.h"
#include "engine/platform/log.h"

namespace fswth {

using namespace fsw;

namespace {
// After a draw without a shader and after the sky the original has no lights until the next pass, and all that follows has those that
// were there last; here only so with FSWTH_AS_ORIGINAL=1 (XBVideo::SetFixedPipeline, SkyDome::Submit)
bool HasLeftLights(const XBVideo &video) { return !video._MaskLights && XBVideo::LIGHTS[video._GfxMode]; }

// In a pass whose lights have a place among the material's constants (AMBIENT, LIGHT) these are left as well, from who knows whom
bool HasOwnLights(const XBVideo &video) {
    const uint32_t mask = XBVideo::LIGHTS[video._GfxMode];
    return video._MaskLights == mask || (!video._MaskLights && !(mask & 0x14));
}

uint32_t Bits(ZeroColor c) { return static_cast<uint32_t>(c); }

// These two passes leave the paint as it is, and with it the item's colour that the limit of the alpha test is scaled by
bool LeavesPaint(TGfxMode mode) { return mode == GFXMODE_AMBIENT || mode == GFXMODE_LIGHT; }

// These have the damage of the item in its constant (XBVideo::InternalUpdate)
bool SetsWound(TGfxMode mode) { return mode == GFXMODE_NORMAL || mode == GFXMODE_COLOR_FB || mode >= GFXMODE_WHOLE; }

// What a program takes from the material. The rest is left from other draws
struct Reads {
    bool paint = false, wound = false, scroll = false;
    bool params = false;  // of the pixel program; those a draw doesn't set are the ones of an earlier draw
    bool own = false;     // constants that nothing here knows: water, smoke, the sky
    bool mirror = false;  // as the water mirrors it: the damage's place has the water's height, and no light is on it
    uint32_t stages = 0;  // with a texture. In the others the vertex program gives a colour or a direction, or nothing
};

Reads ReadsOf(const VertexProgram &vertex, const PixelProgram &pixel) {
    Reads r;
    r.mirror = pixel.pixel == PIXEL_MIRROR;
    r.own = !r.mirror && (vertex.position > POSITION_SKIN ||
                                 (pixel.pixel > PIXEL_COLOUR && pixel.pixel != PIXEL_WHOLE && pixel.pixel != PIXEL_LAMPS));
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t slot = vertex.slot[i];
        if (r.mirror && slot == SLOT_WATER_HEIGHT)
            continue;
        r.own |= slot >= SLOT_GROUND && slot < SLOT_UV;
        r.scroll |= slot >= SLOT_UV + 8;
        if (slot == SLOT_SCREEN || slot == SLOT_REFLECT || slot >= SLOT_GROUND)
            r.stages |= 1u << i;
    }
    // (Lamps by the pixel have their colours there for the original's programs; the port's take them from the lights)
    r.params = pixel.pixel != PIXEL_POINT_LIGHTS && pixel.pixel != PIXEL_TEXTURE;
    if (pixel.pixel == PIXEL_RAMP)  // the ramp
        r.stages |= 1u << 2;
    if (pixel.pixel == PIXEL_WHOLE && pixel.with & WITH_ALPHA)  // what a decal lies on
        r.stages |= 1u << 3;
    for (uint8_t colour : vertex.colour) {
        r.own |= colour == COLOUR_SCATTER || (colour == COLOUR_HEIGHT && !r.mirror);
        r.wound |= colour == COLOUR_WOUND;
        r.paint |= (colour >= COLOUR_PAINT_DIFFUSE && colour <= COLOUR_PAINT_ALPHA) || colour == COLOUR_WOUND;
    }
    return r;
}

void ClearUnread(gpu::Setup &setup, const Reads &reads) {
    for (uint32_t i = 0; i < 4; i++)
        if (!(reads.stages >> i & 1))
            setup.texture[i] = setup.sampler[i] = 0;
}

void ClearUnread(SurfaceConstants &values, const Reads &reads, bool bFlat) {
    if (!reads.paint)
        std::memset(values.paint, 0, sizeof values.paint);
    if (!reads.wound && !reads.mirror)
        std::memset(values.damage, 0, sizeof values.damage);
    if (!reads.scroll)
        std::memset(values.scroll, 0, sizeof values.scroll);
    if (!reads.params)
        std::memset(values.param, 0, sizeof values.param);
    for (uint32_t i = 0; i < 4; i++)
        if (!(reads.stages >> i & 1))
            values.texel[2 * i] = values.texel[2 * i + 1] = 0.0f;
    if (!bFlat)
        values.position[2] = values.position[3] = 0.0f;
    std::memset(values.custom, 0, sizeof values.custom);
}

// Whether the states are the material's. The original leaves those of a faded item on for the next one when both groups have
// the same states (ZeroVideo::SetStateGroup)
bool HasOwnStates(const ZeroVideo &video, bool bFaded) {
    const bool faded = bFaded && video._MtlAlphaBlend == 0;
    const struct {
        ZeroRenderStateType state;
        int value;
    } own[] = {{ZERO_RENDERSTATE_ALPHABLENDENABLE, faded ? 1 : video._MtlAlphaBlend},
            {ZERO_RENDERSTATE_ZWRITEENABLE, faded ? static_cast<int>(video._TweakAlpha_ZWrite) : video._MtlZWriteEnable},
            {ZERO_RENDERSTATE_CULLMODE, faded ? static_cast<int>(video._TweakAlpha_CullMode) : video._MtlCullMode}};
    return std::ranges::all_of(own, [&](const auto &s) { return video._RStates[s.state]._Flags & 1 || video._RStates[s.state]._Curr == s.value; });
}

void Set(float (&out)[4], const ZeroColorValue &c) { out[0] = c.r, out[1] = c.g, out[2] = c.b, out[3] = c.a; }
}  // namespace

// What a kept draw has of the constants of a surface: all but those of the materials that are never known
constexpr size_t SURFACE_BYTES = offsetof(SurfaceConstants, custom);

void KnownMark::Forget() {
    XBTwoLists::Settle();
    s_nVersion++;
}

void ZeroKnownDraws::Free() {
    XBKnownDraws::Free(*this);
}

void XBKnownDraws::Free(ZeroKnownDraws &Known) {
    if (Known._pFirst)
        XBTwoLists::Settle();
    XBKnownPiece *&free = Get()._pFree;
    while (XBKnownPiece *piece = Known._pFirst) {
        Known._pFirst = piece->next;
        piece->owner = nullptr;
        piece->next = free;
        free = piece;
    }
}

void XBKnownDraws::Gone(const XBMaterial &Material) {
    XBTwoLists::Settle();
    _Gone.push_back(&Material);
    _bFresh = true;
}

void XBKnownDraws::Forget() {
    KnownMark::Forget();
    _Device.ForgetKept();
    _bOn = false;
}

void XBKnownDraws::NewPicture() {
    _nPicture++;
    _nNew = 0;
    _bFull = false;
    _bOn = (picture::g_Options.knownDraws || _bCheck) && !_Device.Following() && _Device.CanKeep();
    NewScene();
}

bool XBKnownDraws::BeginItems() {
    if (!_bOn || !std::exchange(_bFresh, false))
        return _bOn;
    if (_nVersion != KnownMark::Version()) {
        _Keys.clear();
        _DrawnTo.clear();
        _WithoutFog.clear();
        _nSettings = 0;
        _nVersion = KnownMark::Version();
    } else if (!_Gone.empty()) {
        FreeGone();
    }
    _Gone.clear();
    return true;
}

// Another material can be made at the address of one that is gone
void XBKnownDraws::FreeGone() {
    _nGone += _Gone.size();
    std::ranges::sort(_Gone);
    for (const auto &pieces : _Pieces)
        for (uint32_t i = 0; i < PIECES_EACH; i++) {
            XBKnownPiece &piece = pieces[i];
            if (!std::ranges::binary_search(_Gone, piece.material) || !piece.owner)
                continue;
            Unlink(piece);
            piece.owner = nullptr;
            piece.next = _pFree;
            _pFree = &piece;
        }
}

void XBKnownDraws::Unlink(XBKnownPiece &Piece) {
    XBKnownPiece **at = &Piece.owner->_pFirst;
    while (*at != &Piece)
        at = &(*at)->next;
    *at = Piece.next;
}

XBKnownPiece *XBKnownDraws::Find(const ZeroRenderItem &Item) {
    if (!_bOn || !Item._pDesc)
        return nullptr;
    if (_bFresh)
        BeginItems();
    const uint32_t version = KnownMark::Version();
    const ZeroRenderDescriptor &desc = *Item._pDesc;
    ZeroKnownDraws &known = Item._pDesc->_Known;
    if (!known._pFirst || _nVersion != version)
        return nullptr;
    if (known._nVersion != version) {
        known.Clear();
        return nullptr;
    }
    const uint32_t paint = Bits(Item._MtlPaint), colour = Bits(Item._Color);
    for (XBKnownPiece *p = known._pFirst; p; p = p->next)
        if (p->material == Item._pMaterial && Bits(p->paint) == paint && Bits(p->colour) == colour &&
                (!p->wound || std::bit_cast<uint32_t>(p->damage) == std::bit_cast<uint32_t>(Item._DmgValue)) &&
                p->cookie == desc.cookie && p->vertices == desc.vertexCount && p->indices == desc.indexCount) {
            p->picture = _nPicture;
            return p;
        }
    return nullptr;
}

// What was around an item. Only the pass with the second sun has that one's share in its constants (XBVideo::CommitLights)
uint64_t XBKnownDraws::SettingsOf(const XBVideo &Video) const {
    uint64_t settings = Video._nSettings;
    if (Video._State._bAlphaZero)
        settings += ZeroVideo::Setting(ZeroVideo::SETTING_ALPHA_ZERO, 1);
    if (HasLeftLights(Video))
        settings += ZeroVideo::Setting(ZeroVideo::SETTING_NO_LIGHTS, 1);
    if (Video._State._bHolesDone)
        settings += ZeroVideo::Setting(ZeroVideo::SETTING_HOLES_DONE, 1);
    if (Video._bMirror)
        settings += ZeroVideo::Setting(ZeroVideo::SETTING_MIRROR, std::bit_cast<uint32_t>(XBWaterManager::Get().getClipHeight())) +
                    ZeroVideo::Setting(ZeroVideo::SETTING_MIRROR + 1, std::bit_cast<uint32_t>(XBWaterManager::Get().getSpecularMask()));
    if (LeavesPaint(Video._GfxMode)) {
        static constexpr float WHITE[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        const auto &paint = Video._State._Surface.paint;
        if (std::memcmp(paint, WHITE, sizeof WHITE))
            for (uint32_t i = 0; i < 4; i++)
                settings += ZeroVideo::Setting(ZeroVideo::SETTING_PAINT_LEFT + i, std::bit_cast<uint32_t>(paint[i]));
        if (Video._CurrTweakColor.a != 0xff)
            settings += ZeroVideo::Setting(ZeroVideo::SETTING_FADED, Video._CurrTweakColor.a);
        if (Video._MaskLightsSun2)
            settings += _nSun;
    }
    return settings;
}

void XBKnownDraws::NewSun(const ZeroColorValue &Color) {
    _nSun = ZeroVideo::Setting(ZeroVideo::SETTING_SUN, std::bit_cast<uint32_t>(Color.r)) +
            ZeroVideo::Setting(ZeroVideo::SETTING_SUN + 1, std::bit_cast<uint32_t>(Color.g)) +
            ZeroVideo::Setting(ZeroVideo::SETTING_SUN + 2, std::bit_cast<uint32_t>(Color.b));
    NewLights();
}

// The number of the settings, with room for the number of lights. 0: there is none any more
uint16_t XBKnownDraws::KeyOf(uint64_t nSettings) {
    const auto [it, bNew] = _Keys.try_emplace(nSettings, 0);
    if (bNew)
        it->second = static_cast<uint16_t>(_Keys.size() < 0x2000 ? _Keys.size() << 3 : 0);
    _nMostKeys = std::max(_nMostKeys, _Keys.size());
    return it->second;
}

void XBKnownDraws::NewAround(XBVideo &Video) {
    XBDrawState &state = Video._State;
    state._bTouched = false;
    _nSettings = Video._nSettings;
    if (_nFrameScene != _nScene || _nFrameVersion != state._nFrameVersion) {
        _nFrameScene = _nScene;
        _nFrameVersion = state._nFrameVersion;
        _FrameAt[0] = _FrameAt[1] = NO_PLACE;
    }
    _bLeftLights = HasLeftLights(Video);
    _nKey = HasOwnLights(Video) ? KeyOf(SettingsOf(Video)) : 0;
}

void XBKnownDraws::LeaveNow(XBVideo &Video) {
    const ZeroRenderItem &item = *std::exchange(_pLeft, nullptr);
    if (Video._CurrLighting != _nLeftGroup) {
        Video._CurrLighting = static_cast<unsigned short>(_nLeftGroup);
        Video._DirtyFlags |= 0x3e;
    }
    Video._nLightsLeft = static_cast<int>(_nLeftGroup);
    Video._TweakColor = item._Color;
    Video._DmgBlend[3] = item._DmgValue;
    Video._scrollingOverride = item._ScrollingOverride;
    if (!LeavesPaint(Video._GfxMode)) {
        Video._bPaintLeft = true;
        Video._PaintLeft[0] = item._MtlPaint;
        Video._PaintLeft[1] = item._Color;
    }
}

uint32_t XBKnownDraws::PlaceFrame(const XBDrawState &State, bool bFog) {
    FrameConstants frame = State._Frame;
    frame.SetFog(bFog ? static_cast<float>(State._RStates[ZERO_RENDERSTATE_FOGTABLEMODE]) : 0.0f);
    return _FrameAt[bFog] = _Device.Uniform(&frame, sizeof frame);
}

uint32_t XBKnownDraws::PlaceLights(XBVideo &Video, uint32_t nGroup) {
    ZeroLighting &group = Video._Lighting[nGroup];
    if (group._nScene == _nLightScene)
        return group._nPlace;
    // Groups with the same lights have the same place, so that draws beside each other can still become one
    uint32_t hash = static_cast<uint32_t>(group._nLights);
    for (float v : {group._SunColor.r, group._SunColor.g, group._SunColor.b})
        hash = (hash ^ std::bit_cast<uint32_t>(v)) * 0x9e3779b1;
    for (const ZeroPointLight *light : group._pLights)
        hash = (hash ^ static_cast<uint32_t>(reinterpret_cast<uintptr_t>(light) >> 4)) * 0x9e3779b1;
    Lights &lights = _Lights[hash >> 26];
    if (lights.scene != _nLightScene || lights.lights != group._nLights || lights.sun != group._SunColor ||
            !std::equal(std::begin(lights.light), std::end(lights.light), std::begin(group._pLights))) {
        LightingConstants values = Video._State._Lighting;
        Set(values.sunColour, group._SunColor);
        std::memset(values.light, 0, sizeof values.light);
        for (int i = 0; i < group._nLights; i++) {
            const ZeroPointLight &light = *group._pLights[i];
            values.light[i].position[0] = light._Pos.x, values.light[i].position[1] = light._Pos.y;
            values.light[i].position[2] = light._Pos.z, values.light[i].position[3] = light._Pos.w;
            Set(values.light[i].colour, light._Color);
        }
        lights.scene = _nLightScene;
        lights.at = _Device.Uniform(&values, sizeof values);
        lights.lights = group._nLights;
        lights.sun = group._SunColor;
        std::copy(std::begin(group._pLights), std::end(group._pLights), std::begin(lights.light));
    }
    group._nScene = _nLightScene;
    return group._nPlace = lights.at;
}

uint32_t XBKnownDraws::PlaceLeftLights(const LightingConstants &Left) {
    if (_nLeftScene != _nLightScene || std::memcmp(&_Left, &Left, sizeof Left)) {
        _nLeftScene = _nLightScene;
        _Left = Left;
        _LeftAt = _Device.Uniform(&Left, sizeof Left);
    }
    return _LeftAt;
}

uint32_t XBKnownDraws::PlaceMoved(const XBVideo &Video, const ZeroRenderItem &Item, const XBMaterial &Scrolls, uint32_t nSurface) {
    const float scale = Video.GetScrollScale(Item._ScrollingOverride);
    Moved &moved = _Moved[((nSurface ^ static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Scrolls) >> 5)) * 0x9e3779b1 >> 16) % std::size(_Moved)];
    if (moved.surface != nSurface || moved.material != &Scrolls || moved.scale != scale || moved.scene != _nLightScene) {
        SurfaceConstants values = {};
        _Device.GetKept(nSurface, &values, SURFACE_BYTES);
        static_cast<const XBScrollingMaterial &>(Scrolls).GetScroll(scale, values.scroll);
        moved = {nSurface, &Scrolls, scale, _nLightScene, _Device.Uniform(&values, sizeof values)};
    }
    return moved.at;
}

uint32_t XBKnownDraws::PlaceObject(XBVideo &Video, ZeroRenderItem &Item, const XBKnownPiece &Piece) {
    const ZeroObject *object = Item._pObject;
    const auto number = reinterpret_cast<uintptr_t>(object);
    Object &there = _Objects[(number >> 4 ^ number >> 14) % std::size(_Objects)];
    if (there.object == object && there.place == Piece.place && there.scene == _nScene)
        return there.at;
    ZeroVector4 own[3], relative[3];
    const ZeroVector4 *rows = own;
    size_t count = 3;
    if (Piece.rigid) {
        ZeroVideo::ToRows(object->_WorldMtx, own);
    } else {
        Video.SetupItem(Item);
        rows = Video._MatrixRegs;
        count = static_cast<size_t>(std::min(std::abs(Video._nUsedRegs), 144));
    }
    uint32_t at;
    if (!Piece.place) {
        at = _Device.Uniform(rows, sizeof(ZeroVector4) * count);
    } else if (!XBDrawState::MakeRelative(*Piece.place, rows, relative)) {
        at = _Device.Uniform(relative, sizeof relative);
    } else {
        // Most of a level: all have the same rows
        if (_nRestScene != _nScene)
            _RestAt = _Device.Uniform(relative, sizeof relative);
        _nRestScene = _nScene;
        at = _RestAt;
    }
    there = {object, Piece.place, _nScene, at};
    return at;
}

gpu::KeptDraw XBKnownDraws::Make(XBVideo &Video, ZeroRenderItem &Item, const XBKnownPiece &Piece, int nPass) {
    const XBKnownPiece::Pass &pass = Piece.passes[nPass];
    const uint32_t group = Video._bMirror || Item._nLighting > 0x1ff ? 1 : Item._nLighting, surface = static_cast<uint32_t>(pass.surface) << 4;
    const bool fog = Piece.fog >> nPass & 1, scrolls = Piece.scrolls >> nPass & 1;
    gpu::KeptDraw draw;
    draw.setup = pass.setup;
    draw.source = Piece.source;
    draw.first = Piece.first;
    draw.count = Piece.count;
    draw.uniform[XBDrawState::FRAME] = _FrameAt[fog] != NO_PLACE ? _FrameAt[fog] : PlaceFrame(Video._State, fog);
    draw.uniform[XBDrawState::LIGHTING] = _bLeftLights ? PlaceLeftLights(Video._State._Lighting)
                                          : Video._Lighting[group]._nScene == _nLightScene ? Video._Lighting[group]._nPlace
                                                                                          : PlaceLights(Video, group);
    draw.uniform[XBDrawState::SURFACE] = scrolls ? PlaceMoved(Video, Item, *Piece.material, surface) : surface | gpu::kLasting;
    if (Item._nPlace == NO_PLACE)
        Item._nPlace = PlaceObject(Video, Item, Piece);
    draw.uniform[XBDrawState::OBJECTS] = Item._nPlace;
    draw.texture = Piece.drawnTo ? Video._State.TextureOf(*Piece.drawnTo) : 0;
    return draw;
}

bool XBKnownDraws::IsAround(const XBVideo &Video) const {
    return !Video._State._bTouched && _nSettings == Video._nSettings;
}

bool XBKnownDraws::Draw(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights) {
    _pFound = nullptr;
    if (!_bOn) {
        Leave(Video);
        return false;
    }
    XBDrawState &state = Video._State;
    if (!IsAround(Video))
        NewAround(Video);
    const XBKnownPiece *piece = Item._pKnown;
    int pass = 0;
    if (piece && _nKey && _nVersion == KnownMark::Version())
        for (const auto key = static_cast<uint16_t>(_nKey | nLights); pass < XBKnownPiece::PASSES && piece->keys[pass] != key;)
            pass++;
    else
        pass = XBKnownPiece::PASSES;
    if (pass == XBKnownPiece::PASSES) {
        _nUnknown++;
        Leave(Video);
        return false;
    }
    _nKnown++;
    if (_bCheck) {
        _pFound = Item._pKnown;
        _nFound = pass;
        return false;
    }
    if (!piece->passes[pass].setup)
        return true;
    if (state._bTargetDirty)
        state.UpdateTarget();
    _Device.Add(Make(Video, Item, *piece, pass), piece->joins);
    if (!Video._bMirror) {
        _pLeft = &Item;
        _nLeftGroup = Item._nLighting;
    }
    return true;
}

XBKnownDraws::Around XBKnownDraws::GetAround(XBVideo &Video) {
    if (_bOn && !IsAround(Video))
        NewAround(Video);
    const bool known = _bOn && _nVersion == KnownMark::Version();
    return {known ? _nKey : uint16_t{0}, {_FrameAt[0], _FrameAt[1]}, {NO_PLACE, NO_PLACE}};
}

gpu::KeptDraw XBKnownDraws::Place(XBVideo &Video, const gpu::KeptDraw &Lasting, Around &Around) {
    const uint32_t wants = Lasting.uniform[XBDrawState::FRAME], fog = wants & LASTING_FOG, group = (wants & LASTING_GROUP) / LASTING_GROUP;
    if (Around.frame[fog] == NO_PLACE)
        Around.frame[fog] = PlaceFrame(Video._State, fog != 0);
    if (Around.light[group] == NO_PLACE)
        Around.light[group] = _bLeftLights ? PlaceLeftLights(Video._State._Lighting) : PlaceLights(Video, group);
    gpu::KeptDraw draw = Lasting;
    draw.uniform[XBDrawState::FRAME] = Around.frame[fog];
    draw.uniform[XBDrawState::LIGHTING] = Around.light[group];
    if (wants & LASTING_DRAWN_TO)
        draw.texture = Video._State.TextureOf(*_DrawnTo[Lasting.texture]);
    return draw;
}

XBKnownDraws::Fog XBKnownDraws::GetFog(const XBVideo &Video) {
    const XBDrawState &state = Video._State;
    const float(&depth)[4] = state._Frame.clipRow[3];
    return {state._RStates[ZERO_RENDERSTATE_FOGTABLEMODE] == 3 ? state._Frame.fogRange[0] : 0.0f, {depth[0], depth[1], depth[2], depth[3]}};
}

uint16_t XBKnownDraws::WithoutFog(uint16_t nSetup) {
    if (nSetup >= _WithoutFog.size())
        _WithoutFog.resize(nSetup + size_t{64});
    uint16_t number = _WithoutFog[nSetup];
    if (!number) {
        gpu::Setup setup = _Device.GetSetup(nSetup);
        setup.program = XBShader::WithoutFog(setup.program);
        number = setup.program ? _Device.Keep(setup) : nSetup;
        _WithoutFog[nSetup] = number;
    }
    return number ? number : nSetup;  // (there may be no room, now)
}

XBKnownDraws::TDrawn XBKnownDraws::Draw(XBVideo &Video, const gpu::KeptDraw &Lasting, Around &Around, bool bBeforeFog) {
    if (!Around.key || Lasting.uniform[XBDrawState::LIGHTING] != Around.key)
        return UNKNOWN;
    if (!Lasting.setup)
        return NOTHING;
    if (Video._State._bTargetDirty)
        Video._State.UpdateTarget();
    gpu::KeptDraw draw = Lasting;
    if (bBeforeFog) {
        draw.setup = WithoutFog(draw.setup);
        draw.uniform[XBDrawState::FRAME] &= ~uint32_t{LASTING_FOG};
    }
    _Device.Add(Place(Video, draw, Around), (Lasting.uniform[XBDrawState::FRAME] & LASTING_JOINS) != 0);
    return DRAWN;
}

bool XBKnownDraws::MakeLasting(const XBVideo &Video, const ZeroRenderItem &Item, gpu::KeptDraw &Lasting) {
    Lasting = {};
    const XBKnownPiece *piece = Item._pKnown;
    if (!_bOn || !piece || !_nKey || _nVersion != KnownMark::Version())
        return false;
    int pass = 0;
    while (pass < XBKnownPiece::PASSES && piece->keys[pass] != _nKey)
        pass++;
    if (pass == XBKnownPiece::PASSES)
        return false;
    bool drawnTo = false;
    if (piece->passes[pass].setup) {
        if (piece->scrolls >> pass & 1 || !piece->rigid || piece->wound)
            return false;
        ZeroVector4 own[3], relative[3];
        ZeroVideo::ToRows(Item._pObject->_WorldMtx, own);
        if (piece->place)
            XBDrawState::MakeRelative(*piece->place, own, relative);
        const uint32_t rows = _Device.KeepUniform(piece->place ? relative : own, sizeof own);
        if (!rows) {
            Forget();
            return false;
        }
        Lasting.setup = piece->passes[pass].setup;
        Lasting.source = piece->source;
        Lasting.first = piece->first;
        Lasting.count = piece->count;
        Lasting.uniform[XBDrawState::SURFACE] = static_cast<uint32_t>(piece->passes[pass].surface) << 4 | gpu::kLasting;
        Lasting.uniform[XBDrawState::OBJECTS] = rows;
        drawnTo = _Device.HasOwnTexture(Lasting.setup);
        if (drawnTo) {
            const auto at = std::ranges::find(_DrawnTo, piece->drawnTo);
            Lasting.texture = static_cast<gpu::Handle>(at - _DrawnTo.begin());
            if (at == _DrawnTo.end())
                _DrawnTo.push_back(piece->drawnTo);
        }
    }
    Lasting.uniform[XBDrawState::FRAME] = (piece->fog >> pass & 1 ? uint32_t{LASTING_FOG} : 0u) | (piece->joins ? uint32_t{LASTING_JOINS} : 0u) |
                                          (drawnTo ? uint32_t{LASTING_DRAWN_TO} : 0u);
    Lasting.uniform[XBDrawState::LIGHTING] = _nKey;
    SetGroup(Lasting, Video._bMirror ? 1 : Item._nLighting);
    return true;
}

void XBKnownDraws::SetGroup(gpu::KeptDraw &Lasting, uint32_t nGroup) {
    uint32_t &wants = Lasting.uniform[XBDrawState::FRAME];
    wants = (wants & ~uint32_t{LASTING_GROUP}) | (nGroup ? uint32_t{LASTING_GROUP} : 0u);
}

// The first thing two setups differ in
static std::string OtherSetup(const gpu::Setup &now, const gpu::Setup &then) {
    const auto numbers = [](const char *what, uint32_t a, uint32_t b) {
        return std::string("setup, ") + what + " " + std::to_string(a) + ", stood with " + std::to_string(b);
    };
    const auto *state = reinterpret_cast<const uint8_t *>(&now.state), *stood = reinterpret_cast<const uint8_t *>(&then.state);
    for (size_t i = 0; i < sizeof now.state; i++)
        if (state[i] != stood[i])
            return numbers(("state " + std::to_string(i) + ":").c_str(), state[i], stood[i]);
    if (now.program != then.program)
        return numbers("program", now.program, then.program);
    for (size_t i = 0; i < now.texture.size(); i++) {
        if (now.texture[i] != then.texture[i])
            return numbers(("texture " + std::to_string(i) + ":").c_str(), now.texture[i], then.texture[i]);
        if (now.sampler[i] != then.sampler[i])
            return numbers(("sampler " + std::to_string(i) + ":").c_str(), now.sampler[i], then.sampler[i]);
    }
    return now.alphaReference != then.alphaReference       ? numbers("limit of the alpha", now.alphaReference, then.alphaReference)
           : now.stencilReference != then.stencilReference ? numbers("number for the stencil", now.stencilReference, then.stencilReference)
           : now.own != then.own                           ? "setup, stage of its own texture"
           : now.blendColour != then.blendColour           ? numbers("colour to mix with", now.blendColour, then.blendColour)
           : now == then                                   ? "setup, the same twice"
                                                           : "setup, depth offset";
}

std::string XBKnownDraws::CheckLasting(XBVideo &Video, ZeroRenderItem &Item, gpu::KeptDraw &Lasting) {
    if (!_pFound || !_nKey)
        return "";
    if (Lasting.uniform[XBDrawState::LIGHTING] != _nKey) {
        MakeLasting(Video, Item, Lasting);
        return "";
    }
    const gpu::KeptDraw now = Make(Video, Item, *_pFound, _nFound);
    if (!now.setup || !Lasting.setup)
        return now.setup == Lasting.setup ? "" : "draw or none";
    Around around = GetAround(Video);
    const gpu::KeptDraw then = Place(Video, Lasting, around);
    if (now.setup != then.setup)
        return OtherSetup(_Device.Kept().setups[now.setup], _Device.Kept().setups[then.setup]);
    if (_Device.Kept().setups[now.setup].own >= 0 && now.texture != then.texture)
        return "own texture";
    if (now.source != then.source || now.first != then.first || now.count != then.count)
        return "source";
    if (now.uniform[XBDrawState::FRAME] != then.uniform[XBDrawState::FRAME])
        return "camera";
    if (now.uniform[XBDrawState::LIGHTING] != then.uniform[XBDrawState::LIGHTING])
        return "light";
    if (now.uniform[XBDrawState::SURFACE] != then.uniform[XBDrawState::SURFACE])
        return "surface";
    if (std::memcmp(_Device.Uniforms() + now.uniform[XBDrawState::OBJECTS],
                _Device.Kept().constants.data() + (then.uniform[XBDrawState::OBJECTS] & ~gpu::kLasting), sizeof(ZeroVector4[3])))
        return "place";
    return ((Lasting.uniform[XBDrawState::FRAME] & LASTING_JOINS) != 0) == (_pFound->joins != 0) ? "" : "joint";
}

// Whether an unknown one should be kept: it was unknown in the picture before as well (at a cut all are, and must cost no more
// than drawing them), and what was kept of it so far was of use. Else it is tried again now and then, not all of them in the same
// picture
bool XBKnownDraws::IsTime(ZeroRenderDescriptor &Desc) const {
    ZeroKnownDraws &Known = Desc._Known;
    const auto now = static_cast<uint16_t>(_nPicture);
    if (static_cast<uint16_t>(now - Known._nLast) > 1)
        Known._nSince = now;
    Known._nLast = now;
    if (s_bUnseen)
        return true;
    return Known._nSince != now && _nNew < MOST_NEW &&
           (Known._nWasted < 4 || (_nPicture + Desc.vertexCount + static_cast<uint32_t>(Desc.indexCount)) % 32 == 0);
}

// A free piece, or one that no picture had for a while
XBKnownPiece *XBKnownDraws::Take() {
    if (!_pFree && _Pieces.size() * PIECES_EACH < MOST_PIECES) {
        XBKnownPiece *pieces = _Pieces.emplace_back(new XBKnownPiece[PIECES_EACH]).get();
        for (uint32_t i = PIECES_EACH; i-- > 0;) {
            pieces[i].owner = nullptr;
            pieces[i].next = _pFree;
            _pFree = &pieces[i];
        }
    }
    if (XBKnownPiece *piece = _pFree) {
        _pFree = piece->next;
        return piece;
    }
    for (int i = 0; i < 64 && !_bFull; i++) {
        _nHand = (_nHand + 1) % MOST_PIECES;
        XBKnownPiece *piece = &_Pieces[_nHand / PIECES_EACH][_nHand % PIECES_EACH];
        if (_nPicture - piece->picture <= 1)
            continue;
        Unlink(*piece);
        return piece;
    }
    _bFull = true;
    return nullptr;
}

// Of an item that has none yet
XBKnownPiece *XBKnownDraws::PieceOf(ZeroRenderItem &Item) {
    if (Item._pKnown)
        return Item._pKnown;
    // More than these of one descriptor (many things with the same one, each in its own colour) aren't worth the search
    constexpr int MOST_EACH = 12;
    const ZeroRenderDescriptor &desc = *Item._pDesc;
    ZeroKnownDraws &known = Item._pDesc->_Known;
    if (known._nVersion != _nVersion)
        known.Clear();
    known._nVersion = _nVersion;
    // In the place of what the same thing was until now in another colour
    XBKnownPiece *piece = known._pFirst;
    int count = 0;
    for (; piece && (_nPicture - piece->picture <= 1 || piece->material != Item._pMaterial); piece = piece->next)
        count++;
    if (piece) {
        known._nWasted = piece->made != piece->picture ? 0 : static_cast<uint8_t>(std::min(known._nWasted + 1, 255));
    } else {
        if (count >= MOST_EACH || !(piece = Take()))
            return nullptr;
        piece->next = known._pFirst;
        piece->owner = &known;
        known._pFirst = piece;
    }
    piece->material = Item._pMaterial;
    piece->cookie = desc.cookie;
    piece->vertices = desc.vertexCount;
    piece->indices = desc.indexCount;
    piece->paint = Item._MtlPaint;
    piece->colour = Item._Color;
    piece->damage = Item._DmgValue;
    std::ranges::fill(piece->keys, static_cast<uint16_t>(0));
    piece->fog = piece->scrolls = piece->joins = piece->rigid = piece->wound = 0;
    piece->source = 0;
    piece->written = XBKnownPiece::PASSES - 1;
    piece->place = nullptr;
    piece->drawnTo = nullptr;
    piece->picture = piece->made = _nPicture;
    return Item._pKnown = piece;
}

// In a free place, or that of the pass that was written longest ago
void XBKnownDraws::AddPass(XBKnownPiece &Piece, uint32_t nLights, uint16_t nSetup, uint16_t nSurface, bool bFog, bool bScrolls) {
    const int pass = Piece.written = static_cast<uint8_t>((Piece.written + 1) % XBKnownPiece::PASSES);
    Piece.keys[pass] = static_cast<uint16_t>(_nKey | nLights);
    Piece.passes[pass] = {nSetup, nSurface};
    Piece.fog = static_cast<uint16_t>((Piece.fog & ~(1 << pass)) | bFog << pass) & 0x1f;
    Piece.scrolls = static_cast<uint16_t>((Piece.scrolls & ~(1 << pass)) | bScrolls << pass) & 0x1f;
    _nNew++;
    _nKept++;
}

void XBKnownDraws::KeepNothing(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights) {
    if (!_bOn || !Item._pDesc)
        return;
    if (_pFound) {
        Judge(Video, Item, _pFound->passes[_nFound].setup ? "draw: there was none" : "");
    } else if (_nKey && _nVersion == KnownMark::Version() && IsTime(*Item._pDesc) && Item._pMaterial->MarkKnown()) {
        if (XBKnownPiece *piece = PieceOf(Item))
            AddPass(*piece, nLights, 0, 0, false, false);
    }
}

void XBKnownDraws::Keep(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights) {
    if (!_bOn || !Item._pDesc)
        return;
    if (_pFound) {
        Judge(Video, Item, Compare(Video, Item, nLights));
        // As if nothing had been drawn beside it: what an item leaves must not matter for the next ones
        Video._State._bTouched = false;
        return;
    }
    if (_nVersion != KnownMark::Version() || (!_bCheck && !IsTime(*Item._pDesc)))
        return;
    const Why why = KeepNow(Video, Item, nLights);
    if (why != KEPT)
        Item._pDesc->_Known._nWasted = 255;
    if (why == NO_ROOM)
        Forget();
    _Unknown[why]++;
}

XBKnownDraws::Why XBKnownDraws::KeepNow(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights) {
    const XBDrawState &state = Video._State;
    const XBShader *shader = Video._pCurrShader;
    XBMaterial &material = *Item._pMaterial;
    const XBMaterial::TOwnRender render = material.GetOwnRender();
    if (render == XBMaterial::RENDER_OWN)
        return OWN_DRAWING;
    if (!state._bDrawn || !shader)
        return NO_PROGRAM;
    const Reads reads = ReadsOf(*shader->_pVSH->_pData, *shader->_pPSH);
    if (reads.own || (reads.scroll && render != XBMaterial::RENDER_SCROLL) || state._pPlaces || state._bStepped)
        return OWN_CONSTANTS;
    if (!_nKey || (reads.params && nLights && Video._MaskLightsPSH))
        return LEFT_LIGHT;
    if (reads.wound && !SetsWound(Video._GfxMode))
        return LEFT_WOUND;
    if (!HasOwnStates(Video, Item._Color.a != 0xff))
        return LEFT_STATE;
    auto &cookie = *static_cast<XBRenderCookie *>(Item._pDesc->cookie);
    if (!cookie.MarkKnown())
        return OWN_BUFFER;
    if (!material.MarkKnown())
        return CHANGES;
    gpu::Setup setup = state._Draw;
    ClearUnread(setup, reads);
    XBSurface *drawnTo = nullptr;
    for (uint32_t i = 0; i < 4; i++)
        if (XBSurface *texture = reads.stages >> i & 1 ? state._pTextures[i] : nullptr) {
            if (texture->_Known.ChangesOften())
                return CHANGES;
            texture->_Known.Set();
            if (!texture->IsTarget())
                continue;
            if (drawnTo)
                return TARGETS;
            drawnTo = texture;
            setup.own = static_cast<int8_t>(i);
            setup.texture[i] = 0;
        }
    SurfaceConstants values = state._Surface;
    ClearUnread(values, reads, state._bFlat);
    std::memset(values.scroll, 0, sizeof values.scroll);
    const uint16_t number = _Device.Keep(setup), source = _Device.Keep(static_cast<const gpu::Source &>(state._Draw));
    const uint32_t surface = _Device.KeepUniform(&values, SURFACE_BYTES);
    if (!number || !source || !surface)
        return NO_ROOM;
    XBKnownPiece *piece = PieceOf(Item);
    if (!piece)
        return TOO_MANY;
    if (piece->source && (piece->source != source || piece->first != state._Draw.first || piece->count != state._Draw.count))
        return SOURCES;
    if (drawnTo && piece->drawnTo && piece->drawnTo != drawnTo)
        return TARGETS;
    if (drawnTo)
        piece->drawnTo = drawnTo;
    piece->source = source;
    piece->first = state._Draw.first;
    piece->count = state._Draw.count;
    piece->place = state._nObjects == 3 ? cookie._pPlace.get() : nullptr;
    if (setup.state.topology == gpu::Topology::Triangles && state._Draw.indices && state._Draw.count % 3 == 0)
        piece->joins = 1;
    if (Item._pObject->_pMesh->IsRigid())
        piece->rigid = 1;
    if (reads.wound) {
        piece->wound = 1;
        piece->damage = Item._DmgValue;
    }
    AddPass(*piece, nLights, number, static_cast<uint16_t>((surface & ~gpu::kLasting) >> 4), state._RStates[ZERO_RENDERSTATE_FOGENABLE] != 0,
            reads.scroll);
    return KEPT;
}

// The draw that was just made anew against the known one: both have their constants in the picture that is recorded.
// What is another one, or nothing
std::string XBKnownDraws::Compare(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights) {
    const XBDrawState &state = Video._State;
    const ZeroMesh &mesh = *Item._pObject->_pMesh;
    const XBKnownPiece &piece = *_pFound;
    if (mesh._paMaterials[Item._nPrim] != Item._pMaterial || mesh.GetPrimitive(Item._nPrim) != Item._pDesc ||
            piece.material != Item._pMaterial || piece.paint != Item._MtlPaint || piece.colour != Item._Color)
        return "thing";
    const bool draws = piece.passes[_nFound].setup != 0;
    if (!state._bDrawn || !draws)
        return state._bDrawn == draws ? "" : draws ? "draw: there was none" : "draw: there was one";
    if (!HasOwnStates(Video, Item._Color.a != 0xff)) {
        _Unknown[LEFT_STATE]++;
        return "";
    }
    const Reads reads = ReadsOf(*Video._pCurrShader->_pVSH->_pData, *Video._pCurrShader->_pPSH);
    const gpu::KeptDraw kept = Make(Video, Item, piece, _nFound);
    gpu::Draw now = state._Draw, then = gpu::Unfold(_Device.Kept(), 0)(kept);
    ClearUnread(now, reads);
    now.uniform = then.uniform = {};
    then.own = -1;
    if (now != then)
        return now.state != then.state          ? "state"
               : now.program != then.program    ? "program"
               : now.texture != then.texture    ? "texture"
               : now.sampler != then.sampler    ? "sampler"
               : now.alphaReference != then.alphaReference ? "limit of the alpha"
                                                : "draw";
    const auto data = [&](const std::array<uint32_t, gpu::kUniformBlocks> &uniform, XBDrawState::Block block) {
        const uint32_t at = uniform[block];
        return at & gpu::kLasting ? _Device.Kept().constants.data() + (at & ~gpu::kLasting) : _Device.Uniforms() + at;
    };
    const auto differ = [](const char *pName, const void *pNow, const void *pThen, size_t bytes) -> std::string {
        for (size_t i = 0; i < bytes; i += sizeof(float)) {
            float a, b;
            std::memcpy(&a, static_cast<const uint8_t *>(pNow) + i, sizeof a);
            std::memcpy(&b, static_cast<const uint8_t *>(pThen) + i, sizeof b);
            if (std::bit_cast<uint32_t>(a) != std::bit_cast<uint32_t>(b))
                return std::string(pName) + " " + std::to_string(i / sizeof(float)) + " (" + std::to_string(a) + ", known " + std::to_string(b) + ")";
        }
        return "";
    };
    const auto &at = state._Draw.uniform, &place = kept.uniform;
    std::string wrong = differ("camera", data(at, XBDrawState::FRAME), data(place, XBDrawState::FRAME), sizeof(FrameConstants));
    LightingConstants light;
    std::memcpy(&light, data(at, XBDrawState::LIGHTING), sizeof light);
    const uint8_t *known = data(place, XBDrawState::LIGHTING);
    if (!Video._MaskLightsSun && !_bLeftLights)
        std::memcpy(light.sunColour, known + offsetof(LightingConstants, sunColour), sizeof light.sunColour);
    const size_t lights = _bLeftLights ? std::size(light.light) : Video._MaskLightsVSH ? nLights : 0;
    std::memcpy(light.light + lights, known + offsetof(LightingConstants, light) + lights * sizeof light.light[0],
            sizeof light.light - lights * sizeof light.light[0]);
    if (wrong.empty() && !reads.mirror)
        wrong = differ("light", &light, known, sizeof light);
    SurfaceConstants surface;
    std::memcpy(&surface, data(at, XBDrawState::SURFACE), sizeof surface);
    ClearUnread(surface, reads, state._bFlat);
    if (wrong.empty())
        wrong = differ("constant", &surface, data(place, XBDrawState::SURFACE), SURFACE_BYTES);
    if (wrong.empty())
        wrong = differ("place", data(at, XBDrawState::OBJECTS), data(place, XBDrawState::OBJECTS),
                sizeof(ZeroVector4) * static_cast<size_t>(state._nObjects));
    return wrong;
}

void XBKnownDraws::Judge(const XBVideo &Video, const ZeroRenderItem &Item, const std::string &Wrong) {
    if (Wrong.empty())
        return;
    if (_nWrong++ < 20)
        log::print("known draw: other %s, picture %u (kept in %u), pass %d, bucket %u, material %d, %d lights, %u indices", Wrong.c_str(),
                _nPicture, _pFound->made, static_cast<int>(Video._GfxMode), Item._pMaterial->_Bucket,
                static_cast<int>(Item._pMaterial->_Attrib.type), _pFound->keys[_nFound] & 7, _pFound->count);
    _pFound->keys[_nFound] = 0;
}

bool XBKnownDraws::Report() const {
    static constexpr const char *NAMES[WHYS] = {"kept", "draw by themselves", "own buffer", "own constants", "no program", "damage left",
            "state left", "light left", "two targets", "two sources", "change", "too many", "no room"};
    const bool flat = XBFlatDraws::Get().Report();
    if (!_nKnown && !_nUnknown)
        return flat;
    const gpu::Tables &tables = _Device.Kept();
    log::print("known draws: %llu of %llu items, %llu kept; %u pieces, %u setups, %u sources, %u KiB of constants, %u settings, version %u, "
               "%llu materials gone",
            static_cast<unsigned long long>(_nKnown), static_cast<unsigned long long>(_nKnown + _nUnknown),
            static_cast<unsigned long long>(_nKept), static_cast<unsigned>(_Pieces.size() * PIECES_EACH), static_cast<unsigned>(tables.setups.size()),
            static_cast<unsigned>(tables.sources.size()), static_cast<unsigned>(tables.constants.size() >> 10), static_cast<unsigned>(_nMostKeys),
            KnownMark::Version(), static_cast<unsigned long long>(_nGone));
    if (!_bCheck)
        return flat;
    for (int i = 0; i < WHYS; i++)
        if (_Unknown[i])
            log::print("  %s: %llu", NAMES[i], static_cast<unsigned long long>(_Unknown[i]));
    log::print("  wrong: %llu", static_cast<unsigned long long>(_nWrong));
    return !_nWrong && flat;
}

}  // namespace fswth
