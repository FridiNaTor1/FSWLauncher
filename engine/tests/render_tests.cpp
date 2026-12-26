// Renderer core pure parts: the native draw state (alpha test plans, texture function, mip level choice), the PS2
// importer's register decoders (blend / test / sampler / 2D materials), frame layout (aspect), display list primitive
// expansion and mesh draws, texture / mesh stores, LAYER register setup, Font layout, 2D ortho mapping; the test-only
// reference of the original's VIF1 / vu1u data path (engine/tests/reference).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <vector>

#include "interface/font.h"
#include "import/ps2/layer.h"
#include "render/blur_kernel.h"
#include "render/compact_texture.h"
#include "platform/gxm_texture.h"
#include "platform/gxm_alpha.h"
#include "platform/gxm_slim.h"
#include "platform/gxm_dual.h"
#include "platform/gxm_stream.h"
#include "platform/gxm_view.h"
#include "render/workers.h"
#include "render/display_remap.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "render/fs_effects.h"
#include "render/lightmap_merge.h"
#include "render/range_allocator.h"
#include "render/mesh_clip.h"
#include "render/mesh_cull.h"
#include "render/mesh_batch.h"
#include "render/pose_blend.h"
#include "render/quad_cutout.h"
#include "render/stereo.h"
#include "scene/mesh_shading.h"
#include "import/ps2/gs_state.h"
#include "reference/fx_cpu.h"
#include "reference/vif.h"
#include "reference/vu1mesh.h"

using namespace fsw;
using namespace fsw::render;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)
static bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }

// Evaluates a BlendDesc on GS values (Cs, Cd 0..255, As, Ad 0..0x80) as the native blender would.
static float evalNative(const BlendDesc& d, float cs, float cd, float as, float ad) {
    auto f = [&](BlendFactor x) {
        switch (x) {
        case BlendFactor::Zero: return 0.0f;
        case BlendFactor::One: return 1.0f;
        case BlendFactor::SrcAlpha: return as / 128.0f;
        case BlendFactor::OneMinusSrcAlpha: return 1.0f - as / 128.0f;
        case BlendFactor::DstAlpha: return ad / 128.0f;
        case BlendFactor::OneMinusDstAlpha: return 1.0f - ad / 128.0f;
        case BlendFactor::Constant: return d.constant;
        case BlendFactor::OneMinusConstant: return 1.0f - d.constant;
        }
        return 0.0f;
    };
    float r = d.op == BlendOp::Add ? cs * f(d.src) + cd * f(d.dst)
            : d.op == BlendOp::Subtract ? cs * f(d.src) - cd * f(d.dst) : cd * f(d.dst) - cs * f(d.src);
    return std::fmin(255.0f, std::fmax(0.0f, r));
}
static float evalGs(const gs::Alpha& a, float cs, float cd, float as, float ad) {
    auto sel = [&](uint32_t s) { return s == 0 ? cs : s == 1 ? cd : 0.0f; };
    const float c = a.c == 0 ? as : a.c == 1 ? ad : float(a.fix);
    return std::fmin(255.0f, std::fmax(0.0f, (sel(a.a) - sel(a.b)) * c / 128.0f + sel(a.d)));
}

static void Blend() {
    // every ALPHA value the game sets (LAYER::SetRenderBlendState and BeginFrame/remap) translates exactly
    const uint64_t values[] = {0x44, 0x80000000a8ull, 0x54, 0x48, 0x58, 0x400000a8, 0x40000068, 0x40000064, 0x89, 0x42,
                               0x01, 0x400000a1, 0x09, 0x8000000088ull, 0x400000a9, 0x40000029, 0x80000000a1ull,
                               0x8000000029ull, 0x800000002aull};
    for (uint64_t v : values) {
        const gs::Alpha a = gs::Alpha::decode(v);
        const BlendDesc d = TranslateBlend(a, true);
        CHECK(d.exact);
        bool ok = true;
        for (float cs : {0.0f, 40.0f, 200.0f, 255.0f})
            for (float cd : {0.0f, 90.0f, 255.0f})
                for (float as : {0.0f, 32.0f, 128.0f})
                    for (float ad : {0.0f, 64.0f, 128.0f})
                        ok = ok && near(evalNative(d, cs, cd, as, ad), evalGs(a, cs, cd, as, ad), 0.01f);
        if (!ok) std::fprintf(stderr, "  ALPHA 0x%llx mismatch\n", (unsigned long long)v);
        CHECK(ok);
    }
    CHECK(!TranslateBlend(gs::Alpha::decode(0x44), false).enable);
    // Cs * (1 + As) - Cd * As (A Cs, B Cd, C As, D Cs) cannot be expressed
    CHECK(!TranslateBlend(gs::Alpha{0, 1, 0, 0, 0x80}, true).exact);
    const BlendDesc std44 = TranslateBlend(gs::Alpha::decode(0x44), true);
    CHECK(std44.src == BlendFactor::SrcAlpha && std44.dst == BlendFactor::OneMinusSrcAlpha && std44.op == BlendOp::Add);
}

static void Tests() {
    AlphaTestDesc at = TranslateAlphaTest(gs::Test::decode(0x3000d));  // ATE GREATER 0, ZTE, ALWAYS
    CHECK(DepthCompare(gs::Test::decode(0x3000d)) == CompareOp::Always);
    CHECK(at.test == CompareOp::Greater && at.ref == 0 && at.fail == AlphaFail::Keep);
    AlphaTestPlan p = PlanAlphaTest(at.test, at.fail, false, true);
    CHECK(p.passes == 1 && p.pass[0].test && !p.pass[0].invert);
    CHECK(AlphaTestPasses(CompareOp::Greater, 0, 1) && !AlphaTestPasses(CompareOp::Greater, 0, 0));
    // AlphaTestCanFail / CanPass agree with the test itself over every reference and lowest alpha
    for (int op = 0; op < 8; ++op)
        for (uint32_t ref = 0; ref < 256; ref += 5)
            for (uint32_t low = 0; low < 256; low += 3) {
                bool fails = false, passes = false;
                for (uint32_t a = low; a < 256; ++a) fails |= !AlphaTestPasses(CompareOp(op), ref, a);
                for (uint32_t a = 0; a < 256; ++a) passes |= AlphaTestPasses(CompareOp(op), ref, a);
                CHECK(AlphaTestCanFail(CompareOp(op), ref, low) == fails);
                CHECK(!passes || AlphaTestCanPass(CompareOp(op), ref));
            }
    CHECK(LowestPixelAlpha(true, false, TexFunc::Modulate, true, 128, 128) == 128);
    CHECK(LowestPixelAlpha(true, false, TexFunc::Highlight, true, 200, 100) == 255);
    CHECK(LowestPixelAlpha(true, true, TexFunc::Modulate, false, 128, 128) == 0);
    CHECK(LowestPixelAlpha(false, false, TexFunc::Decal, true, 77, 0) == 77);
    // AFAIL FB_ONLY with Z writes: two passes, the failing one without Z
    const gs::Test fb = gs::Test::decode(0x100d | 0x40000 | 0x10000);  // GREATER, FB_ONLY, ZTE, GEQUAL
    at = TranslateAlphaTest(fb);
    CHECK(at.fail == AlphaFail::ColourOnly);
    p = PlanAlphaTest(at.test, at.fail, true, true);
    CHECK(p.passes == 2 && p.pass[0].writeZ && !p.pass[1].writeZ && p.pass[1].invert && p.pass[1].writeRGB);
    CHECK(DepthCompare(fb) == CompareOp::GreaterOrEqual);
    // KEEP: one pass, discard
    at = TranslateAlphaTest(gs::Test::decode(0x3000b));
    p = PlanAlphaTest(at.test, at.fail, true, true);
    CHECK(p.passes == 1);
    // NEVER with ZB_ONLY: one pass without a test, depth only
    p = PlanAlphaTest(CompareOp::Never, AlphaFail::DepthOnly, true, true);
    CHECK(p.passes == 1 && !p.pass[0].test && !p.pass[0].writeRGB && p.pass[0].writeZ);
    // texture function on 8-bit values
    const Rgba8 cf{0x80, 0x40, 0x80, 0x80}, ct{0xff, 0x80, 0x10, 0x40};
    Rgba8 o = TextureFunction(TexFunc::Modulate, true, cf, ct);
    CHECK(o.r == 0xff && o.g == 0x40 && o.b == 0x10 && o.a == 0x40);
    o = TextureFunction(TexFunc::Decal, false, cf, ct);
    CHECK(o.r == 0xff && o.a == 0x80);
    o = TextureFunction(TexFunc::Highlight, true, cf, ct);
    CHECK(o.b == 0x90 && o.a == 0xc0);
    CHECK(TranslateTexFunc(gs::Tex0::decode(1ull << 35)) == TexFunc::Decal);
    // sampler: LAYER default TEX1 (MMIN 5, MMAG 1, MXL 0) and the LAYER wrap flags
    const SamplerDesc sd = TranslateSampler(gs::Tex1::decode(0x160), gs::Clamp::decode(5));
    CHECK(sd.mag == Filter::Linear && sd.min == Filter::Linear && !sd.mipmap && sd.wrapU == Wrap::Clamp && sd.wrapV == Wrap::Clamp);
    // 2D materials: the defaults are LAYER's untextured / blend type 0 registers
    Material2D def, fromRegs;
    fromRegs.sampler = {};
    fromRegs.blend = {};
    TranslateMaterial2D(0, 0x60, 5, 0x44, 0x3000d, true, 1, &fromRegs);
    CHECK(fromRegs.texFunc == def.texFunc && fromRegs.texAlpha == def.texAlpha && fromRegs.sampler == def.sampler);
    CHECK(fromRegs.blend == def.blend && fromRegs.alphaTest == def.alphaTest && fromRegs.alphaRef == def.alphaRef);
    CHECK(fromRegs.alphaFail == def.alphaFail && fromRegs.lod == def.lod);
    // additive (ALPHA 0x48: Cs As + Cd)
    TranslateMaterial2D(0, 0x60, 5, 0x48, 0x3000d, true, 1, &fromRegs);
    CHECK(fromRegs.blend.src == BlendFactor::SrcAlpha && fromRegs.blend.dst == BlendFactor::One);
}

static void SceneReadVisibility() {
    DisplayList list;
    DrawState heat;
    heat.texture = kSceneColour;
    heat.wide = true;
    const uint16_t tri[] = {0, 1, 2};
    auto skip = [&] { return gxm::OutsideSceneReads(list, list.sceneCopyAt(), 960, 544); };
    CHECK(!skip());
    Vertex outside[] = {{-200, 100}, {-200, 110}, {-300, 100}};
    outside[2].w = 2;
    list.addIndexed(heat, outside, 3, tri, 3);
    CHECK(skip());
    list.split = true;
    CHECK(!skip());
    list.split = false;
    // A second hidden emitter across the screen is still invisible.
    Vertex right[] = {{900, 100}, {900, 110}, {950, 120}};
    list.addIndexed(heat, right, 3, tri, 3);
    CHECK(skip());
    // All three vertices outside, but the triangle crosses the view.
    right[2].x = -200;
    list.addIndexed(heat, right, 3, tri, 3);
    CHECK(!skip());
    list.clear();
    // Perspective and the widened projection both matter at the edge.
    outside[2].x = -100;
    list.addIndexed(heat, outside, 3, tri, 3);
    CHECK(!skip());
}

static void DrawViewMapping() {
    CHECK(gxm::WorldTileInset(0, 12, true) == 0);
    CHECK(gxm::WorldTileInset(1, 12, true) == 32);
    CHECK(gxm::WorldTileInset(11, 12, true) == 32);
    CHECK(gxm::WorldTileInset(11, 12, false) == 0);
    CHECK(gxm::WorldTileInset(12, 12, true) == 0);
    CHECK(gxm::WorldTileInset(1, 0, true) == 0);
    CHECK(gxm::HalfBloomRows(272, true) == 256);
    CHECK(gxm::HalfBloomRows(272, false) == 272);
    CHECK(gxm::HalfBloomRows(544, true) == 544);
    CHECK(gxm::HalfBloomRows(204, true) == 204);
    DisplayList borders;
    auto clip = [&](size_t copy, bool bloom = true) {
        return gxm::ClippedWorldEnd(borders, 960, 544, copy, 1, bloom);
    };
    const Vertex quad[2]{};
    auto fill = [&](DisplayList& list) { list.add({}, PrimType::Sprites, quad, 2); };
    fill(borders);
    borders.deferWorld(fill);
    fill(borders);
    CHECK(!clip(2));
    borders.cinematicBorders = 1;
    borders.finishWorld();
    CHECK(borders.draws().size() == 3 && clip(3, false) == 2);
    CHECK(!clip(0));
    CHECK(!gxm::ClippedWorldEnd(borders, 720, 408, 3, 1, false));
    borders.split = true;
    CHECK(!clip(3));
    borders.clear();
    fill(borders);
    borders.addEffect(PcBloomPasses({}));
    fill(borders);
    CHECK(!clip(3));
    borders.cinematicBorders = 2;
    CHECK(clip(3) == 1 && !clip(3, false) && !clip(0));
    borders.addEffect(PcFowPasses({}));
    CHECK(!clip(4));
    gxm::DrawView cached;
    DrawState s;
    Viewport screen{0, 0, 960, 544};
    cached.update(screen, s, 0);
    CHECK(cached.left == 117 && cached.right == 843 && cached.top == 0 && cached.bottom == 544);
    const auto original = cached.mapping;
    const auto layout = ComputeFrameLayout(960, 544);
    const float sx = 2 * layout.scaleX / 960, sy = -2 * layout.scaleY / 544;
    CHECK(original[0] == sx && original[1] == sy && original[2] == -319.5f * sx && original[3] == -223.5f * sy);
    s.wide = true;
    cached.update(screen, s, 0);
    CHECK(cached.left == 0 && cached.right == 960 && cached.mapping == original);
    s.scissor = {10, 19, 20, 39};
    cached.update(screen, s, 0);
    CHECK(cached.left == 129 && cached.right == 140 && cached.top == 24 && cached.bottom == 49);
    s.anchor = Anchor::Right;
    cached.update(screen, s, 0);
    CHECK(cached.mapping[2] == (AnchorOffsetX(layout, Anchor::Right) - 319.5f) * sx);
    CHECK(cached.left == 246 && cached.right == 257);
    cached.update(screen, s, 4.f / 3);
    CHECK(cached.mapping == original && cached.left == 129 && cached.right == 140);

    // A changed viewport origin affects the GXM binding only. A change
    // of size also changes the view-local scale and scissor.
    s = {};
    cached.update({0, 0, 480, 544}, s, 0);
    CHECK(cached.left == 0 && cached.right == 480 && cached.top == 92 && cached.bottom == 452);
    const auto split = cached.mapping;
    cached.update({480, 0, 480, 544}, s, 0);
    CHECK(cached.mapping == split && cached.left == 0 && cached.bottom == 452);
    cached.update({0, 0, 480, 272}, s, 0);
    CHECK(cached.top == 0 && cached.bottom == 272 && cached.mapping != split);
    SetOutputAspect(4.0 / 3);
    cached = {};
    s.wide = true;
    cached.update({0, 0, 480, 272}, s, 0);
    CHECK(cached.left == 59 && cached.right == 421);
    SetOutputAspect(0);
}

static void Layout() {
    auto right = SplitViewport(5120, 1440, SplitLayout::Automatic, true);
    CHECK(right.x == 2560 && right.width == 2560 && right.y == 0 && right.height == 1440);
    CHECK(near(ComputeFrameLayout(right.width, right.height).hExtend, 4.f / 3));
    auto bottom = SplitViewport(1920, 1080, SplitLayout::Automatic, true);
    CHECK(bottom.y == 540 && bottom.height == 540 && bottom.width == 1920);
    CHECK(SplitViewport(2100, 900, SplitLayout::Automatic, false).width == 1050);
    CHECK(SplitViewport(1921, 1080, SplitLayout::SideBySide, true).width == 961);
    CHECK(SplitViewport(5120, 1441, SplitLayout::TopBottom, true).height == 721);
    FrameLayout l = ComputeFrameLayout(1920, 1080);
    CHECK(near(l.rectW, 1440) && near(l.rectX, 240) && near(l.rectH, 1080) && near(l.hExtend, 1.3333f));
    float x, y;
    FrameToOutput(l, 0, 0, &x, &y);
    CHECK(near(x, 240) && near(y, 0));
    FrameToOutput(l, 640, 448, &x, &y);
    CHECK(near(x, 1680) && near(y, 1080));
    CHECK(near(AnchorOffsetX(l, Anchor::Left), -320.0f / 3.0f) && near(AnchorOffsetX(l, Anchor::Right), 320.0f / 3.0f));
    l = ComputeFrameLayout(3840, 1080);  // 32:9
    CHECK(near(l.hExtend, 2.6667f) && near(l.rectX, 1200));
    FrameToOutput(l, AnchorOffsetX(l, Anchor::Left), 0, &x, &y);
    CHECK(near(x, 0, 0.01f));
    CHECK(near(AnchorOffsetX(l, Anchor::Left, 4.0f / 3), 0));
    CHECK(near(AnchorOffsetX(l, Anchor::Right, 16.0f / 9), 320.0f / 3));
    CHECK(near(AnchorOffsetX(l, Anchor::Right, 1.6f), 64));
    CHECK(near(AnchorOffsetX(l, Anchor::Centre, 1.6f), 0));
    l = ComputeFrameLayout(1024, 768);  // 4:3: the whole output
    CHECK(near(AnchorOffsetX(l, Anchor::Right, 16.0f / 9), 0));
    CHECK(near(l.rectX, 0) && near(l.rectW, 1024) && near(l.hExtend, 1));
    SetOutputAspect(4.0 / 3);
    l = ComputeFrameLayout(1920, 1080);
    CHECK(near(l.hExtend, 1) && near(l.rectX, 240) && near(l.centreX, 960));
    CHECK(SideBarWidth(l) == 240);
    const auto active = WorldViewport(l);
    const auto native = ComputeFrameLayout(1440, 1080);
    CHECK(active.x == 240 && active.width == native.outW && active.height == native.outH);
    // Output filters sample the 67% FSR source, including its rounded side bars.
    const auto scaled = WorldViewport(ComputeFrameLayout(1920 * 67 / 100, 1080 * 67 / 100));
    CHECK(scaled.x == 161 && scaled.y == 0 && scaled.width == 964 && scaled.height == 723);
    // Rounding at 67% and scaling back would put the first visible column at 321.
    const auto qhd = WorldViewport(ComputeFrameLayout(2560, 1440));
    const auto low = WorldViewport(ComputeFrameLayout(2560 * 67 / 100, 1440 * 67 / 100));
    CHECK(qhd.x == 320 && qhd.width == 1920);
    CHECK(low.x == 215 && low.width == 1285);
    CHECK(l.scaleX == native.scaleX && l.scaleY == native.scaleY);
    CHECK(native.rectY == 0 && native.rectX == 0);
    l.centreX += 1920;  // effect coordinates of a second side-by-side view
    CHECK(SideBarWidth(l) == 240);
    CHECK(WorldViewport(l).x == 1920 + active.x && WorldViewport(l).width == active.width);
    const auto odd = WorldViewport(ComputeFrameLayout(1919, 1080));
    CHECK(odd.x == 240 && odd.width == 1439 && 2 * odd.x + odd.width == 1919);
    SetOutputAspect(16.0 / 9);
    CHECK(SideBarWidth(ComputeFrameLayout(3840, 1080)) == 960);
    l = ComputeFrameLayout(1024, 768);
    CHECK(near(l.rectH, 576) && near(l.rectY, 96) && near(l.hExtend, 4.f / 3));
    CHECK(SideBarWidth(l) == 0);
    auto world = WorldViewport(l);
    CHECK(world.x == 0 && world.width == 1024 && world.y == 96 && world.height == 576);
    SetOutputAspect(0);
    CHECK(SideBarWidth(ComputeFrameLayout(3840, 1080)) == 0);
    l = ComputeFrameLayout(1440, 1081);
    world = WorldViewport(l);
    CHECK(world.y == 1 && world.height == 1080);
    l.centreY += 1081;
    world = WorldViewport(l);
    CHECK(world.y == 1082 && world.height == 1080);
    l = ComputeFrameLayout(1080, 1920);  // tall: letter-box
    CHECK(near(l.rectW, 1080) && near(l.rectH, 810) && near(l.rectY, 555));
}

static void Submission() {
    Display display;
    DisplayList submitted;
    auto& worker = helpers()[0];
    for (unsigned i = 1; i <= 32; ++i) {
        display.BeginFrame();
        DrawState state;
        state.texture = i;
        Vertex vertices[3]{};
        display.list().add(state, PrimType::Triangles, vertices, 3);
        // A direct prefix, two deferred banks separated by a skinned
        // draw, and a direct suffix. Only the list owns the banks at
        // handoff. Reallocation before handoff must not break indices.
        auto& list = display.list();
        MeshUniforms direct{};
        direct.material[0] = 9;
        CHECK(list.addMeshUniforms(direct) == 0);
        auto a = std::make_shared<DisplayList::UniformBank>(1);
        a->front().material[0] = float(i);
        CHECK(list.addBatchUniforms(a, 0, 2, 3, {}) == 1);
        a->resize(64);
        auto b = std::make_shared<DisplayList::UniformBank>(2);
        b->back().mode[0] = kMeshDual;
        const float bone[1][16] = {{3}};
        list.addBones(bone, 1);
        list.addMesh(state, {1, 2, 0, 3}, direct, bone, 1);
        CHECK(list.addBatchUniforms(b, 1, 1, 7, {}) == 3);
        CHECK(list.addMeshUniforms(direct) == 4);
        CHECK(list.uniformCount() == 5 && a.use_count() == 2 && b.use_count() == 2);
        a.reset();
        b.reset();
        display.EndFrame(FrameOutput::Direct);
        const auto* storage = display.shown().vertices().data();
        display.takeShown(submitted);
        CHECK(submitted.vertices().data() == storage && submitted.output() == FrameOutput::Direct);
        CHECK(display.shownSerial() == i * 3 - 2 && display.shown().draws().empty());
        struct Read { const DisplayList* list; TextureId id; } result{&submitted, 0};
        worker.start([](void* data) {
            auto& r = *static_cast<Read*>(data);
            MeshUniforms stream[6]{};
            DisplayList::MeshBinding bindings[5];
            stream[5].mode[0] = -9;
            r.list->writeMeshStream(stream, bindings);
            auto layer = bindings[1];
            layer.mode[1] = 1;
            MeshUniforms extra;
            layer.write(extra);
            if (extra.mode[1] != 1 || extra.lights[2] != 3 || stream[5].mode[0] != -9) return;
            extra.mode[1] = 2;
            if (std::memcmp(&extra, &stream[1], sizeof extra)) return;
            const auto& u = r.list->meshUniforms();
            if (u.size() == 5 && !std::memcmp(stream, u.data(), 5 * sizeof(MeshUniforms)) && u[0].material[0] == 9 && u[1].mode[1] == 2 && u[1].lights[2] == 3 &&
                u[1].material[0] == float(r.list->draws().at(0).state.texture) &&
                r.list->draws().at(1).mesh.uniform == 2 && u[2].mode[3] == 1 &&
                u[3].mode[0] == kMeshDual && u[3].mode[1] == 1 && u[3].lights[2] == 7 && u[4].material[0] == 9)
                r.id = r.list->draws().at(0).state.texture;
        }, &result);
        // Even a completed helper still belongs to its producer until collected.
        const bool owned = worker.outstanding();
        for (unsigned j = 0; j < 2; ++j) {
            display.BeginFrame();
            state.texture = 99;
            display.list().add(state, PrimType::Triangles, vertices, 3);
            display.EndFrame();
        }
        display.trim();
        std::array<unsigned, 3> visited{};
        parallel(3, [&](unsigned lane) { ++visited[lane]; });
        CHECK(visited[0] == 1 && visited[1] == 1 && visited[2] == 1);
        CHECK(worker.outstanding() == owned);
        if (!worker.poll()) worker.wait();
        CHECK(!worker.outstanding() && worker.poll() && result.id == i);
        CHECK(submitted.draws()[0].state.texture == i);
    }
}

// Simulate both owners of the short-job lane. Hold one job open until
// the other caller has finished all its partitions inline.
static void SharedWorker() {
    for (bool recorderFirst : {true, false}) {
        std::atomic<bool> ready{false}, done{false};
        std::array<std::thread::id, 3> first{}, second{};
        auto owner = std::thread([&] {
            parallel(recorderFirst ? 2 : 3, [&](unsigned lane) {
                first[lane] = std::this_thread::get_id();
                if (!lane) {
                    ready.store(true);
                    while (!done.load()) std::this_thread::yield();
                }
            }, recorderFirst);
        });
        while (!ready.load()) std::this_thread::yield();
        const unsigned n = recorderFirst ? 3 : 2;
        parallel(n, [&](unsigned lane) { second[lane] = std::this_thread::get_id(); }, !recorderFirst);
        done.store(true);
        owner.join();
        for (unsigned i = 0; i < n; ++i) CHECK(second[i] == std::this_thread::get_id());
        CHECK(first[0] != first[recorderFirst ? 1 : 2]);
        // The next caller must be able to borrow the helper again.
        parallel(n, [&](unsigned lane) { second[lane] = std::this_thread::get_id(); }, !recorderFirst);
        CHECK(second[n - 1] == first[recorderFirst ? 1 : 2]);
    }
}

// Reuse a retired ring across changing camera, selectors, direct
// draws, bank replacements and shorter frames. Compare every byte
// with an independent full gather, including across the lane split.
static void RetainedUniforms() {
    using Bank = DisplayList::UniformBank;
    std::vector<MeshUniforms> rows(513);
    std::vector<DisplayList::MeshBinding> bindings(rows.size());
    std::vector<uint64_t> revisions;
    for (unsigned frame = 0; frame < 6; ++frame) {
        DisplayList list;
        auto bank = std::make_shared<Bank>();
        const unsigned count = frame == 3 ? 256 : 513;
        revisions.resize(count);
        for (unsigned i = 0; i < count; ++i) {
            MeshUniforms u{};
            u.modelView[3][0] = float(frame + i);
            u.proj[2][2] = float(frame);
            u.frame[3] = float(frame + 1);
            u.mode[3] = int(frame + 2);
            u.lights[3] = int(frame + 3);
            const bool direct = frame == 2 && (i < 20 || i % 7 == 0);
            const bool change = direct || i % 11 == 0;
            const unsigned value = i + (change ? 1000 * frame : 0);
            u.ambient[0] = float(value);
            u.texMatrix2[2][3] = float(value + 1);
            if (direct) list.addMeshUniforms(u);
            else {
                const uint64_t revision = i % 5 ? uint64_t(value + 1) << 32 : 0;
                list.addBatchUniforms(bank, uint32_t(bank->size()), int(frame % 3), frame, {}, revision);
                bank->push_back(u);
            }
        }
        list.writeMeshStream(rows.data(), bindings.data(), revisions.data());
        CHECK(!std::memcmp(rows.data(), list.meshUniforms().data(), count * sizeof(MeshUniforms)));
        for (unsigned i = 0; i < count; ++i) {
            const bool direct = frame == 2 && (i < 20 || i % 7 == 0);
            CHECK(bool(revisions[i]) == (!direct && i % 5 != 0));
        }
        if (count < rows.size()) std::fill(rows.begin() + count, rows.end(), MeshUniforms{});
    }
}

static void UniformStream() {
    // Let the midpoint fall in the direct prefix, on a deferred row
    // and between direct rows in the tail, with uneven partition sizes.
    for (unsigned count : {0u, 255u, 256u, 257u, 515u}) {
        for (unsigned prefix : {0u, 1u, 90u, 200u, count}) {
            DisplayList list;
            auto a = std::make_shared<DisplayList::UniformBank>();
            auto b = std::make_shared<DisplayList::UniformBank>();
            for (unsigned i = 0; i < count; ++i) {
                MeshUniforms u{};
                u.modelView[2][0] = float(i);
                for (int j = 0; j < 4; ++j) {
                    u.mode[j] = int(i) * 4 + j;
                    u.lights[j] = -1 - u.mode[j];
                }
                if (i < prefix || i % 3) {
                    list.addMeshUniforms(u);
                } else {
                    auto& bank = i % 2 ? a : b;
                    bank->push_back(u);
                    list.addBatchUniforms(bank, uint32_t(bank->size() - 1), int(i % 5), i % 17, {});
                }
            }
            std::vector<MeshUniforms> rows(count + 1);
            rows[count].mode[0] = -1;
            std::vector<DisplayList::MeshBinding> bindings(count);
            list.writeMeshStream(rows.data(), bindings.data());
            for (unsigned i = 0; i < count; ++i) {
                MeshUniforms copy;
                bindings[i].write(copy);
                CHECK(!std::memcmp(&copy, &rows[i], sizeof copy));
                CHECK(copy.modelView[2][0] == float(i));
                list.meshBinding(i).write(copy);
                CHECK(!std::memcmp(&copy, &rows[i], sizeof copy));
            }
            CHECK(rows[count].mode[0] == -1);
            const auto& expected = list.meshUniforms();
            CHECK(expected.size() == count &&
                  (!count || !std::memcmp(rows.data(), expected.data(), count * sizeof(MeshUniforms))));
        }
    }
}

static void List() {
    DisplayList list;
    DrawState s = Display::defaults();
    s.gouraud = false;
    Vertex v[4];
    for (int i = 0; i < 4; ++i) v[i].x = float(i), v[i].r = uint8_t(i * 10);
    list.beginSplit(SplitLayout::Automatic);
    list.add(s, PrimType::Triangles, v, 3);
    list.secondView();
    list.add(s, PrimType::Triangles, v, 3);
    list.endSplit();
    list.add(s, PrimType::Triangles, v, 3);
    CHECK(list.draws().size() == 3 && list.secondStart == 1 && list.overlayStart == 2);
    list.clear();
    CHECK(!list.split && list.secondStart == size_t(-1) && list.overlayStart == size_t(-1));
    list.add(s, PrimType::TriangleStrip, v, 4);  // strip: 2 triangles
    CHECK(list.draws().size() == 1 && list.draws()[0].count == 6);
    // flat shading: every vertex takes the last vertex's colour
    CHECK(list.vertices()[0].r == 20 && list.vertices()[3].r == 30);
    s.gouraud = true;
    list.add(s, PrimType::TriangleFan, v, 4);  // fan, Gouraud: a new draw (the state differs)
    CHECK(list.draws().size() == 2 && list.vertices()[6].r == 0 && list.vertices()[7].r == 10);
    list.add(s, PrimType::Triangles, v, 3);  // same state: merged
    CHECK(list.draws().size() == 2 && list.draws()[1].count == 9);
    Vertex sp[2];
    sp[0].x = 10, sp[0].y = 20, sp[0].s = 0, sp[0].r = 1;
    sp[1].x = 30, sp[1].y = 40, sp[1].s = 1, sp[1].r = 2;
    list.add(s, PrimType::Sprites, sp, 2);  // same state again: appended to the draw
    CHECK(list.draws().back().count == 15);
    const Vertex* q = &list.vertices()[list.vertices().size() - 6];
    CHECK(q[1].x == 30 && q[1].y == 20 && q[1].s == 1 && q[0].r == 2);
    list.add(s, PrimType::Lines, v, 4);  // lines
    CHECK(list.draws().back().topology == Topology::Lines && list.draws().back().count == 4);

    // mesh draws: their own parameters each, bone matrices shared through addBones
    MeshDrawRef ref;
    ref.geometry = 3, ref.colours = 4, ref.indexCount = 6;
    MeshUniforms u{};
    u.mode[0] = kMeshDual;
    const float bones[2][16] = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, {2}};
    list.addMesh(s, ref, u, bones, 2);
    CHECK(list.draws().back().kind == DrawKind::Mesh && list.draws().back().mesh.uniform == 0);
    CHECK(list.meshUniforms()[0].mode[3] == 0 && list.boneMatrices().size() == 32 && list.boneMatrices()[16] == 2);
    u.mode[3] = list.addBones(bones, 2);
    CHECK(u.mode[3] == 2);
    list.addMesh(s, ref, u);
    list.addMesh(s, ref, u);
    CHECK(list.meshUniforms().size() == 3 && list.meshUniforms()[2].mode[3] == 2 && list.boneMatrices().size() == 64);
    ref.indexCount = 0;
    list.addMesh(s, ref, u);  // nothing to draw
    CHECK(list.meshUniforms().size() == 3);
    DisplayList runs;
    runs.addMeshUniforms(u);
    ref.indexCount = 6;
    runs.addMeshDraw({}, ref);
    ref.firstIndex = 6;
    runs.addMeshDraw({}, ref);
    CHECK(runs.draws().size() == 1 && runs.draws()[0].mesh.indexCount == 12);
    runs.secondView();
    ref.firstIndex = 12;
    runs.addMeshDraw({}, ref);
    CHECK(runs.draws().size() == 2);
    DrawState twoPass;
    twoPass.alphaTest = CompareOp::Less;
    twoPass.alphaFail = AlphaFail::DepthOnly;
    twoPass.depthWrite = true;
    runs.addMeshDraw(twoPass, ref);
    ref.firstIndex += 6;
    runs.addMeshDraw(twoPass, ref);
    CHECK(runs.draws().size() == 4);
    // Half a triangle at a mesh's end never gets into the list, alone or behind a draw that it goes on from
    for (uint32_t n = 0; n < 9; ++n) {
        const uint32_t whole = n - n % 3;
        MeshDrawRef cut = ref;
        cut.firstIndex = 0, cut.indexCount = n;
        DisplayList alone, behind;
        alone.addMeshUniforms(u), behind.addMeshUniforms(u);
        alone.addMeshDraw({}, cut);
        alone.addMesh({}, cut, u);
        CHECK(alone.draws().size() == (whole ? 2 : 0));
        for (const Draw& d : alone.draws()) CHECK(d.mesh.indexCount == whole);
        cut.indexCount = 9;
        behind.addMeshDraw({}, cut);
        cut.firstIndex = 9, cut.indexCount = n;
        behind.addMeshDraw({}, cut);
        CHECK(behind.draws().size() == 1 && behind.draws()[0].mesh.indexCount == 9 + whole);
    }
    // Objects with meshes of their own keep their draws, also beside each other in the same buffers
    const MeshPart parts[] = {{7, 8, 0, 6}, {9, 8, 0, 6}, {7, 8, 6, 6}};
    MeshDrawRef own;
    own.geometry = 7, own.colours = 8, own.indexCount = 12, own.objects = 2;
    own.parts = runs.addMeshParts({parts, 2});
    CHECK(own.parts == 1);
    runs.addMeshDraw({}, own);
    own.parts = runs.addMeshParts({parts + 1, 2});
    CHECK(own.parts == 3 && runs.meshParts().size() == 4 && runs.meshParts()[3].firstIndex == 6);
    own.firstIndex = 12;
    runs.addMeshDraw({}, own);
    CHECK(runs.draws().size() == 6 && runs.draws()[4].mesh.parts == 1 && runs.draws()[5].mesh.parts == 3);
    runs.clear();
    CHECK(runs.meshParts().empty());
    {
        // extendMeshDraw: the same whole mesh for consecutive uniform rows joins one draw of the repeated copies
        DisplayList rep;
        MeshDrawRef one;
        one.geometry = 7, one.colours = 8, one.indexCount = 6;
        DrawState blended;
        blended.blend.enable = true;
        blended.blend.src = BlendFactor::SrcAlpha;
        blended.blend.dst = BlendFactor::OneMinusSrcAlpha;
        blended.alphaTest = CompareOp::Greater;
        one.uniform = rep.addMeshUniforms(u);
        CHECK(!rep.extendMeshDraw(blended, one, 17, 18, 4));  // nothing before it
        CHECK(!rep.joinsLast(blended, one, 0, 0, 4));
        rep.addMeshDraw(blended, one);
        for (int k = 0; k < 4; ++k) {
            one.uniform = rep.addMeshUniforms(u);
            // asked before the copies exist, then with them: the first joins the single mesh, the others the run
            CHECK(rep.joinsLast(blended, one, k ? 17 : 0, k ? 18 : 0, 4) == (k < 3));
            CHECK(!rep.extendMeshDraw(blended, one, 0, 0, 4));  // no copies, no joined draw
            if (!rep.extendMeshDraw(blended, one, 17, 18, 4)) rep.addMeshDraw(blended, one);
        }
        CHECK(rep.draws().size() == 2);
        const auto& run = rep.draws()[0].mesh;
        CHECK(run.geometry == 17 && run.colours == 18 && run.objects == 4 && run.indexCount == 24 && !run.firstIndex);
        CHECK(rep.draws()[1].mesh.geometry == 7 && rep.draws()[1].mesh.uniform == 4);
        // another state, a gap in the rows, part of the mesh or a second alpha-test pass: separate draws
        one.uniform = rep.addMeshUniforms(u);
        auto other = blended;
        other.alphaRef = 5;
        CHECK(!rep.extendMeshDraw(other, one, 17, 18, 4));
        rep.addMeshUniforms(u);
        one.uniform = rep.addMeshUniforms(u);
        CHECK(!rep.extendMeshDraw(blended, one, 17, 18, 4));
        one.uniform = 5;
        auto part = one;
        part.firstIndex = 3, part.indexCount = 3;
        CHECK(!rep.extendMeshDraw(blended, part, 17, 18, 4));
        DisplayList passes;
        one.uniform = passes.addMeshUniforms(u);
        passes.addMeshDraw(twoPass, one);
        one.uniform = passes.addMeshUniforms(u);
        CHECK(!passes.extendMeshDraw(twoPass, one, 17, 18, 4) && passes.draws().size() == 1);
        // never across a view boundary
        DisplayList views;
        one.uniform = views.addMeshUniforms(u);
        views.addMeshDraw(blended, one);
        views.secondView();
        one.uniform = views.addMeshUniforms(u);
        CHECK(!views.extendMeshDraw(blended, one, 17, 18, 4));
    }
    DisplayList old, now;
    MeshUniforms oldPose{}, newPose{}, out[2]{};
    oldPose.modelView[3][0] = 10;
    newPose.modelView[3][0] = 14;
    const PoseId pose{5, 2, 3, 4, 1};
    old.addBones(bones, 1);
    old.addMeshUniforms(oldPose, pose);
    now.addBones(bones + 1, 1);
    now.addMeshUniforms(newPose, pose);
    now.addMeshUniforms(newPose, {5, 4, 3, 4, 1});
    float palette[16]{};
    now.writePose(out, palette, &old, 0.25f);
    CHECK(out[0].modelView[3][0] == 11 && palette[0] == 1.25f && out[1].modelView[3][0] == 14);
    now.writePose(out, palette, &old, 1);
    CHECK(out[0].modelView[3][0] == 14 && palette[0] == 2);
    old.addMeshUniforms(oldPose, pose);
    now.writePose(out, palette, &old, .5f);
    CHECK(out[0].modelView[3][0] == 12 && palette[0] == 1.5f);  // another run of the same palette
    oldPose.mode[3] = old.addBones(bones + 1, 1);
    old.addMeshUniforms(oldPose, pose);
    now.writePose(out, palette, &old, .5f);
    CHECK(out[0].modelView[3][0] == 14 && palette[0] == 2);  // ambiguous palettes
    oldPose.mode[3] = 0;
    // Interpolation can be the first reader of both views.
    old.clear();
    now.clear();
    old.addBatchUniforms(std::make_shared<DisplayList::UniformBank>(1, oldPose), 0, 1, 0, pose);
    now.addBatchUniforms(std::make_shared<DisplayList::UniformBank>(1, newPose), 0, 1, 0, pose);
    now.writePose(out, palette, &old, .25f);
    CHECK(out[0].mode[1] == 1 && out[0].modelView[3][0] == 11);
    DisplayList passes;
    DrawState stencil;
    Vertex face[3]{};
    stencil.stencil = StencilMode::Increment;
    passes.add(stencil, PrimType::Triangles, face, 3);
    stencil.stencil = StencilMode::Decrement;
    passes.add(stencil, PrimType::Triangles, face, 3);
    CHECK(passes.draws().size() == 2 && passes.vertices().size() == 3 && passes.draws()[1].first == 0);
    stencil.stencil = StencilMode::Increment;
    passes.add(stencil, PrimType::Triangles, face, 3);
    face[0].z = 1;
    stencil.stencil = StencilMode::Decrement;
    passes.add(stencil, PrimType::Triangles, face, 3);
    CHECK(passes.vertices().size() == 9 && passes.draws()[3].first == 6);
    // indexed triangles: their own vertex and index ranges, never merged, the second pass on the same ranges
    Vertex quad[4]{};
    const uint16_t quadIndices[] = {0, 1, 2, 2, 1, 3, 0};
    stencil.stencil = StencilMode::Increment;
    DisplayList joined;
    CHECK(!joined.extendIndexed(quad, quadIndices));
    joined.addIndexed(stencil, quad, 4, quadIndices, 6);
    CHECK(!joined.extendIndexed(quad, quadIndices));
    CHECK(joined.extendIndexed(quad, std::span(quadIndices).first(6)));
    CHECK(joined.vertices().size() == 8 && joined.indices().size() == 12 && joined.draws().size() == 1);
    for (unsigned i = 0; i < 6; ++i) CHECK(joined.indices()[6 + i] == quadIndices[i] + 4);
    passes.addIndexed(stencil, quad, 4, quadIndices, 7);
    stencil.stencil = StencilMode::Decrement;
    passes.repeat(stencil);
    passes.add(stencil, PrimType::Triangles, face, 3);
    CHECK(passes.draws().size() == 7 && passes.indices().size() == 6);
    CHECK(passes.draws()[4].first == 9 && passes.draws()[4].count == 4 && passes.draws()[4].indexCount == 6 &&
          passes.draws()[5].firstIndex == 0 && passes.draws()[5].indexCount == 6 &&
          passes.draws()[5].state.stencil == StencilMode::Decrement && passes.draws()[6].indexCount == 0);

    MeshStore meshes;
    const MeshBufferId mb = meshes.create(std::vector<uint8_t>(64), 64, {0, 1, 2});
    CHECK(mb == 1 && meshes.get(mb)->indices.size() == 3 && meshes.get(mb)->stride == 64);
    CHECK(meshes.create({}, 4) == 0);
    CHECK(meshes.residentBytes() >= 76);
    meshes.uploaded(mb);
    CHECK(meshes.get(mb) && !meshes.residentBytes());
    meshes.destroy(mb);
    CHECK(!meshes.get(mb) && meshes.takeDestroyed().size() == 1 && meshes.create(std::vector<uint8_t>(4), 4) == mb);

    TextureImage image;
    image.levels = {{0x80ff0020, 0, 0, 0}, {0}};
    CompactTexture indexed;
    indexed.encode(image);
    CHECK(indexed.stride == 1 && indexed.bytes.size() == 8);
    CHECK(indexed.palette[indexed.bytes[0]] == 0x80ff0020 && !indexed.palette[indexed.bytes[4]]);
    image.levels = {{0x80f8f8f8, 8}};
    CompactTexture packed;
    packed.encode(image);
    CHECK(packed.stride == 2 && packed.bytes == std::vector<uint8_t>({255, 255, 1, 0}));
    image.levels = {{0x80808081}};
    CompactTexture direct;
    direct.encode(image);
    CHECK(direct.stride == 4 && direct.bytes.empty());
    {  // the RGBA a compact texture stands for (vk_gs on tile GPUs): exactly the encoded texels
        TextureImage round;
        round.width = round.height = 2;
        round.levels = {{0x80ff0020, 0x00102030, 0x80ff0020, 7}, {0x00102030}};
        CompactTexture c;
        c.encode(round);
        CHECK(c.stride == 1 && ExpandCompact(c, 2, 2, 2) == std::vector<uint32_t>({0x80ff0020, 0x00102030, 0x80ff0020, 7, 0x00102030}));
        round.levels = {{0x80f8f8f8, 8, 0x00000800, 0x80081018}, {8}};
        c.encode(round);
        CHECK(c.stride == 2 && ExpandCompact(c, 2, 2, 2) == std::vector<uint32_t>({0x80f8f8f8, 8, 0x00000800, 0x80081018, 8}));
        CHECK(ExpandCompact(direct, 1, 1, 1).empty());
        CHECK(CompactTexels(c, 2, 2, 2) == 5 && CompactTexels(c, 2, 2, 1) == 4 && CompactTexels(direct, 1, 1, 1) == 0);
        std::vector<uint32_t> direct4(6, 77);  // into the caller's memory, nothing past the end
        ExpandCompact(c, 2, 2, 2, direct4.data());
        CHECK(direct4 == std::vector<uint32_t>({0x80f8f8f8, 8, 0x00000800, 0x80081018, 8, 77}));
        c.bytes.resize(6);
        CHECK(CompactTexels(c, 2, 2, 2) == 0 && ExpandCompact(c, 2, 2, 2).empty());
    }
    {
        // Stress linear probing and wraparound with 256 distinct colours
        // sharing the final hash slot. The last valid palette index is 255.
        TextureImage collisions;
        collisions.levels.resize(2);
        for (uint32_t c = 0; collisions.levels[0].size() < 256; ++c)
            if ((c * 0x9e3779b1u) >> 23 == 511) collisions.levels[0].push_back(c);
        auto& mip = collisions.levels[1];
        for (int i = 255; i >= 0; --i) mip.push_back(collisions.levels[0][i]);
        CompactTexture c;
        c.encode(collisions);
        CHECK(c.stride == 1 && c.palette == collisions.levels[0] && c.bytes.size() == 512);
        for (size_t i = 0; i < c.bytes.size(); ++i)
            CHECK(c.bytes[i] == (i < 256 ? i : 511 - i));
        mip.push_back(1);
        c.encode(collisions);
        CHECK(c.stride == 4 && c.palette.empty() && c.bytes.empty());
        collisions.levels.assign(1, {});
        for (unsigned i = 0; i <= 256; ++i) collisions.levels[0].push_back((i % 32) * 8 + (i / 32) * 2048);
        c.encode(collisions);
        CHECK(c.stride == 2 && c.palette.empty() && ExpandCompact(c, 257, 1, 1) == collisions.levels[0]);
    }
    for (unsigned w : {1u, 5u, 8u, 17u, 176u}) {
        const unsigned stride = (w + 7) & ~7u;
        std::vector<uint32_t> pixels(w * 3, 0x80000000u), copy(stride * 3 + 1, ~0u);
        pixels.back() = 0x7fffffffu;
        CHECK(gxm::CopyDynamic(copy.data(), pixels.data(), w, 3) == 127);
        for (unsigned i = 0; i < stride * 3; ++i)
            CHECK(copy[i] == (i % stride < w ? pixels[i / stride * w + i % stride] : 0u));
        CHECK(copy.back() == ~0u);
    }
    // Independent Morton address check for narrow mip tails, rectangular
    // textures on either axis and the two nibbles of paletted texels.
    for (unsigned bits : {4u, 8u, 16u, 32u}) {
        for (unsigned w = 1; w <= 128; w *= 2) for (unsigned h = 1; h <= 128; h *= 2) {
            const unsigned row = ((w + 7) & ~7u) * bits / 8;
            std::vector<uint8_t> input(row * h);
            uint32_t seed = 123;
            for (auto& byte : input) {
                seed = seed * 1664525u + 1013904223u;
                byte = uint8_t(seed >> 24);
            }
            std::vector<uint8_t> expected((w * h * bits + 7) / 8 + 1);
            expected.back() = 0xab;
            auto actual = expected;
            gxm::SwizzleLevel(input.data(), actual.data(), w, h, bits);
            for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
                unsigned at = 0, next = 1;
                for (unsigned mask = 1; mask < std::max(w, h); mask *= 2) {
                    if (mask < h) { if (y & mask) at |= next; next *= 2; }
                    if (mask < w) { if (x & mask) at |= next; next *= 2; }
                }
                const auto* pixel = input.data() + y * row + x * bits / 8;
                if (bits == 4) expected[at / 2] |= ((*pixel >> (x % 2 * 4)) & 15) << (at % 2 * 4);
                else std::memcpy(expected.data() + at * (bits / 8), pixel, bits / 8);
            }
            CHECK(actual == expected);
        }
    }
    gxm::LinearTexture surface;
    image.width = 5;
    image.height = 2;
    image.levels = {{1, 2, 3, 1, 3, 2, 3, 2, 1, 2}, {3, 2}};
    CHECK(surface.pack(image));
    CHECK(surface.bits == 4 && surface.offset == 64 && surface.bytes.size() == 76);
    CHECK(surface.bytes[64] == 0x10 && surface.bytes[65] == 2 && surface.bytes[66] == 2 && !surface.bytes[67]);
    CHECK(surface.bytes[68] == 0x21 && surface.bytes[72] == 0x12);
    std::vector<uint8_t> padded;
    CHECK(gxm::PadLinearMips(surface, 5, 2, 2, padded) && padded == surface.bytes);
    {
        // The Vita menu logo is 320 square after the two large levels
        // are dropped. Its first mip starts beyond the entire packed file.
        PreparedTexture logo;
        logo.bits = 32;
        for (unsigned side = 320; side; side /= 2)
            logo.bytes.insert(logo.bytes.end(), ((side + 7) & ~7u) * side * 4, uint8_t(side));
        CHECK(logo.bytes.size() < 0x100000);
        CHECK(gxm::PadLinearMips(logo, 320, 320, 9, padded));
        CHECK(padded.size() > 0x150000 && padded[320 * 320 * 4 - 1] == 64 &&
              padded[320 * 320 * 4] == 0 && padded[0x100000] == 160 &&
              padded[0x140000] == 80 && padded[0x150000] == 40);
        logo.bytes.pop_back();
        CHECK(!gxm::PadLinearMips(logo, 320, 320, 9, padded));
    }
    image.width = 17;
    image.levels = {std::vector<uint32_t>(34)};
    for (unsigned i = 0; i < 34; ++i) image.levels[0][i] = 1 + i % 17;
    CHECK(surface.pack(image));
    CHECK(surface.bits == 8 && surface.offset == 1024 && surface.bytes.size() == 1072);
    CHECK(surface.bytes[1040] == 16 && surface.bytes[1048] == 0 && surface.bytes[1049] == 1);
    image.width = 1;
    image.levels = {{0x80f8f8f8, 8}};
    CHECK(surface.pack(image) && surface.bits == 16 && surface.bytes.size() == 32);
    CHECK(surface.bytes[0] == 255 && surface.bytes[1] == 255 && surface.bytes[16] == 1);
    image.dynamic = true;
    CHECK(surface.pack(image) && surface.bits == 32 && surface.bytes.size() == 64);
    CHECK(surface.bytes[3] == 128 && surface.bytes[32] == 8);
    image.width = 2;
    CHECK(!surface.pack(image) && surface.bytes.empty());

    TextureStore pending;
    auto pendingId = pending.create(4, 2, {{1, 2, 1, 2, 1, 2, 1, 2}, {2, 1}});
    CHECK(surface.pack(*pending.get(pendingId)));
    auto expectedBytes = surface.bytes;
    pending.finishImport();
    pending.prepareUploads(true);
    CHECK(pending.get(pendingId)->compact && pending.get(pendingId)->levels[0].empty());
    // Another level may finish before first use. Even a change of
    // mip packing policy must preserve the only copy of both levels.
    const auto pendingData = pending.get(pendingId)->compact;
    for (bool allow : {true, false}) {
        pending.finishImport();
        pending.prepareUploads(allow);
        CHECK(pending.get(pendingId)->compact == pendingData);
        CHECK(surface.pack(*pending.get(pendingId)) && surface.bytes == expectedBytes);
    }


    TextureStore store;
    const TextureId a = store.create(2, 2, {{1, 2, 3, 4}});
    CHECK(a == 1 && store.get(a)->width == 2);
    const TextureId d = store.createDynamic(2, 1);
    const uint64_t v0 = store.get(d)->version;
    const uint32_t px[4] = {7, 8, 0, 0};
    CHECK(store.update(d, px, 4) && store.get(d)->levels[0][1] == 8 && store.get(d)->version > v0);
    CHECK(store.create(2, 2, {{1, 2, 3, 4}}) == a);
    store.destroy(a);
    CHECK(store.get(a) && store.takeDestroyed().empty());
    store.finishImport();
    CHECK(!store.get(a)->compact);
    const auto small = store.create(8, 8, {std::vector<uint32_t>(64, 0x80ffffff)});
    store.prepareUploads(true);
    CHECK(store.get(small)->compact && store.get(small)->levels.front().empty());
    CHECK(!store.get(d)->compact);
    store.uploaded(small);
    CHECK(!store.get(small)->compact);
    store.uploaded(a);
    store.uploaded(d);
    CHECK(store.get(a)->levels.empty() && !store.update(a, px));
    CHECK(store.get(d)->levels.size() == 1 && store.update(d, px));
    store.destroy(a);
    CHECK(store.get(a) == nullptr && store.takeDestroyed().size() == 1 && store.takeDestroyed().empty());
    CHECK(store.create(1, 1, {{0}}) == a);  // id reused
    CHECK(!store.update(99, px));

    Display disp;
    disp.BeginFrame();
    disp.list().add(Display::defaults(), PrimType::Sprites, sp, 2);
    CHECK(disp.shown().draws().empty());
    disp.EndFrame();
    CHECK(disp.shown().draws().size() == 1 && disp.shownSerial() == 1);
}

static void Layer() {
    MMI::LAYER l;
    l.alphaRef = 0;
    MMI::BlendRegs r = MMI::SetRenderBlendState(l, 0);
    CHECK(r.set && r.alpha == 0x44 && r.test == (0xd | 0x18000 | 1u << 17));
    l.flags = MMI::LF_DEST_ALPHA_TEST;
    l.fix = 0.5f;
    r = MMI::SetRenderBlendState(l, 5);
    CHECK(r.alpha == (0x3full << 32 | 0xa8) && (r.test & 0x1c000) == 0x1c000);
    CHECK(MMI::AlphaFromFloat(1.0f) == 0x7f && MMI::AlphaFromFloat(0.0f) == 0);
    CHECK(!MMI::SetRenderBlendState(l, 0x13).set);
    // LAYER::Render: T8 128x128, 1 mip, filter 5, no wrap flags -> CLAMP both, TEX1 MMIN 5 | MMAG
    MMI::TEXTURE t;
    t.type = MMI::TT_T8;
    t.width = t.height = 128;
    t.mips = 1;
    t.blocks = 36;
    static const uint8_t clut[0x400] = {};
    t.clut = clut;
    MMI::FillPS2Fields(t);
    MMI::LAYER ly;
    ly.texture = &t;
    ly.textureCount = 1;
    ly.filter = 5;
    MMI::LayerRegs lr = MMI::LayerRender(ly, 0x2000);
    CHECK(lr.textured && lr.clamp == 5 && lr.tex1 == (0x140 | 0x20));
    const gs::Tex0 t0 = gs::Tex0::decode(lr.tex0);
    CHECK(t0.tbp0 == 0x2000 && t0.tcc && t0.psm == gs::PSMT8);
    ly.flags = MMI::LF_WRAP_U | MMI::LF_WRAP_V | MMI::LF_NO_TEXTURE_ALPHA;
    lr = MMI::LayerRender(ly, 0);
    CHECK(lr.clamp == 0 && !gs::Tex0::decode(lr.tex0).tcc);
}

static void FontLayout() {
    // a synthetic .fnt: 'A' (advance 8, quad 0,0..7,10) and ' ' (advance 4)
    std::vector<uint8_t> f(Font::kFileHeader + 2 * Font::kGlyphSize);
    std::memcpy(f.data(), "FNT2", 4);
    f[4] = 2;
    std::memcpy(f.data() + 8, "test.tga", 8);
    auto glyph = [&](int i, uint8_t ch, uint8_t adv, uint8_t x1, uint8_t y1, float u1) {
        uint8_t* p = f.data() + Font::kFileHeader + i * Font::kGlyphSize;
        p[0] = ch, p[1] = adv, p[4] = x1, p[5] = y1;
        std::memcpy(p + 0x10, &u1, 4);
    };
    glyph(0, 'A', 8, 7, 10, 0.25f);
    glyph(1, ' ', 4, 0, 0, 0.0f);
    Font font;
    CHECK(font.Read(f.data(), f.size(), "x.fnt"));
    CHECK(font.textureName() == "test.tga" && font.glyphCount() == 2);
    CHECK(font.Width("AA A", 4) == 28 && font.Width('A') == 8 && font.Width(0x200) == 0);
    std::vector<Font::Vertex> v;
    font.Draw(v, 100, 50, "A\nA", 3, 0xffaaaaaa);
    CHECK(v.size() == 18);
    CHECK(v[1].x == 107 && v[1].u == 0.25f && v[2].y == 60);
    // after the newline: x back to 100, y + |0 - 10| * 3 / 2 = 15
    CHECK(v[12].x == 100 && v[12].y == 65);
    v.clear();
    font.DrawOutline(v, 0, 0, "A", 1, 1, 2);
    CHECK(v.size() == 30 && v[0].x == -2 && v[0].colour == 2 && v[24].colour == 1);
    // wide text: the low byte of each character (U+0141 draws slot 0x41), unless a glyph source answers it
    const uint16_t wide[2] = {0x141, 0x3042};
    CHECK(font.Width(wide, 1) == 8 && font.Width(0x141) == 0);
    struct Source : Font::WideGlyphs {
        Font::Glyph g;
        const Font::Glyph* Find(uint32_t ch) override { return ch == 0x3042 ? &g : nullptr; }
    } source;
    source.g.advance = 12, source.g.x1 = 12, source.g.y1 = 12, source.g.u0 = 0.5f;
    font.SetWideGlyphs(&source);
    CHECK(font.Width(wide, 2) == 20 && font.Width(0x3042) == 12 && font.glyphW(0x141).advance == 8);
    v.clear();
    font.Draw(v, 0, 0, wide, 2, 1);
    CHECK(v.size() == 12 && v[1].x == 7 && v[6].x == 8 && v[7].x == 20 && v[6].u == 0.5f);
    font.SetWideGlyphs(nullptr);
    CHECK(font.Width(wide + 1, 1) == font.Width("B", 1));
    CHECK(!font.Read(f.data(), 10));
}

static void Ortho() {
    const OrthoPoint c = OrthoToFrame(320, 240);
    CHECK(near(c.x, 320) && near(c.y, 224));
    const OrthoPoint o = OrthoToFrame(0, 0);
    CHECK(near(o.x, -32) && near(o.y, 224 - 240 * 1.07f * 448 / 480));
    DisplayList list;
    Material2D m;
    DrawQuad2D(list, m, 0, 0, 640, 480, 0, 0, 1, 1, 0xffaaaaaa);
    CHECK(list.draws().size() == 1 && list.vertices().size() == 6);
    // untextured: the colour as given, the alpha halved (0x80 = 1.0); textured (MODULATE): the colour halved too
    CHECK(list.vertices()[0].r == 0xaa && list.vertices()[0].a == 0x7f);
    m.texture = 1;
    DrawQuad2D(list, m, 0, 0, 640, 480, 0, 0, 1, 1, 0xffaaaaaa);
    CHECK(list.vertices()[6].r == 0x55 && list.vertices()[6].a == 0x7f);
    Font::Vertex text[102]{};
    float q[102]{};
    q[101] = .25f;
    text[101].u = .5f;
    DrawTriangles2D(list, m, text, 102, q);
    CHECK(list.draws().size() == 2 && list.draws().back().count == 108);
    CHECK(list.vertices().back().s == .125f && list.vertices().back().q == .25f);
    // markers over world points (Material2D::wide) keep the whole-output scissor of the widened 3D view
    CHECK(!list.draws().back().state.wide);
    m.wide = true;
    DrawQuad2D(list, m, 700, 0, 720, 20, 0, 0, 1, 1, 0xffffffff);
    CHECK(list.draws().back().state.wide);
}

// The PC's display gamma ramp (display_remap.h PcGammaRamp, FSW.dll FUN_1019f5e0): black and white points, the
// S-curve's values (computed by hand from the x87 sequence), monotonic, the slider's top.
static void PcGamma() {
    CHECK(PcGammaRamp(0) == 0 && PcGammaRamp(12) == 0 && PcGammaRamp(230) == 0xffff && PcGammaRamp(255) == 0xffff);
    // t = 0.5 (i = 121): 0.5 * 0.5 * 1.5 + 0.08 * (sin(pi / 2) + 1) = 0.535
    CHECK(std::abs(PcGammaRamp(121) / 65535.0 - 0.535) < 1e-4);
    for (int i = 1; i < 256; ++i) CHECK(PcGammaRamp(i) >= PcGammaRamp(i - 1));
    // the frame's darker values get darker, the brighter ones brighter (the PC's contrast)
    CHECK(PcGammaChannel(34) == 18 && PcGammaChannel(100) == 109 && PcGammaChannel(154) == 170);
    CHECK(PcGammaRamp(200, 250) < PcGammaRamp(200) && PcGammaRamp(250, 250) == 0xffff);
}

// RGBREMAP::DoRemap (display_remap.h): dither + 5-bit cut per display pixel, 448 target rows on 512 lines.
static void Remap() {
    const auto& d = kDitherMatrix;
    CHECK(d[0][0] == -4 && d[0][1] == 2 && d[0][3] == 3 && d[1][1] == -2 && d[3][3] == -2 && d[2][2] == -4);
    // the matrix DISPLAY::BeginFrame sets (DIMX 0x6071243571603524, as the GS register decodes) is this table
    const gs::Dimx dimx = gs::Dimx::decode(0x6071243571603524ull);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) CHECK(dimx.m[y][x] == d[y][x]);
    // the matrix sums to -8: a flat value loses 4 on average over a 4 x 4 tile (floor to 8 after the dither)
    int sum = 0;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) sum += Remap16Channel(100, x, y);
    CHECK(sum == 16 * 96);  // 100 + d in 96..103 for every d in -4..3
    CHECK(Remap16Channel(0, 0, 0) == 0 && Remap16Channel(255, 3, 0) == 248 && Remap16Channel(4, 0, 0) == 0);
    CHECK(Remap16Channel(6, 1, 0) == 8 && Remap16Channel(6, 5, 4) == 8);  // pattern repeats every 4 pixels
    // rows: line 0 shows row 0, line 511 row 447; 64 rows shown twice; first line of each row consistent
    CHECK(RemapTargetRow(0) == 0 && RemapTargetRow(511) == 447);
    int doubled = 0;
    for (int l = 1; l < kDisplayHeight; ++l) {
        const int a = RemapTargetRow(l - 1), b = RemapTargetRow(l);
        CHECK(b == a || b == a + 1);
        doubled += b == a;
    }
    CHECK(doubled == kDisplayHeight - 448);
    for (int r = 0; r < 448; ++r) {
        const int l = RemapFirstLine(r);
        CHECK(RemapTargetRow(l) == r && (l == 0 || RemapTargetRow(l - 1) == r - 1));
    }
    // frames: EndFrame's default is the remap, a direct frame (SplashScreen) keeps its pixels
    Display disp;
    disp.BeginFrame();
    disp.EndFrame();
    CHECK(disp.shown().output() == FrameOutput::Remap16);
    disp.BeginFrame();
    disp.EndFrame(FrameOutput::Direct);
    CHECK(disp.shown().output() == FrameOutput::Direct);
    disp.BeginFrame();
    CHECK(disp.list().output() == FrameOutput::Remap16);
}

// --- the test-only reference of the original's mesh data path: VIF1 model, vu1u -------------------------------------
static void PutW(std::vector<uint8_t>& b, uint32_t w) {
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(w >> (8 * i)));
}
static void PutF(std::vector<uint8_t>& b, float f) {
    uint32_t w;
    std::memcpy(&w, &f, 4);
    PutW(b, w);
}
static void SetQ(MMI::VuQword& q, float a, float b, float c, float d) {
    const float f[4] = {a, b, c, d};
    std::memcpy(q.w, f, 16);
}

static void Vif() {
    using MMI::Vif1;
    CHECK(Vif1::UnpackBits(2, 1) == 48 && Vif1::UnpackBits(3, 3) == 16 && Vif1::UnpackBits(1, 0) == 64);
    // STCYCL 4 / 1, V3-16 USN FLG x2 at 3 (+ TOPS), V4-5 x2 at 4, V2-32 x1 at 6, MSCNT
    std::vector<uint8_t> b;
    PutW(b, 0x01000104);                    // STCYCL CL 4 WL 1
    PutW(b, 0x6902c003);                    // UNPACK V3-16, 2, USN | FLG | 3
    for (uint16_t h : {0x8000, 0xc000, 0x0001, 0xffff, 0x0002, 0x0003}) { b.push_back(uint8_t(h)); b.push_back(uint8_t(h >> 8)); }
    PutW(b, 0x6f028004);                    // UNPACK V4-5, 2, FLG | 4
    b.push_back(0x1f); b.push_back(0x80);   // r 31, a 1
    b.push_back(0xe0); b.push_back(0x03);   // g 31
    PutW(b, 0x68018006);                    // V3-32 at 6 (FLG)
    PutF(b, 1.5f); PutF(b, -2.0f); PutF(b, 0.25f);
    PutW(b, 0x17000000);                    // MSCNT
    PutW(b, 0x6c018000);                    // V4-32 at 0 + TOPS (the other buffer now)
    PutW(b, 1); PutW(b, 2); PutW(b, 3); PutW(b, 4);
    while (b.size() % 16) PutW(b, 0);
    Vif1 vif;
    MMI::Vu1MakeActive(vif, 640, 448);
    int starts = 0;
    uint32_t firstTop = 0;
    vif.onStart = [&](Vif1& v, int addr) { ++starts; firstTop = v.top; CHECK(addr == -1); };
    CHECK(vif.Run(b.data(), b.size() / 16, false));
    CHECK(starts == 1 && firstTop == 0xb0);
    const MMI::VuQword* m = vif.mem;
    CHECK(m[0xb0 + 3].w[0] == 0x8000 && m[0xb0 + 3].w[1] == 0xc000 && m[0xb0 + 3].w[2] == 1);   // USN
    CHECK(m[0xb0 + 7].w[0] == 0xffff && m[0xb0 + 7].w[2] == 3);                                 // stride CL = 4
    CHECK(m[0xb0 + 4].w[0] == 0xf8 && m[0xb0 + 4].w[1] == 0 && m[0xb0 + 4].w[3] == 0x80);      // V4-5
    CHECK(m[0xb0 + 8].w[1] == 0xf8 && m[0xb0 + 8].w[3] == 0);
    CHECK(m[0xb0 + 6].f(0) == 1.5f && m[0xb0 + 6].f(1) == -2.0f && m[0xb0 + 6].f(2) == 0.25f);
    CHECK(m[0x1a3].w[0] == 1 && m[0x1a3].w[3] == 4);                                            // TOPS swapped
    CHECK(m[0].w[3] == 0x296);
    // signed V2-16, S-32 broadcast, masked write with STROW
    std::vector<uint8_t> c;
    PutW(c, 0x01000101);
    PutW(c, 0x65010010);                    // V2-16 signed at 0x10
    c.push_back(0xff); c.push_back(0xff); c.push_back(0x05); c.push_back(0x00);
    PutW(c, 0x60010011);                    // S-32 at 0x11
    PutW(c, 7);
    PutW(c, 0x20000000);                    // STMASK: field x of cycle 0 = row
    PutW(c, 0x00000001);
    PutW(c, 0x30000000);                    // STROW
    PutW(c, 9); PutW(c, 9); PutW(c, 9); PutW(c, 9);
    PutW(c, 0x7c010012);                    // V4-32 masked at 0x12
    PutW(c, 1); PutW(c, 2); PutW(c, 3); PutW(c, 4);
    while (c.size() % 16) PutW(c, 0);
    Vif1 v2;
    CHECK(v2.Run(c.data(), c.size() / 16, false));
    CHECK(v2.mem[0x10].w[0] == 0xffffffffu && v2.mem[0x10].w[1] == 5);
    CHECK(v2.mem[0x11].w[0] == 7 && v2.mem[0x11].w[3] == 7);
    CHECK(v2.mem[0x12].w[0] == 9 && v2.mem[0x12].w[1] == 2 && v2.mem[0x12].w[3] == 4);
    std::vector<uint8_t> bad;
    PutW(bad, 0x48000000);
    PutW(bad, 0); PutW(bad, 0); PutW(bad, 0);
    Vif1 v3;
    CHECK(!v3.Run(bad.data(), 1, false) && !v3.Error().empty());
}

static void Vu1() {
    CHECK(MMI::VuFtoi(1.99f, 0) == 1 && MMI::VuFtoi(-1.99f, 0) == -1 && MMI::VuFtoi(2.5f, 4) == 40);
    CHECK(MMI::VuFtoi(1e30f, 0) == 2147483647);
    CHECK(MMI::VuItof(0x1000, 12) == 1.0f);
    MMI::Vif1 vif;
    MMI::Vu1MakeActive(vif, 640, 448);
    MMI::VuQword* m = vif.mem;
    // GS projection (MATRIX::SetPerspective shape) and identity view / world
    SetQ(m[2], 400, 0, 0, 0);
    SetQ(m[3], 0, -400, 0, 0);
    SetQ(m[4], 2048, 2048, 8000, 1);
    SetQ(m[5], 0, 0, 1.6e6f, 0);
    SetQ(m[10], 1, 0, 0, 0); SetQ(m[11], 0, 1, 0, 0); SetQ(m[12], 0, 0, 1, 0); SetQ(m[13], 0, 0, 0, 1);
    SetQ(m[32], 1, 0, 0, 0); SetQ(m[33], 0, 1, 0, 0); SetQ(m[34], 0, 0, 1, 0); SetQ(m[35], 0, 0, 0, 1);
    SetQ(m[14], -2.0f, 200.0f, 0, 0);       // fog: F = 200 - 2 z
    SetQ(m[36], 1.0f, 0.5f, 1.0f, 1.0f);    // material colour
    m[15].w[3] = 1;                         // unlit
    m[31].w[3] = 1;                         // no backface test
    m[30].w[1] = 0x302e4000;
    const uint32_t top = 0xb0;
    vif.top = top;
    m[top].w[0] = 2; m[top].w[1] = 3; m[top].w[2] = 0; m[top].w[3] = 1;   // float positions, 3 vertices
    const float pos[3][3] = {{0, 0, 2}, {1, 0, 2}, {0, 1, 4}};
    for (int k = 0; k < 3; ++k) {
        const uint32_t b = top + 3 + uint32_t(k) * 4;
        SetQ(m[b], pos[k][0], pos[k][1], pos[k][2], 0);
        m[b + 1].w[0] = m[b + 1].w[1] = m[b + 1].w[2] = 124;
        m[b + 1].w[3] = k == 0 ? 0x80 : 0;   // strip restart flag
        m[b + 2].w[0] = 100; m[b + 2].w[1] = 100; m[b + 2].w[2] = 100; m[b + 2].w[3] = 128;
        SetQ(m[b + 3], 0.5f, 0.25f, 0, 0);
    }
    MMI::Vu1u vu;
    MMI::Vu1Kick k;
    CHECK(vu.Run(vif, MMI::kVu1uPF, &k));
    CHECK(k.v.size() == 3 && k.tag[0] == (3u | 0x8000u) && k.tag[1] == 0x302e4000);
    CHECK(k.v[0].adc && !k.v[1].adc && !k.v[2].adc);
    CHECK(k.v[0].rgba[0] == 100 && k.v[0].rgba[1] == 50 && k.v[0].rgba[3] == 128);
    // x = 2048 + 400 * x / z, Q = 1 / z, Z = 8000 + 1.6e6 / z
    CHECK(k.v[1].x == MMI::VuFtoi(2048.0f + 200.0f, 4) && k.v[2].y == MMI::VuFtoi(2048.0f - 100.0f, 4));
    CHECK(std::fabs(k.v[1].q - 0.5f) < 1e-6f && std::fabs(k.v[1].s - 0.25f) < 1e-6f);
    CHECK(k.v[0].z == uint32_t(808000));
    CHECK(k.v[2].fog == 192 && k.v[0].fog == 196);
    // backface test: the same triangle with the test on, both signs
    m[31].w[3] = 0;
    m[15].w[3] = 1;
    MMI::Vu1Kick a, c;
    CHECK(vu.Run(vif, MMI::kVu1uP, &a));
    m[31].w[3] = 2;  // flipped sign
    CHECK(vu.Run(vif, MMI::kVu1uP, &c));
    CHECK(a.v[2].adc != c.v[2].adc);
    // lighting: one directional light straight along the normal, colour 0.5, ambient 0.25
    m[31].w[3] = 1;
    m[15].w[3] = 0;
    SetQ(m[15], 0.25f, 0.25f, 0.25f, 0);
    m[20].w[3] = 1;
    SetQ(m[41], 1, 0, 0, 0); SetQ(m[42], 0, 0, 0, 0); SetQ(m[43], 0, 0, 0, 0);
    SetQ(m[16], 0.5f, 0.5f, 0.5f, 0);
    for (int k2 = 0; k2 < 3; ++k2) m[top + 4 + uint32_t(k2) * 4].w[0] = 248;   // normal x = 248 / 124 - 1 = 1
    MMI::Vu1Kick l;
    CHECK(vu.Run(vif, MMI::kVu1uP, &l));
    CHECK(l.v[0].rgba[0] == 75 && l.v[0].rgba[1] == 37);   // 100 * 0.75 (* 0.5)
    m[22].w[3] = 1;
    CHECK(!vu.Run(vif, MMI::kVu1uP, &l));                    // spot lights: not ported
    m[22].w[3] = 0;

}

static void Lod() {
    // TEX1: LCM 0, MXL 3, MMIN 4 (LINEAR_MIPMAP_NEAREST), L 1, K = -1.5 (signed 7.4)
    const uint64_t tex1 = (3ull << 2) | (1ull << 5) | (4ull << 6) | (1ull << 19) | (uint64_t(uint32_t(-24) & 0xfff) << 32);
    const MipLod l = TranslateLod(gs::Tex1::decode(tex1), 3);
    CHECK(l.k == -1.5f && l.lScale == 2.0f && l.maxLevel == 2.0f && !l.fixed && l.mipmap && l.nearestLevel);
    CHECK(MipLodLevel(l, 1.0f) < 0.0f);                            // log2(1) * 2 - 1.5 < 0: magnified
    CHECK(MipLodLevel(l, 0.5f) == 0.0f);                           // 2 - 1.5 = 0.5 -> level 0
    CHECK(MipLodLevel(l, 0.25f) == 2.0f);                          // 4 - 1.5 = 2.5 -> 2
    CHECK(MipLodLevel(l, 0.01f) == 2.0f);                          // clamped to MXL / levels
    const MipLod f = TranslateLod(gs::Tex1::decode(1ull | (5ull << 6) | (1ull << 2) | (uint64_t(16) << 32)), 4);
    CHECK(f.fixed && MipLodLevel(f, 0.001f) == 1.0f && !f.nearestLevel);
}

// Full-screen effects: the translated FSBLOOM / FSBLUR passes, the GS-arithmetic CPU reference on synthetic frames,
// and the display list's effect draws
// Evaluate both bilinear kernels on unit impulses, including clamped
// edges. An upsample to full resolution does not have this equivalence.
static void HalfSizeBlur() {
    for (int blurs = 1; blurs <= 8; ++blurs) {
        const auto original = fsw::render::BlurKernel::make(blurs, 1.04f);
        const auto compact = original.halfSize();
        CHECK(compact.taps <= 5 && compact.gain == original.gain);
        for (int at = 0; at < 11; ++at) {
            for (int impulse = 0; impulse < 11; ++impulse) {
                auto sample = [&](const fsw::render::BlurKernel& k) {
                    float sum = 0;
                    for (unsigned i = 0; i < k.taps; ++i) {
                        const float x = std::clamp(at + k.offset[i] * .5f, 0.f, 10.f);
                        sum += k.weight[i] * std::max(0.f, 1.f - std::fabs(x - impulse));
                    }
                    return sum;
                };
                CHECK(std::fabs(sample(original) - sample(compact)) < 1.e-6f);
            }
        }
    }
}

static void Effects() {
    // Render_Xbox's FIX values with the m1_500 sky (g_Intensity, g_Brightness, g_IntensityScale from PCSX2)
    BloomParams bp;
    bp.intensity = 0.10977362f, bp.brightness = 0.91503263f, bp.intensityScale = 1.5f;
    uint8_t fixCopy = 0, fixAdd = 0;
    BloomFix(bp, &fixCopy, &fixAdd);
    CHECK(fixAdd == 57 && fixCopy == 123);

    const FxSetup bloom = BloomPasses(bp, FxFrame{});
    CHECK(bloom.targets.size() == 2 && bloom.targets[0].width == 320 && bloom.targets[0].height == 224);
    CHECK(bloom.passes.size() == 24);  // clear, downsample, first copy, 20 taps, final add
    CHECK(bloom.passes[1].source == FxSource::Frame && bloom.passes[1].alphaTest == CompareOp::Equal &&
          bloom.passes[1].alphaRef == 0xff);
    CHECK(bloom.passes.back().target == 0 && bloom.passes.back().depthTest == CompareOp::Greater &&
          bloom.passes.back().depthZ == 0xffffff && bloom.passes.back().quads.size() == 20);
    BloomParams off = bp;
    off.flags = 0;
    CHECK(BloomPasses(off, FxFrame{}).passes.empty());

    const auto half = bloom.targets.front().outputSize(1919, 1079);
    CHECK(half.width == 960 && half.height == 540);
    CHECK(FxTargetDesc{}.outputSize(1920, 1080).width == 0);
    for (const auto& fx : {PcBloomPasses({-100, 740}), PcFowPasses({-100, 740})}) {
        const bool glow = fx.effect == FsEffect::Bloom;
        CHECK(fx.passes.size() == (glow ? 10u : 8u));
        CHECK(fx.targets.size() == 2);
        for (const auto& t : fx.targets) {
            for (auto frame : {FxTargetDesc{1919, 1079}, FxTargetDesc{3840, 2160}, FxTargetDesc{5120, 1440}}) {
                const auto size = t.outputSize(frame.width, frame.height);
                CHECK(size.width == frame.width && size.height == frame.height);
            }
        }
        CHECK(fx.passes.front().mode == (glow ? FxMode::BloomMask : FxMode::FowTransfer));
        for (size_t i = 0; i < fx.passes.size(); ++i) {
            const auto& pass = fx.passes[i];
            const bool last = i + 1 == fx.passes.size();
            CHECK(pass.source == (i ? FxSource::Target : FxSource::Frame));
            CHECK(pass.sourceTarget == (i ? fx.passes[i - 1].target : 0));
            CHECK(pass.target == (last ? 0 : 1 + int(i % 2)));
            CHECK(pass.blend.enable == last);
            CHECK(pass.linear == (i == 1));
            if (i && !last) CHECK(pass.mode == (glow ? FxMode::BloomBlur : FxMode::FowBlur));

            // Even the initial transfer must cover the extended view without PAL strip insets.
            CHECK(pass.quads.size() == 1);
            if (pass.quads.empty()) continue;
            const auto& q = pass.quads.front();
            CHECK(q.x0 == -100 && q.x1 == 740 && q.y0 == 0 && q.y1 == 448);
            CHECK(q.u0 == q.x0 && q.u1 == q.x1 && q.v0 == q.y0 && q.v1 == q.y1);
        }
        const auto& end = fx.passes.back();
        CHECK(end.mode == (glow ? FxMode::BloomFinal : FxMode::FowFinal));
        CHECK(end.colourMask == 7);
        CHECK(end.blend.src == BlendFactor::SrcAlpha);
        CHECK(end.blend.dst == (glow ? BlendFactor::One : BlendFactor::OneMinusSrcAlpha));
    }

    const FxSetup blur = BlurPasses(BlurParams{}, FxFrame{});
    CHECK(blur.passes.size() == 7);  // depth -> alpha, 4 taps, FOV CLUT, final blend
    CHECK(blur.passes[0].mode == FxMode::DepthAlpha && blur.passes[0].colourMask == 0x8);
    CHECK(blur.passes[5].mode == FxMode::AlphaClut && blur.passes[5].quads.size() == 10);
    CHECK(blur.passes[6].alphaTest == CompareOp::Less && blur.passes[6].alphaRef == 0x80 &&
          blur.passes[6].depthZ == 0x7ffff && blur.passes[6].quads.size() == 20);
    BlurParams noDof;
    noDof.flags = 1;
    CHECK(BlurPasses(noDof, FxFrame{}).passes.size() == 5);

    // wide outputs: the frame reaches past 0..640 symmetrically, the strips continue over it
    const FxFrame wide = FxFrameFor(ComputeFrameLayout(1920, 1080));
    CHECK(wide.x0 < -100.0f && wide.x1 > 740.0f && near(-wide.x0, wide.x1 - 640.0f, 1.0f));
    const FxFrame narrow = FxFrameFor(ComputeFrameLayout(1024, 768));
    CHECK(narrow.x0 == 0.0f && narrow.x1 == 640.0f);
    const FxSetup blurWide = BlurPasses(BlurParams{}, wide);
    float minX = 1e9f, maxX = -1e9f;
    for (const FxQuad& q : blurWide.passes.back().quads) minX = std::fmin(minX, q.x0), maxX = std::fmax(maxX, q.x1);
    CHECK(minX <= wide.x0 && maxX >= wide.x1);
    CHECK(blurWide.passes[0].quads[0].x0 == wide.x0 && blurWide.passes[0].quads[0].x1 == wide.x1);

    // CPU reference: a uniform frame stays uniform under the depth of field (the 50 % blend of equal colours);
    // Z 0x4000 -> alpha 0x40 -> FOV CLUT 0x20 (< 0x80: blended), Z 0 -> alpha 0 -> 0x80 (not blended)
    ref::FxImage frame;
    frame.width = 640, frame.height = 448;
    frame.px.assign(640 * 448, 0x80406080u);
    std::vector<uint32_t> z(640 * 448, 0x4000);
    ref::RunFxCpu(blur, &frame, z);
    const uint32_t centre = frame.px[224 * 640 + 320];
    // (the downsample's four products truncate: G 0x60 -> 0x5e blurred, blended to 0x5f, as the GS does)
    CHECK((centre & 0xff) == 0x80 && ((centre >> 8) & 0xff) == 0x5f && ((centre >> 16) & 0xff) == 0x3f &&
          (centre >> 24) == 0x20);
    // a vertical edge: the blend softens it where the depth allows, not where Z is 0
    for (int y = 0; y < 448; ++y)
        for (int x = 0; x < 640; ++x) frame.px[size_t(y) * 640 + size_t(x)] = x < 320 ? 0x80ffffffu : 0x80000000u;
    std::vector<uint32_t> zEdge(640 * 448, 0x4000);
    for (int y = 0; y < 224; ++y)
        for (int x = 0; x < 640; ++x) zEdge[size_t(y) * 640 + size_t(x)] = 0;
    ref::RunFxCpu(blur, &frame, zEdge);
    const uint32_t soft = frame.px[300 * 640 + 320], hard = frame.px[100 * 640 + 320];
    CHECK((soft & 0xff) > 0 && (soft & 0xff) < 0xff);
    CHECK((hard & 0xffffff) == 0);

    // bloom: a frame whose alpha is 0xff (the sky dome's) gets brighter by the blurred copy x FIX
    frame.px.assign(640 * 448, 0xff404040u);
    std::vector<uint32_t> zSky(640 * 448, 0);
    ref::RunFxCpu(bloom, &frame, zSky);
    const uint32_t lit = frame.px[224 * 640 + 320];
    CHECK((lit & 0xff) > 0x40 && (lit & 0xff) == ((lit >> 8) & 0xff));
    // ... and stays unchanged where the frame has no sky alpha
    frame.px.assign(640 * 448, 0x80404040u);
    ref::RunFxCpu(bloom, &frame, zSky);
    CHECK((frame.px[224 * 640 + 320] & 0xffffff) == 0x404040);

    // display list: effect draws in submission order, empty ones dropped, cleared with the list
    DisplayList list;
    list.addEffect(FxSetup{});
    CHECK(list.draws().empty() && list.effects().empty());
    Vertex v[2];
    list.add(Display::defaults(), PrimType::Sprites, v, 2);
    list.addEffect(blur);
    list.add(Display::defaults(), PrimType::Sprites, v, 2);
    CHECK(list.draws().size() == 3 && list.draws()[1].kind == DrawKind::Effect && list.draws()[1].effect == 0 &&
          list.effects().size() == 1 && list.draws()[2].kind == DrawKind::Vertices);
    list.clear();
    CHECK(list.effects().empty());
}

static void FogOfWar() {
    // FSFOW with CFogOfWar's flags (0x13 | 4): five targets, 22 passes, the last over the frame where no one sees
    const FxSetup fow = FowPasses(FowParams{}, FxFrame{});
    CHECK(fow.effect == FsEffect::FogOfWar && fow.targets.size() == 5);
    CHECK(fow.targets[0].width == 320 && fow.targets[1].width == 160 && fow.targets[1].height == 112);
    CHECK(fow.passes.size() == 22);
    int mono = 0, depth = 0;
    for (const FxPass& p : fow.passes) {
        mono += p.mode == FxMode::MonoRemap;
        depth += p.mode == FxMode::DepthThreshold;
    }
    CHECK(mono == 1 && depth == 7);
    CHECK(fow.passes.back().target == 0 && fow.passes.back().unseenOnly && fow.passes.back().quads.size() == 20);
    CHECK(!fow.passes.front().unseenOnly);
    // wider frames: the strips continue past both edges
    const FxSetup wide = FowPasses(FowParams{}, FxFrame{-213.3f, 853.3f});
    CHECK(wide.passes.back().quads.size() > 20 && wide.passes.back().quads.front().x0 < -200.0f);
    FowParams noDepth;
    noDepth.flags = 0x07;
    CHECK(FowPasses(noDepth, FxFrame{}).passes.size() == 15);
    FowParams off;
    off.flags = 0;
    CHECK(FowPasses(off, FxFrame{}).passes.empty());
    // the in-place remap (PCSX2 software renderer: R 173 -> 89, 112 -> 57)
    CHECK(FowMonochrome(173) == 89 && FowMonochrome(112) == 57 && FowMonochrome(0) == 0);
    CHECK(FowMonochrome(255) == 132);
    // the depth alpha: near stays 0x80, the far plane 0x20
    CHECK(FowDepthAlpha(0) == 0x80 && FowDepthAlpha(0xffff) == 0x80);
    CHECK(FowDepthAlpha(0x20000) == 0x70 && FowDepthAlpha(0xffffff) == 0x20);
}

// The DecalTL lightmap triple (scene.cpp RenderItem) is recognised for the one-pass draw, and nothing else is.
static void FogBounds() {
    MeshUniforms u{};
    u.frame[2] = -2;
    u.frame[3] = 100;
    u.modelView[0][2] = -1;
    u.modelView[1][2] = 2;
    u.modelView[2][2] = -3;
    const std::array<float, 4> extent{4, 2, 1, 1000};
    u.modelView[3][2] = 62;
    CHECK(gxm::FullyFogged(u, extent));
    u.modelView[3][2] = 61;
    CHECK(!gxm::FullyFogged(u, extent));  // rounding boundary
    u.modelView[3][2] = 60;
    CHECK(!gxm::FullyFogged(u, extent));
    u.modelView[3][2] = 40;
    CHECK(!gxm::FullyFogged(u, extent));
    u.modelView[3][2] = 100;
    CHECK(!gxm::FullyFogged(u, {4, 2, std::numeric_limits<float>::infinity(), 0}));
    u.frame[2] = 0;
    u.frame[3] = 0;
    CHECK(!gxm::FullyFogged(u, extent));
}

static void FaintParticles() {
    PreparedTexture data;
    data.bits = 4;
    data.offset = 64;
    data.bytes.resize(64 + 128);
    data.bytes[1] = data.bytes[64] = 255;
    data.bytes[63] = 75;
    CHECK(gxm::MaxTextureAlpha(data) == 75);
    data.bits = 8;
    CHECK(gxm::MaxTextureAlpha(data) == 255);
    data.offset = 1024;
    data.bytes.resize(1024);
    data.bytes[1023] = 127;
    CHECK(gxm::MaxTextureAlpha(data) == 127);
    data.bits = 16;
    CHECK(gxm::MaxTextureAlpha(data) == 128);
    data.bits = 32;
    CHECK(gxm::MaxTextureAlpha(data) == 255);

    DrawState s;
    s.texAlpha = true;
    s.alphaTest = CompareOp::Greater;
    s.alphaRef = 4;
    Vertex v[12]{}, out[12]{};
    for (int i = 0; i < 12; ++i) {
        v[i].x = float(i);
        v[i].a = 6;
    }
    v[2].a = v[7].a = 7;
    CHECK(gxm::CullFaintTriangles(s, 75, v, out) == 6);
    for (int i = 0; i < 6; ++i) CHECK(out[i].x == float(i < 3 ? i : i + 3));
    CHECK(gxm::CullFaintTriangles(s, 75, v, {out, 9}) == 12);
    CHECK(gxm::CullFaintTriangles(s, 75, {v, 11}, out) == 11);
    CHECK(gxm::CullFaintTriangles(s, 128, v, out) == 12);
    CHECK(gxm::CullFaintTriangles(s, 70, v, out) == 0);
    CHECK(gxm::CullFaintTriangles(s, 71, v, out) == 6);  // exactly on the guard
    auto keep = [&](auto change) {
        auto other = s;
        change(other);
        CHECK(gxm::CullFaintTriangles(other, 75, v, out) == 12);
    };
    keep([](auto& d) { d.alphaTest = CompareOp::GreaterOrEqual; });
    keep([](auto& d) { d.alphaFail = AlphaFail::RgbOnly; });
    keep([](auto& d) { d.texAlpha = false; });
    keep([](auto& d) { d.texFunc = TexFunc::Decal; });
    keep([](auto& d) { d.combine = TextureCombine::Clouds; });
    keep([](auto& d) { d.stencil = StencilMode::Increment; });
}

static void CutoutAlpha() {
    // cutout.fp uses the same rounded bytes as fv_1m10, including
    // intermediate vertex alpha during fades. PC and 1555 textures
    // stop at 128, other textures may reach the 255 bloom marker.
    for (unsigned ca = 0; ca <= 255; ++ca) {
        for (unsigned ta = 0; ta <= 255; ++ta) {
            const auto pixel = TextureFunction(TexFunc::Modulate, true, {0, 0, 0, uint8_t(ca)}, {0, 0, 0, uint8_t(ta)});
            const auto a = std::min(std::floor(float(ca) * ta / 128), 255.f);
            CHECK(pixel.a == a);
            CHECK((a / 128 >= 254.5f / 128) == (pixel.a == 255));
        }
    }
    for (unsigned a = 0; a <= 255; ++a) {
        for (unsigned ref = 0; ref <= 255; ++ref) {
            CHECK(AlphaTestPasses(CompareOp::Greater, ref, a) == (a - .5f - ref >= 0));
            CHECK(AlphaTestPasses(CompareOp::GreaterOrEqual, ref, a) == (a + .5f - ref >= 0));
        }
    }
}

// tone.fp in half precision against the display ramp's table.
static void ToneProgram() {
    auto half = [](double v) {
        int e;
        const double m = std::frexp(v, &e);
        return std::ldexp(std::nearbyint(m * 2048), e - 11);
    };
    int different = 0;
    std::array<float, 8> k;
    for (int brightness = 50; brightness <= 130; ++brightness) {
        CHECK(gxm::ToneParams(brightness, k));
        double f[8];
        for (int i = 0; i < 8; ++i) f[i] = half(k[i]);
        for (int c = 0; c < 256; ++c) {
            const double s = half(c / 255.), x = half(s * f[0] + f[1]), y = half(x * x), q = half(s * f[2] + f[3]);
            const double r = half(half(half(y * f[4] + f[5]) * y + f[6]) * y + q);
            const int got = int(std::min(std::max(r, 0.), 1.) * 255 + .5);
            const int want = PcGammaChannel(uint8_t(std::min(c * brightness * .01 + .5, 255.)));
            CHECK(std::abs(got - want) <= (brightness == 100 ? 1 : 2));
            different += brightness == 100 && got != want;
        }
    }
    std::printf("tone program: %d of 256 inputs one level beside the table\n", different);
    CHECK(different <= 90);
    CHECK(!gxm::ToneParams(131, k));
}

// The pixel programs of gxm_slim.h run here on their folded constants,
// against fast.fp.in's formulas (its exact alpha where a test reads it).
static void SlimPrograms() {
    using Colour = std::array<float, 4>;
    auto clamp01 = [](float v) { return std::min(std::max(v, 0.f), 1.f); };
    auto reference = [&](const DrawState& s, const Colour& t, const Colour& c, float fog, gxm::SlimScale k) {
        Colour o;
        for (int i = 0; i < 3; ++i) {
            o[i] = clamp01(t[i] * c[i] * k.rgb + (s.fog ? 0 : -.499f / 255));
            if (s.fog) o[i] = s.fogColour[i] / 256.f * (1 - fog) + o[i] * (255.f / 256) * fog - .499f / 255;
            o[i] = clamp01(o[i]);
        }
        const float x = t[3] * c[3] * k.alpha - .499f / 128;
        o[3] = x >= 254.3f / 128 ? 1 : clamp01(std::min(x, 254.f / 255));
        return o;
    };
    // slim.fp.in; false: the pixel is dropped
    auto slim = [&](const std::array<float, 20>& f, bool fogged, gxm::SlimAlpha kind, const Colour& t, const Colour& c,
                    float fog, Colour& out) {
        Colour p, o;
        for (int i = 0; i < 4; ++i) p[i] = t[i] * c[i];
        if (kind == gxm::SlimAlpha::Discard && p[3] < f[15]) return false;
        for (int i = 0; i < 4; ++i) o[i] = std::min(p[i], f[i]);
        if (fogged) {
            Colour r;
            for (int i = 0; i < 4; ++i) r[i] = fog * f[4 + i] + f[8 + i];
            for (int i = 0; i < 3; ++i) out[i] = o[i] * r[3] + r[i];
            out[3] = o[3] * f[16];
        } else
            for (int i = 0; i < 4; ++i) out[i] = o[i] * f[4 + i] + f[8 + i];
        for (int i = 0; i < 4; ++i) {
            const bool below = p[i] - f[12 + i] < 0;
            if (kind == gxm::SlimAlpha::Marker && !below) out[i] = 1;
            if (kind == gxm::SlimAlpha::Zero && below) out[i] = 0;
            out[i] = clamp01(out[i]);
        }
        return true;
    };
    DrawState s;
    s.fogColour[0] = 200, s.fogColour[1] = 97, s.fogColour[2] = 13;
    s.blend = {true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha};
    unsigned random = 1;
    auto next = [&] { return (random = random * 1664525 + 1013904223) >> 24; };
    const gxm::SlimScale scales[] = {{255, 255}, {255, 128}, {248, 128}};
    float worst = 0, worstAlpha = 0;
    for (const auto& k : scales) {
        for (int round = 0; round < 40000; ++round) {
            s.fog = round & 1;
            s.alphaTest = round & 2 ? CompareOp::Greater : CompareOp::GreaterOrEqual;
            s.alphaRef = round & 4 ? 4 : round & 8 ? 99 : 0;
            Colour t, c;
            for (int i = 0; i < 4; ++i) t[i] = next() / 255.f, c[i] = next() / 255.f;
            if (round % 7 == 0) t[3] = c[3] = 1;
            const float fog = next() / 255.f;
            const float alpha = t[3] * c[3] * k.alpha * 128;  // GS units, before the floor
            const auto want = reference(s, t, c, fog, k);
            for (auto kind : {gxm::SlimAlpha::Plain, gxm::SlimAlpha::Marker, gxm::SlimAlpha::Zero, gxm::SlimAlpha::Discard}) {
                if (kind == gxm::SlimAlpha::Plain && alpha >= 254.2f) continue;  // the renderer takes Marker
                if (kind >= gxm::SlimAlpha::Zero && alpha >= 254.2f) continue;
                if (std::fabs(alpha - 254.8f) < .3f) continue;
                Colour got{};
                const bool drawn = slim(gxm::SlimParams(s, kind, k), s.fog, kind, t, c, fog, got);
                if (kind >= gxm::SlimAlpha::Zero) {
                    // the byte in half steps, as cutout.fp
                    const float edge = s.alphaRef + (s.alphaTest == CompareOp::Greater ? .5f : -.5f);
                    if (std::fabs(alpha - edge) < .001f) continue;
                    const bool passes = alpha >= edge;
                    CHECK(kind == gxm::SlimAlpha::Discard ? drawn == passes : (got[3] > 0) == (passes && alpha > 0));
                    if (!passes) continue;
                }
                for (int i = 0; i < 3; ++i) worst = std::max(worst, std::fabs(got[i] - want[i]));
                worstAlpha = std::max(worstAlpha, std::fabs(got[3] - want[3]));
            }
        }
    }
    CHECK(worst < 1.01f / 255);
    CHECK(worstAlpha < .6f / 128);

    // layer.vp and its pixel programs: linear in the vertex, exact alpha test.
    worst = worstAlpha = 0;
    for (const auto& k : scales) {
        for (int round = 0; round < 40000; ++round) {
            s.fog = round & 1;
            s.alphaTest = round & 2 ? CompareOp::Greater : CompareOp::GreaterOrEqual;
            s.alphaRef = round & 4 ? 4 : round & 8 ? 99 : 0;
            const bool textured = round % 5 != 0;
            const float factor = round % 3 ? 1 : .37f;
            const float topAlpha = k.alpha > 1.5f ? 128.f / 255 : 1;  // no texel above 128
            Colour t, c;
            for (int i = 0; i < 4; ++i) t[i] = next() / 255.f * (i == 3 ? topAlpha : 1), c[i] = (next() & 127) / 255.f;
            const float fog = next() / 255.f;
            for (auto kind : {gxm::SlimAlpha::Plain, gxm::SlimAlpha::Zero}) {
                if (!textured && kind == gxm::SlimAlpha::Zero) continue;
                const auto fold = gxm::LayerParams(s, textured, kind, textured ? k : gxm::SlimScale(128, 128), factor);
                const auto& f = fold.vertex;
                Colour mul, add, got{};
                for (int i = 0; i < 4; ++i) mul[i] = c[i] * f[i];
                for (int i = 0; i < 3; ++i) mul[i] *= fog * f[7] + f[11];
                for (int i = 0; i < 3; ++i) add[i] = f[4 + i] * (1 - fog) + f[8];
                add[3] = f[9];
                if (!textured) {
                    CHECK(f[10] == 1);
                    const float a = mul[3] >= 254.5f / 128 ? 1 : std::min(mul[3], 254.f / 255);
                    for (int i = 0; i < 3; ++i) got[i] = clamp01(add[i] + mul[i]);
                    got[3] = a;
                } else {
                    CHECK(f[10] == 0);
                    for (int i = 0; i < 4; ++i) got[i] = t[i] * mul[i] + add[i];
                    if (kind == gxm::SlimAlpha::Zero) {
                        // Exactly on the edge passes; the margin below it stays under the next product.
                        const float a = t[3] * c[3] * k.alpha * 128, edge = s.alphaRef + (s.alphaTest == CompareOp::Greater);
                        const float margin = std::max(.0040f, .0016f * edge);
                        if (a >= edge) CHECK(got[3] >= fold.test[3]);
                        if (a < edge - margin) CHECK(got[3] < fold.test[3]);
                        if (got[3] < fold.test[3]) continue;
                    }
                    for (auto& v : got) v = clamp01(v);
                }
                auto want = reference(s, textured ? t : Colour{1, 1, 1, 1}, c, fog, textured ? k : gxm::SlimScale(128, 128));
                if (!textured) want[3] = std::min(c[3] * 255 / 128, 254.f / 255);
                for (int i = 0; i < 3; ++i) worst = std::max(worst, std::fabs(got[i] - want[i] * factor));
                worstAlpha = std::max(worstAlpha, std::fabs(got[3] - want[3]));
            }
        }
    }
    CHECK(worst < 1.01f / 255);
    CHECK(worstAlpha < .6f / 128);

    // Which draws take which program.
    const auto plan = PlanAlphaTest(CompareOp::Greater, AlphaFail::Keep, false, true);
    s.alphaTest = CompareOp::Greater;
    s.alphaRef = 4;
    CHECK(gxm::SlimKind(s, plan, true, 128) == gxm::SlimAlpha::Zero);
    CHECK(gxm::SlimKind(s, plan, false, 128) == gxm::SlimAlpha::Plain);
    CHECK(gxm::SlimKind(s, plan, false, 255) == gxm::SlimAlpha::Marker);
    CHECK(gxm::SlimKind(s, plan, true, 255) == gxm::SlimAlpha::Not);
    auto other = s;
    other.depthWrite = true;
    CHECK(gxm::SlimKind(other, plan, true, 128) == gxm::SlimAlpha::Discard);
    other = s;
    other.stencil = StencilMode::Increment;
    CHECK(gxm::SlimKind(other, plan, true, 128) == gxm::SlimAlpha::Discard);
    other = s;
    other.blend.dst = BlendFactor::Zero;
    CHECK(gxm::SlimKind(other, plan, true, 128) == gxm::SlimAlpha::Discard);
    other.blend = {true, BlendFactor::SrcAlpha, BlendFactor::One, BlendOp::ReverseSubtract};
    CHECK(gxm::SlimKind(other, plan, true, 128) == gxm::SlimAlpha::Zero);
    other.blend.op = BlendOp::Subtract;
    CHECK(gxm::SlimKind(other, plan, true, 128) == gxm::SlimAlpha::Discard);
    other = s;
    other.alphaTest = CompareOp::Equal;
    CHECK(gxm::SlimKind(other, plan, true, 128) == gxm::SlimAlpha::Not);
    CHECK(gxm::SlimKind(s, PlanAlphaTest(CompareOp::Greater, AlphaFail::ColourOnly, true, true), true, 128) == gxm::SlimAlpha::Not);

    CHECK(gxm::TopLevelOnly(s));
    other = s;
    other.lod.mipmap = true;
    other.lod.maxLevel = 0;
    CHECK(gxm::TopLevelOnly(other));
    other.lod.maxLevel = 3;
    CHECK(!gxm::TopLevelOnly(other));
    other = s;
    other.lod.gradients = true;
    CHECK(!gxm::TopLevelOnly(other));
    other = s;
    other.sampler.wrapV = Wrap::RegionClamp;
    CHECK(!gxm::TopLevelOnly(other));
    CHECK(gxm::Replaces({true, BlendFactor::One, BlendFactor::Zero}) && !gxm::Replaces({}));
    CHECK(!gxm::Replaces({true, BlendFactor::One, BlendFactor::One}));
    CHECK(gxm::DimMaterial(std::nextafter(1.f, 2.f)) && gxm::DimMaterial(0) && !gxm::DimMaterial(1.01f) && !gxm::DimMaterial(-1.f));

    Vertex v[3];
    auto range = gxm::ListRange(v);
    CHECK(range.known && range.unitQ && !range.bright && range.low == 128 && range.high == 128);
    v[1].g = 129;
    v[2].a = 7;
    range = gxm::ListRange(v);
    CHECK(range.bright && range.low == 7 && range.high == 128);
    v[1].q = .5f;
    CHECK(!gxm::ListRange(v).unitQ && !gxm::ListRange().known);
}

static void MeshAlphaBounds() {
    uint8_t stream[] = {0, 0, 0, 128, 0, 0, 0, 71, 0, 0, 0, 255};
    CHECK(gxm::VertexColourRange(stream).low[3] == 71 && gxm::VertexColourRange(stream).high[3] == 255);
    CHECK(gxm::VertexColourRange({}).low[3] == 0 && gxm::VertexColourRange({}).high[0] == 255);
    CHECK(gxm::VertexColourRange(std::span(stream).first(11)).low[3] == 0);
    stream[11] = 0;
    stream[4] = 9;
    const auto range = gxm::VertexColourRange(stream);
    CHECK(range.low[3] == 0 && range.high[3] == 128 && range.low[0] == 0 && range.high[0] == 9 && range.high[1] == 0);

    MeshUniforms u[2]{};
    DisplayList::MeshBinding rows[2];
    for (int i = 0; i < 2; ++i) {
        u[i].mode[0] = i ? kMeshLit : kMeshDual;
        u[i].mode[1] = i ? 0 : 1;
        u[i].material[3] = std::nextafter(1.f, 2.f);
        rows[i].set(u[i]);
    }
    CHECK(gxm::MinModulatedAlpha(128, 128, rows) > 99);
    CHECK(!gxm::MinModulatedAlpha(0, 128, rows));
    CHECK(!gxm::MinModulatedAlpha(128, 0, rows));
    CHECK(!gxm::MinModulatedAlpha(128, 128, {}));
    for (float scale : {0.f, -1.f, 256.f / 255, 2.f, std::numeric_limits<float>::quiet_NaN()}) {
        u[1].material[3] = scale;
        CHECK(!gxm::MinModulatedAlpha(255, 255, rows));
    }
    for (float scale : {0.01f, 0.5f, 1.f, std::nextafter(1.f, 2.f)}) {
        u[1].material[3] = scale;
        for (unsigned v = 0; v < 256; ++v) {
            for (unsigned t = 0; t < 256; ++t) {
                const auto low = gxm::MinModulatedAlpha(v, t, rows);
                for (unsigned a : {v, 128u, 255u}) {
                    const auto byte = unsigned(a * scale) & 255;
                    CHECK(low <= std::min(byte * t / 128, 255u));
                }
            }
        }
    }
    rows[1].mode[0] = kMeshShadow;
    CHECK(!gxm::MinModulatedAlpha(128, 128, rows));

    DrawState s;
    s.alphaTest = CompareOp::Greater;
    s.colourMask = 7;
    s.blend = {true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha};
    CHECK(gxm::ZeroAlphaPreservesTarget(s));
    {
        auto sky = s;
        sky.lod.gradients = true;
        CHECK(!gxm::ShortSky(sky, true));
        sky.combine = TextureCombine::Clouds;
        CHECK(gxm::ShortSky(sky, true) && !gxm::ShortSky(sky, false));
        sky.colourMask = 15;
        CHECK(!gxm::ShortSky(sky, true));
        sky.colourMask = 7;
        sky.depthWrite = true;
        CHECK(!gxm::ShortSky(sky, true));
        sky.depthWrite = false;
        sky.combine = TextureCombine::Dome;
        CHECK(!gxm::ShortSky(sky, false));
        sky.alphaTest = CompareOp::GreaterOrEqual;
        CHECK(gxm::ShortSky(sky, false));
        sky.alphaRef = 1;
        CHECK(!gxm::ShortSky(sky, false));
        sky.alphaRef = 0;
        sky.fog = true;
        CHECK(!gxm::ShortSky(sky, false));
        sky.fog = false;
        sky.lod.gradients = false;
        CHECK(!gxm::ShortSky(sky, false));
    }
    for (unsigned dst = 0; dst <= 255; ++dst)
        CHECK(evalNative(s.blend, 255, float(dst), 0, 1) == dst);
    auto reject = [&](auto change) {
        auto other = s;
        change(other);
        CHECK(!gxm::ZeroAlphaPreservesTarget(other));
    };
    reject([](auto& d) { d.depthWrite = true; });
    reject([](auto& d) { d.colourMask = 15; });
    reject([](auto& d) { d.stencil = StencilMode::Increment; });
    reject([](auto& d) { d.alphaRef = 1; });
    reject([](auto& d) { d.alphaTest = CompareOp::Equal; });
    reject([](auto& d) { d.alphaFail = AlphaFail::RgbOnly; });
    reject([](auto& d) { d.blend.enable = false; });
    reject([](auto& d) { d.blend.op = BlendOp::Subtract; });
    reject([](auto& d) { d.blend.src = BlendFactor::One; });
    reject([](auto& d) { d.blend.dst = BlendFactor::Zero; });
}

static void DualColours() {
    MeshUniforms u{};
    u.mode[0] = kMeshDual;
    u.mode[2] = kMeshFog;
    u.ambient[0] = u.ambient[1] = 0.5f;
    u.dirAxis[1][0] = 1;
    u.dirColour[0][0] = 0.75f;
    u.dirColour[0][2] = 0.25f;
    u.material[0] = u.material[1] = u.material[2] = 1;
    u.material[3] = 0.5f;
    u.lights[0] = 1;
    DisplayList::MeshBinding b;
    b.set(u);
    const gxm::DualLight key(b);
    const uint8_t src[] = {160, 101, 8, 99};
    const float front[] = {0, 1, 0}, back[] = {0, -1, 0};
    uint8_t dst[4];
    CHECK(key.shade(front, src, dst));
    CHECK(dst[0] == 160 && dst[1] == 50 && dst[2] == 2 && dst[3] == 49);
    CHECK(key.shade(back, src, dst));
    CHECK(dst[0] == 80 && dst[1] == 50 && dst[2] == 0 && dst[3] == 49);
    u.modelView[3][2] = 500;
    u.frame[2] = -0.25f;
    CHECK(key == gxm::DualLight(b));
    CHECK(key.matches(b));
    for (float* field : {u.ambient, u.dirAxis[1], u.dirColour[0], u.material + 3}) {
        *field += 1;
        CHECK(key != gxm::DualLight(b));
        CHECK(!key.matches(b));
        *field -= 1;
    }
    b.mode[2] |= kMeshAdditive;
    CHECK(key != gxm::DualLight(b));
    const gxm::DualLight slots[] = {key, gxm::DualLight(b)};
    DisplayList::MeshBinding rows[] = {b, b};
    rows[0].mode[2] = kMeshFog;
    CHECK(gxm::MatchesDualLights(slots, rows));
    rows[0].mode[1] = 1;
    CHECK(gxm::MatchesDualLights(slots, rows));
    rows[0].mode[1] = 2;
    CHECK(!gxm::MatchesDualLights(slots, rows));
    rows[0].mode[1] = 0;
    rows[1].mode[1] = 1;
    CHECK(!gxm::MatchesDualLights(slots, rows));
    rows[1] = b;
    rows[1].lights[2] = 1;
    CHECK(gxm::MatchesDualLights(slots, std::span(rows).last(1)));
    rows[1].lights[2] = 2;
    CHECK(!gxm::MatchesDualLights(slots, std::span(rows).last(1)));
    rows[1].lights[2] = 0;
    u.dirColour[0][0] = 0.5f;
    CHECK(!gxm::MatchesDualLights(slots, rows));
    u.dirColour[0][0] = 0.75f;
    CHECK(gxm::DualLight(b).shade(front, src, dst));
    CHECK(dst[0] == 255 && dst[1] == 165 && dst[2] == 40 && dst[3] == 49);
    b.mode[2] = kMeshFog;
    b.lights[0] = 0;
    CHECK(key != gxm::DualLight(b));
    CHECK(gxm::DualLight(b).shade(front, src, dst));
    CHECK(dst[0] == 80 && dst[2] == 0);
    b.mode[1] = 1;
    const gxm::DualLight ambient(b);
    CHECK(ambient.matches(b));
    u.dirAxis[1][0] = 2;
    u.dirColour[0][0] = 0;
    CHECK(ambient.matches(b));  // no active direction
    u.ambient[2] = 1.25f;
    CHECK(!gxm::DualLight(b).matches(b));
    b.lights[0] = 1;
    CHECK(gxm::DualLight(b).matches(b));  // directional clamps
    u.material[3] = std::nextafter(1.f, 2.f);
    CHECK(gxm::DualLight(b).matches(b));
    u.material[3] = 256.f / 255.f;
    CHECK(!gxm::DualLight(b).matches(b));
    b.mode[1] = 0;
    CHECK(gxm::DualLight(b).matches(b));
    u.material[3] = -1;
    CHECK(!gxm::DualLight(b).shade(front, src, dst));
}

static void DualInstances() {
    MeshUniforms u{};
    u.lights[0] = 1;
    u.mode[0] = kMeshDual;
    u.mode[2] = kMeshFog;
    u.dirColour[0][0] = 1;
    u.dirAxis[0][0] = 1;
    std::fill_n(u.material, 4, 1.f);
    DisplayList::MeshBinding row;
    row.set(u);
    const gxm::DualLight first(row);
    u.dirAxis[0][0] = -1;
    const gxm::DualLight rotated(row);
    CHECK(gxm::SameDualMaterial(first, rotated));
    CHECK(!first.matches(row) && rotated.matches(row));
    u.material[3] = 0.5f;
    CHECK(!gxm::SameDualMaterial(first, gxm::DualLight(row)));
    u.material[3] = 1;
    u.ambient[2] = 0.5f;
    CHECK(!gxm::SameDualMaterial(first, gxm::DualLight(row)));

    MeshVertex vertices[2]{};
    vertices[0].normal[0] = 1;
    vertices[1].normal[0] = -1;
    const uint32_t rgba[] = {0x80808080, 0x40404040};
    RigidMeshPart parts[] = {{vertices, {}, rgba}, {vertices, {}, rgba}};
    const gxm::DualLight keys[] = {first, rotated};
    uint8_t result[16]{};
    CHECK(gxm::ShadeDualBatch(parts, keys, result));
    CHECK(result[0] == 128 && result[4] == 0 && result[8] == 0 && result[12] == 64);
    CHECK(result[3] == 128 && result[7] == 64 && result[11] == 128 && result[15] == 64);
    CHECK(!gxm::ShadeDualBatch(parts, keys, std::span(result).first(15)));
    CHECK(!gxm::ShadeDualBatch(parts, std::span(keys).first(1), result));
    CHECK(!gxm::ShadeDualBatch(std::span(parts).first(1), std::span(keys).first(1), result));
    vertices[1].flags = 0x100;
    CHECK(!gxm::ShadeDualBatch(parts, keys, result));
    vertices[1].flags = 0;
    parts[1].colours = {};
    CHECK(!gxm::ShadeDualBatch(parts, keys, result));
}

static void FogDepth() {
    fsw::render::MeshUniforms u{};
    u.proj[2][3] = 1;
    for (int r = 0; r < 4; ++r) u.modelView[r][2] = r * .125f - .25f;
    CHECK(fsw::gxm::PerspectiveDepth(u));
    float clip[4][4];
    fsw::render::ModelClip(u, clip);
    for (int r = 0; r < 4; ++r) {
        CHECK(clip[r][3] == u.modelView[r][2]);
        u.proj[r][3] += .5f;
        CHECK(!fsw::gxm::PerspectiveDepth(u));
        u.proj[r][3] -= .5f;
    }
}

static void SimpleDual() {
    MeshUniforms u{};
    u.mode[0] = kMeshDual;
    u.mode[2] = kMeshFog;
    u.texMatrix[0][0] = u.texMatrix[1][1] = u.texMatrix2[0][0] = u.texMatrix2[1][1] = 1;
    DisplayList::MeshBinding b;
    b.set(u);
    CHECK(gxm::SimpleDual(b));
    b.mode[1] = 1;
    b.lights[3] = 1;
    b.source = nullptr;  // The marked case needs only the binding header.
    CHECK(gxm::SimpleDual(b));
    b.source = &u;
    b.lights[3] = 0;
    b.mode[2] |= kMeshAdditive;
    b.lights[0] = 1;
    CHECK(gxm::SimpleDual(b));
    CHECK(!gxm::SimpleDual(b, true));
    b.mode[2] |= kMeshSkinned;
    CHECK(gxm::SimpleDual(b, true));
    b.lights[1] = 1;
    CHECK(!gxm::SimpleDual(b, true));
    b.lights[1] = 0;
    b.mode[2] &= ~kMeshSkinned;
    for (int flag : {kMeshLightOnly, kMeshUnlit, kMeshSkinned, kMeshEnv, kMeshFog}) {
        b.mode[2] ^= flag;
        CHECK(!gxm::SimpleDual(b));
        b.mode[2] ^= flag;
    }
    for (auto* m : {u.texMatrix, u.texMatrix2})
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j) {
                m[i][j] += .25f;
                CHECK(!gxm::SimpleDual(b));
                m[i][j] -= .25f;
            }
    b.lights[0] = 2;
    CHECK(!gxm::SimpleDual(b));
    b.lights[0] = 0;
    b.lights[1] = 1;
    CHECK(!gxm::SimpleDual(b));
    b.lights[1] = 0;
    b.mode[0] = kMeshLightmap;
    CHECK(!gxm::SimpleDual(b));
}

// Places in the device's shared mesh buffers
static void Ranges() {
    RangeAllocator none, a(100);
    CHECK(none.take(1) == RangeAllocator::kNone && a.empty() && a.size() == 100);
    CHECK(a.take(0) == RangeAllocator::kNone && a.take(101) == RangeAllocator::kNone);
    CHECK(a.take(10) == 0 && a.take(20) == 10 && a.take(30) == 30 && a.take(40) == 60 && a.take(1) == RangeAllocator::kNone);
    // What is given back joins the gap before it, the one after it, or both
    a.give(10, 20);
    CHECK(a.take(21) == RangeAllocator::kNone && a.take(5) == 10);
    a.give(60, 40);
    a.give(30, 30);
    CHECK(a.take(86) == RangeAllocator::kNone && a.take(85) == 15 && a.take(1) == RangeAllocator::kNone);
    a.give(0, 10), a.give(15, 85);
    CHECK(!a.empty());
    a.give(10, 5);
    CHECK(a.empty() && a.take(100) == 0);
    // Against a plain map of every element
    RangeAllocator b(500);
    std::vector<int> owner(500);
    std::map<int, std::pair<uint32_t, uint32_t>> held;
    uint32_t seed = 1;
    auto random = [&](uint32_t n) { return (seed = seed * 1664525 + 1013904223) / 65536 % n; };
    for (int id = 1; id < 4000; ++id) {
        if (!held.empty() && random(5) < 2) {
            auto it = std::next(held.begin(), random(uint32_t(held.size())));
            const auto [first, count] = it->second;
            CHECK(std::all_of(owner.begin() + first, owner.begin() + first + count, [&](int o) { return o == it->first; }));
            std::fill_n(owner.begin() + first, count, 0);
            b.give(first, count);
            held.erase(it);
            continue;
        }
        const uint32_t count = 1 + random(40);
        const auto fits = std::search_n(owner.begin(), owner.end(), int(count), 0);
        const uint32_t first = b.take(count);
        CHECK(first == (fits == owner.end() ? RangeAllocator::kNone : uint32_t(fits - owner.begin())));
        if (first == RangeAllocator::kNone) continue;
        std::fill_n(owner.begin() + first, count, id);
        held[id] = {first, count};
    }
    for (const auto& [id, range] : held) b.give(range.first, range.second);
    CHECK(b.empty());
}

static void LightmapMerge() {
    MeshUniforms u[3]{};
    for (int i = 0; i < 3; ++i) u[i].mode[0] = kMeshLightmap, u[i].mode[1] = i;
    Draw d[3];
    for (int i = 0; i < 3; ++i) {
        d[i].kind = DrawKind::Mesh;
        d[i].mesh.geometry = 5;
        d[i].mesh.firstIndex = 12;
        d[i].mesh.indexCount = 300;
        d[i].mesh.uniform = uint32_t(i);
        d[i].state.texture = i == 1 ? 9 : 7;
        d[i].state.blend.enable = i > 0;
    }
    d[1].state.blend.src = BlendFactor::Zero, d[1].state.blend.dst = BlendFactor::SrcAlpha;
    d[2].state.blend.src = BlendFactor::One, d[2].state.blend.dst = BlendFactor::One;
    d[2].state.fog = true;
    CHECK(LightmapPasses(d, 3, u, 3));
    Draw shared[] = {d[0], d[1], d[2]};
    for (unsigned i = 1; i < 3; ++i) {
        shared[i].mesh.uniform = 0;
        shared[i].mesh.layer = i;
    }
    CHECK(LightmapPasses(shared, 3, u, 1));
    DisplayList::MeshBinding bindings[3];
    for (int i = 0; i < 3; ++i) bindings[i].set(u[i]);
    CHECK(LightmapPassesWhy(d, 3, bindings, 3) == 0);
    CHECK(LightmapPassesWhy(shared, 3, bindings, 1) == 0);
    Draw pc[] = {d[0], d[2]}, inputs[3];
    pc[0].state.combine = TextureCombine::Lightmap;
    pc[0].state.secondTexture = 9;
    for (auto& draw : pc) draw.state.lod.gradients = draw.state.depthWrite = true;
    CHECK(PcLightmapPair(pc, 2, bindings, 3, inputs));
    CHECK(inputs[0].state.texture == 7 && inputs[1].state.texture == 9 && inputs[2].state.fog);
    CHECK(!PcLightmapPair(pc, 1, bindings, 3, inputs));
    CHECK(!PcLightmapPair(pc, 2, bindings, 2, inputs));
    auto rejectsPair = [&](auto change) {
        Draw pair[] = {pc[0], pc[1]};
        change(pair);
        return !PcLightmapPair(pair, 2, bindings, 3, inputs);
    };
    CHECK(rejectsPair([](Draw* p) { p[1].mesh.geometry++; }));
    CHECK(rejectsPair([](Draw* p) { p[1].state.depthWrite = false; }));
    CHECK(rejectsPair([](Draw* p) { p[0].state.secondTexture = 0; }));
    CHECK(rejectsPair([](Draw* p) { p[0].state.combine = TextureCombine::Clouds; }));
    CHECK(rejectsPair([](Draw* p) { p[0].state.alphaTest = CompareOp::Greater; }));
    CHECK(rejectsPair([](Draw* p) { p[1].state.blend.dst = BlendFactor::Zero; }));
    shared[2].mesh.layer = 1;
    CHECK(LightmapPassesWhy(shared, 3, bindings, 1) == LightmapPassesWhy(shared, 3, u, 1));
    CHECK(!LightmapPasses(shared, 3, u, 1));
    CHECK(!LightmapPasses(d, 2, u, 3));
    CHECK(!LightmapPasses(d, 3, u, 2));
    auto broken = [&](auto change) {
        Draw e[3] = {d[0], d[1], d[2]};
        MeshUniforms v[3] = {u[0], u[1], u[2]};
        change(e, v);
        return !LightmapPasses(e, 3, v, 3);
    };
    CHECK(broken([](Draw* e, MeshUniforms*) { e[1].mesh.firstIndex = 0; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[0].mesh.parts = e[1].mesh.parts = 1, e[2].mesh.parts = 3; }));
    CHECK(!broken([](Draw* e, MeshUniforms*) { e[0].mesh.parts = e[1].mesh.parts = e[2].mesh.parts = 1; }));
    CHECK(broken([](Draw*, MeshUniforms* v) { v[2].mode[1] = 1; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[0].state.fog = true; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[2].state.texture = 8; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[0].state.alphaTest = CompareOp::Greater; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[1].state.colourMask = 7; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[2].state.blend.dst = BlendFactor::Zero; }));
    CHECK(broken([](Draw* e, MeshUniforms*) { e[1].state.stencil = StencilMode::Increment; }));
    CHECK(!broken([](Draw* e, MeshUniforms*) { e[1].state.lod.k = 3; }));
}

// The GXM programs' one model -> clip matrix against the two steps (mesh.vert / mesh_shading.cpp), with the frame
// offset and depth scale folded in; and the ring writes carry it only when asked.
static void ModelClipRows() {
    uint32_t seed = 12345;
    auto rnd = [&](float lo, float hi) {
        seed = seed * 1664525u + 1013904223u;
        return lo + (hi - lo) * float(seed >> 8) / float(1u << 24);
    };
    double worst = 0, depth = 0, twoStep = 0, twoStepDepth = 0;
    for (int n = 0; n < 200; ++n) {
        MeshUniforms u{};
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) u.modelView[r][c] = rnd(-1, 1);
        for (int c = 0; c < 3; ++c) u.modelView[3][c] = rnd(-50, 50);
        u.modelView[3][2] = rnd(5, 300);
        // ZeroCamera's projection shape: frame pixels + 2048 in x / y, 24-bit depth in z, w = depth
        const float sx = rnd(300, 600), sy = rnd(300, 600);
        u.proj[0][0] = sx; u.proj[1][1] = sy;
        u.proj[2][0] = 2048; u.proj[2][1] = 2048; u.proj[2][2] = rnd(-16777215, 16777215); u.proj[2][3] = 1;
        u.proj[3][2] = rnd(0, 16777215);
        u.frame[0] = 2048 - 320; u.frame[1] = 2048 - 224;
        float clip[4][4];
        ModelClip(u, clip);
        for (int k = 0; k < 20; ++k) {
            const float p[3] = {rnd(-20, 20), rnd(-20, 20), rnd(-20, 20)};
            float v[3], P[4], C[4];
            double dv[3], dP[4];
            for (int c = 0; c < 3; ++c) {
                v[c] = u.modelView[3][c] + u.modelView[0][c] * p[0] + u.modelView[1][c] * p[1] + u.modelView[2][c] * p[2];
                dv[c] = double(u.modelView[3][c]) + double(u.modelView[0][c]) * p[0] + double(u.modelView[1][c]) * p[1] +
                        double(u.modelView[2][c]) * p[2];
            }
            for (int c = 0; c < 4; ++c) {
                P[c] = u.proj[3][c] + u.proj[0][c] * v[0] + u.proj[1][c] * v[1] + u.proj[2][c] * v[2];
                dP[c] = double(u.proj[3][c]) + double(u.proj[0][c]) * dv[0] + double(u.proj[1][c]) * dv[1] +
                        double(u.proj[2][c]) * dv[2];
            }
            for (int c = 0; c < 4; ++c) C[c] = clip[3][c] + clip[0][c] * p[0] + clip[1][c] * p[1] + clip[2][c] * p[2];
            if (!(dP[3] > 1)) continue;
            // screen pixels and 24-bit depth units after the divide, against the double reference
            const double x = (dP[0] - u.frame[0] * dP[3]) / dP[3], y = (dP[1] - u.frame[1] * dP[3]) / dP[3];
            const double z = dP[2] / dP[3];
            worst = std::max({worst, std::fabs(double(C[0]) / C[3] - x), std::fabs(double(C[1]) / C[3] - y)});
            depth = std::max(depth, std::fabs(double(C[2]) * 16777216.0 / C[3] - z));
            twoStep = std::max({twoStep, std::fabs((P[0] - u.frame[0] * P[3]) / P[3] - x),
                                std::fabs((P[1] - u.frame[1] * P[3]) / P[3] - y)});
            twoStepDepth = std::max(twoStepDepth, std::fabs(double(P[2]) / P[3] - z));
        }
    }
    std::printf("model clip: max %.5f pixels, %.2f depth units (two steps %.5f, %.2f)\n", worst, depth, twoStep,
                twoStepDepth);
    CHECK(worst < 1e-2 && depth < 64);  // about 1e-6 of the depth range
    // the ring head: modelView and frame unchanged, proj replaced
    MeshUniforms src{}, dst{};
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) src.modelView[r][c] = float(r * 4 + c), src.proj[r][c] = float(c == r);
    src.frame[0] = 7; src.ambient[0] = 0.5f;
    WriteClipHead(dst, src);
    float clip[4][4];
    ModelClip(src, clip);
    CHECK(std::memcmp(dst.modelView, src.modelView, sizeof src.modelView) == 0);
    CHECK(std::memcmp(dst.proj, clip, sizeof clip) == 0 && dst.frame[0] == 7 && dst.ambient[0] == 0);
}

// High refresh presentation (render/pose_blend.h, DisplayList::writePose below fraction 1): blended cameras, the
// matched and unmatched paths agree, jumps and cuts snap, CPU-projected vertices follow the blended camera.
static void HighRefresh() {
    namespace pb = fsw::render::blend;
    // a camera yawing about y and moving along x: view = the inverse of the camera's world matrix (row vectors)
    auto viewAt = [](float x, float yaw, float (&out)[4][4]) {
        const float c = std::cos(yaw), s = std::sin(yaw);
        const float world[4][4] = {{c, 0, -s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}, {x, 1.5f, -4, 1}};
        pb::M4 w, inv{};
        pb::Load(w, world);
        pb::Invert(inv, w);
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 4; ++k) out[r][k] = float(inv[r][k]);
        out[0][3] = out[1][3] = out[2][3] = 0;  // (the scene's views leave the fourth column 0)
        out[3][3] = 0;
    };
    // a GS-style projection: x, y around 2048 times w, z for the 24-bit buffer, w = depth
    const float proj[4][4] = {{600, 0, 0, 0}, {0, 600, 0, 0}, {2048, 2048, 8.0e6f, 1}, {0, 0, -1.6e6f, 0}};
    auto modelView = [](const float (&world)[4][4], const float (&view)[4][4], float (&out)[4][4]) {
        for (int r = 0; r < 4; ++r) {
            for (int k = 0; k < 3; ++k)
                out[r][k] = world[r][0] * view[0][k] + world[r][1] * view[1][k] + world[r][2] * view[2][k];
            out[r][3] = 0;
        }
        for (int k = 0; k < 3; ++k) out[3][k] += view[3][k];
    };
    float v0[4][4], v1[4][4];
    viewAt(0.0f, 0.00f, v0);
    viewAt(0.1f, 0.05f, v1);  // 10 cm and 2.9 degrees in a tick
    const float world[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {2, 0, 8, 1}};
    const float t = 0.25f;
    // The camera translates in world space and turns without scaling the world.
    float vt[4][4], expect[4][4];
    viewAt(.1f * t, 2 * std::atan2(t * std::sin(.025f), 1 - t + t * std::cos(.025f)), vt);
    modelView(world, vt, expect);
    auto near = [](const float (&a)[4][4], const float (&b)[4][4], float eps) {
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 3; ++k)
                if (std::fabs(a[r][k] - b[r][k]) > eps) return false;
        return true;
    };
    // a world point projected on the CPU as the scene's immediate draws do
    auto point = [&](float x, float y, float z, const float (&view)[4][4]) {
        float vv[3], clip[4];
        for (int k = 0; k < 3; ++k) vv[k] = view[3][k] + view[0][k] * x + view[1][k] * y + view[2][k] * z;
        for (int k = 0; k < 4; ++k) clip[k] = proj[3][k] + proj[0][k] * vv[0] + proj[1][k] * vv[1] + proj[2][k] * vv[2];
        Vertex v{};
        v.x = clip[0] - (2048.0f - kFrameWidth / 2) * clip[3];
        v.y = clip[1] - (2048.0f - kFrameHeight / 2) * clip[3];
        v.z = clip[2] / 16777216.0f;
        v.w = clip[3];
        return v;
    };
    const Thing scene;
    auto build = [&](DisplayList& list, const float (&view)[4][4], uint32_t cuts, const float (&objectWorld)[4][4]) {
        const uint16_t camera = list.useCamera(scene, view, proj, cuts);
        CHECK(camera == 1 && list.useCamera(scene, view, proj, cuts) == 1);
        MeshUniforms u{};
        modelView(objectWorld, view, u.modelView);
        std::memcpy(u.proj, proj, sizeof proj);
        list.addMeshUniforms(u, {scene, 7, 0, 3, 0, camera, true});    // matched by its node
        list.addMeshUniforms(u, {scene, 8, 0, 3, 0, camera, false});   // a dynamic submission: never matched
        list.addMeshUniforms(u, {scene, 9, 0, 3, 0, 0, true});         // no camera: matched as before
        const VertexCameraScope scope(list, camera);
        list.add({}, PrimType::Triangles, std::vector<Vertex>(3, point(objectWorld[3][0], objectWorld[3][1], objectWorld[3][2], view)).data(), 3);
    };
    DisplayList old, now;
    build(old, v0, 5, world);
    build(now, v1, 5, world);
    CHECK(now.draws().size() == 1 && now.draws()[0].camera == 1);
    MeshUniforms out[3]{};
    float bones[16]{};
    std::vector<Vertex> verts = now.vertices();
    now.writePose(out, bones, &old, t, verts.data());
    CHECK(near(out[0].modelView, expect, 1e-4f));  // blended by its own two poses
    CHECK(near(out[1].modelView, expect, 1e-4f));  // held in the world, seen through the blended camera
    // Without a camera the two model-views still interpolate directly.
    float linear[4][4];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            linear[i][j] = v0[i][j] + (v1[i][j] - v0[i][j]) * t;
    float direct[4][4];
    modelView(world, linear, direct);
    CHECK(near(out[2].modelView, direct, 1e-4f));
    // the CPU-projected vertex lands where the blended camera projects the point
    {
        float vv[3], clip[4];
        for (int k = 0; k < 3; ++k) vv[k] = vt[3][k] + vt[0][k] * 2 + vt[1][k] * 0 + vt[2][k] * 8;
        for (int k = 0; k < 4; ++k) clip[k] = proj[3][k] + proj[0][k] * vv[0] + proj[1][k] * vv[1] + proj[2][k] * vv[2];
        const float x = clip[0] / clip[3] - (2048.0f - kFrameWidth / 2), y = clip[1] / clip[3] - (2048.0f - kFrameHeight / 2);
        CHECK(std::fabs(verts[0].x / verts[0].w - x) < 1e-2f && std::fabs(verts[0].y / verts[0].w - y) < 1e-2f);
        CHECK(std::fabs(verts[0].w - clip[3]) < 1e-3f && std::fabs(verts[0].z - clip[2] / 16777216.0f) < 1e-5f);
    }
    // the re-projected positions come from the list, never from `vertices` (mapped device memory: write only)
    {
        std::vector<Vertex> poisoned = now.vertices();
        for (Vertex& v : poisoned) v.x = v.y = v.z = v.w = 1e30f;
        MeshUniforms other[3]{};
        now.writePose(other, bones, &old, t, poisoned.data());
        CHECK(!std::memcmp(poisoned.data(), verts.data(), verts.size() * sizeof(Vertex)));
    }
    // fraction 1: the newest tick's bytes, vertices untouched
    verts = now.vertices();
    now.writePose(out, bones, &old, 1, verts.data());
    CHECK(!std::memcmp(out[0].modelView, now.meshUniforms()[0].modelView, sizeof out[0].modelView));
    CHECK(!std::memcmp(verts.data(), now.vertices().data(), verts.size() * sizeof(Vertex)));

    // Late eye poses use the same scene for both eyes, even without a previous list.
    // The right eye sees a fixed point to its left. Asymmetric tangents shift the optical centre.
    {
        namespace xr = fsw::stereo;
        xr::anchor.scene = scene;
        auto ref = xr::basis({0,0,1}, {});
        float x[2]{},wrist[2]{};
        DisplayList ui;
        ui.useCamera(scene,v1,proj,0);
        ui.setVertexCamera(xr::worldCamera);
        Vertex face[]={{0,0,.4f},{.1f,0,.4f},{0,.1f,.4f}};
        ui.add({},PrimType::Triangles,face,3);
        for (int i = 0; i < 2; ++i) {
            fsw::scene::Mat4 pose;
            pose.m[3][0] = i ? .032f : -.032f;
            xr::Eye eye{xr::eyeView(pose, ref), -.8f, 1.2f, 1, -1};
            xr::current = &eye;
            auto layout=ComputeFrameLayout(1832,1920);
            CHECK(layout.rectW==1832 && layout.rectH==1920);
            double depth[4][4]{};
            depth[2][2]=8192.-16760831.*.2/(160.-.2);
            depth[3][2]=16760831.*160.*.2/(160.-.2);
            xr::project(depth,eye,640,448);
            CHECK(std::abs(depth[3][2]/(16769023.-depth[2][2])-.04)<1e-6);
            CHECK(std::abs(depth[3][2]/(8192.-depth[2][2])-160)<1e-4);
            auto projected=ui.vertices();
            ui.writePose(nullptr,nullptr,nullptr,1,projected.data());
            CHECK(std::abs(projected[0].w-.4f)<1e-5f);
            wrist[i]=projected[0].x/projected[0].w;
            CHECK(projected[2].y<projected[0].y);
            for (float alpha : {1.f, .5f}) {
                now.writePose(out, bones, alpha == 1 ? nullptr : &old, alpha, verts.data());
                CHECK(std::abs(out[0].proj[2][0] - 1983.5f) < .001f);
                CHECK(std::abs(out[0].modelView[3][2] - 8) < .001f);
                CHECK(near(out[0].modelView, out[1].modelView, .001f));
                CHECK(std::abs(verts[0].w - 8) < .001f);
                x[i] = verts[0].x / verts[0].w;
            }
        }
        // A tag over a man who walks stands over him between two ticks as well. The depth test takes it for near (reach).
        {
            const xr::Eye eye{xr::eyeView({}, ref), -1, 1, 1, -1};
            xr::current = &eye;
            DisplayList ticks[2];
            for (int i = 0; i < 2; ++i) {
                DisplayList& list = ticks[i];
                const float z = i ? 10.f : 8.f;
                list.useCamera(scene, v1, proj, 0);
                list.setVertexCamera(xr::worldCamera);
                const Vertex close[] = {{0, 0, 1}, {.1f, 0, 1}, {0, .1f, 1}}, tag[] = {{0, 0, z}, {.1f, 0, z}, {0, .1f, z}};
                list.add({}, PrimType::Triangles, close, 3);
                DrawState state;
                state.reach = 1;
                const MarkerScope over(list, 0, 0, z, scene);
                list.add(state, PrimType::Triangles, tag, 3);
            }
            for (float f : {.25f, 1.f}) {
                auto seen = ticks[1].vertices();
                ticks[1].writePose(nullptr, nullptr, &ticks[0], f, seen.data());
                CHECK(std::abs(seen[0].w - 1) < 1e-5f && std::abs(seen[3].w - (8 + 2 * f)) < 1e-4f);
                CHECK(std::abs(seen[3].z / seen[3].w - seen[0].z / seen[0].w) < 1e-5f);
            }
        }
        CHECK(std::abs(x[0] - x[1] - .064f * 320 / 8) < .001f);
        CHECK(std::abs(wrist[0]-wrist[1]-.064f*320/.4f)<.001f);
        xr::current = nullptr;
        xr::anchor = {};
    }
    // The skin palette is bind * joint world. The point (1,0,0)
    // must follow the joint's translation while its axes turn by 90 degrees.
    {
        const float bind[1][16] = {{1,0,0,0, 0,1,0,0, 0,0,1,0, -1,0,0,1}};
        const float before[1][16] = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 9,0,0,1}};
        const float after[1][16] = {{0,0,-1,0, 0,1,0,0, 1,0,0,0, 11,0,1,1}};
        const PoseId id{scene, 1, 0, 3, 1};
        DisplayList a, b;
        a.addBones(before, 1, bind);
        b.addBones(after, 1, bind);
        a.addMeshUniforms({}, id);
        b.addMeshUniforms({}, id);
        for (float alpha : {.25f, .5f, .75f}) {
            b.writePose(out, bones, &a, alpha);
            CHECK(std::abs(bones[0]*bones[0] + bones[2]*bones[2] - 1) < 1e-5f);
            CHECK(std::abs(bones[12] + bones[0] - (10 + alpha)) < 1e-5f);
            CHECK(std::abs(bones[14] + bones[2]) < 1e-5f);
        }
        b.writePose(out, bones, &a, 1);
        CHECK(!std::memcmp(bones, after, sizeof bones));
        // PC palette visibility changes snap even when the part is near the origin.
        const fsw::scene::Mat4 visible;
        fsw::scene::Mat4 hidden;
        for (auto& row : hidden.m) for (float& x : row) x = 0;
        CHECK(pb::Pose(hidden, visible, .5f).m[0][0] == 1 && pb::Pose(visible, hidden, .5f).m[0][0] == 0);
    }
    // A rigid attachment and a CPU-projected particle translate by a metre
    // while the view turns. Reusing a particle slot starts at the new pose.
    {
        DisplayList a, b;
        float moved[4][4];
        std::memcpy(moved, world, sizeof world);
        moved[3][0] += 1;
        build(a, v0, 5, world);
        build(b, v1, 5, moved);
        a.recordParticle(0, 3, 7, 8);
        b.recordParticle(0, 3, 7, 8);
        auto vb = b.vertices();
        b.writePose(out, bones, &a, t, vb.data());
        moved[3][0] = world[3][0] + t;
        float attachment[4][4];
        modelView(moved, vt, attachment);
        CHECK(near(out[0].modelView, attachment, 1e-4f));
        const float x = attachment[3][0] * 600 + (kFrameWidth / 2) * attachment[3][2];
        CHECK(std::abs(vb[0].x - x) < .01f && std::abs(vb[0].w - attachment[3][2]) < 1e-4f);
        a.clear();
        build(a, v0, 5, world);
        a.recordParticle(0, 3, 7, 7);
        b.writePose(out, bones, &a, t, vb.data());
        CHECK(std::abs(vb[0].x - x) > 1);
    }

    // A thing's number goes with it to another place in memory. A copy is another thing.
    {
        std::vector<Thing> things(3);
        const std::vector<uint32_t> numbers(things.begin(), things.end());
        things.reserve(things.capacity() + 1);
        CHECK(std::ranges::equal(things, numbers) && numbers[0] && numbers[0] != numbers[1] && numbers[1] != numbers[2]);
        const Thing copy = things[0];
        CHECK(copy != numbers[0] && things[0] == numbers[0]);
        things[1] = things[0];
        CHECK(std::ranges::count(numbers, uint32_t(things[1])) == 0);
        things.erase(things.begin());
        CHECK(things[1] == numbers[2]);
        things[1].renew();
        CHECK(things[1] != numbers[2] && things[1]);
    }
    // Several things of one node: each known by its number goes its own way, whatever their order. One that has a new
    // number, or none, is held in the world.
    {
        const uint32_t one = newThing(), two = newThing();
        CHECK(one && two && one != two);
        DisplayList a, b;
        auto place = [&](DisplayList& list, const float (&view)[4][4], float x, uint32_t which) {
            float at[4][4];
            std::memcpy(at, world, sizeof world);
            at[3][0] = x;
            MeshUniforms u{};
            modelView(at, view, u.modelView);
            std::memcpy(u.proj, proj, sizeof proj);
            list.addMeshUniforms(u, {scene, 7, 0, 3, 0, list.useCamera(scene, view, proj, 5), false, which});
        };
        place(a, v0, 1, one), place(a, v0, 3, two), place(a, v0, 5, 0);
        place(b, v1, 3.5f, two), place(b, v1, 1.5f, one), place(b, v1, 5.5f, 0), place(b, v1, 1.5f, newThing());
        MeshUniforms seen[4]{};
        for (float f : {t, 1.f}) {
            float middle[4][4];
            std::memcpy(middle, vt, sizeof vt);
            const auto& view = f < 1 ? middle : v1;
            b.writePose(seen, bones, &a, f);
            const float x[] = {3 + .5f * f, 1 + .5f * f, 5.5f, 1.5f};
            for (int i = 0; i < 4; ++i) {
                float at[4][4], want[4][4];
                std::memcpy(at, world, sizeof world);
                at[3][0] = x[i];
                modelView(at, view, want);
                CHECK(near(seen[i].modelView, want, 1e-4f));
            }
        }
    }
    // Points projected on the CPU that are one thing (MovingScope): each on its way from where it was. With another number
    // of points, as another thing, 3 m further on or after a cut they are where they are now.
    {
        auto line = [&](DisplayList& list, const float (&view)[4][4], uint32_t cuts, float x, int count, uint32_t which) {
            const VertexCameraScope scope(list, list.useCamera(scene, view, proj, cuts));
            const MovingScope moving(list, which, {x, 0, 8});
            std::vector<Vertex> v;
            for (int i = 0; i < count; ++i) v.push_back(point(x + .1f * i, .2f * i, 8, view));
            list.add({}, PrimType::Triangles, v.data(), count);
        };
        const uint32_t which = newThing();
        struct { float from, to; int before; uint32_t was, cuts; float seen; } cases[] = {
            {1, 1.5f, 6, which, 5, 1 + .5f * t}, {1, 1.5f, 3, which, 5, 1.5f}, {1, 1.5f, 6, newThing(), 5, 1.5f},
            {1, 4.5f, 6, which, 5, 4.5f},        {1, 1.5f, 6, which, 6, 1.5f},
        };
        for (const auto& c : cases) {
            DisplayList a, b;
            line(a, v0, 5, c.from + 7, 6, newThing());  // (another one, which was there and has gone)
            line(a, v0, 5, c.from, c.before, c.was);
            line(b, v1, c.cuts, c.to, 6, which);
            auto v = b.vertices();
            b.writePose(nullptr, bones, &a, t, v.data());
            float middle[4][4];
            std::memcpy(middle, vt, sizeof vt);
            const auto& view = c.cuts == 5 ? middle : v1;
            for (int i = 0; i < 6; ++i) {
                const Vertex want = point(c.seen + .1f * i, .2f * i, 8, view);
                CHECK(std::abs(v[i].x / v[i].w - want.x / want.w) < 1e-2f && std::abs(v[i].y / v[i].w - want.y / want.w) < 1e-2f);
                CHECK(std::abs(v[i].w - want.w) < 1e-3f);
            }
            v = b.vertices();
            b.writePose(nullptr, bones, &a, 1, v.data());
            CHECK(!std::memcmp(v.data(), b.vertices().data(), v.size() * sizeof(Vertex)));
        }
    }
    // A trail of lines, the newest first, goes along itself: a line is where the one is that came so much earlier as there is
    // still to go. Behind its end, and as another trail, nothing moves.
    {
        const auto along = [](double at) {
            const auto place = [](double n) { return std::array{2 * std::cos(.5 * n), 2 * std::sin(.5 * n)}; };
            const double whole = std::floor(at), part = at - whole;
            const auto a = place(whole), z = place(whole + 1);
            return std::array{float(a[0] + (z[0] - a[0]) * part), float(a[1] + (z[1] - a[1]) * part)};
        };
        const auto trail = [&](DisplayList& list, const float (&view)[4][4], uint32_t lines, int count, uint32_t which) {
            const VertexCameraScope scope(list, list.useCamera(scene, view, proj, 5));
            const MovingScope moving(list, which, {}, lines);
            std::vector<Vertex> v;
            for (int i = 0; i < count; ++i)
                for (int corner : {0, 1, 2, 1, 3, 2}) {
                    const auto at = along(int(lines) - i - (corner >> 1));
                    v.push_back(point(at[0], at[1] + (corner & 1 ? -.01f : .01f), 8, view));
                }
            list.add({}, PrimType::Triangles, v.data(), int(v.size()));
        };
        const uint32_t which = newThing();
        for (const bool same : {true, false})
            for (const float f : {0.f, t}) {
                DisplayList a, b;
                trail(a, v0, 20, 12, same ? which : newThing()), trail(b, v1, 25, 14, which);
                auto v = b.vertices();
                b.writePose(nullptr, bones, &a, f, v.data());
                float middle[4][4];
                std::memcpy(middle, vt, sizeof vt);
                for (int i = 0; i < int(v.size()); ++i) {
                    constexpr int corners[] = {0, 1, 2, 1, 3, 2};
                    const int corner = corners[i % 6];
                    const double at = std::max(25. - 14, 25 - i / 6 - (corner >> 1) - (same ? 5 * (1 - double(f)) : 0));
                    const auto there = along(at);
                    const Vertex want = point(there[0], there[1] + (corner & 1 ? -.01f : .01f), 8, f > 0 ? middle : v0);
                    CHECK(std::abs(v[size_t(i)].x / v[size_t(i)].w - want.x / want.w) < 2e-2f &&
                          std::abs(v[size_t(i)].y / v[size_t(i)].w - want.y / want.w) < 2e-2f);
                }
                if (same && f == 0)
                    for (size_t i = 0; i < 8 * 6; ++i)
                        CHECK(std::abs(v[i].x / v[i].w - a.vertices()[i].x / a.vertices()[i].w) < 2e-2f);
            }
    }
    // Flat markers go with their world point between two ticks, seen through the blended camera, and how they stand beside it
    // changes evenly, too. Without the marker of the tick before they keep to where the point is now; after a cut, on a tick and
    // without a camera they are as they were drawn.
    {
        using Place = std::array<float, 2>;
        const auto on = [&](float x, const float (&view)[4][4]) -> Place {
            const Vertex v = point(x, 0, 8, view);
            return {v.x / v.w, v.y / v.w};
        };
        const auto triangle = [](DisplayList& list, Place at) {
            const Vertex flat[3] = {{at[0], at[1], .5f}, {at[0] + 10, at[1], .5f}, {at[0], at[1] + 10, .5f}};
            list.add({}, PrimType::Triangles, flat, 3);
        };
        const auto stands = [&](const DisplayList& before, const DisplayList& now, float f, Place at) {
            auto v = now.vertices();
            now.writePose(nullptr, bones, &before, f, v.data());
            return std::abs(v[0].x - at[0]) < 1e-2f && std::abs(v[0].y - at[1]) < 1e-2f && std::abs(v[1].x - at[0] - 10) < 1e-2f &&
                   std::abs(v[2].y - at[1] - 10) < 1e-2f && v[0].z == .5f && v[0].w == 1;
        };
        float middle[4][4];
        std::memcpy(middle, vt, sizeof vt);
        const auto mark = [&](DisplayList& list, const float (&view)[4][4], uint32_t cuts, float x, Place beside, uint32_t of, bool known = true) {
            const uint16_t camera = list.useCamera(scene, view, proj, cuts);
            if (known) list.setMarkerCamera(camera);
            const MarkerScope at(list, x, 0, 8, of, 1);
            const Place p = on(x, view);
            triangle(list, {p[0] + beside[0], p[1] + beside[1]});
        };
        const Thing whose, other;
        struct { uint32_t of; float to; Place beside; uint32_t cuts; bool known; float seen; Place seenBeside; } cases[] = {
            {whose, 2.5f, {0, 0}, 5, true, 2 + .5f * t, {4 - 4 * t, 8 - 8 * t}},
            {0, 2.5f, {3, 2}, 5, true, 2.5f, {3, 2}},
            {other, 2.5f, {3, 2}, 5, true, 2.5f, {3, 2}},
            {whose, 5.5f, {3, 2}, 5, true, 5.5f, {3, 2}},           // (3.5 m further on: another place)
            {whose, 2.5f, {300, 2}, 5, true, 2 + .5f * t, {300, 2}},  // (from one edge of the picture to the other)
            {whose, 2.5f, {3, 2}, 6, true, -1, {}},
            {whose, 2.5f, {3, 2}, 5, false, -1, {}},
        };
        for (const auto& c : cases) {
            DisplayList a, b;
            mark(a, v0, 5, 2, {4, 8}, whose, c.known);
            mark(b, v1, c.cuts, c.to, c.beside, c.of, c.known);
            const Place now{b.vertices()[0].x, b.vertices()[0].y};
            const Place then = c.seen < 0 ? now : on(c.seen, middle);
            CHECK(stands(a, b, t, {then[0] + c.seenBeside[0], then[1] + c.seenBeside[1]}));
            CHECK(stands(a, b, 1, now));
            CHECK(c.seen < 0 || std::abs(then[0] - now[0]) > 5);
        }
        // Another man where the first one lay in memory is not that man.
        {
            std::optional<Thing> man(std::in_place);
            const auto* address = &*man;
            DisplayList a, b;
            mark(a, v0, 5, 2, {4, 8}, *man);
            man.emplace();
            CHECK(&*man == address);
            mark(b, v1, 5, 2.5f, {3, 2}, *man);
            const Place then = on(2.5f, middle);
            CHECK(stands(a, b, t, {then[0] + 3, then[1] + 2}));
        }
        // Split views: the same man's name in each, by that view's camera
        float vb0[4][4], vb1[4][4], vbt[4][4];
        viewAt(1.0f, .1f, vb0), viewAt(1.2f, .1f, vb1), viewAt(1.0f + .2f * t, .1f, vbt);
        DisplayList a, b;
        for (DisplayList* list : {&a, &b}) {
            const bool now = list == &b;
            list->split = true;
            mark(*list, now ? v1 : v0, 5, now ? 2.5f : 2, {}, whose);
            list->secondView();
            mark(*list, now ? vb1 : vb0, 5, now ? 2.5f : 2, {}, whose);
        }
        auto v = b.vertices();
        b.writePose(nullptr, bones, &a, t, v.data());
        CHECK(std::abs(v[0].x - on(2 + .5f * t, middle)[0]) < 1e-2f && std::abs(v[3].x - on(2 + .5f * t, vbt)[0]) < 1e-2f);

        // What has no point in the world goes from one place in the picture to the other, a mark of the compass with the
        // camera's turn; once round is no way.
        for (const float turned : {.05f, -.05f}) for (const float from : {0.f, 3.12f}) {
            float before[4][4], after[4][4];
            viewAt(0, from, before), viewAt(0, from + turned, after);
            DisplayList older, newer;
            constexpr float perRadian = 400;
            for (DisplayList* list : {&older, &newer}) {
                const bool now = list == &newer;
                list->setMarkerCamera(list->useCamera(scene, now ? after : before, proj, 5));
                triangle(*list, {200 + (now ? turned * perRadian : 0), now ? 20.f : 24.f});
                list->recordHeading(0, 3, perRadian, 7);
                {
                    const MarkerScope flat(*list, whose, 2);
                    triangle(*list, now ? Place{120, 40} : Place{100, 60});
                }
                const auto first = uint32_t(list->vertices().size());
                triangle(*list, {200 + (now ? turned * perRadian : 0), 20});
                list->recordHeading(first, 3, perRadian, now ? 8 : 9);  // (one that has just come round the edge)
            }
            auto seen = newer.vertices();
            newer.writePose(nullptr, bones, &older, t, seen.data());
            CHECK(std::abs(seen[0].x - (200 + turned * perRadian * t)) < 2e-2f && std::abs(seen[0].y - (24 - 4 * t)) < 1e-3f);
            CHECK(std::abs(seen[3].x - (100 + 20 * t)) < 1e-3f && std::abs(seen[3].y - (60 - 20 * t)) < 1e-3f);
            CHECK(std::abs(seen[6].x - (200 + turned * perRadian * t)) < 2e-2f && seen[6].y == 20);
        }
    }
    // Cloth: a new mesh every tick, whose object goes along: both are on their way
    {
        DisplayList a, b, c;
        std::vector<MeshVertex> cloth(3), moved(3), out;
        for (int i = 0; i < 3; ++i) {
            cloth[size_t(i)].pos[0] = float(i), moved[size_t(i)].pos[0] = float(i) + .25f, moved[size_t(i)].pos[1] = 1;
            cloth[size_t(i)].uv[0] = moved[size_t(i)].uv[0] = .5f * float(i);
        }
        const auto record = [&](DisplayList& list, int node, MeshBufferId geometry, const float (&view)[4][4], float x,
                                const std::vector<MeshVertex>& vertices) {
            MeshUniforms u{};
            float at[4][4];
            std::memcpy(at, world, sizeof at);
            at[3][0] += x;
            modelView(at, view, u.modelView);
            std::memcpy(u.proj, proj, sizeof u.proj);
            PoseId id{scene, node, 0};
            id.camera = list.useCamera(scene, view, proj, 5);
            list.recordCloth(id, geometry, vertices);
            list.addMeshUniforms(u, id);
        };
        record(a, 7, 3, v0, 0, cloth);
        record(b, 7, 4, v1, .5f, moved);
        record(b, 8, 5, v1, .5f, moved);
        b.recordCloth({scene, 7, 0}, 4, moved);  // (another pass over it)
        CHECK(b.cloth().size() == 2 && b.cloth()[0].count == 3);
        CHECK(b.poseCloth(b.cloth()[0], &a, t, out) && out.size() == 3);
        for (int i = 0; i < 3; ++i) {
            CHECK(std::abs(out[size_t(i)].pos[0] - (float(i) + .25f * t)) < 1e-5f && std::abs(out[size_t(i)].pos[1] - t) < 1e-5f);
            CHECK(out[size_t(i)].uv[0] == .5f * float(i));
        }
        MeshUniforms rows[2]{};
        b.writePose(rows, nullptr, &a, t);
        float at[4][4], expected[4][4];
        std::memcpy(at, world, sizeof at);
        at[3][0] += .5f * t;
        modelView(at, vt, expected);
        CHECK(near(rows[0].modelView, expected, 1e-4f));
        CHECK(!b.poseCloth(b.cloth()[0], &a, 1, out) && !b.poseCloth(b.cloth()[0], nullptr, t, out));
        CHECK(!b.poseCloth(b.cloth()[1], &a, t, out));  // (it wasn't there)
        cloth.resize(2);
        record(c, 7, 3, v0, 0, cloth);
        CHECK(!b.poseCloth(b.cloth()[0], &c, t, out));
        a.trim();  // its level has gone
        CHECK(!b.poseCloth(b.cloth()[0], &a, t, out));
    }

    // a jump: the object 10 m further in one tick shows where it is now (through the blended camera)
    {
        DisplayList a, b;
        float moved[4][4];
        std::memcpy(moved, world, sizeof world);
        moved[3][0] += 10;
        build(a, v0, 5, world);
        build(b, v1, 5, moved);
        b.writePose(out, bones, &a, t);
        float held[4][4];
        modelView(moved, vt, held);
        CHECK(near(out[0].modelView, held, 1e-4f) && near(out[1].modelView, held, 1e-4f));
    }
    // ... unless it goes on as it did in the tick before: the blades of a rotor, 9 m from its middle, turn by 20 degrees a tick.
    // The first tick isn't known to be one of several, a jump out of the circle is none of them.
    {
        std::array<DisplayList, 6> ticks;
        std::array<std::array<float, 2>, 6> stood;
        for (int i = 0; i < 6; ++i) {
            const float angle = .35f * float(i), away = i == 4 ? 12.f : 0.f;
            stood[size_t(i)] = {9 * std::cos(angle), 9 * std::sin(angle) + away};
            float blade[4][4];
            std::memcpy(blade, world, sizeof world);
            blade[3][0] = stood[size_t(i)][0], blade[3][1] = stood[size_t(i)][1];
            build(ticks[size_t(i)], v0, 5, blade);
        }
        for (int i = 1; i < 6; ++i) for (const float f : {0.f, t, t}) {  // (as often as the screen asks for one)
            ticks[size_t(i)].writePose(out, bones, &ticks[size_t(i - 1)], f);
            const bool goesOn = i == 2 || i == 3;
            const auto &from = stood[size_t(goesOn ? i - 1 : i)], &to = stood[size_t(i)];
            float blade[4][4], seen[4][4];
            std::memcpy(blade, world, sizeof world);
            for (size_t k = 0; k < 2; ++k) blade[3][k] = from[k] + (to[k] - from[k]) * f;
            modelView(blade, v0, seen);
            CHECK(near(out[0].modelView, seen, 1e-4f));
        }
    }
    // camera cuts: a big move or turn, or the game's own cut signal with any move, shows the newest tick as it is
    auto cutCase = [&](const float (&view)[4][4], uint32_t cuts, bool cut) {
        DisplayList a, b;
        build(a, v0, 5, world);
        build(b, view, cuts, world);
        std::vector<Vertex> vb = b.vertices();
        b.writePose(out, bones, &a, t, vb.data());
        const bool newest = !std::memcmp(out[0].modelView, b.meshUniforms()[0].modelView, sizeof out[0].modelView) &&
                            !std::memcmp(out[1].modelView, b.meshUniforms()[1].modelView, sizeof out[1].modelView) &&
                            !std::memcmp(vb.data(), b.vertices().data(), vb.size() * sizeof(Vertex));
        CHECK(newest == cut);
    };
    float far[4][4], turned[4][4], tiny[4][4];
    viewAt(5.0f, 0.0f, far);
    viewAt(0.0f, 0.7f, turned);
    viewAt(0.05f, 0.0f, tiny);
    cutCase(far, 5, true);
    cutCase(turned, 5, true);
    cutCase(v1, 5, false);
    cutCase(tiny, 5, false);
    cutCase(tiny, 6, true);  // signalled: 5 cm is a cut
    // A camera newer than both ticks (the mouse look): the draws and the markers of its view are seen through it at
    // any fraction, 2D draws and other views stay, a cut shows the newest tick as it is.
    {
        float ahead[4][4], held[4][4];
        viewAt(.1f, .12f, ahead);
        modelView(world, ahead, held);
        auto& late = pb::late;
        std::memcpy(late.view, v1, sizeof v1);
        pb::M4 view, inverse, placed;
        pb::LoadAffine(view, v1), pb::LoadAffine(placed, ahead);
        CHECK(pb::Invert(inverse, view));
        pb::Mul(late.moved, placed, inverse);
        for (int m = 0; m < 3; ++m) {  // placed, a cut since the last tick, nothing placed
            DisplayList a, b;
            build(a, v0, 5, world);
            build(b, v1, m == 1 ? 6 : 5, world);
            const Vertex flat[3] = {{100, 50, .5f}, {110, 50, .5f}, {100, 60, .5f}};
            b.add({}, PrimType::Triangles, flat, 3);
            {
                const MarkerScope at(b, world[3][0], world[3][1], world[3][2]);
                b.add({}, PrimType::Triangles, flat, 3);
            }
            CHECK(b.vertices().size() == 9);
            late.valid = m != 2;
            const float x0 = b.vertices()[0].x / b.vertices()[0].w, x = held[3][0] * 600 / held[3][2] + kFrameWidth / 2;
            for (float f : {.25f, 1.f}) {
                auto vb = b.vertices();
                b.writePose(out, bones, &a, f, vb.data());
                const bool ours = m == 0 || (m == 1 && f == 1);  // (whole, it is the newest tick's own camera)
                CHECK(near(out[0].modelView, held, 1e-4f) == ours && near(out[1].modelView, held, 1e-4f) == ours);
                CHECK(!std::memcmp(&vb[3], flat, sizeof flat));
                CHECK((std::fabs(vb[0].x / vb[0].w - x) < 1e-2f) == ours);
                const float moved = ours ? x - x0 : 0;
                CHECK(std::fabs(vb[6].x - (100 + moved)) < 1e-2f && std::fabs(vb[7].x - (110 + moved)) < 1e-2f);
                CHECK(!ours || std::fabs(moved) > 10);
            }
        }
        late.valid = false;
    }
    // the math alone: the correction of an unmoved camera is the identity
    pb::CameraStep still = pb::StepCamera(v1, proj, v1, proj, false, 0.5);
    CHECK(still.valid);
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) CHECK(std::fabs(still.correction[r][k] - (r == k ? 1.0 : 0.0)) < 1e-9);
    const pb::M4 identM{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    const pb::M4 turnedM{{0, 0, -1, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 1}};
    CHECK(std::fabs(pb::TurnAngle(identM, turnedM) - 1.5707963) < 1e-6);
}

// The pictures between two ticks share what the first of them worked out (DisplayList::between), and with `held` only
// the rows that move are written again: the same bytes as a picture made from nothing, in every way they are drawn.
static void PosesBetweenTicks() {
    using fsw::scene::Mat4;
    using fsw::scene::Vec3;
    namespace pb = fsw::render::blend;
    const float proj[4][4] = {{600, 0, 0, 0}, {0, 600, 0, 0}, {2048, 2048, 8.0e6f, 1}, {0, 0, -1.6e6f, 0}};
    const auto turned = [](float yaw, float pitch, Vec3 at, float scale = 1) {
        const float c = std::cos(yaw), s = std::sin(yaw), d = std::cos(pitch), e = std::sin(pitch);
        Mat4 m{{{c, 0, -s, 0}, {s * e, d, c * e, 0}, {s * d, -e, c * d, 0}, {at.x, at.y, at.z, 1}}};
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k) m.m[r][k] *= scale;
        return m;
    };
    const auto viewFrom = [&](float yaw, Vec3 at) {
        Mat4 v;
        Inverse(turned(yaw, 0, at), &v);
        for (int r = 0; r < 4; ++r) v.m[r][3] = 0;
        return v;
    };
    const auto near = [](const float (&a)[4][4], const Mat4& b, float eps) {
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 3; ++k)
                if (std::fabs(a[r][k] - b.m[r][k]) > eps) return false;
        return true;
    };
    const Thing scene, room;  // the headset stands in the first
    const float bind[2][16] = {{1,0,0,0, 0,1,0,0, 0,0,1,0, -1,0,0,1}, {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,-.5f,0,1}};
    // What the tick `at` (0, 1, ..) looks like: rigid things that move, stand, jump to and fro and leave; a soldier whose
    // three materials share one palette, the second in two index runs; one whose bones are scaled; a second view
    const auto tick = [&](DisplayList& list, int at, const Mat4& view, uint32_t cuts) {
        const float x = float(at);
        const uint16_t camera = list.useCamera(scene, view.m, proj, cuts);
        const uint16_t other = list.useCamera(room, viewFrom(.02f * x, {0, 1, -2}).m, proj, 0);
        const auto rigid = [&](int node, const Mat4& world, uint16_t cam, const Mat4& seen, bool stable = true) {
            MeshUniforms u{};
            const Mat4 mv = Mul(world, seen);
            std::memcpy(u.modelView, mv.m, sizeof u.modelView);
            std::memcpy(u.proj, proj, sizeof proj);
            if (node == 5) u.proj[3][2] += 100;  // (a decal, a little nearer)
            u.ambient[0] = float(node) + x;
            list.addMeshUniforms(u, {cam == other ? room : scene, node, 0, 3, 0, cam, stable});
        };
        rigid(1, turned(.1f * x, .03f * x, {2 + .2f * x, 0, 8}), camera, view);
        rigid(2, turned(.4f, 0, {-2, 0, 9}), camera, view);
        rigid(3, turned(0, 0, {3 + 9 * float(at % 2), 0, 9}), camera, view);
        rigid(4 + 10 * at, turned(0, 0, {1, 1, 6}), camera, view);
        rigid(5, turned(.2f * x, 0, {1, 0, 7 + .1f * x}), camera, view);
        rigid(6, turned(0, 0, {1 + .1f * x, 0, 7}), camera, view, false);
        rigid(7, turned(.1f * x, 0, {.1f * x, 0, 4}, 1.3f), camera, view);
        rigid(8, turned(.1f * x, 0, {.3f * x, 1, 5}), other, viewFrom(.02f * x, {0, 1, -2}));
        const float two[2][16] = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 4,0,0,1}, {1,0,0,0, 0,1,0,0, 0,0,1,0, 4,1,0,1}};
        const auto soldier = [&](int node, float scale, float far) {
            float bones[2][16];
            for (int b = 0; b < 2; ++b) {
                const Mat4 m = Mul(turned(.3f * x + .1f * float(b), .1f * x, {.05f * x + far * float(at % 2), 0, 0}, scale), Mat4::FromFloats(two[b]));
                std::memcpy(bones[b], m.m, sizeof bones[b]);
            }
            const int32_t base = list.addBones(bones, 2, bind);
            for (int part : {0, 1, 1, 2}) {
                MeshUniforms u{};
                std::memcpy(u.modelView, view.m, sizeof u.modelView);
                std::memcpy(u.proj, proj, sizeof proj);
                u.mode[3] = base;
                list.addMeshUniforms(u, {scene, node, part, 3, 2, camera, true});
            }
        };
        soldier(20, 1, 0), soldier(21, 1.2f, 0), soldier(22, 1, 30);
        // a particle, projected on the CPU
        const VertexCameraScope scope(list, camera);
        const Vec3 p = TransformPoint({1, .3f * x, 6}, view);
        Vertex v[3]{};
        for (Vertex& o : v) {
            o.w = p.z, o.x = p.x * proj[0][0] + p.z * (proj[2][0] - (2048.0f - kFrameWidth / 2));
            o.y = p.y * proj[1][1] + p.z * (proj[2][1] - (2048.0f - kFrameHeight / 2));
            o.z = (p.z * proj[2][2] + proj[3][2]) / 16777216.0f;
        }
        list.add({}, PrimType::Triangles, v, 3);
        list.recordParticle(0, 3, 7, 8);
    };
    const auto same = [](const std::vector<MeshUniforms>& a, const std::vector<MeshUniforms>& b, const std::vector<float>& p, const std::vector<float>& q) {
        return !std::memcmp(a.data(), b.data(), a.size() * sizeof a[0]) && !std::memcmp(p.data(), q.data(), p.size() * 4);
    };
    fsw::stereo::Eye eye{viewFrom(.3f, {.5f, 1.6f, -1}), -.8f, 1.2f, 1, -1};
    for (int way = 0; way < 4; ++way) {  // flat; flat behind a cut; a headset; a headset behind a cut
        const bool headset = way >= 2, cut = way % 2;
        fsw::stereo::current = headset ? &eye : nullptr;
        fsw::stereo::anchor.scene = headset ? uint32_t(scene) : 0;
        DisplayList lists[2];
        std::vector<MeshUniforms> kept;
        std::vector<float> keptBones;
        uint64_t held = 0;
        for (int n = 0; n < 4; ++n) {  // the two lists in turns, as a game reuses them
            DisplayList &now = lists[n & 1], &old = lists[~n & 1];
            now.clear();
            const Mat4 view = viewFrom(.05f * float(n), {.1f * float(n) + (cut ? 7.f * float(n) : 0), 1.5f, -4});
            tick(now, n, view, cut ? uint32_t(n) : 0);
            const size_t rows = now.meshUniforms().size(), bones = now.boneMatrices().size();
            CHECK(rows == 20 && bones == 6 * 16);
            kept.resize(rows), keptBones.resize(bones);
            for (float f : {.2f, .7f, .4f, 1.f, .9f}) {
                std::vector<MeshUniforms> fresh(rows);
                std::vector<float> freshBones(bones);
                now.writePose(fresh.data(), freshBones.data(), n ? &old : nullptr, f);
                now.writePose(kept.data(), keptBones.data(), n ? &old : nullptr, f, nullptr, held);
                held = now.contents();
                CHECK(held && held != old.contents());
                CHECK(same(kept, fresh, keptBones, freshBones));
                {
                    // nothing left of another pair of ticks: a copy has a number of its own
                    const DisplayList again = now;
                    CHECK(again.contents() != now.contents());
                    std::vector<MeshUniforms> anew(rows);
                    std::vector<float> anewBones(bones);
                    again.writePose(anew.data(), anewBones.data(), n ? &old : nullptr, f);
                    CHECK(same(anew, fresh, anewBones, freshBones));
                }
                // The joints: each blended about its own pivot, all index runs from the one palette; scaled ones by
                // their numbers; the soldier who jumped stands where the newest tick has them
                const float t = n && !(cut && !headset) ? f : 1;
                for (int s = 0; s < 3; ++s)
                    for (int b = 0; b < 2; ++b) {
                        const size_t at = size_t(s * 2 + b) * 16;
                        const Mat4 z = Mat4::FromFloats(&now.boneMatrices()[at]), a = n ? Mat4::FromFloats(&old.boneMatrices()[at]) : z;
                        const Mat4 want = pb::Pose(a, z, s == 2 ? 1 : t, b ? Vec3{0, .5f, 0} : Vec3{1, 0, 0});
                        CHECK(!std::memcmp(&freshBones[at], want.m, sizeof want.m));
                    }
                if (!headset) continue;
                // A headset sees the world move on, whatever the game's own camera does
                const float x = float(n) - 1 + t;
                const Vec3 where = {2 + .2f * x, 0, 8}, seen = TransformPoint(where, eye.view);
                CHECK(std::fabs(fresh[0].modelView[3][0] - seen.x) < 1e-3f && std::fabs(fresh[0].modelView[3][1] - seen.y) < 1e-3f &&
                      std::fabs(fresh[0].modelView[3][2] - seen.z) < 1e-3f);
                CHECK(near(fresh[1].modelView, Mul(turned(.4f, 0, {-2, 0, 9}), eye.view), 1e-3f));
                CHECK(near(fresh[2].modelView, Mul(turned(0, 0, {3 + 9 * float(n % 2), 0, 9}), eye.view), 1e-3f));
                CHECK(std::fabs(fresh[4].proj[3][2] - fresh[0].proj[3][2] - 100) < 1);
                std::vector<Vertex> dust(now.vertices().size());
                now.writePose(fresh.data(), freshBones.data(), n ? &old : nullptr, f, dust.data());
                CHECK(std::fabs(dust[0].w - TransformPoint({1, .3f * x, 6}, eye.view).z) < 1e-3f);
            }
            if (n < 3) continue;
            // Nothing goes on from a level that is over, though the next one's scene lies at the same address
            old.trim();
            std::vector<MeshUniforms> between(rows), end(rows);
            std::vector<float> betweenBones(bones), endBones(bones);
            now.writePose(between.data(), betweenBones.data(), &old, .3f);
            now.writePose(end.data(), endBones.data(), nullptr, 1);
            CHECK(same(between, end, betweenBones, endBones));
        }
    }
    fsw::stereo::current = nullptr;
    fsw::stereo::anchor = {};
}

// A headset eye's exact culling: nothing with a vertex on screen is dropped, what lies wholly outside mostly is
static void EyeCulling() {
    unsigned seed = 77;
    const auto next = [&seed] { return float((seed = seed * 1664525 + 1013904223) >> 8) / 16777216.f; };
    MeshBuffer mesh;
    mesh.stride = sizeof(MeshVertex);
    float cx = 0, cy = 0, cz = 0;
    for (uint32_t tri = 0; tri < 900; ++tri) {
        if (tri % 50 == 0) cx = next() * 80 - 40, cy = next() * 20 - 10, cz = next() * 80 - 40;
        for (uint32_t k = 0; k < 3; ++k) {
            MeshVertex v;
            v.pos[0] = cx + next() * 2, v.pos[1] = cy + next() * 2, v.pos[2] = cz + next() * 2;
            const auto* bytes = reinterpret_cast<const uint8_t*>(&v);
            mesh.vertices.insert(mesh.vertices.end(), bytes, bytes + sizeof v);
            mesh.indices.push_back(tri * 3 + k);
        }
    }
    const auto pieces = MeshPieces(mesh);
    CHECK(pieces.size() == 15 && pieces.back().first + pieces.back().count == 2700);
    const float map[4] = {2.f / 640, -2.f / 448, 0.02f, -0.03f};
    size_t dropped = 0;
    for (int view = 0; view < 200; ++view) {
        MeshUniforms u{};
        const float a = next() * 6.283f;
        const float rows[4][4] = {{std::cos(a), 0, std::sin(a), 0}, {0, 1, 0, 0}, {-std::sin(a), 0, std::cos(a), 0},
                                  {next() * 60 - 30, next() * 4 - 2, next() * 60 - 30, 1}};
        const float proj[4][4] = {{300, 0, 0, 0}, {0, -280, 0, 0}, {2040, 2050, 8191, 1}, {0, 0, 670000, 0}};
        std::memcpy(u.modelView, rows, sizeof rows);
        std::memcpy(u.proj, proj, sizeof proj);
        u.frame[0] = 1728, u.frame[1] = 1824;
        // (indices that start and end inside pieces)
        MeshSpans spans;
        CHECK(VisibleSpans(pieces, 30, 2640, u, map, spans));
        std::vector<char> drawn(2700);
        uint32_t last = 0;
        for (const auto& [from, count] : spans) {
            CHECK(count && count % 3 == 0 && from >= 30 && from + count <= 2670 && from >= last);
            last = from + count;
            std::fill_n(drawn.begin() + from, count, 1);
        }
        for (uint32_t i = 30; i < 2670; ++i) {
            if (drawn[i / 3 * 3]) continue;
            ++dropped;
            MeshVertex v;
            std::memcpy(&v, mesh.vertices.data() + i * sizeof v, sizeof v);
            float e[3], c[4];
            for (int k = 0; k < 3; ++k)
                e[k] = u.modelView[3][k] + u.modelView[0][k] * v.pos[0] + u.modelView[1][k] * v.pos[1] + u.modelView[2][k] * v.pos[2];
            for (int k = 0; k < 4; ++k) c[k] = u.proj[3][k] + u.proj[0][k] * e[0] + u.proj[1][k] * e[1] + u.proj[2][k] * e[2];
            const float x = (c[0] - u.frame[0] * c[3]) * map[0] + map[2] * c[3], y = (c[1] - u.frame[1] * c[3]) * map[1] + map[3] * c[3];
            CHECK(!(std::fabs(x) <= c[3] && std::fabs(y) <= c[3] && c[2] / 16777216.f <= c[3]));
        }
        u.mode[2] = kMeshSkinned;
        CHECK(!VisibleSpans(pieces, 30, 2640, u, map, spans));  // bones move the vertices: drawn whole
    }
    CHECK(dropped > 200 * 2640 / 4);
}

// One pass for both eyes (render/eye_step.h): the right eye's picture from the left one's is the one it would have drawn
// itself, and the culling keeps what either of them sees
static void EyesTogether() {
    unsigned seed = 4711;
    const auto next = [&seed] { return float((seed = seed * 1664525 + 1013904223) >> 8) / 16777216.f; };
    MeshBuffer mesh;
    mesh.stride = sizeof(MeshVertex);
    for (uint32_t tri = 0; tri < 2560; ++tri) {
        const float turn = float(tri / 64) * .16f, away = 3 + float(tri / 64 % 7) * 5;
        for (uint32_t k = 0; k < 3; ++k) {
            MeshVertex v;
            v.pos[0] = std::sin(turn) * away + next(), v.pos[1] = next() * 6 - 3, v.pos[2] = std::cos(turn) * away + next();
            const auto* bytes = reinterpret_cast<const uint8_t*>(&v);
            mesh.vertices.insert(mesh.vertices.end(), bytes, bytes + sizeof v);
            mesh.indices.push_back(tri * 3 + k);
        }
    }
    const auto pieces = MeshPieces(mesh);
    const float map[4] = {2.f / 640, 2.f / 448, 0.02f, -0.03f};
    size_t kept = 0, oneEyed = 0;
    for (int view = 0; view < 200; ++view) {
        stereo::Eye eyes[2]{};
        for (int i = 0; i < 2; ++i) {
            eyes[i].left = -1.1f + next() * .4f, eyes[i].right = .7f + next() * .4f;
            eyes[i].up = .8f + next() * .2f, eyes[i].down = -1 + next() * .2f;
        }
        eyes[1].move = {-.063f - next() * .01f, next() * .002f, 0};
        double proj[2][4][4] = {{{300, 0, 0, 0}, {0, -280, 0, 0}, {2047.5, 2047.5, 8191.5, 1}, {0, 0, 838000, 0}}};
        std::memcpy(proj[1], proj[0], sizeof proj[0]);
        for (int i = 0; i < 2; ++i) stereo::project(proj[i], eyes[i], kFrameWidth, kFrameHeight);
        const auto step = stereo::eyeStep(proj[0], proj[1], eyes[1].move.x, eyes[1].move.y, 1728, 1824);
        CHECK(step.stereo);
        for (int point = 0; point < 50; ++point) {
            const double v[3] = {next() * 20 - 10, next() * 8 - 4, next() * 40 - 2};
            for (int k = 0; k < 2; ++k) {
                const double offset = k ? 1824 : 1728, at = k ? eyes[1].move.y : eyes[1].move.x;
                const double left = v[k] * proj[0][k][k] + v[2] * (proj[0][2][k] - offset);
                const double right = (v[k] + at) * proj[1][k][k] + v[2] * (proj[1][2][k] - offset);
                CHECK(std::fabs(left * step.scale[k] + v[2] * step.lean[k] + step.shift[k] - right) < .01);
            }
        }
        MeshUniforms u[2]{};
        const float angle = next() * 6.283f;
        for (int i = 0; i < 2; ++i) {
            const float rows[4][4] = {{std::cos(angle), 0, std::sin(angle), 0}, {0, 1, 0, 0}, {-std::sin(angle), 0, std::cos(angle), 0},
                                      {eyes[i].move.x, eyes[i].move.y, 0, 1}};
            std::memcpy(u[i].modelView, rows, sizeof rows);
            for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) u[i].proj[r][c] = float(proj[i][r][c]);
            u[i].frame[0] = 1728, u[i].frame[1] = 1824;
        }
        const auto drawn = [&](const MeshUniforms& row, const stereo::EyeStep* right) {
            MeshSpans spans;
            CHECK(VisibleSpans(pieces, 0, uint32_t(mesh.indices.size()), row, map, spans, right));
            std::vector<char> out(mesh.indices.size());
            for (const auto& [from, count] : spans) std::fill_n(out.begin() + from, count, 1);
            return out;
        };
        const auto left = drawn(u[0], nullptr), right = drawn(u[1], nullptr), both = drawn(u[0], &step);
        for (size_t i = 0; i < both.size(); ++i) {
            CHECK(both[i] == (left[i] | right[i]));
            kept += both[i];
            oneEyed += left[i] != right[i];
        }
    }
    CHECK(kept && oneEyed);
    // Whether they look the same way: a runtime works out each eye's turn by itself, so the last digits differ
    for (int i = 0; i < 20000; ++i) {
        const auto turned = [](const scene::Quat& q, float s) {  // about its own y axis; `s`: the sine of half the angle
            const float c = std::sqrt(1 - s * s);
            return scene::Quat{q.x * c - q.z * s, q.y * c + q.w * s, q.z * c + q.x * s, q.w * c - q.y * s};
        };
        const float a = next() * 6.283f, b = next() * 6.283f, h = next(), k = std::sqrt(1 - h * h), out = next() * .1f;
        const scene::Quat head{std::sin(a) * k, std::cos(a) * k, std::sin(b) * h, std::cos(b) * h};
        const auto eye = turned(turned(head, out), -out);
        CHECK(stereo::angleBetween(head, eye) < stereo::kSameWay / 50);
        CHECK(stereo::angleBetween(head, scene::Quat{-eye.x, -eye.y, -eye.z, -eye.w}) < stereo::kSameWay / 50);
        CHECK(stereo::angleBetween(head, turned(head, 1e-4f)) > stereo::kSameWay);
    }
}

// The bound that lets a mesh draw do without discard: no vertex the programs shade lies below it
static void LowestAlpha() {
    unsigned seed = 99;
    const auto pick = [&seed](unsigned n) { return ((seed = seed * 1664525 + 1013904223) >> 8) % n; };
    unsigned above = 0;
    for (int i = 0; i < 20000; ++i) {
        MeshUniforms u[2]{};
        const unsigned low = pick(256);
        for (auto& row : u) {
            row.mode[0] = int(pick(3)), row.mode[1] = int(pick(3)), row.mode[2] = int(pick(8)) | (pick(8) ? 0 : kMeshEnv);
            for (float& m : row.material) m = pick(4) ? 1.f : float(pick(300)) / 200;
        }
        const unsigned bound = LowestMeshAlpha(u, 0, low);
        above += bound != 0;
        for (const auto& row : u) {
            if ((row.mode[2] & kMeshEnv) && row.mode[1] == 1) { CHECK(bound <= 128); continue; }  // (mesh.vert: 128)
            MeshVertex v;
            v.normal[1] = 1, v.flags = pick(2);
            CHECK(scene::ShadeVertex(row, v, (low + pick(256 - low)) << 24 | 0x808080, nullptr).rgba[3] >= bound);
        }
    }
    CHECK(above > 10000);
    MeshUniforms shadow{};
    shadow.mode[0] = kMeshShadow;
    CHECK(!LowestMeshAlpha({&shadow, 1}, 0, 255) && !LowestMeshAlpha({}, 0, 255));
}

// Particles cut to what can be seen of them: no pixel that passes the alpha test is lost
static void QuadCutouts() {
    const auto inside = [](const Cutout::Shape& s, float u, float v) {
        for (int i = 0; i < s.count; ++i) {
            const float *a = s.at[i], *b = s.at[(i + 1) % s.count];
            if ((b[0] - a[0]) * (v - a[1]) - (b[1] - a[1]) * (u - a[0]) < -1e-5f) return false;
        }
        return s.count > 2;
    };
    const auto area = [](const Cutout::Shape& s) {
        float sum = 0;
        for (int i = 0, j = s.count - 1; i < s.count; j = i++) sum += (s.at[j][0] * s.at[i][1] - s.at[i][0] * s.at[j][1]) / 2;
        return sum;
    };
    for (int kind = 0; kind < 4; ++kind) {
        const int w = kind == 1 ? 16 : 32, h = kind == 2 ? 16 : 32;
        std::vector<uint8_t> alpha(size_t(w * h));
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                // a round spot off the middle, one with a ragged edge, a leaning streak, a spot over the edges (its other
                // parts are in the other corners when the texture repeats)
                const float dx = (float(x) + .5f) / float(w) - (kind == 3 ? .05f : .55f), dy = (float(y) + .5f) / float(h) - (kind == 3 ? .95f : .45f);
                float a = 255 - 700 * std::hypot(dx, dy) + (kind == 1 ? float((x * 37 + y * 101) % 60) : 0.f);
                if (kind == 2) a = 200 - 1500 * std::fabs(dx + dy) - 900 * std::max(0.f, std::fabs(dx - dy) - .5f);
                alpha[size_t(y * w + x)] = uint8_t(std::clamp(a, 0.f, 255.f));
            }
        const auto cutout = Cutout::make(w, h, alpha.data());
        CHECK(!cutout == (kind == 3));
        if (!cutout) continue;
        CHECK(cutout->width() == w && cutout->height() == h);
        int lost = 0;
        float last = 1.001f;
        for (unsigned least : {1u, 2u, 5u, 9u, 10u, 33u, 64u, 100u, 129u, 200u, 255u, 256u, 640u}) {
            const auto& shape = cutout->shape(least);
            CHECK(area(shape) <= last);
            last = area(shape) + 1e-5f;
            for (int j = 0; j < 101; ++j)
                for (int i = 0; i < 101; ++i) {
                    const float u = float(i) / 100, v = float(j) / 100, x = u * float(w) - .5f, y = v * float(h) - .5f;
                    const float fx = x - std::floor(x), fy = y - std::floor(y);
                    const auto texel = [&](int ox, int oy) {
                        return float(alpha[size_t((int(std::floor(y)) + oy + h) % h * w + (int(std::floor(x)) + ox + w) % w)]);
                    };
                    const float a = (texel(0, 0) * (1 - fx) + texel(1, 0) * fx) * (1 - fy) + (texel(0, 1) * (1 - fx) + texel(1, 1) * fx) * fy;
                    lost += std::floor(a + .5f) >= float(least) && !inside(shape, u, v);
                }
        }
        CHECK(!lost);
        CHECK(!cutout->shape(256).count);
        if (kind == 0) CHECK(area(cutout->shape(1)) < .6f && area(cutout->shape(128)) < .2f);
    }
    std::vector<uint8_t> full(64, 128);
    CHECK(!Cutout::make(8, 8, full.data()));

    std::vector<uint8_t> spot(8 * 8);
    spot[8 * 3 + 3] = spot[8 * 3 + 4] = spot[8 * 4 + 3] = spot[8 * 4 + 4] = 75;
    const auto cutout = Cutout::make(8, 8, spot.data());
    CHECK(cutout);
    if (!cutout) return;
    // A quad that leans away from the eye (homogeneous corners), 100 frame pixels wide
    const auto quad = [](float size, uint8_t alpha) {
        std::vector<Vertex> v(6);
        const float place[4][4] = {{100, 100, .5f, 1}, {100 + size, 100, .5f, 1}, {200, 200 + size, .25f, 2}, {200 + size, 200 + size, .25f, 2}};
        const int order[6] = {0, 1, 2, 1, 2, 3};
        for (int i = 0; i < 6; ++i) {
            const float* c = place[order[i]];
            v[size_t(i)].x = c[0], v[size_t(i)].y = c[1], v[size_t(i)].z = c[2], v[size_t(i)].w = c[3];
            v[size_t(i)].s = float(order[i] & 1), v[size_t(i)].t = float(order[i] >> 1), v[size_t(i)].r = 9, v[size_t(i)].a = alpha, v[size_t(i)].fog = 77;
        }
        return v;
    };
    const auto big = quad(200, 128);
    CHECK(WholeQuads(big.data(), 6));
    std::vector<Vertex> out(2);
    CHECK(CutQuads(big.data(), 6, *cutout, 5, 1, 1, out) && out.size() > 5 && (out.size() - 2) % 3 == 0);
    float sum = 0;
    for (size_t i = 2; i + 2 < out.size(); i += 3) {
        const Vertex *a = &out[i], *b = a + 1, *c = a + 2;
        sum += std::fabs((b->s - a->s) * (c->t - a->t) - (b->t - a->t) * (c->s - a->s)) / 2;
    }
    CHECK(near(sum, area(cutout->shape(5)), 1e-4f) && sum < .35f);
    for (size_t i = 2; i < out.size(); ++i) {
        const Vertex& v = out[i];
        CHECK(near(v.x, 100 + 200 * v.s + 100 * v.t, 1e-2f) && near(v.y, 100 + 300 * v.t, 1e-2f) && near(v.w, 1 + v.t) &&
              near(v.z, .5f - .25f * v.t) && v.r == 9 && v.a == 128 && v.fog == 77 && v.q == 1);
    }
    // Nothing passes: nothing is left. Small on the screen, or not flat: drawn whole
    out.clear();
    const auto faint = quad(200, 4);
    CHECK(CutQuads(faint.data(), 6, *cutout, 5, 1, 1, out) && out.empty());
    CHECK(!CutQuads(big.data(), 6, *cutout, 5, .1f, .1f, out) && out.empty());
    auto bent = big;
    bent[5].x += 30;
    CHECK(!CutQuads(bent.data(), 6, *cutout, 5, 1, 1, out) && out.empty());
    // A corner behind the eye is large; beside it a small one stays whole
    auto both = quad(200, 128);
    for (Vertex& v : both) v.w -= 1.5f;
    const auto small = quad(4, 128);
    both.insert(both.end(), small.begin(), small.end());
    CHECK(CutQuads(both.data(), 12, *cutout, 5, 1, 1, out) && out.size() > 6 && out[out.size() - 1].x == small[5].x);

    // The list knows such draws, and forgets it when others join them
    DrawState s;
    s.blend.enable = true;
    s.texture = 3;
    DisplayList list;
    list.add(s, PrimType::Triangles, big.data(), 6);
    list.add(s, PrimType::Triangles, small.data(), 6);
    CHECK(list.draws().size() == 1 && list.draws()[0].quads && list.draws()[0].count == 12);
    auto shaded = big;
    shaded[4].g = 1;
    CHECK(!WholeQuads(shaded.data(), 6));
    list.add(s, PrimType::Triangles, shaded.data(), 6);
    CHECK(list.draws().size() == 1 && !list.draws()[0].quads);
    list.clear();
    list.add(s, PrimType::Triangles, big.data(), 6);
    list.add(s, PrimType::Sprites, big.data(), 2);
    CHECK(list.draws().size() == 1 && !list.draws()[0].quads);
}

int main() {
    EyeCulling();
    EyesTogether();
    LowestAlpha();
    CHECK(threadLimit("", 0) == 1 && threadLimit("auto", 16) == 4);
    CHECK(threadLimit("1", 16) == 1 && threadLimit("2", 1) == 2);
    CHECK(threadLimit("99", 2) == maxThreads && threadLimit("-1", 2) == 2);
    CHECK(threadLimit("3abc", 2) == 2 && threadLimit("0", 3) == 3);
    CHECK(threadLimit("8", 3, 3) == 3 && threadLimit("1", 3, 3) == 1 && threadLimit("", 0, 3) == 1);
    {
        ReserveHelpers first;
        { ReserveHelpers second; CHECK(ReserveHelpers::active()); }
        CHECK(ReserveHelpers::active());
        const auto caller = std::this_thread::get_id();
        std::array<std::thread::id, maxThreads> ranOn{};
        parallel(maxThreads, [&](unsigned i) { ranOn[i] = std::this_thread::get_id(); });
        for (auto id : ranOn) CHECK(id == caller);
    }
    CHECK(!ReserveHelpers::active());
    std::array<unsigned, maxThreads> slots{};
    for (unsigned round = 1; round <= 64; ++round) {
        const unsigned n = 1 + round % threadCount();
        parallel(n, [&](unsigned i) { slots[i] = round * 10 + i; });
        for (unsigned i = 0; i < n; ++i) CHECK(slots[i] == round * 10 + i);
    }
    ModelClipRows();
    HighRefresh();
    PosesBetweenTicks();
    PcGamma();
    Remap();
    Blend();
    Tests();
    SceneReadVisibility();
    DrawViewMapping();
    Layout();
    Submission();
    SharedWorker();
    UniformStream();
    RetainedUniforms();
    List();
    Layer();
    FontLayout();
    Ortho();
    Vif();
    Vu1();
    Lod();
    HalfSizeBlur();
    Effects();
    FogOfWar();
    FogBounds();
    FaintParticles();
    CutoutAlpha();
    MeshAlphaBounds();
    SlimPrograms();
    ToneProgram();
    DualColours();
    DualInstances();
    FogDepth();
    SimpleDual();
    LightmapMerge();
    Ranges();
    QuadCutouts();
    if (g_failures == 0) std::puts("render_tests: ok");
    return g_failures;
}
