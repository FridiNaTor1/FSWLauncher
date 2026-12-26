#include "fswth/libraries/menu/controls/CUIFont.h"

#include <array>
#include <initializer_list>
#include <cstdlib>
#include <algorithm>
#include <optional>
#include <vector>
#include <string>

#include "fswth/libraries/menu/controls/SharpFont.h"
#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/zero/ZeroArray.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/import/uifont.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/runtime/strings.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/runtime/unported.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/prompts.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

float CUIFont::s_FontScale = 1.0f;
[[maybe_unused]] static wchar JapaneseTerminators[35] = {8221, 12289, 12290, 12353, 12355, 12357, 12359, 12361,
        12387, 12419, 12421, 12423, 12435, 12445, 12449, 12451, 12453, 12455, 12457, 12483, 12515, 12517, 12519,
        12531, 12539, 12540, 65281, 65295, 65306, 65310, 65311, 65343, 65374, 65507, 0};
ZeroTree<CUIFont *,CRC> CUIFont::_fontDatabase;
[[maybe_unused]] static ZeroRenderState renderStates[11] = {ZeroRenderState(ZERO_RENDERSTATE_ZBIAS, 0),
        ZeroRenderState(ZERO_RENDERSTATE_DIFFUSEMATERIALSOURCE, 1), ZeroRenderState(ZERO_RENDERSTATE_COLORVERTEX,
        1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHATESTENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ALPHAREF, 10),
        ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroRenderState renderStatesGlyph[8] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroRenderState renderStates2D[8] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 1), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 1),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage surfaceStages[15] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
// The devices' buttons are larger than here and have smaller levels
static ZeroTextureStage glyphStages[15] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroRenderState renderStatesZDisable[8] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static XBShader *s_pShader;
ZeroMaterial *CUIFont::_pLineMaterial;
ZeroMaterial *CUIFont::_pMaterial2D;
ZeroMaterial *CUIFont::_pMaterialGlyph;
CUIFont::TAsian CUIFont::s_AsianFonts = CUIFont::ASIAN_NONE;
bool CUIFont::s_bWidescreen;
void (*CUIFont::s_BlurCallback)(ZeroSurface *, ZeroSurface *, int);
ZeroArray<CUIFont::Glyph> CUIFont::s_Glyphs;
static float distancefactor = 0.05f;  // the underline: this part of the height under it

static int CmpChars(const void *char1, const void *char2) {
    return static_cast<const CUIFont::FontChar *>(char1)->code - static_cast<const CUIFont::FontChar *>(char2)->code;
}

// A button's picture in the text is written {X}.
template <typename C>
static bool IsGlyph(const C *str, int left) {
    return left > 2 && str[0] == '{' && str[1] && str[2] == '}';
}

// The original's are 16 pixels; ours have an empty rim and more to read on them
static int GlyphSize(bool scale) {
    const int size = AsOriginal() ? 16 : 22;
    return scale ? static_cast<int>(CUIFont::s_FontScale * static_cast<float>(size)) : size;
}

// The device's own buttons (runtime/prompts.h); a key without a picture is written out
int CUIFont::GetGlyphWidth(wchar code, bool scale) {
    if (AsOriginal())
        return FindGlyph(code) ? GlyphSize(scale) : 0;
    const prompts::Picture picture = prompts::GetPicture(code);
    return picture.texture ? GlyphSize(scale) : GetWidth(picture.label.c_str(), scale, -1);
}

static void AddQuadIndices(ZeroVertexRecord &rec, int quad) {
    static const unsigned short corners[6] = {0, 1, 2, 0, 2, 3};
    for (unsigned short corner : corners)
        *rec.indexArray++ = static_cast<unsigned short>(quad * 4 + corner);
}

static void AddQuad(ZeroVertexRecord &rec, float left, float top, float right, float bottom) {
    rec.AddVertexPos(right, top, 0.0f);
    rec.AddVertexPos(left, top, 0.0f);
    rec.AddVertexPos(left, bottom, 0.0f);
    rec.AddVertexPos(right, bottom, 0.0f);
}

// 8 bit text: as wide characters.
static std::u16string Widen(const char *str, int len) {
    const int count = len >= 0 ? std::min(len, str::Len(str)) : str::Len(str);
    std::u16string wide(count, 0);
    for (int i = 0; i < count; i++)
        wide[i] = static_cast<unsigned char>(str[i]);
    return wide;
}

static bool IsSpace(wchar c) {
    return c == ' ' || c == '\t' || c == 0x3000;
}

// The font's own program: the vertex colour picks one of the four glyph planes, the text's colour is constant 5.
void CUIFont::InitShaders() {
    s_pShader = XBShaderFactory::Get().CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&VSH_Font, 0), &PSH_Font, 0x60000000);
}

void CUIFont::InitFontSys(CUIFont::TAsian asian, bool widescreen, float scale, void (*callback)(ZeroSurface *,
        ZeroSurface *, int)) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    s_FontScale = scale;
    s_AsianFonts = asian;
    s_bWidescreen = widescreen;
    s_BlurCallback = callback;
    _pLineMaterial = pVideo->CreateMaterial(ZeroMaterialDesc(CRC("LineMaterial"), AttribData(0xf0u), 0, nullptr, 0));
    _pLineMaterial->SetStateGroup(ZeroStateGroup::Create(0xf0, renderStatesZDisable, g_TexStatesVColor, nullptr, nullptr, nullptr));
    ZeroSurface *surfaces[4] = {pVideo->GetTempbuffer2()};
    ZeroTexGroup *pTexGroup = ZeroTexGroup::Create(surfaces, surfaces[0] != nullptr);
    _pMaterial2D = pVideo->CreateCustomMaterial(renderStates2D, surfaceStages, nullptr, nullptr, nullptr);
    _pMaterial2D->AttachShader(0x20, 0xf);
    _pMaterial2D->SetTexGroup(pTexGroup);
    _pMaterialGlyph = pVideo->CreateCustomMaterial(renderStatesGlyph, glyphStages, nullptr, nullptr, nullptr);
    _pMaterialGlyph->AttachShader(9, 0xf);
    _pMaterialGlyph->_Diffuse = ZeroColor::WHITE;
}

void CUIFont::SetFontScale(float scale) {
    s_FontScale = scale;
}

void CUIFont::SetGlyphTable(const CUIFont::Glyph *glyphs, int count) {
    s_Glyphs.SetCount(count);
    for (int i = 0; i < count; i++)
        s_Glyphs._Data[i] = glyphs[i];
}

void CUIFont::CleanupFontSys() {
    for (auto *node = _fontDatabase.Minimum(); node; node = node->Next())
        delete node->info;
    _fontDatabase.RemoveAll();
    for (ZeroMaterial **ppMaterial : {&_pLineMaterial, &_pMaterial2D, &_pMaterialGlyph}) {
        if (*ppMaterial)
            (*ppMaterial)->Release();
        *ppMaterial = nullptr;
    }
    s_Glyphs.SetCount(0);
}

// Asian versions have one font for all names.
CUIFont *CUIFont::GetFont(CRC filename) {
    auto *node = s_AsianFonts == ASIAN_NONE ? _fontDatabase.Find(filename) : _fontDatabase.GetRoot();
    return node ? node->info : nullptr;
}

int CUIFont::GetHeight(bool scale) {
    return scale ? static_cast<int>(static_cast<float>(_header._nHeight) * s_FontScale) : _header._nHeight;
}

// The first character of the font stands for all it does not have.
const CUIFont::FontChar *CUIFont::FindChar(wchar code) {
    FontChar key = {};
    key.code = code;
    auto *pChar = static_cast<const FontChar *>(std::bsearch(&key, _chars, _header.count, sizeof(FontChar), CmpChars));
    return pChar ? pChar : _chars;
}

bool CUIFont::HasChar(wchar code) {
    const FontChar *const pChar = FindChar(code);
    return pChar && pChar->code == code;
}

int CUIFont::GetWidth(wchar code, bool scale) {
    if (code == '\n')
        return 0;
    const FontChar *pChar = FindChar(code);
    if (!pChar)
        return 0;
    return scale ? static_cast<int>(static_cast<float>(pChar->width) * s_FontScale) : pChar->width;
}

int CUIFont::GetWidth(const wchar *str, bool scale, int len) {
    int left = len < 0 ? str::Len(str) : len;
    int width = 0;
    for (; *str && left != 0; str++, left--) {
        if (IsGlyph(str, left)) {
            width += GetGlyphWidth(str[1], scale);
            str += 2;
            left -= 2;
        } else {
            width += GetWidth(*str, scale);
        }
    }
    return width;
}

int CUIFont::GetWidth(const char *str, bool scale, int len) {
    int left = len < 0 ? str::Len(str) : len;
    int width = 0;
    for (; *str && left != 0; str++, left--) {
        if (IsGlyph(str, left)) {
            width += GetGlyphWidth(static_cast<wchar>(str[1]), scale);
            str += 2;
            left -= 2;
        } else {
            width += GetWidth(static_cast<wchar>(*str), scale);
        }
    }
    return width;
}

void CUIFont::Draw(const wchar *str, int x, int y, const ZeroColor &color, int flags, const ZeroColor &color2,
        int len) {
    Draw(str, static_cast<float>(x), static_cast<float>(y), color, flags, color2, len);
}

// On the screen, in its pixels: a camera whose near plane fits the screen (4:3 in the middle of a wider one) exactly.
void CUIFont::Draw(const wchar *str, float x, float y, const ZeroColor &color, int flags, const ZeroColor &color2,
        int len) {
    if (s_pWatcher && str)
        s_pWatcher(*this, str, len < 0 ? str::Len(str) : len, x, y, GetWidth(str, !(flags & FONT_NOSCALE), len),
                GetHeight(!(flags & FONT_NOSCALE)), 0, 0);
    if (!str || !*str || !len || DrawFlat(str, x, y, color, flags, color2, len))
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMatrix oldView = pVideo->_mViewMatrix;
    const ZeroMatrix oldProj = pVideo->_mProjMatrix;
    const float width = static_cast<float>(pVideo->GetBackbuffer()->widthInPixels);
    const float height = static_cast<float>(pVideo->GetBackbuffer()->heightInPixels);
    const float zNear = width * 0.5f;
    const float zFar = zNear + 1.0f;
    ZeroMatrix proj = {};
    proj.front___.x = zNear * 2.0f / (width * static_cast<XBVideo *>(pVideo)->GetWide());
    proj.up___.y = 0.0f - zNear * 2.0f / (height * static_cast<XBVideo *>(pVideo)->GetTall());
    proj.right___.z = zFar / (zFar - zNear);
    proj.right___.w = 1.0f;
    proj.posit___.z = 0.0f - zFar * zNear / (zFar - zNear);
    pVideo->SetProjMatrix(proj);
    ZeroMatrix matrix = GetIdentityMatrix();
    matrix.posit___ = ZeroVector4(x, y, 0.0f, 1.0f);
    ZeroMatrix view = GetIdentityMatrix();
    view.posit___ = ZeroVector4(width * -0.5f, height * -0.5f, zNear, 1.0f);
    pVideo->SetViewMatrix(view);
    Draw3D(str, matrix, color, flags, color2, len);
    if (!(flags & FONT_UNDERLINE))
        XBFlatDraws::Get().Learn(*GetLetters(flags).pMaterial, true);
    pVideo->SetViewMatrix(oldView);
    pVideo->SetProjMatrix(oldProj);
}

static constexpr float OUTLINE[4][2] = {{-2.0f, 0.0f}, {2.0f, 0.0f}, {0.0f, -2.0f}, {0.0f, 2.0f}};

// The planes of the font's picture, as the vertex colour picks them
static std::array<ZeroColor, 4> GetPlanes(uint32_t alpha) {
    return {ZeroColor(alpha << 16), ZeroColor(alpha << 8), ZeroColor(alpha), ZeroColor(alpha << 24)};
}

bool CUIFont::DrawFlat(const wchar *str, float x, float y, const ZeroColor &color, int flags, const ZeroColor &color2,
        int len) {
    const int all = str::Len(str), count = len < 0 ? all : std::min(len, all);
    if (flags & FONT_UNDERLINE)
        return false;
    for (int i = 0; i < count; i++)
        if (IsGlyph(str + i, all - i))
            return false;
    const Letters letters = GetLetters(flags);
    XBFlatDraws &flat = XBFlatDraws::Get();
    const XBFlatDraws::Kind *kind = flat.Find(*letters.pMaterial);
    if (!kind)
        return false;
    const std::array<ZeroColor, 4> planes = GetPlanes(color.a);
    const uint32_t corners = static_cast<uint32_t>(count) * 4;
    uint32_t first;
    auto *corner = flat.AddCorners<XBFlatDraws::Corner1000110>(corners, first);
    float at = 0.0f;
    for (int i = 0; i < count; i++, corner += 4) {
        const FontChar *pChar = str[i] == '\n' ? nullptr : FindChar(str[i]);
        const Face face = pChar ? GetFace(*pChar, letters, at) : Face{};
        const ZeroColor plane = planes[pChar ? pChar->plane : 0];
        corner[0] = {face.right, face.top, 0.0f, plane, face.u1, face.v0};
        corner[1] = {face.left, face.top, 0.0f, plane, face.u0, face.v0};
        corner[2] = {face.left, face.bottom, 0.0f, plane, face.u0, face.v1};
        corner[3] = {face.right, face.bottom, 0.0f, plane, face.u1, face.v1};
    }
    if (flags & FONT_SHADOW) {
        flat.DrawText(*kind, first, corners, x + 2.0f, y + 2.0f, color2);
    } else if (flags & FONT_OUTLINE) {
        for (const auto &offset : OUTLINE)
            flat.DrawText(*kind, first, corners, x + offset[0], y + offset[1], color2);
    }
    flat.DrawText(*kind, first, corners, x, y, color);
    return !flat.IsChecking();
}

void CUIFont::Draw(const char *str, int x, int y, const ZeroColor &color, int flags, const ZeroColor &color2,
        int len) {
    Draw(Widen(str, len).c_str(), static_cast<float>(x), static_cast<float>(y), color, flags, color2, len);
}

void CUIFont::UpdateMaterial(ZeroRenderDescriptor &desc, const ZeroColor &color, ZeroMaterial *pMaterial) {
    auto *pVideo = static_cast<XBVideo *>(ZeroVideo::GetVideo());
    pVideo->Update(desc, static_cast<XBMaterial *>(pMaterial), 0);
    const float constant[4] = {static_cast<float>(color.r) * (1.0f / 255.0f), static_cast<float>(color.g) * (1.0f / 255.0f),
            static_cast<float>(color.b) * (1.0f / 255.0f), static_cast<float>(color.a) * (1.0f / 255.0f)};
    pVideo->SetPixelConstant(5, constant, 1);
}

// Display pixels for one of the 640 x 480 of the menus and the HUD
static float GetPixelScale() {
    const auto *pTarget = static_cast<const XBSurface *>(ZeroVideo::GetVideo()->GetBackbuffer());
    return std::min(static_cast<float>(pTarget->GetPixelWidth()) / 640.0f, static_cast<float>(pTarget->GetPixelHeight()) / 480.0f);
}

CUIFont::Letters CUIFont::GetLetters(int flags) {
    Letters letters;
    letters.bScale = !(flags & FONT_NOSCALE);
    letters.fHeight = static_cast<float>(GetHeight(letters.bScale));
    const float pixels = GetPixelScale();
    ZeroMaterial *const pSharp = GetSharpMaterial(pixels * (letters.bScale ? s_FontScale : 1.0f));
    letters.bSharp = pSharp != nullptr;
    letters.pMaterial = pSharp ? pSharp : _pMaterial;
    // The sharp letters end half a display pixel before their cell does: a filter must not see the next one's
    letters.fInside = pSharp ? 0.5f / pixels : 0.0f;
    letters.fInCell = letters.bScale ? letters.fInside / s_FontScale : letters.fInside;
    // They are drawn pixel for pixel: what CommitMatrices moves by is that of the display's pixels
    letters.fEdge = pSharp ? 0.53125f / pixels : 0.5f;
    letters.fEnd = pSharp ? -letters.fEdge : letters.fEdge;
    return letters;
}

CUIFont::Face CUIFont::GetFace(const FontChar &letter, const Letters &letters, float &x) const {
    const bool high = letter.row < _header.height1rows;
    int top = high ? 0 : _header.height1 - _header.height2;
    int width = letter.width;
    if (letters.bScale) {
        top = static_cast<int>(static_cast<float>(top) * s_FontScale);
        width = static_cast<int>(static_cast<float>(width) * s_FontScale);
    }
    Face face;
    face.left = x + letters.fInside;
    face.top = static_cast<float>(top) + letters.fInside;
    face.right = x + static_cast<float>(width) - letters.fInside;
    face.bottom = letters.fHeight - letters.fInside;
    x += static_cast<float>(width);
    const int row = high ? letter.row * _header.height1
            : (_header.height1 - _header.height2) * _header.height1rows + letter.row * _header.height2;
    const int rowEnd = row + (high ? _header.height1 : _header.height2);
    const float bmpWidth = static_cast<float>(_header.bmpWidth);
    const float bmpHeight = static_cast<float>(_header.bmpHeight);
    const auto pack = [](float v, float size) { return static_cast<short>(static_cast<int>((v / size - 0.5f) * 65535.0f - 0.5f)); };
    face.v0 = pack(static_cast<float>(row) + letters.fEdge + letters.fInCell, bmpHeight);
    face.v1 = pack(static_cast<float>(rowEnd) - letters.fEnd - letters.fInCell, bmpHeight);
    face.u0 = pack(static_cast<float>(letter.x) + letters.fEdge + letters.fInCell, bmpWidth);
    face.u1 = pack(static_cast<float>(letter.x + letter.width) + letters.fEdge - letters.fInCell, bmpWidth);
    return face;
}

void CUIFont::Draw3D(const wchar *str, const ZeroMatrix &mat, const ZeroColor &color, int flags,
        const ZeroColor &color2, int len) {
    if (!str)
        return;
    int count = str::Len(str);
    if (count == 0)
        return;
    if (len >= 0 && len < count)
        count = len;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const Letters letters = GetLetters(flags);
    ZeroMaterial *const pMaterial = letters.pMaterial;
    const bool scale = letters.bScale;
    const float height = letters.fHeight;
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    desc.format = 0x1000110;
    desc._Codec = 0x50002;  // 0x50000 in the original, whose font program reads 0..1 all the same
    desc.vertexCount = count * 4;
    desc.indexCount = count * 6;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    const uint32_t alpha = color.a;
    const std::array<ZeroColor, 4> planes = GetPlanes(alpha);
    float x = 0.0f;
    const auto addEmpty = [&](int i) {
        AddQuad(rec, 0.0f, 0.0f, 0.0f, 0.0f);
        for (int corner = 0; corner < 4; corner++) {
            rec.AddVertexUVPreCompressed(0, 0);
            rec.AddVertexColor(planes[0]);
        }
        AddQuadIndices(rec, i);
    };
    for (int i = 0; i < count; i++) {
        if (IsGlyph(str + i, str::Len(str + i))) {
            ZeroTexGroup *pTexture = nullptr;
            float edge = 0.0f;
            if (AsOriginal()) {
                const Glyph *pGlyph = FindGlyph(str[i + 1]);
                pTexture = pGlyph ? pGlyph->texture : nullptr;
                edge = 0.03125f;
            } else {
                const prompts::Picture picture = prompts::GetPicture(str[i + 1]);
                pTexture = picture.texture;
                if (!picture.label.empty()) {
                    ZeroMatrix offset = GetIdentityMatrix();
                    offset.posit___ = ZeroVector4(x, 0.0f, 0.0f, 1.0f);
                    Draw3D(picture.label.c_str(), offset * mat, color, flags & ~FONT_UNDERLINE, color2, -1);
                    x += static_cast<float>(GetWidth(picture.label.c_str(), scale, -1));
                }
            }
            if (pTexture) {
                const float size = static_cast<float>(GlyphSize(scale));
                ZeroRenderDescriptor glyph;
                glyph.primitive = ZERO_PRIMITIVE_TRIANGLELIST;
                glyph.format = 0x1000110;
                glyph._Codec = 0x50001;
                glyph.vertexCount = 4;
                glyph.indexCount = 6;
                ZeroVertexRecord quad;
                glyph.Lock(1, quad);
                const float middle = height - 8.0f * (scale ? s_FontScale : 1.0f);
                AddQuad(quad, x, middle - size * 0.5f, x + size, middle + size * 0.5f);
                quad.AddVertexUVCompressed(1.0f + edge, edge);
                quad.AddVertexUVCompressed(edge, edge);
                quad.AddVertexUVCompressed(edge, 1.0f + edge);
                quad.AddVertexUVCompressed(1.0f + edge, 1.0f + edge);
                for (int corner = 0; corner < 4; corner++)
                    quad.AddVertexColor(ZeroColor(alpha << 24 | 0xffffff));
                AddQuadIndices(quad, 0);
                glyph.Unlock();
                pVideo->SetMatrices(&mat, 1);
                _pMaterialGlyph->SetTexGroup(pTexture);
                pVideo->Render(glyph, _pMaterialGlyph);
                x += size;
            }
            // The text's own mesh keeps its places for the three characters.
            for (int n = 0; n < 3 && i + n < count; n++)
                addEmpty(i + n);
            i += 2;
            continue;
        }
        const FontChar *pChar = str[i] == '\n' ? nullptr : FindChar(str[i]);
        if (!pChar) {
            addEmpty(i);
            continue;
        }
        const Face face = GetFace(*pChar, letters, x);
        AddQuad(rec, face.left, face.top, face.right, face.bottom);
        rec.AddVertexUVPreCompressed(face.u1, face.v0);
        rec.AddVertexUVPreCompressed(face.u0, face.v0);
        rec.AddVertexUVPreCompressed(face.u0, face.v1);
        rec.AddVertexUVPreCompressed(face.u1, face.v1);
        for (int corner = 0; corner < 4; corner++)
            rec.AddVertexColor(planes[pChar->plane]);
        AddQuadIndices(rec, i);
    }
    desc.Unlock();
    const auto draw = [&](float dx, float dy, const ZeroColor &passColor) {
        ZeroMatrix offset = GetIdentityMatrix();
        offset.posit___ = ZeroVector4(dx, dy, 0.0f, 1.0f);
        const ZeroMatrix matrix = offset * mat;
        UpdateMaterial(desc, passColor, pMaterial);
        pVideo->SetMatrices(&matrix, 1);
        pVideo->Render(desc, pMaterial);
    };
    if (flags & FONT_SHADOW) {
        draw(2.0f, 2.0f, color2);
    } else if (flags & FONT_OUTLINE) {
        for (const auto &offset : OUTLINE)
            draw(offset[0], offset[1], color2);
    }
    pVideo->SetMatrices(&mat, 1);
    UpdateMaterial(desc, color, pMaterial);
    pVideo->Render(desc, pMaterial);
    if (!(flags & FONT_UNDERLINE))
        return;
    const int quads = flags & FONT_SHADOW ? 2 : flags & FONT_OUTLINE ? 5 : 1;
    const float y = (distancefactor + 1.0f) * height - 2.0f;
    ZeroRenderDescriptor line;
    line.primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    line.format = 0x10;
    line._Codec = 0x50000;
    line.vertexCount = quads * 4;
    line.indexCount = quads * 6;
    ZeroVertexRecord lineRec;
    line.Lock(1, lineRec);
    if (flags & FONT_SHADOW) {
        AddQuad(lineRec, 2.0f, y + 2.0f, x + 2.0f, y + 4.0f);
    } else if (flags & FONT_OUTLINE) {
        for (const auto &offset : OUTLINE)
            AddQuad(lineRec, offset[0], y + offset[1], x + offset[0], y + offset[1] + 2.0f);
    }
    AddQuad(lineRec, 0.0f, y, x, y + 2.0f);
    for (int i = 0; i < quads; i++) {
        for (int corner = 0; corner < 4; corner++)
            lineRec.AddVertexColor(i == quads - 1 ? color : color2);
        AddQuadIndices(lineRec, i);
    }
    line.Unlock();
    pVideo->Render(line, _pLineMaterial);
}

void CUIFont::Draw3D(const char *str, const ZeroMatrix &mat, const ZeroColor &color, int flags,
        const ZeroColor &color2, int len) {
    Draw3D(Widen(str, len).c_str(), mat, color, flags, color2, len);
}

void CUIFont::Blur(ZeroRenderDescriptor &desc) {
    UNPORTED("CUIFont::Blur");  // no caller in the original
}

CUIFont::CUIFont(CRC filename)
    : _filename(filename), _header(), _chars(nullptr), _pTexture(nullptr), _pTextureMem(nullptr), _pMaterial(nullptr) {
    _bValid = Read(filename);
}

CUIFont::~CUIFont() {
    if (_pMaterial)
        _pMaterial->Release();
    if (_pTexture)
        _pTexture->Release();
    delete[] _chars;
}

CUIFont *CUIFont::CreateFont(CRC filename) {
    if (auto *node = _fontDatabase.Find(filename))
        return node->info;
    auto *pFont = new CUIFont(filename);
    if (!pFont->_bValid) {
        delete pFont;
        return nullptr;
    }
    _fontDatabase.Insert(pFont, filename);
    return pFont;
}

static bool g_bSharp = true;
CUIFont::Watcher *CUIFont::s_pWatcher = nullptr;

struct CUIFont::Sharp {
    struct Picture {
        float scale;
        ZeroSurface *pTexture;
        ZeroMaterial *pMaterial;
    };

    ~Sharp() {
        for (Picture &picture : pictures)
            Release(picture);
    }
    static void Release(Picture &picture) {
        if (picture.pMaterial)
            picture.pMaterial->Release();
        if (picture.pTexture)
            picture.pTexture->Release();
    }

    import::UIFont font;                // the copy's
    std::optional<import::UIFont> own;  // in its place, where the copy has another drawing than the others
    std::vector<Picture> pictures;
};

static ZeroMaterial *CreateFontMaterial(ZeroSurface *pTexture) {
    ZeroMaterial *pMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC("FontMaterial"), AttribData(0u), 0, &pTexture, 1));
    if (!pMaterial)
        return nullptr;
    pMaterial->SetStateGroup(ZeroStateGroup::Create(0xf0, renderStates, surfaceStages, nullptr, nullptr, nullptr));
    static_cast<XBMaterial *>(pMaterial)->SetShader(s_pShader, static_cast<TGfxMode>(0), 0);
    return pMaterial;
}

bool CUIFont::Read(CRC filename) {
    if (filename == CRC("none"))
        return false;
    CRC fileName = filename;
    fileName.Append(s_bWidescreen ? "W.fnt" : ".fnt");
    ZeroFile file(fileName, "rb");
    const int size = file.Size();
    if (size <= 0)
        return false;
    std::vector<uint8_t> data(size);
    file.Read8(data.data(), 1, size);
    import::UIFont font;
    if (!font.read(data))
        return false;
    _pSharp = std::make_shared<Sharp>();
    _pSharp->own = AsOriginal() ? std::nullopt : sharp_font::Remake(font, filename);
    _pSharp->font = std::move(font);
    Use(g_bSharp && _pSharp->own ? *_pSharp->own : _pSharp->font);
    return _pMaterial != nullptr;
}

// The widths, the places and the picture of its characters
void CUIFont::Use(const import::UIFont &font) {
    if (_pMaterial)
        _pMaterial->Release();
    if (_pTexture)
        _pTexture->Release();
    delete[] _chars;
    _header = FontHeader{static_cast<int>(font.chars.size()), font.height, font.height1, font.height1rows, font.height2, font.bmpWidth, font.bmpHeight};
    _chars = new FontChar[_header.count];
    for (int i = 0; i < _header.count; i++) {
        const auto &c = font.chars[i];
        _chars[i].code = c.code;
        _chars[i].row = c.row;
        _chars[i].x = c.x;
        _chars[i].plane = c.plane;
        _chars[i].width = c.width;
    }
    // The original keeps the bytes with a palette that gives each plane, two bits, a channel: 0 red, 1 green, 2 blue,
    // 3 alpha.
    std::vector<uint32_t> pixels(font.bitmap.size());
    for (size_t i = 0; i < pixels.size(); i++) {
        const uint32_t b = font.bitmap[i];
        pixels[i] = (b >> 6 & 3) * 85 << 24 | (b & 3) * 85 << 16 | (b >> 2 & 3) * 85 << 8 | (b >> 4 & 3) * 85;
    }
    CRC textureName = _filename;
    textureName.Append("_tex");
    _pTexture = new XBSurface(textureName, _header.bmpWidth, _header.bmpHeight, 1, D3DFMT_A8R8G8B8, pixels.data());
    _pMaterial = CreateFontMaterial(_pTexture);
}

void CUIFont::SetSharp(bool bSharp) {
    if (g_bSharp == bSharp)
        return;
    g_bSharp = bSharp;
    for (auto *node = _fontDatabase.Minimum(); node; node = node->Next())
        if (CUIFont *pFont = node->info; pFont->_pSharp->own) {
            for (Sharp::Picture &picture : pFont->_pSharp->pictures)
                Sharp::Release(picture);
            pFont->_pSharp->pictures.clear();
            pFont->Use(bSharp ? *pFont->_pSharp->own : pFont->_pSharp->font);
        }
}

bool CUIFont::IsSharp() {
    return g_bSharp;
}

ZeroMaterial *CUIFont::GetSharpMaterial(float scale) {
    const fsw::outline::Face *const pFace = g_bSharp && !AsOriginal() ? sharp_font::FindFace(_filename) : nullptr;
    if (!pFace || !_pSharp || scale < 1.05f)  // at the original's size its own letters are the sharpest
        return nullptr;
    scale = std::clamp(scale, 1.0f, 8.0f);
    std::vector<Sharp::Picture> &pictures = _pSharp->pictures;
    const auto known = std::ranges::find(pictures, scale, &Sharp::Picture::scale);
    if (known != pictures.end())
        return known->pMaterial;
    // One for the whole display, others for the windows of a split screen
    if (pictures.size() >= 4) {
        _pSharp->Release(pictures.front());
        pictures.erase(pictures.begin());
    }
    sharp_font::Picture picture = sharp_font::Draw(_pSharp->own ? *_pSharp->own : _pSharp->font, *pFace, scale);
    Sharp::Picture &made = pictures.emplace_back(Sharp::Picture{scale, nullptr, nullptr});
    if (picture.pixels.empty())
        return nullptr;
    CRC name = _filename;
    name.Append("_sharp");
    made.pTexture = new XBSurface(name, picture.width, picture.height, 1, D3DFMT_A8R8G8B8, picture.pixels.data());
    made.pMaterial = CreateFontMaterial(made.pTexture);
    return made.pMaterial;
}

void CUIFont::MakeSharp() {
    for (auto *node = _fontDatabase.Minimum(); node; node = node->Next())
        node->info->GetSharpMaterial(GetPixelScale() * s_FontScale);
}

// The next line of the text: `offset` spaces to leave out, then `size` characters that are `width` wide.
void CUIFont::WordWrap(const wchar *str, int &offset, int &size, int &width, int maxWidth, bool scale, int len) {
    if (len == -1)
        len = str::Len(str);
    offset = 0;
    for (; len > 0 && IsSpace(*str); str++, len--)
        offset++;
    int current = 0, breakAt = 0, breakWidth = 0;
    bool wasSpace = true;
    for (int i = 0; i < len; i++) {
        const wchar c = str[i];
        if (c == '\n') {
            width = current;
            size = i + 1;
            return;
        }
        const bool space = IsSpace(c);
        bool canBreak = space && !wasSpace;
        // Japanese breaks everywhere but before the characters that must not begin a line.
        if (!canBreak && s_AsianFonts == ASIAN_JAPANESE && c > 0x1000) {
            canBreak = true;
            for (const wchar *p = JapaneseTerminators; *p; p++)
                canBreak &= *p != c;
        }
        wasSpace = space;
        if (canBreak) {
            breakAt = i;
            breakWidth = current;
        }
        if (IsGlyph(str + i, len - i)) {
            current += GetGlyphWidth(str[i + 1], scale);
            i += 2;
        } else {
            current += GetWidth(c, scale);
        }
        if (current > maxWidth && breakAt > 0) {
            width = breakWidth;
            size = breakAt;
            return;
        }
    }
    width = current;
    size = len;
}

void CUIFont::DrawLine(const wchar *str, float x, float y, int width, const ZeroColor &color, int flags,
        const ZeroColor &color2, int len) {
    const bool scale = !(flags & FONT_NOSCALE);
    if (flags & FONT_RIGHT)
        x = static_cast<float>(width) + x - static_cast<float>(GetWidth(str, scale, len));
    else if (flags & FONT_CENTER)
        x += static_cast<float>((width - GetWidth(str, scale, len)) / 2);
    Draw(str, x, y, color, flags, color2, len);
}

void CUIFont::DrawEx(const wchar *str, int x, int y, int width, int height, const ZeroColor &color, int flags,
        const ZeroColor &color2, int len) {
    DrawEx(str, static_cast<float>(x), static_cast<float>(y), width, height, color, flags, color2, len);
}

void CUIFont::DrawEx(const wchar *str, float x, float y, int width, int height, const ZeroColor &color, int flags,
        const ZeroColor &color2, int len) {
    const bool scale = !(flags & FONT_NOSCALE);
    if (len == -1)
        len = str::Len(str);
    if (s_pWatcher) {
        int textWidth = width, textHeight = 0;
        CalcArea(str, textWidth, textHeight, flags, len);
        s_pWatcher(*this, str, len, x, y, textWidth, textHeight, width, height);
    }
    if (flags & (FONT_BOTTOM | FONT_VCENTER)) {
        int textWidth = width, textHeight = 0;
        CalcArea(str, textWidth, textHeight, flags, len);
        y += static_cast<float>(flags & FONT_BOTTOM ? height - textHeight : (height - textHeight) / 2);
    }
    const float lineHeight = static_cast<float>(GetHeight(scale));
    if (flags & FONT_SINGLE) {
        DrawLine(str, x, y, width, color, flags, color2, len);
        return;
    }
    if (flags & FONT_WRAP) {
        for (int i = 0; i < len;) {
            int offset, size, lineWidth;
            WordWrap(str + i, offset, size, lineWidth, width, scale, len - i);
            DrawLine(str + i + offset, x, y, width, color, flags, color2, size);
            i += offset + size;
            y += lineHeight;
        }
        return;
    }
    int start = 0;
    for (int i = 0; i < len; i++) {
        if (str[i] != '\n')
            continue;
        DrawLine(str + start, x, y, width, color, flags, color2, i - start);
        start = i + 1;
        y += lineHeight;
    }
    DrawLine(str + start, x, y, width, color, flags, color2, len - start);
}

void CUIFont::DrawEx(const char *str, float x, float y, int width, int height, const ZeroColor &color, int flags,
        const ZeroColor &color2, int len) {
    DrawEx(Widen(str, len).c_str(), x, y, width, height, color, flags, color2, len);
}

// The size of the text; FONT_WRAP: within the given width.
void CUIFont::CalcArea(const wchar *str, int &width, int &height, int flags, int len) {
    const bool scale = !(flags & FONT_NOSCALE);
    if (len == -1)
        len = str::Len(str);
    const int lineHeight = GetHeight(scale);
    if (flags & FONT_WRAP) {
        const int maxWidth = width;
        width = height = 0;
        for (int i = 0; i < len;) {
            int offset, size, lineWidth;
            WordWrap(str + i, offset, size, lineWidth, maxWidth, scale, len - i);
            i += offset + size;
            width = std::max(width, lineWidth);
            height += lineHeight;
        }
        return;
    }
    if (flags & FONT_SINGLE) {
        height = *str && len != 0 ? lineHeight : 0;
        width = GetWidth(str, scale, len);
        return;
    }
    height = lineHeight;
    width = 0;
    int current = 0;
    for (int i = 0; i < len; i++) {
        if (str[i] == '\n') {
            width = std::max(width, current);
            height += lineHeight;
            current = 0;
        } else if (IsGlyph(str + i, len - i)) {
            current += GetGlyphWidth(str[i + 1], scale);
            i += 2;
        } else {
            current += GetWidth(str[i], scale);
        }
    }
    width = std::max(width, current);
}

const CUIFont::Glyph *CUIFont::FindGlyph(wchar code) const {
    for (int i = 0; i < s_Glyphs._Count; i++)
        if (s_Glyphs._Data[i].code == code)
            return &s_Glyphs._Data[i];
    return nullptr;
}

CUIFont::CUIFont() : _header(), _chars(nullptr), _pTexture(nullptr), _pTextureMem(nullptr), _pMaterial(nullptr), _bValid(false) {}

bool CUIFont::IsValid() {
    return _bValid;  // inlined
}

}  // namespace fswth
