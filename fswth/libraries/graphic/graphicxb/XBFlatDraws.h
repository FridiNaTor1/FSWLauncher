#pragma once
#include <cstdint>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "render/gpu.h"

namespace fswth {

class XBRenderCookie;

// What lies flat on the screen and is made anew for every picture: the display's icons, its texts, the arrows over the men. Dozens
// of them in a picture have nothing of their own but their corners, a texture, a place or a colour; each was a mesh all the same,
// with buffers, groups of states and constants that came out as those of the one before. So the first one of a kind is drawn as
// ever in each picture, and the others take over what it set up.
//
// A kind holds between Begin and End, for the same target and the same states laid over those of the materials. What else is
// drawn in between doesn't matter, for a group of states sets all of them. With pictures between two steps
// (gpu::Device::Following) all go the long way: there each draw has to be found again in the next picture.
class XBFlatDraws {
public:
    // As a mesh of the format in the name has them
    struct Corner1000111 { float x, y, z, w; ZeroColor colour; short u, v; };
    struct Corner1000110 { float x, y, z; ZeroColor colour; short u, v; };
    struct Corner11 { float x, y, z, w; ZeroColor colour; };

    struct Kind {
        const ZeroMaterial *pMaterial;
        const XBSurface *pTarget;
        ZeroColor paint, tweak;
        uint64_t settings;
        fsw::gpu::KeptDraw draw;  // without its corners
        uint32_t others[3];       // the textures of the other stages
        int surface;              // of a text: its constants (_Surfaces), else -1
    };

    static XBFlatDraws &Get() { return s_Flat; }
    void Begin();
    void End() { _bOn = false; }

    // How the first one with this material was drawn. None: draw it as ever and Learn from it. (Nor anything that is as wide
    // as the screen: XBRenderCookie::_bWholeScreen)
    const Kind *Find(const ZeroMaterial &Material);
    // It was the last draw. `bText`: one whose colour is constant 5 and whose matrix is its place alone
    void Learn(const ZeroMaterial &Material, bool bText = false);
    // The number of a group's texture if it can stand for the first one's, else 0
    static uint32_t GetTexture(const Kind &Kind, const ZeroTexGroup &Group);

    // Place for corners, all of which are to be written, and the number of the first
    template <typename T> T *AddCorners(uint32_t nCount, uint32_t &nFirst) {
        return static_cast<T *>(AddCorners(nCount, sizeof(T), nFirst));
    }
    void Draw(const Kind &Kind, uint32_t nFirst, uint32_t nCount, uint32_t nTexture);
    void DrawText(const Kind &Kind, uint32_t nFirst, uint32_t nCount, float x, float y, ZeroColor Color);

    // With XBKnownDraws::_bCheck everything is drawn as ever and compared with what would have been drawn here
    bool IsChecking() const { return _bCheck; }
    void Compare(const fsw::gpu::Draw &Draw, const XBRenderCookie &Cookie);
    bool Report() const;

private:
    static constexpr int MOST_KINDS = 8;
    static constexpr size_t MOST_COLOURS = 8;
    struct TextColour {
        const Kind *kind;
        ZeroColor colour;
        uint32_t at;
    };

    void *AddCorners(uint32_t nCount, uint32_t nStride, uint32_t &nFirst);
    void Add(const fsw::gpu::KeptDraw &Draw);

    static XBFlatDraws s_Flat;

    bool _bOn = false, _bCheck = false;
    int _nKinds = 0;
    Kind _Kinds[MOST_KINDS];
    SurfaceConstants _Surfaces[MOST_KINDS];
    size_t _nColours = 0;
    TextColour _Colours[MOST_COLOURS];

    std::vector<unsigned char> _Expected;             // _bCheck: the corners
    std::vector<fsw::gpu::KeptDraw> _ExpectedDraws;   // and the draws that are to come
    size_t _nCompared = 0;
    uint64_t _nFlat = 0, _nWrong = 0;
};

}  // namespace fswth
