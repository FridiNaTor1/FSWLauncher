#include "fswth/libraries/zero/ZeroLine.h"

#include <cmath>
#include <utility>

#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static ZeroRenderState renderStates[7] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState renderStatesZDisable[8] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState s_NoCullRenderStates[7] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState s_NoCullRenderStatesZDisabled[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderDescriptor *s_pLineDesc;
static ZeroRenderDescriptor *s_pTriangleDesc;
static ZeroMaterial *s_pLineMaterial;
static ZeroMaterial *s_pZDisableMaterial;
static ZeroMaterial *s_pNoCullMaterial;
static ZeroMaterial *s_pNoCullMaterialZDisabled;

static ZeroRenderDescriptor *GetLineDesc() {
    if (!s_pLineDesc)
        s_pLineDesc = new ZeroRenderDescriptor();
    return s_pLineDesc;
}

static ZeroRenderDescriptor *GetTriangleDesc() {
    if (!s_pTriangleDesc)
        s_pTriangleDesc = new ZeroRenderDescriptor();
    return s_pTriangleDesc;
}

static ZeroMaterial *VertexColourMaterial(ZeroMaterial *&material, const char *name, unsigned char flags,
        ZeroRenderState *states) {
    if (!material) {
        material = ZeroVideo::GetVideo()->CreateMaterial(
                ZeroMaterialDesc(CalcLowerCRC(name), AttribData(flags), 0, nullptr, 0));
        material->SetStateGroup(ZeroStateGroup::Create(flags, states, g_TexStatesVColor, nullptr, nullptr, nullptr));
    }
    return material;
}

static ZeroMaterial *GetLineMaterial() {
    return VertexColourMaterial(s_pLineMaterial, "LineMtl", 0x70, renderStates);
}

static ZeroMaterial *GetLineZDisableMaterial() {
    return VertexColourMaterial(s_pZDisableMaterial, "LineNoZMtl", 0xf0, renderStatesZDisable);
}

static ZeroMaterial *GetNoCullMaterial() {
    return VertexColourMaterial(s_pNoCullMaterial, "NoCullMtl", 0xf0, s_NoCullRenderStates);
}

static ZeroMaterial *GetNoCullMaterialZDisabled() {
    return VertexColourMaterial(s_pNoCullMaterialZDisabled, "NoCullNoZMtl", 0xf0, s_NoCullRenderStatesZDisabled);
}

void CleanupZeroLine() {
    for (ZeroRenderDescriptor **desc : {&s_pLineDesc, &s_pTriangleDesc}) {
        delete *desc;
        *desc = nullptr;
    }
    for (ZeroMaterial **material : {&s_pLineMaterial, &s_pZDisableMaterial, &s_pNoCullMaterial,
                 &s_pNoCullMaterialZDisabled}) {
        if (*material)
            (*material)->Release();
        *material = nullptr;
    }
}

static void Draw(ZeroRenderDescriptor &desc, ZeroMaterial *material) {
    desc.Unlock();
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(desc, material);
}

// The depth of something drawn in pixels; without a depth it lies over the picture
struct ScreenDepth {
    ScreenDepth(const ZeroCamera *camera, float z)
        : w(z > 0.0f ? 1.0f / z : 1.0f), z(z > 0.0f ? camera->viewport.homScalez1 * w
                + camera->viewport.homScalez0 : 1.0f) {}
    float w, z;
};

static void ScreenShape(ZeroCamera *camera, ZeroMaterial *material, ZeroPrimitiveType primitive,
        const ZeroPoint<float> *points, const ZeroColor *colours, bool oneColour, unsigned int count, float z,
        ZeroRenderDescriptor &&desc = {}) {
    const ScreenDepth depth(camera, z);
    desc.indexCount = 0;
    desc.primitive = primitive;
    desc.format = 0x11;
    desc.vertexCount = count & 0x1ffff;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    for (unsigned int i = 0; i < count; ++i) {
        rec.AddVertexPos(points[i].x, points[i].y, depth.z, depth.w);
        rec.AddVertexColor(colours[oneColour ? 0 : i]);
    }
    Draw(desc, material);
}

static ZeroMaterial *LineMaterial(float z) {
    return z > 0.0f ? GetLineMaterial() : GetLineZDisableMaterial();
}

static ZeroMaterial *NoCullMaterial(float z) {
    return z > 0.0f ? GetNoCullMaterial() : GetNoCullMaterialZDisabled();
}

static bool InViewport(const ZeroCamera *camera, float x0, float y0, float x1, float y1) {
    const auto &pane = camera->viewport.pane;
    return x0 < static_cast<float>(pane.x1 - 1) && y0 < static_cast<float>(pane.y1 - 1) &&
            static_cast<float>(pane.x0) < x1 && static_cast<float>(pane.y0) < y1;
}

static void Circle(ZeroCamera *camera, ZeroPrimitiveType primitive, ZeroColor color, const ZeroPoint<float> &p0,
        float radius, float z) {
    if (!InViewport(camera, p0.x - radius, p0.y - radius, p0.x + radius, p0.y + radius))
        return;
    ZeroPoint<float> points[17];
    for (int i = 0; i < 17; ++i) {
        const float angle = static_cast<float>(i) * 6.2831855f * 0.0625f;
        points[i] = {std::cos(angle) * radius + p0.x, std::sin(angle) * radius + p0.y};
    }
    ScreenShape(camera, LineMaterial(z), primitive, points, &color, true, 17, z);
}

void GraphicCircle(ZeroCamera *camera, const ZeroColor color, const ZeroPoint<float> &p0, const float radius,
        const float z) {
    Circle(camera, ZERO_PRIMITIVE_LINESTRIP, color, p0, radius, z);
}

void GraphicCircleFilled(ZeroCamera *camera, const ZeroColor color, const ZeroPoint<float> &p0, const float radius,
        const float z) {
    Circle(camera, ZERO_PRIMITIVE_TRIANGLEFAN, color, p0, radius, z);
}

// Only its upper half is slanted: the original's fourth corner is the left one again
void GraphicDiamond(ZeroCamera *camera, const ZeroColor color, const ZeroPoint<float> &p0, const float radius,
        const float z) {
    if (!InViewport(camera, p0.x - radius, p0.y - radius, p0.x + radius, p0.y + radius))
        return;
    const ZeroPoint<float> left(p0.x - radius, p0.y), right(p0.x + radius, p0.y);
    const ZeroPoint<float> points[5] = {right, {p0.x, p0.y + radius}, left, left, right};
    ScreenShape(camera, GetLineMaterial(), ZERO_PRIMITIVE_LINESTRIP, points, &color, true, 5, z);
}

void WorldCLine(ZeroCamera *, const ZeroColor color0, const ZeroColor color1, const ZeroVector3 &p0,
        const ZeroVector3 &p1) {
    ZeroRenderDescriptor *desc = GetLineDesc();
    desc->vertexCount = 2;
    desc->primitive = ZERO_PRIMITIVE_LINESTRIP;
    desc->format = 0x10;
    desc->indexCount = 0;
    ZeroVertexRecord rec;
    desc->Lock(1, rec);
    rec.AddVertexPos(p0);
    rec.AddVertexColor(color0);
    rec.AddVertexPos(p1);
    rec.AddVertexColor(color1);
    Draw(*desc, GetLineMaterial());
}

void WorldLine(ZeroCamera *, const ZeroColor color, const ZeroVector3 &p0, const ZeroVector3 &p1, bool zTestAlways) {
    ZeroRenderDescriptor desc;
    desc.vertexCount = 2;
    desc.primitive = ZERO_PRIMITIVE_LINESTRIP;
    desc.format = 0x10;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(p0);
    rec.AddVertexColor(color);
    rec.AddVertexPos(p1);
    rec.AddVertexColor(color);
    Draw(desc, zTestAlways ? GetLineZDisableMaterial() : GetLineMaterial());
}

void ClippedLine(ZeroCamera *camera, const ZeroColor color, const ZeroPoint<float> &p0, const ZeroPoint<float> &p1,
        const float z) {
    const ZeroPoint<float> points[2] = {p0, p1};
    ScreenShape(camera, GetLineMaterial(), ZERO_PRIMITIVE_LINESTRIP, points, &color, true, 2, z);
}

void ClippedRectFilled(ZeroCamera *camera, const ZeroColor color, const ZeroArea<float> &rect, const float z) {
    const ZeroPoint<float> points[4] = {rect.p0, {rect.p0.x, rect.p1.y}, rect.p1, {rect.p1.x, rect.p0.y}};
    ScreenShape(camera, LineMaterial(z), ZERO_PRIMITIVE_TRIANGLEFAN, points, &color, true, 4, z);
}

// The original writes the first corner again but draws four points: the left side stays open
void ClippedRectEmpty(ZeroCamera *camera, const ZeroColor color, const ZeroArea<float> &rect, const float z) {
    const ZeroPoint<float> points[4] = {rect.p0, {rect.p1.x, rect.p0.y}, rect.p1, {rect.p0.x, rect.p1.y}};
    ScreenShape(camera, LineMaterial(z), ZERO_PRIMITIVE_LINESTRIP, points, &color, true, 4, z);
}

void GraphicLine(ZeroCamera *camera, const ZeroColor color, const ZeroPoint<float> &p0, const ZeroPoint<float> &p1,
        const float z) {
    const ZeroPoint<float> points[2] = {p0, p1};
    ScreenShape(camera, LineMaterial(z), ZERO_PRIMITIVE_LINESTRIP, points, &color, true, 2, z);
}

void GraphicRectFilled(ZeroCamera *camera, const ZeroColor color, const ZeroArea<float> &rect, const float z) {
    if (!InViewport(camera, rect.p0.x, rect.p0.y, rect.p1.x, rect.p1.y))
        return;
    const ZeroPoint<float> points[4] = {rect.p0, {rect.p1.x, rect.p0.y}, rect.p1, {rect.p0.x, rect.p1.y}};
    ScreenShape(camera, LineMaterial(z), ZERO_PRIMITIVE_TRIANGLEFAN, points, &color, true, 4, z);
}

void GraphicRectEmpty(ZeroCamera *camera, const ZeroColor color, const ZeroArea<float> &rect, const float z) {
    if (!InViewport(camera, rect.p0.x, rect.p0.y, rect.p1.x, rect.p1.y))
        return;
    const ZeroPoint<float> points[5] = {rect.p0, {rect.p1.x, rect.p0.y}, rect.p1, {rect.p0.x, rect.p1.y}, rect.p0};
    ScreenShape(camera, LineMaterial(z), ZERO_PRIMITIVE_LINESTRIP, points, &color, true, 5, z);
}

void GraphicTriangleFilled(ZeroCamera *camera, const ZeroColor color, const ZeroPoint<float> &p0,
        const ZeroPoint<float> &p1, const ZeroPoint<float> &p2, const float z) {
    const ZeroPoint<float> points[3] = {p0, p1, p2};
    ZeroMaterial *const material = NoCullMaterial(z);
    XBFlatDraws &flat = XBFlatDraws::Get();
    if (const XBFlatDraws::Kind *kind = flat.Find(*material)) {
        const ScreenDepth depth(camera, z);
        uint32_t first;
        auto *corner = flat.AddCorners<XBFlatDraws::Corner11>(3, first);
        for (const ZeroPoint<float> &point : points)
            *corner++ = {point.x, point.y, depth.z, depth.w, color};
        flat.Draw(*kind, first, 3, kind->draw.texture);
        if (!flat.IsChecking())
            return;
    }
    ScreenShape(camera, material, ZERO_PRIMITIVE_TRIANGLELIST, points, &color, true, 3, z, std::move(*GetTriangleDesc()));
    flat.Learn(*material);
}

void GraphicTriVertexColor(ZeroCamera *camera, const ZeroColor *color, const ZeroPoint<float> *p, const float z) {
    ScreenShape(camera, NoCullMaterial(z), ZERO_PRIMITIVE_TRIANGLELIST, p, color, false, 3, z);
}

}  // namespace fswth
