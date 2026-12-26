#include "fswth/ui/menusystem/PageDrawing.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth::page_drawing {

static float GetWide() {
    return static_cast<XBVideo *>(ZeroVideo::GetVideo())->GetWide();
}

static float Place(float x) {
    return (x - 320.0f) / GetWide() + 320.0f;
}

struct Corner {
    float x, y;
};

static void Quad(const Corner (&corners)[4], uint32_t color, ZeroTexGroup *pTexture) {
    ZeroMatrix matrix = GetIdentityMatrix();
    ZeroVideo &video = *ZeroVideo::GetVideo();
    video.SetMatrices(&matrix, 1);
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
    desc.format = pTexture ? 0x1000110 : 0x10;
    desc._Codec = pTexture ? 0x50001 : 0x50000;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    for (const Corner &corner : corners)
        rec.AddVertexPos(Place(corner.x), corner.y, 0.0f);
    if (pTexture)
        for (const Corner &uv : {Corner{0, 0}, Corner{1, 0}, Corner{1, 1}, Corner{0, 1}})
            rec.AddVertexUVCompressed(uv.x, uv.y);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(ZeroColor(color));
    desc.Unlock();
    ZeroMaterial *const pMaterial = pTexture ? CUIFont::_pMaterialGlyph : CUIControl::GetLineZDisableMaterial();
    if (pTexture)
        pMaterial->SetTexGroup(pTexture);
    video.Render(desc, pMaterial);
}

void Fill(float x, float y, float width, float height, uint32_t color) {
    Quad({{x, y}, {x + width, y}, {x + width, y + height}, {x, y + height}}, color, nullptr);
}

void Frame(float x, float y, float width, float height, uint32_t color) {
    Fill(x, y, width, 1.0f, color);
    Fill(x, y + height - 1.0f, width, 1.0f, color);
    Fill(x, y + 1.0f, 1.0f, height - 2.0f, color);
    Fill(x + width - 1.0f, y + 1.0f, 1.0f, height - 2.0f, color);
}

void Line(float x0, float y0, float x1, float y1, float thickness, uint32_t color) {
    const float length = std::hypot(x1 - x0, y1 - y0);
    if (length < 1.0f)
        return;
    const float x = (y1 - y0) / length * thickness * 0.5f, y = (x0 - x1) / length * thickness * 0.5f;
    Quad({{x0 + x, y0 + y}, {x1 + x, y1 + y}, {x1 - x, y1 - y}, {x0 - x, y0 - y}}, color, nullptr);
}

void Picture(ZeroTexGroup *pTexture, float x, float y, float width, float height, uint32_t color) {
    if (!pTexture)
        return;
    const float left = x - width * 0.5f, top = y - height * 0.5f;
    Quad({{left, top}, {left + width, top}, {left + width, top + height}, {left, top + height}}, color, pTexture);
}

static CUIFont *GetFont() {
    return CUIFont::GetFont(CRC("MyriadWebBold12"));
}

float GetTextWidth(const std::u16string &text, float scale) {
    CUIFont *const pFont = GetFont();
    return pFont ? static_cast<float>(pFont->GetWidth(text.c_str(), false, -1)) * scale : 0.0f;
}

void Text(const std::u16string &text, float x, float y, float room, Side side, uint32_t color, float scale) {
    CUIFont *const pFont = GetFont();
    if (!pFont || text.empty())
        return;
    const float width = GetTextWidth(text), across = std::min(scale, room / std::max(width, 1.0f));
    const float left = side == Side::LEFT ? x : side == Side::RIGHT ? x - width * across : x - width * across * 0.5f;
    ZeroMatrix matrix = GetIdentityMatrix();
    matrix.front___.x = across / GetWide();
    matrix.up___.y = scale;
    matrix.posit___ = ZeroVector4(Place(left), y - static_cast<float>(pFont->GetHeight(false)) * scale * 0.5f, 0.0f, 1.0f);
    pFont->Draw3D(text.c_str(), matrix, ZeroColor(color), CUIFont::FONT_NOSCALE, ZeroColor(color), -1);
}

std::u16string Get(const char *key, const std::u16string &first, const std::u16string &second) {
    const wchar *const found = LocationGetString(key);
    std::u16string text = found ? found : u"";
    const std::u16string *const values[] = {&first, &second};
    for (size_t i = 0; i < std::size(values); i++) {
        const char16_t name[] = {u'%', static_cast<char16_t>(u'1' + i), 0};
        if (const size_t at = text.find(name); at != std::u16string::npos)
            text.replace(at, 2, *values[i]);
    }
    return text;
}

}  // namespace fswth::page_drawing
