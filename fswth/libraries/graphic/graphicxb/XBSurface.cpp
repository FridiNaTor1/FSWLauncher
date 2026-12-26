#include "fswth/libraries/graphic/graphicxb/XBSurface.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <span>

#include "fswth/runtime/picture.h"
#include "import/xbox/bytes.h"
#include "platform/vita_formats.h"
#include "render/gpu.h"

namespace fswth {

namespace gpu = fsw::gpu;

char XBSurface::s_bLinear[24] = {0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 1, 0};
// The original has 32 for A4R4G4B4 and nothing for the format after the table
uint32_t XBSurface::s_BitCount[24] = {32, 16, 16, 16, 32, 16, 32, 32, 2, 2, 2, 2, 2, 8, 16, 32, 16, 16, 8, 32, 16,
        8, 8, 8};
uint32_t XBSurface::_nUsedSize;
ZeroColor XBSurface::s_Palette[256];

unsigned int XBSurface::FormatToIndex(_D3DFORMAT fmt) {
    for (unsigned int i = 0; i < 24; i++)
        if (IndexToFormat(i) == fmt)
            return i == 9 ? 3 : i;
    return 3;
}

_D3DFORMAT XBSurface::IndexToFormat(unsigned int index) {
    static constexpr _D3DFORMAT FORMATS[24] = {D3DFMT_A8R8G8B8, D3DFMT_A1R5G5B5, D3DFMT_A4R4G4B4, D3DFMT_R5G6B5,
            D3DFMT_X8R8G8B8, D3DFMT_LIN_D16, D3DFMT_LIN_D24S8, D3DFMT_LIN_A8R8G8B8, D3DFMT_DXT1, D3DFMT_R5G6B5,
            D3DFMT_DXT3, D3DFMT_R5G6B5, D3DFMT_DXT5, D3DFMT_A8, D3DFMT_LIN_R5G6B5, D3DFMT_LIN_X8R8G8B8, D3DFMT_G8B8,
            D3DFMT_LIN_X1R5G5B5, D3DFMT_L8, D3DFMT_V16U16, D3DFMT_YUY2, D3DFMT_LIN_L8, D3DFMT_LIN_A8, D3DFMT_P8};
    return index < 24 ? FORMATS[index] : D3DFMT_R5G6B5;
}

unsigned int GetRGBBitCount(_D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_L8: case D3DFMT_P8: case D3DFMT_LIN_L8: case D3DFMT_A8: case D3DFMT_LIN_A8: return 8;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_LIN_A8R8G8B8: case D3DFMT_LIN_X8R8G8B8:
    case D3DFMT_LIN_D24S8: case D3DFMT_V16U16: return 32;
    case D3DFMT_DXT1: return 1;
    case D3DFMT_DXT3: return 3;
    case D3DFMT_DXT5: return 5;
    default: return 16;
    }
}

unsigned int GetRBitMask(_D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_L8: return 0xff;
    case D3DFMT_A1R5G5B5: return 0x7c00;
    case D3DFMT_A4R4G4B4: return 0xf00;
    case D3DFMT_R5G6B5: case D3DFMT_LIN_R5G6B5: case D3DFMT_LIN_X1R5G5B5: return 0xf800;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_LIN_A8R8G8B8: return 0xff0000;
    case D3DFMT_G8B8: return 0xff00;
    case D3DFMT_V16U16: return 0xffff0000;
    default: return 0;
    }
}

unsigned int GetGBitMask(_D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_L8: case D3DFMT_G8B8: return 0xff;
    case D3DFMT_A1R5G5B5: return 0x3e0;
    case D3DFMT_A4R4G4B4: return 0xf0;
    case D3DFMT_R5G6B5: case D3DFMT_LIN_R5G6B5: case D3DFMT_LIN_X1R5G5B5: return 0x7e0;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_LIN_A8R8G8B8: return 0xff00;
    case D3DFMT_V16U16: return 0xffff;
    default: return 0;
    }
}

unsigned int GetBBitMask(_D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_L8: case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_LIN_A8R8G8B8: return 0xff;
    case D3DFMT_A1R5G5B5: case D3DFMT_R5G6B5: case D3DFMT_LIN_R5G6B5: case D3DFMT_LIN_X1R5G5B5: return 0x1f;
    case D3DFMT_A4R4G4B4: return 0xf;
    default: return 0;
    }
}

unsigned int GetAlphaBitMask(_D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_A1R5G5B5: return 0x8000;
    case D3DFMT_A4R4G4B4: return 0xf000;
    case D3DFMT_A8R8G8B8: case D3DFMT_LIN_A8R8G8B8: case D3DFMT_LIN_L8: case D3DFMT_A8: case D3DFMT_LIN_A8:
        return 0xff000000;
    default: return 0;
    }
}

XBSurface::XBSurface()
    : ZeroSurface(1, 1, nullptr), _FormatIndex(0), _IsHeightmap(false), _nTexture(0), _nLevelsUsed(0), _bTarget(false),
      _nPixelWidth(1), _nPixelHeight(1), _bChanged(false), _nSize(0) {}

XBSurface::XBSurface(CRC fileName)
    : ZeroSurface(fileName), _FormatIndex(0), _IsHeightmap(false), _nTexture(0), _nLevelsUsed(0), _bTarget(false),
      _nPixelWidth(1), _nPixelHeight(1), _bChanged(false), _nSize(0) {
    widthInPixels = heightInPixels = depthInPixels = 1;
}

XBSurface::XBSurface(CRC fileName, int width, int height, int nLevels, _D3DFORMAT format) : XBSurface(fileName) {
    widthInPixels = width;
    heightInPixels = height;
    mipMapLevels = nLevels - 1;
    _FormatIndex = FormatToIndex(format);
    SetPixelFormat();
}

XBSurface::XBSurface(CRC fileName, int width, int height, int nLevels, _D3DFORMAT format, void *pData)
    : XBSurface(fileName, width, height, nLevels, format) {
    mipMapLevels = 0;
    std::memcpy(GetLevel(0), pData, GetPitch() * static_cast<uint32_t>(height));
    _bChanged = true;
}

XBSurface::XBSurface(CRC fileName, int width, int height, const ZeroTextureDesc *context) : XBSurface(fileName) {
    widthInPixels = width;
    heightInPixels = height;
    if (context) {
        _IsHeightmap = (context->flags & 4) != 0;
        _FormatIndex = _IsHeightmap ? 0 : static_cast<unsigned int>(context->pixelFormatIndex);
        if (context->flags & 2)
            mipMapLevels = -1;
    }
    SetPixelFormat();
}

XBSurface *XBSurface::CreateTarget(CRC name, int width, int height, _D3DFORMAT format, int pixelWidth,
    int pixelHeight, bool scene) {
    auto *surface = new XBSurface(name, width, height, 1, format);
    surface->_bTarget = true;
    surface->_bScene = scene;
    surface->MakeTarget(pixelWidth, pixelHeight);
    return surface;
}

void XBSurface::MakeTarget(int pixelWidth, int pixelHeight) {
    const _D3DFORMAT format = IndexToFormat(_FormatIndex);
    _nPixelWidth = pixelWidth;
    _nPixelHeight = pixelHeight;
    gpu::TextureInfo info;
    info.width = pixelWidth;
    info.height = pixelHeight;
    info.format = format == D3DFMT_LIN_D24S8 || format == D3DFMT_LIN_D16 ? gpu::Format::Depth : gpu::Format::RGBA8;
    info.target = true;
    info.scene = _bScene;
    _nTexture = gpu::Get().CreateTexture(info, nullptr, "target");
    _nSize = static_cast<uint32_t>(pixelWidth * pixelHeight * 4);
    _nUsedSize += _nSize;
}

void XBSurface::ResizeTarget(int pixelWidth, int pixelHeight) {
    Destroy();
    MakeTarget(pixelWidth, pixelHeight);
}

void XBSurface::SwapTarget(XBSurface &other) {
    std::swap(_nTexture, other._nTexture);
    std::swap(_nPixelWidth, other._nPixelWidth);
    std::swap(_nPixelHeight, other._nPixelHeight);
    std::swap(_nSize, other._nSize);
}

XBSurface::~XBSurface() {
    Destroy();
}

void XBSurface::Destroy() {
    if (_nTexture)
        gpu::Get().DestroyTexture(_nTexture);
    _nTexture = 0;
    _nUsedSize -= _nSize;
    _nSize = 0;
}

uint8_t *XBSurface::GetLevel(unsigned int Level) {
    if (_Levels.size() <= Level)
        _Levels.resize(Level + 1);
    auto &data = _Levels[Level];
    if (data.empty()) {
        const int w = std::max(widthInPixels >> Level, 1), h = std::max(heightInPixels >> Level, 1);
        const uint32_t rows = static_cast<uint32_t>(IsCompressed(_FormatIndex) ? std::max(h / 4, 1) : h);
        const uint32_t blocks = _FormatIndex == 8 ? 8 : 16;
        const uint32_t pitch = GetPitch(_FormatIndex, static_cast<uint32_t>(w)) * (IsCompressed(_FormatIndex)
                ? blocks : 1);
        data.resize(pitch * rows);
    }
    return data.data();
}

// With the highest bit set the rest are flags of the lock, and it is the first level.
void *XBSurface::Lock(unsigned int Level) {
    if (_bTarget)
        return nullptr;
    locksCount++;
    return GetLevel(Level & 0x80000000 ? 0 : Level);
}

void XBSurface::Unlock(unsigned int) {
    if (_bTarget || !locksCount)
        return;
    if (--locksCount == 0) {
        _bChanged = true;
        _bOpaque = false;
        _Known.Change();
    }
}

// Whoever comes first does it
void XBSurface::Upload() {
    static std::mutex s_Mutex;
    const std::lock_guard lock(s_Mutex);
    if (!_bChanged)
        return;
    UploadNow();
    _bChanged.store(false, std::memory_order_release);
}

void XBSurface::UploadNow() {
    const _D3DFORMAT format = IndexToFormat(_FormatIndex);
    gpu::TextureInfo info;
    info.width = widthInPixels;
    info.height = heightInPixels;
    info.levels = static_cast<int>(_Levels.size());
    for (size_t i = 0; i < _Levels.size(); i++)
        if (_Levels[i].empty())
            info.levels = std::min(info.levels, static_cast<int>(i));
    if (!info.levels)
        return;
    info.format = import::GpuFormat(format);
    std::vector<uint8_t> pixels(gpu::TextureSize(info));
    size_t at = 0;
    for (int i = 0; i < info.levels; i++) {
        const size_t size = gpu::LevelSize(info, i);
        const auto &level = _Levels[static_cast<size_t>(i)];
        const int w = std::max(info.width >> i, 1), h = std::max(info.height >> i, 1);
        if (IsCompressed(_FormatIndex))
            std::memcpy(&pixels[at], level.data(), std::min(size, level.size()));
        else
            import::ConvertTexels(format, level.data(), w, h, GetPitch(_FormatIndex, static_cast<uint32_t>(w)),
                    reinterpret_cast<const uint8_t *>(s_Palette), &pixels[at]);
        at += size;
    }
    // (a prepared texture can have another size or format on the GPU than the game knows)
    if (_nTexture && gpu::Get().Info(_nTexture) == info) {
        gpu::Get().UpdateTexture(_nTexture, pixels.data());
        return;
    }
    Destroy();
    _nTexture = gpu::Get().CreateTexture(info, pixels.data());
    _nLevelsUsed = info.levels;
    _nSize = static_cast<uint32_t>(pixels.size());
    _nUsedSize += _nSize;
}

void XBSurface::SetFilm(const uint8_t *planes) {
    gpu::TextureInfo info;
    info.width = widthInPixels;
    info.height = heightInPixels;
    info.format = gpu::Format::Film;
    _bChanged = false;
    if (_nTexture && gpu::Get().Info(_nTexture) == info) {
        gpu::Get().UpdateTexture(_nTexture, planes);
        return;
    }
    Destroy();
    _nTexture = gpu::Get().CreateTexture(info, planes);
    _nLevelsUsed = 1;
    _nSize = static_cast<uint32_t>(gpu::TextureSize(info));
    _nUsedSize += _nSize;
    _Known.Change();
}

XBSurface *XBSurface::CreateFlatNormal(const float (&mean)[2]) {
    auto *surface = new XBSurface(CRC(0), 1, 1, 1, D3DFMT_A8R8G8B8);
    std::ranges::copy(mean, surface->_FlatNormal);
    surface->Lock(0);
    surface->Unlock(0);
    return surface;
}

// The alpha of a block's texels (DXT3, DXT5)
static void BlockAlpha(const uint8_t *in, bool bDXT3, uint8_t (&alpha)[16]) {
    uint64_t bits;
    std::memcpy(&bits, in, 8);
    if (bDXT3) {
        for (int i = 0; i < 16; i++)
            alpha[i] = static_cast<uint8_t>((bits >> (4 * i) & 15) * 17);
        return;
    }
    int a[8] = {in[0], in[1]};
    for (int i = 0; i < 6; i++)
        a[2 + i] = a[0] > a[1] ? ((6 - i) * a[0] + (1 + i) * a[1]) / 7 : i < 4 ? ((4 - i) * a[0] + (1 + i) * a[1]) / 5 : i == 4 ? 0 : 255;
    for (int i = 0; i < 16; i++)
        alpha[i] = static_cast<uint8_t>(a[bits >> (16 + 3 * i) & 7]);
}

// Of a small picture that shows little at its edges. (With more there smoke would end in a line)
static std::shared_ptr<const fsw::render::Cutout> CutoutOf(const import::GpuTexture &texture) {
    constexpr int LARGEST = 256, LITTLE = 64;
    gpu::TextureInfo first = texture.info;
    first.levels = 1;
    const int width = first.width, height = first.height;
    const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height), size = gpu::LevelSize(first, 0);
    const bool blocks = first.format == gpu::Format::BC2 || first.format == gpu::Format::BC3;
    if (first.shape != gpu::Shape::Flat || first.format == gpu::Format::BC1 || std::max(width, height) > LARGEST ||
            std::min(width, height) < 16 || texture.pixels.size() < size || (texture.native && (!blocks || texture.native->minAlpha > 1)))
        return nullptr;
    const uint8_t *texels = texture.pixels.data();
    std::vector<uint8_t> rows, alpha(w * h);
    if (texture.native) {
        rows.resize(size);
        fsw::vita::SwizzleBlocks(texels, rows.data(), first.width, first.height, 16, false);
        texels = rows.data();
    }
    const auto read = [&](size_t x, size_t y) {  // a block, or a texel
        if (!blocks) {
            alpha[y * w + x] = texels[(y * w + x) * 4 + 3];
            return;
        }
        uint8_t block[16];
        BlockAlpha(texels + (y / 4 * (w / 4) + x / 4) * 16, first.format == gpu::Format::BC2, block);
        for (size_t i = 0; i < 4; i++)
            std::memcpy(&alpha[(y + i) * w + x], block + i * 4, 4);
    };
    const size_t step = blocks ? 4 : 1;
    for (size_t x = 0; x < w; x += step)
        read(x, 0), read(x, h - step);
    for (size_t y = 0; y < h; y += step)
        read(0, y), read(w - step, y);
    for (size_t x = 0; x < w; x++)
        if (alpha[x] > LITTLE || alpha[(h - 1) * w + x] > LITTLE)
            return nullptr;
    for (size_t y = 0; y < h; y++)
        if (alpha[y * w] > LITTLE || alpha[y * w + w - 1] > LITTLE)
            return nullptr;
    for (size_t y = 0; y < h; y += step)
        for (size_t x = 0; x < w; x += step)
            read(x, y);
    return fsw::render::Cutout::make(width, height, alpha.data());
}

static bool HasNoClearTexel(const import::GpuTexture &texture) {
    if (texture.native)
        return texture.native->minAlpha > 255;  // (one more than the lowest)
    std::vector<uint8_t> rows;
    std::span<const uint8_t> texels = texture.pixels;
    if (texture.info.format >= gpu::Format::BC1 && texture.info.format <= gpu::Format::BC3)
        texels = rows = gpu::ExpandBlocks(texture.info, texture.pixels.data());
    for (size_t i = 3; i < texels.size(); i += 4)
        if (texels[i] != 255)
            return false;
    return true;
}

XBSurface *XBSurface::FromPAK(const import::WldPak &pak, uint32_t surface, const import::GpuTexture *ready) {
    using fsw::import::xbox::U32;
    const auto record = pak.record(import::SURFACE, surface);
    if (record.empty())
        return nullptr;
    auto *out = new XBSurface(CRC(static_cast<int>(U32(record, 12))), static_cast<int>(U32(record, 0x18)),
            static_cast<int>(U32(record, 0x1c)), 1, IndexToFormat(U32(record, 0xac)));
    out->_IsHeightmap = (U32(record, 0xb0) & 0xff) != 0;
    import::GpuTexture texture;
    if (!ready) {
        import::ReadTexture(pak, surface, texture);
        ready = &texture;
    }
    if (ready->pixels.empty())
        return out;
    out->widthInPixels = ready->width;
    out->heightInPixels = ready->height;
    out->_FormatIndex = FormatToIndex(ready->format);
    out->SetPixelFormat();
    out->mipMapLevels = ready->info.levels - 1;
    out->_nTexture = ready->native ? gpu::Get().CreateNative(ready->info, *ready->native, ready->pixels.data())
                                   : gpu::Get().CreateTexture(ready->info, ready->pixels.data());
    out->_nLevelsUsed = ready->info.levels;
    out->_nSize = static_cast<uint32_t>(ready->pixels.size());
    if (picture::g_Options.smokeShape)
        out->_pCutout = CutoutOf(*ready);
    out->_bOpaque = picture::g_Options.solidDecals && HasNoClearTexel(*ready);
    _nUsedSize += out->_nSize;
    return out;
}

void XBSurface::SetPalette(const ZeroColor *pColors) {
    std::copy_n(pColors, 256, s_Palette);
}

void XBSurface::SetPixelFormat() {
    const _D3DFORMAT fmt = IndexToFormat(_FormatIndex);
    pixelFormat.bitCount = static_cast<int>(GetRGBBitCount(fmt));
    pixelFormat.red.mask = GetRBitMask(fmt);
    pixelFormat.green.mask = GetGBitMask(fmt);
    pixelFormat.blue.mask = GetBBitMask(fmt);
    pixelFormat.alpha.mask = GetAlphaBitMask(fmt);
    for (ZeroColorFormat *c : {&pixelFormat.red, &pixelFormat.green, &pixelFormat.blue, &pixelFormat.alpha})
        GetPixelMaskAndScale(c->mask, c->shift, c->scale);
}

// Only between Lock and Unlock of level 0
void XBSurface::SetPixel(int x, int y, ZeroColor color) {
    if (_Levels.empty() || _Levels[0].empty())
        return;
    const auto put = [](unsigned char v, const ZeroColorFormat &f) {
        return f.scale < 32 && f.shift < 32 ? static_cast<uint32_t>(v >> f.scale) << f.shift : 0u;
    };
    const uint32_t value = put(color.a, pixelFormat.alpha) | put(color.b, pixelFormat.blue) |
            put(color.g, pixelFormat.green) | put(color.r, pixelFormat.red);
    const size_t bytes = static_cast<size_t>(pixelFormat.bitCount / 8);
    std::memcpy(&_Levels[0][GetPitch() * static_cast<size_t>(y) + bytes * static_cast<size_t>(x)], &value,
            bytes == 2 ? 2 : std::min<size_t>(bytes, 4));
}

ZeroColor XBSurface::GetPixel(int x, int y) const {
    if (_Levels.empty() || _Levels[0].empty())
        return ZeroColor();
    const size_t bytes = static_cast<size_t>(pixelFormat.bitCount / 8);
    uint32_t value = 0;
    std::memcpy(&value, &_Levels[0][GetPitch() * static_cast<size_t>(y) + bytes * static_cast<size_t>(x)],
            bytes == 2 ? 2 : std::min<size_t>(bytes, 4));
    const auto get = [value](const ZeroColorFormat &f) {
        return static_cast<unsigned char>((f.mask & value) >> ((f.shift - f.scale) & 31));
    };
    ZeroColor out;
    out.r = get(pixelFormat.red);
    out.g = get(pixelFormat.green);
    out.b = get(pixelFormat.blue);
    out.a = get(pixelFormat.alpha);
    return out;
}

uint32_t XBSurface::GetPitch(uint32_t Format, uint32_t Width) {
    if (IsCompressed(Format))
        return std::max(Width >> 2, 1u);
    const uint32_t pitch = s_BitCount[Format] * Width >> 3;
    return s_bLinear[Format] ? (pitch + 0x3f) & ~0x3fu : pitch;
}

uint32_t XBSurface::GetPitch() const {
    return GetPitch(_FormatIndex, static_cast<uint32_t>(widthInPixels));  // inlined
}

uint32_t XBSurface::GetBitCount(uint32_t Format) {
    return s_BitCount[Format];  // inlined
}

uint32_t XBSurface::GetBitCount() const {
    return s_BitCount[_FormatIndex];  // inlined
}

unsigned int XBSurface::GetPixelFormatIndex() {
    return _FormatIndex;  // inlined
}

bool XBSurface::IsCompressed(uint32_t Format) {
    return Format >= 8 && Format <= 12;  // inlined
}

uint32_t XBSurface::IsLinearFormat(uint32_t Format) {
    return static_cast<uint32_t>(s_bLinear[Format]);  // inlined
}

uint32_t XBSurface::GetMemoryUsed() {
    return _nUsedSize;  // inlined
}

uint32_t XBSurface::GetUsedSize() {
    return _nUsedSize;  // inlined
}

// The original gives the textures of a level back by winding its memory pool back to the mark; here each surface
// frees its own.
void XBSurface::MarkMemory() {}

void XBSurface::Cleanup() {}

ZeroTextureDesc::ZeroTextureDesc(int pixelFormatIndexArg, unsigned int flagsArg, unsigned int bankHintArg)
    : pixelFormatIndex(pixelFormatIndexArg), flags(flagsArg), bankHint(bankHintArg), vramAddress(0), wrap(false),
      textureAddress(nullptr), paletteAddress(nullptr), width(0), height(0), priority(0) {}

}  // namespace fswth
