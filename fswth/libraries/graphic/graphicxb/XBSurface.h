#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/import/gpu_texture.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "render/quad_cutout.h"

namespace fswth {

struct ZeroTextureDesc {
    ZeroTextureDesc(int = {}, unsigned int = {}, unsigned int = {});

    int pixelFormatIndex;
    unsigned int flags;
    unsigned int bankHint;
    unsigned int vramAddress;
    bool wrap;
    void *textureAddress;
    void *paletteAddress;
    unsigned int width;
    unsigned int height;
    unsigned int priority;
};

class XBSurface : public ZeroSurface {
public:
    XBSurface();
    XBSurface(CRC fileName);
    XBSurface(CRC fileName, int width, int height, int nLevels, _D3DFORMAT format);
    XBSurface(CRC fileName, int width, int height, int nLevels, _D3DFORMAT format, void *pData);
    XBSurface(CRC fileName, int width, int height, const ZeroTextureDesc *context);
    XBSurface(const XBSurface &) = delete;
    XBSurface &operator=(const XBSurface &) = delete;
    virtual ~XBSurface();
    // The pak's SURFACE record; null without its texture. `ready`: a prepared level has the texture elsewhere
    static XBSurface *FromPAK(const import::WldPak &pak, uint32_t surface, const import::GpuTexture *ready = nullptr);
    // A picture that is drawn to: the size the game knows and the size it has
    static XBSurface *CreateTarget(CRC name, int width, int height, _D3DFORMAT format, int pixelWidth, int pixelHeight,
            bool scene = false);
    // Another size on the display, the same one for the game; what was drawn is gone
    void ResizeTarget(int pixelWidth, int pixelHeight);
    // Both pictures change places with their sizes on the display: what holds this surface draws to the other one
    void SwapTarget(XBSurface &other);
    int GetPixelWidth() const { return _nPixelWidth; }
    int GetPixelHeight() const { return _nPixelHeight; }
    // The texels of a level, row after row in the format of the surface; Unlock sends them to the GPU
    virtual void *Lock(unsigned int Level) override;
    virtual void Unlock(unsigned int Level) override;
    virtual void SetPixel(int x, int y, ZeroColor color) override;
    virtual ZeroColor GetPixel(int x, int y) const override;
    // A film's picture as its decoder has it (gpu::Format::Film), in place of the texels
    void SetFilm(const uint8_t *planes);
    // The texture on the GPU, up to date. While two threads draw (XBTwoLists) both may ask
    uint32_t GetTexture() {
        if (_bChanged.load(std::memory_order_acquire))
            Upload();
        return _nTexture;
    }
    // A normal map of which a prepared level only has the mean: length and alpha; the programs read these two instead
    static XBSurface *CreateFlatNormal(const float (&mean)[2]);
    const float *GetFlatNormal() const { return _FlatNormal[0] > 0.0f ? _FlatNormal : nullptr; }
    // No texel of any of its levels is clear, not even a little. Only looked at for picture::Options::solidDecals
    bool IsOpaque() const { return _bOpaque; }
    // The part of the picture in which there is anything to be seen, for one with empty edges: smoke, dust, fire. Null: all of it
    const fsw::render::Cutout *GetCutout() const { return _pCutout.get(); }
    static uint32_t GetPitch(uint32_t Format, uint32_t Width);
    uint32_t GetPitch() const;
    static uint32_t GetBitCount(uint32_t Format);
    uint32_t GetBitCount() const;
    unsigned int GetPixelFormatIndex();
    static bool IsCompressed(uint32_t Format);
    static uint32_t IsLinearFormat(uint32_t Format);
    static _D3DFORMAT IndexToFormat(unsigned int index);
    static unsigned int FormatToIndex(_D3DFORMAT fmt);
    static uint32_t GetMemoryUsed();
    static uint32_t GetUsedSize();
    static void MarkMemory();
    static void Cleanup();
    void SetPixelFormat();
    // The colours of the textures with a table: four channels of two bits each, the letters of four fonts in one
    static void SetPalette(const ZeroColor *pColors);

    // It is drawn to: the picture on the GPU can change places with another one
    bool IsTarget() const { return _bTarget; }

    unsigned int _FormatIndex;
    bool _IsHeightmap;
    KnownMark _Known;

private:
    void Destroy();
    void MakeTarget(int pixelWidth, int pixelHeight);
    uint8_t *GetLevel(unsigned int Level);
    void Upload();
    void UploadNow();

    uint32_t _nTexture;
    int _nLevelsUsed;
    bool _bTarget;
    bool _bOpaque = false;
    bool _bScene = false;  // the world's picture or its depth: takes part in anti-aliasing
    float _FlatNormal[2] = {0.0f, 0.0f};
    std::shared_ptr<const fsw::render::Cutout> _pCutout;
    int _nPixelWidth;
    int _nPixelHeight;
    std::atomic<bool> _bChanged;
    uint32_t _nSize;
    std::vector<std::vector<uint8_t>> _Levels;
    static uint32_t _nUsedSize;
    static uint32_t s_BitCount[24];
    static char s_bLinear[24];
    static ZeroColor s_Palette[256];
};

unsigned int GetRGBBitCount(_D3DFORMAT fmt);
unsigned int GetRBitMask(_D3DFORMAT fmt);
unsigned int GetGBitMask(_D3DFORMAT fmt);
unsigned int GetBBitMask(_D3DFORMAT fmt);
unsigned int GetAlphaBitMask(_D3DFORMAT fmt);

}  // namespace fswth
