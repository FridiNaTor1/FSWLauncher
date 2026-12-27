#pragma once
#include <array>
#include <unordered_map>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/import/gpu_mesh.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "render/gpu.h"

namespace fswth {

// The constants of the shaders, as shaders/zero_blocks.glsl has them
struct FrameConstants {
    float clipRow[4][4];
    float camera[4];
    float screenTexture[4];
    float fogColour[4];
    float fogRange[4];
    float sunDirection[4];
    float ambient[4];
    float pixel[4];
    float air[2][4];

    // Which kind of fog there is (0: none), and its numbers for programs that work it out at the corners
    void SetFog(float Kind);
};

struct LightingConstants {
    float sunColour[4];
    float sunBump[4];
    float sun2Direction[4];
    struct {
        float position[4];
        float colour[4];
    } light[4];
};

struct SurfaceConstants {
    float paint[4];
    float damage[4];
    float scroll[4][4];
    float uvScale[8];
    float uvOffset[8];
    float texel[8];
    float position[4];
    float direction[4];
    float param[4][4];
    float custom[12][4];
};

// What the next draw gets: the pipeline's states, textures and constants. The original sends each change to the
// graphics chip at once; here they are collected, and a draw writes a constant block only when it has changed.
class XBDrawState {
    friend class XBFlatDraws;
    friend class XBKnownDraws;

public:
    enum Block { FRAME, LIGHTING, SURFACE, OBJECTS };
    // Beside 0x900 and 0x901 a value of the port for ZERO_RENDERSTATE_CULLMODE: no side is left out, the stencil's count is
    // the opposite one for the front (gpu::Cull::Count)
    static constexpr uint32_t CULL_COUNT = 0x902;
    // What a surface that is drawn to has: it can change its picture with another one (XBSurface::SwapTarget)
    struct Target {
        const XBSurface *pSurface;
        uint32_t nTexture;
        int nWidth, nHeight;
    };
    using Targets = std::array<Target, 3>;

    XBDrawState();
    void Reset();
    // To write to a block
    FrameConstants &Frame() { return Touch(FRAME), _nFrameVersion++, _Frame; }
    LightingConstants &Lighting() { return Touch(LIGHTING), _Lighting; }
    // The point lights from the given one on are dark
    void EndLights(int nFrom);
    SurfaceConstants &Surface() { return Touch(SURFACE), _Surface; }
    void SetObjects(const ZeroVector4 *pRows, int nRows);
    bool HasFog() const { return _Frame.fogRange[3] != 0.0f; }
    // Constants 4..7 of the pixel programs and the materials' own ones of the vertex programs
    void SetParam(int n, const float *pValue);
    void SetScroll(int n, const float *pValue);
    void SetCustom(int n, const float *pValue, int nCount = 1);

    void SetRenderState(ZeroRenderStateType State, uint32_t Value);
    void SetTextureState(int nStage, ZeroTextureStageType State, uint32_t Value);
    void SetTexture(int nStage, XBSurface *pSurface);
    void SetCubeTexture(uint32_t nTexture) { _nCube = nTexture; }
    void SetTarget(XBSurface *pColor, XBSurface *pDepth);
    // What is drawn from here on is a list beside the picture's own one (XBTwoLists): nothing has been sent yet, and these surfaces have
    // the pictures they had here, for the other list goes on with other ones
    void BeginList(const Targets &Targets);
    // Something else may have been drawn to before the next draws
    void NewTurn() { _bTargetDirty = true; }
    Target GetTarget(const XBSurface &Surface) const;
    uint32_t TextureOf(XBSurface &Surface) const;
    // Of the pictures drawn on the screen: the size the game knows and the size there is
    // (and how much wider it is than that)
    void SetPixelScale(float Width, float Height, float Wide = 1.0f, float Tall = 1.0f);
    float GetWide() const { return _Wide; }
    float GetTall() const { return _Tall; }
    // How the packed texture coordinates (two bits for each set) and positions are stored
    void SetCodec(uint32_t Codec, float PositionRange);
    // For the pictures between two steps (render/gpu_blend.h): whose matrices the next draws have, none: only what they
    // look like tells them apart; and whether the view is that of the game's camera
    void SetOwner(const void *pOwner);
    // An object of this frame only (ZeroMesh::RenderDynamic): what it stands for. Between BeginNames and EndNames.
    void NameObject(const void *pObject);
    void BeginNames(const void *pOwner, uint32_t nIndex) { _Name = (reinterpret_cast<uintptr_t>(pOwner) << 24) + (nIndex << 4); }
    void EndNames() { _Name = 0; }
    void SetMainView(bool bMain) { _bMainView = bMain; }
    // The next draws' alpha is for the test alone: what they write is 0
    void SetAlphaZero(bool bZero) {
        _bTouched |= _bAlphaZero != bZero;
        _bAlphaZero = bZero;
    }
    // The depth picture has the holes of the next draws already: no alpha is tested
    void SetHolesDone(bool bDone) { _bHolesDone = bDone, _bTouched = true; }
    // Split screen: what moves is found again in the same window only. Another number: nothing is, so a cut
    void SetView(uint64_t nView) { _nView = nView; }
    // The next draws' numbers go in steps (which picture of an animation), there is nothing between them
    void SetStepped(bool bStepped) { _bStepped = bStepped; }
    void Clear(uint32_t Mask, ZeroColor Color, float Depth, uint32_t Stencil);
    void CoverLines(int nLines);
    int CountCovered() const { return _pCovered ? _nCovered : 0; }
    void Draw(const ZeroRenderDescriptor &Desc, XBShader *pShader);
    // The next pictures and texts on the screen mark places in the world and go with them when the camera turns until the
    // picture is shown: so many vertices for each place. None: they have their place on the screen.
    void SetPlaces(const ZeroVector3 *pPlaces, int nPlaces = 1, int nVertices = 0) {
        _pPlaces = pPlaces;
        _nPlaces = nPlaces;
        _nPlaceVertices = nVertices;
    }
    // The next objects are what the player holds with the mouse: a picture puts them where it is by then
    void SetHeld(fsw::gpu::Held::Kind kind) { _Held = kind; }
    // Something beside the constants is another one for the next draws
    void SetTouched() { _bTouched = true; }
    // A frame is over: the places of the constants in it are gone
    void NewFrame();
    uint32_t GetPrimitives() const { return _nPrimitives; }
    // The rows of an object for vertices that stand in the world already. True: it is where it was put
    static bool MakeRelative(const import::GpuPlace &Place, const ZeroVector4 *pNow, ZeroVector4 (&Rows)[3]);

private:
    void Touch(Block block) { _Dirty |= 1u << block, _bTouched = true; }
    void UpdateTarget();
    void UpdateCodec(uint32_t ZeroFmt);
    void UpdateScreen(bool Whole);
    void Follow(uint32_t Blocks, const XBRenderCookie &Cookie, const XBShader *pShader);

    FrameConstants _Frame;
    LightingConstants _Lighting;
    SurfaceConstants _Surface;
    ZeroVector4 _Objects[144];
    int _nObjects;
    uint32_t _Dirty;
    uint32_t _nFrameVersion = 0;  // of _Frame, but for whether there is fog
    bool _bTouched = true;        // what the known draws have around them may be another one (XBKnownDraws)
    bool _bDrawn = false;         // the last Draw came to a draw
    bool _bFlat = false;          // and had the mean of a normal map in its constants
    Staying<std::vector<unsigned char>> _Sent[4];  // what the blocks of _Draw.uniform hold, empty: nothing yet
    uint32_t _RStates[ZERO_RENDERSTATE_COUNT];
    fsw::gpu::Draw _Draw;
    fsw::gpu::Sampler _Samplers[4];
    XBSurface *_pTextures[4];
    XBSurface *_pColor, *_pDepth;
    bool _bTargetDirty;
    Targets _Targets{};           // BeginList
    XBSurface *_pCovered;  // where nothing is drawn into the first and the last _nCovered lines
    int _nCovered;
    uint32_t _nCube;
    uint32_t _nPrimitives;
    uint32_t _Codec;
    float _PositionRange;
    uint32_t _CodecFormat;  // what the packed attributes were last
    bool _bCodecDirty;
    float _Width, _Height, _Wide, _Tall;
    bool _bWhole;
    bool _bAlphaKill;
    bool _bAlphaZero;
    bool _bHolesDone = false;
    uint64_t _Owner, _Name;
    Staying<std::unordered_map<const void *, uint64_t>> _Names;  // of this frame
    bool _bMainView;
    uint64_t _nView = 0;
    bool _bStepped;
    const ZeroVector3 *_pPlaces;
    int _nPlaces, _nPlaceVertices;
    fsw::gpu::Held::Kind _Held = fsw::gpu::Held::None;
};

}  // namespace fswth
