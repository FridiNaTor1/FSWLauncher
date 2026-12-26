#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/fwd.h"
#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "render/gpu.h"

namespace fswth {

// What came of a descriptor with one material, paint, colour and damage in the passes of a picture. On the PS Vita these are
// three lines of the cache: the first finds it, the other two draw it
struct alignas(32) XBKnownPiece {
    static constexpr int PASSES = 5;
    struct Pass {
        uint16_t setup;    // the number of all it sets up (gpu::Device::Keep), 0: the material has no program for the pass
        uint16_t surface;  // the place of its constants, in sixteens of bytes
    };

    const XBMaterial *material;
    const ZeroRenderCookie *cookie;
    uint32_t vertices;
    int indices;
    ZeroColor paint, colour;
    float damage;
    XBKnownPiece *next;     // of the same descriptor, or the next free one

    uint16_t keys[PASSES];  // what was around it and how many lights were on it (XBKnownDraws::KeyOf), 0: none
    uint16_t fog : PASSES;      // a bit for each pass
    uint16_t scrolls : PASSES;  // the same: its coordinates move
    uint16_t joins : 1;     // whole triangles: they can become one draw with others
    uint16_t rigid : 1;     // it goes with the matrix of its object alone
    uint16_t wound : 1;     // the damage counts: a figure that bleeds
    Pass passes[PASSES];

    uint32_t first, count;
    uint16_t source;        // the number of where its vertices are, 0: nobody knows yet
    uint8_t written;        // the pass that was written last
    const import::GpuPlace *place;  // its vertices stand in the world already
    XBSurface *drawnTo;     // a texture that is drawn to: such pictures change places
    ZeroKnownDraws *owner;  // none: it is free
    uint32_t picture, made;  // that had it last, and first
};

// Draws that are made as they were in the picture before. Most of what is seen was there already, with the same material, the
// same colours and the same light: its states, textures, program and constants were worked out then and are kept with its
// descriptor. New are only the places of the constants in the picture: the camera's, the lights', the object's.
//
// A draw is known by the first line of a piece and the key of a pass. What else it hangs on has a mark (KnownMark) and says
// when it changes or goes: groups of states and textures, materials, surfaces, buffers. Never known is what works out constants
// of its own while it is drawn (water, smoke, the sky), what lies in the stream of a picture and what has its place on the
// screen.
class XBKnownDraws {
public:
    static constexpr uint32_t NO_PLACE = 0xffffffff;

    static XBKnownDraws &Get() {
        // It never goes: what has a mark can go later than anything else
        if (!s_pKnown)
            s_pKnown = new XBKnownDraws;
        return *s_pKnown;
    }
    // One that knows nothing: the game's video has it while a second thread draws with the other one (XBTwoLists)
    static XBKnownDraws &GetNone() {
        static XBKnownDraws *s_pNone = new XBKnownDraws;
        return *s_pNone;
    }
    // For an item that is submitted: how it was drawn before, or nothing
    XBKnownPiece *Find(const ZeroRenderItem &Item);
    // An item that is known goes into the picture. False: draw it as ever, then Keep
    bool Draw(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights);
    // The item was drawn just now, or there was nothing to draw
    void Keep(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights);
    void KeepNothing(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights);
    // Before anything else is drawn, or the video's colour, lights or settings are read or changed: they get what the last item
    // left there
    void Leave(XBVideo &Video) {
        if (_pLeft)
            LeaveNow(Video);
    }
    // The constants have no place yet: in a new picture, in another scene of it, and when what all lights share is another
    void NewPicture();
    void NewScene() { NewList(), _bFresh = true; }
    void NewList() { _nScene++, _nLightScene++; }
    void NewLights() { _nLightScene++; }
    void NewSun(const ZeroColorValue &Color);
    static void Free(ZeroKnownDraws &Known);
    // The level goes, or there is no room for more: all begins anew
    void Forget();
    // A material goes, and only pieces were made from it: they do as well, before the next item comes
    void Gone(const XBMaterial &Material);

    // What stands still (StandingScene) keeps its draws whole: only the camera and the light are other ones in each picture.
    // These are around it, until something else is drawn or set
    struct Around {
        uint16_t key;  // 0: nothing is known here
        uint32_t frame[2], light[2];
    };
    enum TDrawn { UNKNOWN, NOTHING, DRAWN };
    // The items of a picture begin to come. False: nothing is known in this one
    bool BeginItems();
    bool IsAround(const XBVideo &Video) const;  // still what it was
    Around GetAround(XBVideo &Video);
    // bBeforeFog: it lies wholly before the fog (GetFog)
    TDrawn Draw(XBVideo &Video, const fsw::gpu::KeptDraw &Lasting, Around &Around, bool bBeforeFog = false);
    // A fog that begins at a distance: how far away, and the row that gives the distance of a place. Without such
    // a fog the start is 0
    struct Fog {
        float start;
        float depth[4];
    };
    static Fog GetFog(const XBVideo &Video);
    // The last one of these that was drawn, before anything else is
    void SetLeft(const ZeroRenderItem &Item) { _pLeft = &Item, _nLeftGroup = Item._nLighting; }
    // An item without lamps was drawn just now: how it is drawn in the pictures to come. False: it is never known, or not yet
    bool MakeLasting(const XBVideo &Video, const ZeroRenderItem &Item, fsw::gpu::KeptDraw &Lasting);
    // The same with _bCheck; what is another one than the one there was, or nothing
    std::string CheckLasting(XBVideo &Video, ZeroRenderItem &Item, fsw::gpu::KeptDraw &Lasting);
    static void SetGroup(fsw::gpu::KeptDraw &Lasting, uint32_t nGroup);

    // While a picture is drawn that nobody will see: all that is new in it is kept at once
    inline static bool s_bUnseen = false;

    // Of all pictures. With _bCheck everything is drawn as ever, and compared with what is known; true: no difference
    bool Report() const;
    uint64_t GetTaken() const { return _nKnown; }  // so many draws were known so far
    bool _bCheck = false;
    uint64_t _nKnown = 0, _nUnknown = 0, _nKept = 0, _nWrong = 0;

private:
    // Why an item isn't kept (the names are in Report)
    enum Why { KEPT, OWN_DRAWING, OWN_BUFFER, OWN_CONSTANTS, NO_PROGRAM, LEFT_WOUND, LEFT_STATE, LEFT_LIGHT, TARGETS, SOURCES, CHANGES,
        TOO_MANY, NO_ROOM, WHYS };
    static constexpr uint32_t MOST_PIECES = 8192, PIECES_EACH = 128;
    // So many new passes in a picture: at a cut all are unknown at once
    static constexpr uint32_t MOST_NEW = 200;
    // A lasting draw has the key in the place of the lights, and in that of the camera what it wants of the two. Its texture is
    // the number of a surface that is drawn to (_DrawnTo)
    enum TLasting : uint32_t { LASTING_FOG = 1, LASTING_GROUP = 2, LASTING_JOINS = 4, LASTING_DRAWN_TO = 8 };

    struct Object {
        const ZeroObject *object;
        const import::GpuPlace *place;
        uint32_t scene, at;
    };
    struct Lights {
        uint32_t scene, at;
        int lights;
        ZeroColorValue sun;
        const ZeroPointLight *light[4];
    };
    // Constants of a surface that are other ones in each picture
    struct Moved {
        uint32_t surface;
        const XBMaterial *material;  // that moves the coordinates
        float scale;
        uint32_t scene, at;
    };

    XBKnownDraws() : _Device(fsw::gpu::Get()) {}
    void NewAround(XBVideo &Video);
    fsw::gpu::KeptDraw Place(XBVideo &Video, const fsw::gpu::KeptDraw &Lasting, Around &Around);
    uint16_t WithoutFog(uint16_t nSetup);
    uint64_t SettingsOf(const XBVideo &Video) const;
    uint16_t KeyOf(uint64_t nSettings);
    void LeaveNow(XBVideo &Video);
    fsw::gpu::KeptDraw Make(XBVideo &Video, ZeroRenderItem &Item, const XBKnownPiece &Piece, int nPass);
    uint32_t PlaceFrame(const XBDrawState &State, bool bFog);
    uint32_t PlaceLights(XBVideo &Video, uint32_t nGroup);
    uint32_t PlaceLeftLights(const LightingConstants &Left);
    uint32_t PlaceMoved(const XBVideo &Video, const ZeroRenderItem &Item, const XBMaterial &Scrolls, uint32_t nSurface);
    uint32_t PlaceObject(XBVideo &Video, ZeroRenderItem &Item, const XBKnownPiece &Piece);
    bool IsTime(ZeroRenderDescriptor &Desc) const;
    Why KeepNow(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights);
    XBKnownPiece *PieceOf(ZeroRenderItem &Item);
    XBKnownPiece *Take();
    static void Unlink(XBKnownPiece &Piece);
    void FreeGone();
    void AddPass(XBKnownPiece &Piece, uint32_t nLights, uint16_t nSetup, uint16_t nSurface, bool bFog, bool bScrolls);
    std::string Compare(XBVideo &Video, ZeroRenderItem &Item, uint32_t nLights);
    void Judge(const XBVideo &Video, const ZeroRenderItem &Item, const std::string &Wrong);

    inline static XBKnownDraws *s_pKnown;

    // What the next items have around them, until the video's settings or its state are another one
    bool _bOn = false;
    bool _bFresh = true;                // no item of the scene yet
    bool _bLeftLights = false;          // no lights are set in a pass that has some: those of the last draw stay
    uint16_t _nKey = 0;                 // 0: nothing is known here
    uint64_t _nSettings = 0;
    uint32_t _nVersion = 0;             // KnownMark::Version, when the scene's items began to come
    uint32_t _FrameAt[2] = {};          // the camera's constants without and with fog
    uint32_t _nLightScene = 1;
    const ZeroRenderItem *_pLeft = nullptr;  // the last item that was known, until Leave
    uint32_t _nLeftGroup = 0;           // and its lights
    fsw::gpu::Device &_Device;

    uint32_t _nPicture = 1, _nScene = 1;
    uint32_t _nNew = 0;                 // kept in this picture
    uint32_t _nFrameScene = 0, _nFrameVersion = 0;
    uint64_t _nSun = 0;                 // the sun's colour among the settings
    std::unordered_map<uint64_t, uint16_t> _Keys;  // by the settings
    std::vector<XBSurface *> _DrawnTo;  // that lasting draws read
    std::vector<uint16_t> _WithoutFog;  // by the number of a setup: that of the same one without fog, 0: nobody has asked yet
    std::vector<std::unique_ptr<XBKnownPiece[]>> _Pieces;
    XBKnownPiece *_pFree = nullptr;     // by `next`
    std::vector<const XBMaterial *> _Gone;
    uint32_t _nHand = 0;                // where the search for one that nobody needs goes on
    bool _bFull = false;                // it found none in this picture
    uint32_t _nRestScene = 0, _RestAt = 0;  // the rows of what stands where it was put
    Object _Objects[1024] = {};
    Lights _Lights[64] = {};
    Moved _Moved[256] = {};
    LightingConstants _Left = {};       // the lights as an earlier draw left them, and where they are
    uint32_t _nLeftScene = 0, _LeftAt = 0;
    XBKnownPiece *_pFound = nullptr;    // _bCheck: of the item that is drawn, and the pass
    int _nFound = 0;
    size_t _nMostKeys = 0;
    uint64_t _nGone = 0;                // materials
    uint64_t _Unknown[WHYS] = {};
};

}  // namespace fswth
