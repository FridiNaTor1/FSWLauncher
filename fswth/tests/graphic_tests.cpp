// The parts of graphicxb that need no device: vertex layouts, texel formats, the shader tables, the draw recorder's
// block expansion and sampler keys. No game data needed.
#include <cmath>
#include <cstdio>
#include <iterator>
#include <random>
#include <set>
#include <vector>

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/managers/Sides.h"
#include "fswth/runtime/picture.h"
#include "render/gpu.h"

using namespace fswth;
namespace gpu = fsw::gpu;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static void Blocks() {
    gpu::TextureInfo info;
    info.width = info.height = 4;
    info.format = gpu::Format::BC1;
    // white and black, and the two between them; the second row all black
    const uint8_t four[8] = {0xff, 0xff, 0x00, 0x00, 0xb4 /* 0 1 3 2 */, 0x55, 0x00, 0x00};
    auto texels = gpu::ExpandBlocks(info, four);
    CHECK(texels.size() == 64);
    CHECK(texels[0] == 255 && texels[4] == 0 && texels[8] == 85 && texels[12] == 170 && texels[3] == 255);
    CHECK(texels[16] == 0 && texels[32] == 255);
    // colour 0 not above colour 1: code 3 is a hole
    const uint8_t three[8] = {0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    texels = gpu::ExpandBlocks(info, three);
    CHECK(texels[0] == 0 && texels[3] == 0);
    info.format = gpu::Format::BC2;
    const uint8_t bc2[16] = {0xf0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0};
    texels = gpu::ExpandBlocks(info, bc2);
    CHECK(texels[3] == 0 && texels[7] == 255 && texels[0] == 255);
    info.format = gpu::Format::BC3;
    const uint8_t bc3[16] = {255, 0, 0x08 /* 0, 1 */, 0, 0, 0, 0, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0};
    texels = gpu::ExpandBlocks(info, bc3);
    CHECK(texels[3] == 255 && texels[7] == 0);
    CHECK(gpu::LevelSize(info, 2) == 16);
}

static void Samplers() {
    gpu::Sampler s;
    s.u = gpu::Address::Clamp;
    s.w = gpu::Address::Border;
    s.minify = gpu::Filter::Anisotropic;
    s.mip = gpu::Filter::None;
    s.anisotropy = 16;
    s.lodBias = -9;
    s.firstLevel = 3;
    s.whiteBorder = 1;
    const auto t = gpu::Sampler::FromKey(s.Key());
    CHECK(t.Key() == s.Key() && t.u == s.u && t.v == s.v && t.w == s.w && t.lodBias == -9 && t.anisotropy == 16);
    CHECK(t.minify == s.minify && t.mip == s.mip && t.firstLevel == 3 && t.whiteBorder == 1);
}

static void Layouts() {
    int textures = 0, vectors = 0;
    gpu::VertexLayout layout;
    // position, normal, colour, two packed UV sets: what most of a level's meshes have
    const uint32_t format = ZERO_FORMAT_NORMAL | ZERO_FORMAT_DIFFUSE | 0x200 | ZERO_FORMAT_PACKED_UV;
    const uint32_t size = XBRenderCookie::CalcLayout(format, 0, textures, vectors, &layout);
    CHECK(size == 12 + 12 + 4 + 2 * 4 && size == XBRenderCookie::CalcSize(format));
    CHECK(layout.count == 5 && textures == 2 && vectors == 0);
    CHECK(layout.input[4].offset == 32 && layout.input[4].format == gpu::Attribute::Snorm16x2);
    // every format's attributes lie one after the other and inside the vertex
    for (uint32_t bits = 0; bits < 0x400; bits++) {
        uint32_t f = (bits & 0x3) * 2 | (bits & 4 ? 0x10 : 0) | (bits & 8 ? 0x20 : 0) | (bits >> 4 & 3) << 6 |
                (bits >> 6 & 3) << 8 | (bits & 0x100 ? ZERO_FORMAT_PACKED_POSITION | ZERO_FORMAT_PACKED_NORMAL : 0) |
                (bits & 0x200 ? uint32_t(ZERO_FORMAT_PACKED_UV) : 0u);
        gpu::VertexLayout l;
        textures = vectors = 0;
        const uint32_t s = XBRenderCookie::CalcLayout(f, 0, textures, vectors, &l);
        int last = -1;
        bool ordered = true;
        for (int i = 0; i < l.count; i++) {
            ordered = ordered && l.input[static_cast<size_t>(i)].offset % 4 == 0
                    && l.input[static_cast<size_t>(i)].offset >= last;
            last = l.input[static_cast<size_t>(i)].offset;
        }
        CHECK(ordered && last < static_cast<int>(s) && s % 4 == 0);
    }
}

static void Formats() {
    for (unsigned int i = 0; i < 24; i++) {
        const _D3DFORMAT format = XBSurface::IndexToFormat(i);
        CHECK(XBSurface::IndexToFormat(XBSurface::FormatToIndex(format)) == format);
    }
    const auto index = [](_D3DFORMAT f) { return XBSurface::FormatToIndex(f); };
    CHECK(XBSurface::IsLinearFormat(index(D3DFMT_LIN_A8R8G8B8)) && !XBSurface::IsLinearFormat(index(D3DFMT_A8R8G8B8)));
    CHECK(XBSurface::IsCompressed(index(D3DFMT_DXT5)) && !XBSurface::IsCompressed(index(D3DFMT_P8)));
    CHECK(XBSurface::GetPitch(index(D3DFMT_A8R8G8B8), 64) == 256);
}

// Every program a material can ask for by its code has both halves. Some codes stand twice in the original's list too:
// the first is the one that is found.
static void Shaders() {
    std::set<uint32_t> ids;
    int missing = 0;
    for (int i = 0; i < g_nShaderCodes; i++) {
        const ShaderCode &code = g_ShaderCodes[i];
        CHECK(code.vsh < VSH_COUNT && code.psh < PSH_COUNT);
        ids.insert(code.id);
        if (!g_VertexPrograms[code.vsh].shader || !g_PixelPrograms[code.psh].shader)
            missing++;
    }
    CHECK(ids.size() == static_cast<size_t>(g_nShaderCodes) - 29);
    // A flat normal map left in a stage where the vertex program gives the light must not take its place
    auto &factory = XBShaderFactory::Get();
    XBShader shader;
    const auto first = [&](uint32_t vsh, uint32_t stages) {
        shader._pVSH = &factory._VertexShaders[vsh];
        return shader.FirstTextureStage(stages);
    };
    CHECK(first(VSH_T1_VL, 2) == 0 && first(VSH_T1_VL, 3) == 1 && first(VSH_T2_VL, 0) == 0);
    CHECK(first(VSH_T1_NM1_SUN2, 2) == 2 && first(VSH_AMB_T1_NM1_SUN, 2) == 2);
    std::printf("shader codes: %d, without a program yet: %d\n", g_nShaderCodes, missing);
}

// The PS Vita's programs for shine leave limits out that these constants make needless (gxm/zero.fp.in, Specular and Skin)
static void Shine() {
    int shining = 0, steep = 0;
    for (const PixelProgram &p : g_PixelPrograms) {
        if (!p.shader || (p.pixel != PIXEL_SPECULAR && p.pixel != PIXEL_SKIN))
            continue;
        const int kind = p.with >> WITH_POWER_SHIFT & 3;
        const float start = (p.start[2] >> 24) / 255.0f;
        if (p.pixel == PIXEL_SPECULAR) {
            // no shine of the material's own, and the line that decides about it lies where there is none from the sun either
            CHECK(p.start[1] >> 24 == 0 && (p.start[1] & 0xff) >= 0x80);
            shining++;
        }
        // the steep line ends just above 1 (its square is written into 255 levels), and is 0 on the far side
        if (p.pixel == PIXEL_SPECULAR ? kind == 2 : kind == 0 || kind == 3) {
            CHECK(4 * (1 - start) < 1.005f && start >= 0);
            steep++;
        }
    }
    CHECK(shining == 36 && steep == 14);
}

// Grey levels of the original's menu, before its display ramp and as its pictures show them
static void Gamma() {
    CHECK(FixedGamma(8) == 0 && FixedGamma(250) == 255 && FixedGamma(255) == 255);
    CHECK(FixedGamma(40) == 26 && FixedGamma(100) == 102 && FixedGamma(140) == 147);
}

// 4:3 and 16:9 show the same width, as in the original; a still wider display keeps the height of 16:9
static void Wide() {
    struct Camera : ZeroCamera {
        explicit Camera(float shape) : ZeroCamera(640, 480, 0.1f, 1000.0f, 1.0f, 1.0f), aspect(shape) {
            SetZoom(1.0f, 0.1f, 1000.0f, 1.0f);
        }
        float GetAspectRatio() const override { return aspect; }
        const ZeroMatrix &GetViewMatrix() const override { return matrix; }
        const ZeroMatrix &GetProjMatrix() const override { return matrix; }
        void SetProjMatrix(const ZeroMatrix &) override {}
        void SetViewMatrix(const ZeroMatrix &) override {}
        float aspect;
        ZeroMatrix matrix;
    };
    const auto same = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
    for (float aspect : {4.0f / 3.0f, 16.0f / 9.0f, 32.0f / 9.0f, 9.0f / 16.0f}) {
        const Camera camera(aspect), normal(4.0f / 3.0f), hd(16.0f / 9.0f);
        CHECK(same(camera.viewport.homScaley, camera.viewport.homScalex * aspect));
        if (aspect < 2.0f)
            CHECK(same(camera.viewport.homScalex, normal.viewport.homScalex));
        else
            CHECK(same(camera.viewport.homScaley, hd.viewport.homScaley));
    }
}

// The switches of the cheaper ways to a picture, by their names
static void Switches() {
    const picture::Options before = picture::g_Options;
    CHECK(picture::Set("occlusion=1,leave_out=0,short_bloom=1,curve=0"));
    CHECK(picture::g_Options.occlusion && !picture::g_Options.leaveOut && picture::g_Options.shortBloom && !picture::g_Options.curve);
    CHECK(picture::Set("") && picture::Set("curve=1") && picture::g_Options.curve && picture::g_Options.occlusion);
    CHECK(!picture::Set("curve") && !picture::Set("curve=2") && !picture::Set("sky=1"));
    picture::g_Options = before;
}

// Of what is said to lie beside the picture, all corners do: a skin on bones that are anywhere, a rigid thing on it, their shadows
static void Beside() {
    static XBVideo video;
    std::minstd_rand random(5);
    const auto any = [&](float from, float to) { return from + (to - from) * static_cast<float>(random() % 10001) / 10000.0f; };
    const auto somewhere = [&](float far) { return ZeroVector3(any(-far, far), any(-far, far), any(-far, far)); };
    const auto turned = [&](const ZeroVector3 &at) {
        ZeroMatrix m = YawPitchRollMatrix(any(-3.1f, 3.1f), any(-1.5f, 1.5f), any(-3.1f, 3.1f), ZeroVector4(at, 1.0f));
        if (random() % 4 == 0)
            m.up___ = ZeroVector4(ZeroVector3(m.up___) * 1.5f, 0.0f);
        return m;
    };
    constexpr int BONES = 4, CORNERS = 60;
    ZeroObject man, *bones[BONES];
    auto *skin = new ZeroSkinMesh;
    auto *corners = new ZeroRenderDescriptor;
    auto *cookie = new XBRenderCookie;
    corners->cookie = cookie;
    corners->format = ZERO_FORMAT_SKIN | ZERO_FORMAT_NORMAL;
    corners->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    corners->vertexCount = CORNERS;
    ZeroVertexRecord rec;
    corners->Lock(0, rec);
    std::vector<ZeroVector3> places;
    ZeroMatrix poses[BONES], palette[BONES];
    for (ZeroMatrix &pose : poses)
        pose = turned(somewhere(0.5f));
    for (int i = 0; i < CORNERS; i++) {
        places.push_back(somewhere(0.4f));
        rec.SetPosition(i, places.back());
        const int first = static_cast<int>(random() % 256), second = i % 3 ? static_cast<int>(random()) % (256 - first) : 255 - first;
        const int weights[] = {first, second, 0}, on[] = {i % BONES, static_cast<int>(random()) % BONES, i % 3 ? static_cast<int>(random()) % BONES : 200};
        for (size_t k = 0; k < 3; k++) {
            rec.weights.pBytes[rec.weights.Stride * static_cast<uint32_t>(i) + k] = static_cast<unsigned char>(weights[k]);
            rec.triWeights.pBytes[rec.triWeights.Stride * static_cast<uint32_t>(i) + k] = static_cast<unsigned char>(on[k]);
        }
    }
    corners->Unlock();
    cookie->MeasureBones(*corners);
    CHECK(cookie->_BoneBalls.size() == BONES);
    skin->_paPrimitives.SetCount(1, true);
    skin->_paPrimitives[0] = corners;
    skin->_pBasePoses = poses;
    skin->_MatrixPalette = palette;
    skin->_paBones.SetCount(BONES, true);
    for (int i = 0; i < BONES; i++)
        skin->_paBones[static_cast<short>(i)] = bones[i] = new ZeroObject;
    man._pMesh = skin;
    auto *held = new ZeroObject;  // what he holds
    held->_pMesh = new ZeroMesh;
    const ZeroVector3 size(0.2f, 0.1f, 0.6f), offset(0.1f, 0.0f, 0.4f);
    held->_pMesh->SetExtents(ZeroVector4(size, size.GetLength()), offset);
    held->Attach(&man);

    const picture::Options before = picture::g_Options;
    picture::g_Options.occlusion = true;
    int said[3] = {}, right[3] = {};
    for (int n = 0; n < 20000; n++) {
        // A camera, and a man on the ground or in a scene that has his bones anywhere
        const ZeroMatrix eye = YawPitchRollMatrix(any(-3.1f, 3.1f), any(-1.0f, 1.0f), 0.0f, ZeroVector4(somewhere(2.0f), 1.0f));
        const ZeroVector4 *axes[] = {&eye.right___, &eye.up___, nullptr, &eye.front___};
        for (int row : {0, 1, 3}) {
            const ZeroVector3 along = ZeroVector3(*axes[row]) * (row == 0 ? 1.2f : row == 1 ? 2.1f : 1.0f);
            video._ViewProjMatrix[row] = ZeroVector4(along, -along.Dot(eye.posit___));
        }
        const ZeroVector3 where = somewhere(12.0f);
        for (int i = 0; i < BONES; i++) {
            bones[i]->SetWorldMatrix(turned(where + somewhere(n % 5 ? 0.6f : 3.0f)));
            MatrixMultiply(palette[i], poses[i], bones[i]->_WorldMtx);
        }
        skin->_kExtents.w = n % 5 ? 3.0f : 7.0f;  // (half of what no corner is farther from the first bone than)
        held->SetWorldMatrix(turned(where + somewhere(0.6f)));
        // The sides beyond which all of these places lie
        const auto beyond = [&](const std::vector<ZeroVector3> &all) {
            uint32_t sides = 0x1f;
            for (const ZeroVector3 &v : all) {
                const auto of = [&](int row) { return video._ViewProjMatrix[row].Dot(v) + video._ViewProjMatrix[row].w; };
                const float x = of(0), y = of(1), w = of(3);
                sides &= (x < -w ? 1u : 0u) | (x > w ? 2u : 0u) | (y < -w ? 4u : 0u) | (y > w ? 8u : 0u) | (w < 0.0f ? 16u : 0u);
            }
            return sides != 0;
        };
        std::vector<ZeroVector3> body, thing;
        for (int i = 0; i < CORNERS; i++) {
            const unsigned char *weight = rec.weights.pBytes + rec.weights.Stride * static_cast<uint32_t>(i);
            const float weights[] = {static_cast<float>(weight[0]) / 255.0f, static_cast<float>(weight[1]) / 255.0f};
            unsigned char on[3];
            std::copy_n(rec.triWeights.pBytes + rec.triWeights.Stride * static_cast<uint32_t>(i), 3, on);
            on[2] = on[2] < BONES ? on[2] : 0;  // (no part of the corner hangs on it)
            ZeroVector3a at, normal;
            at.Set(places[static_cast<size_t>(i)].x, places[static_cast<size_t>(i)].y, places[static_cast<size_t>(i)].z);
            Skin(at, normal, palette, on, weights, 3);
            body.push_back(at);
        }
        for (int i = 0; i < 8; i++)
            thing.push_back(held->_WorldMtx.TransformVector(offset + ZeroVector3(i & 1 ? size.x : -size.x, i & 2 ? size.y : -size.y, i & 4 ? size.z : -size.z)));
        const Sides sides;
        const auto count = [&](int which, bool is, bool may) {
            said[which] += is;
            right[which] += may;
            return may || !is;
        };
        bool good = count(0, sides.IsBesideInParts(man), beyond(body) && beyond(thing));
        // The shadow of a corner goes from there to where it ends, up against the light if the corner lies below
        const ZeroVector3 sun = ZeroVector3(any(-1.0f, 1.0f), any(-1.0f, -0.1f), any(-1.0f, 1.0f)).GetNormalize();
        const float end = where.y + any(-3.0f, 1.0f);
        const auto thrown = [&](std::vector<ZeroVector3> all) {
            for (size_t i = all.size(); i-- > 0;)
                all.push_back(all[i] + sun * ((all[i].y - end) / -sun.y));
            return beyond(all);
        };
        good &= count(1, sides.IsShadowBeside(man, sun, end), thrown(body));
        const ZeroVector4 ball = GetSkinBall(*skin);
        for (const ZeroVector3 &corner : body)
            good &= (corner - ball).GetLength() <= ball.w;
        good &= count(2, sides.IsShadowBeside(*held, sun, end), thrown(thing));
        CHECK(good);
        if (!good)
            break;
    }
    std::printf("beside the picture: said of %d of %d men, %d of %d shadows, %d of %d things\n", said[0], right[0], said[1], right[1], said[2], right[2]);
    CHECK(said[0] > right[0] * 0.7f && said[1] > right[1] * 0.6f && said[2] > right[2] * 0.7f);
    // How far a thing reaches from its place; a man's bones can be anywhere
    const float reach = GetReach(*held);
    CHECK(reach >= (offset + size).GetLength() && reach < offset.GetLength() + size.GetLength() + 0.01f && GetReach(man) < 0.0f);
    picture::g_Options.occlusion = false;
    CHECK(!Sides().IsBeside(ZeroVector3(0.0f, 0.0f, 1e6f), 0.0f) && !Sides().IsBesideInParts(man));
    picture::g_Options = before;
    skin->_pBasePoses = skin->_MatrixPalette = nullptr;
    for (ZeroObject *bone : bones)
        delete bone;
}

// What a shadow reaches meets it, a ball and a box; and of the boxes that it doesn't reach nearly all are told from the others
static void Reached() {
    std::minstd_rand random(7);
    const auto any = [&](float from, float to) { return from + (to - from) * static_cast<float>(random() % 10001) / 10000.0f; };
    int met = 0, passed = 0, taken = 0;
    for (int n = 0; n < 200000; n++) {
        const ZeroVector3 centre(any(-5.0f, 5.0f), any(-2.0f, 6.0f), any(-5.0f, 5.0f));
        const ZeroVector3 sun = ZeroVector3(any(-1.0f, 1.0f), any(-1.0f, -0.1f), any(-1.0f, 1.0f)).GetNormalize();
        const float radius = any(0.05f, 1.5f), end = any(-3.0f, 3.0f);
        const ShadowWay way(centre, radius, end, sun);
        const occlusion::Bounds box{{any(-12.0f, 12.0f), any(-4.0f, 8.0f), any(-12.0f, 12.0f)}, {any(0.0f, 4.0f), any(0.0f, 3.0f), any(0.0f, 4.0f)}};
        // The nearest place of the way: how far the box is from it falls and rises once
        const auto from = [&](float t) {
            const ZeroVector3 off = way.middle + way.half * t - box.centre;
            return ZeroVector3(std::max(std::fabs(off.x) - box.half.x, 0.0f), std::max(std::fabs(off.y) - box.half.y, 0.0f),
                    std::max(std::fabs(off.z) - box.half.z, 0.0f)).GetLength();
        };
        float low = -1.0f, high = 1.0f;
        for (int i = 0; i < 60; i++) {
            const float a = low + (high - low) / 3.0f, b = high - (high - low) / 3.0f;
            (from(a) < from(b) ? high : low) = from(a) < from(b) ? b : a;
        }
        const float distance = from((low + high) * 0.5f), size = box.half.GetLength();
        const bool meets = way.Meets(box);
        if (distance < radius - 0.001f)
            met++;
        else
            passed++, taken += meets;
        // Each point of the thing, thrown down along the sun or up to the plane that lies above it, stays within reach
        const ZeroVector3 point = centre + ZeroVector3(any(-1.0f, 1.0f), any(-1.0f, 1.0f), any(-1.0f, 1.0f)).GetNormalize() * (radius * any(0.0f, 0.99f));
        const ZeroVector3 thrown = point + sun * ((point.y - end) / -sun.y * any(0.0f, 1.0f));
        if ((distance < radius - 0.001f && !(meets && way.Meets(box.centre, size))) || !way.Meets(thrown, 0.0f) || !way.Meets({thrown, {0.0f, 0.0f, 0.0f}})) {
            CHECK(!"a shadow is said not to reach what it reaches");
            break;
        }
    }
    std::printf("a shadow's reach: %d boxes met, %d passed by, %d of these taken for met\n", met, passed, taken);
    CHECK(met > 10000 && taken < passed / 100);
}

int main() {
    Beside();
    Reached();
    Switches();
    Wide();
    Gamma();
    Blocks();
    Samplers();
    Layouts();
    Formats();
    Shaders();
    Shine();
    std::printf("graphic_tests: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
