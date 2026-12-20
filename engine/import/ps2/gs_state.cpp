#include "import/ps2/gs_state.h"

namespace fsw::render {
namespace {
// One linear term: coefficient of a colour (Cs or Cd) as k0 + k1 * C, C the ALPHA.C coefficient.
struct Term { int k0 = 0, k1 = 0; };

// The factor giving `t` for coefficient source `c` (0 As, 1 Ad, 2 FIX); sign separately. False if none does.
bool FactorFor(Term t, uint32_t c, BlendFactor* f, bool* negative) {
    *negative = false;
    if (t.k0 < 0 || (t.k0 == 0 && t.k1 < 0)) {
        t.k0 = -t.k0;
        t.k1 = -t.k1;
        *negative = true;
    }
    const BlendFactor plain = c == 0 ? BlendFactor::SrcAlpha : c == 1 ? BlendFactor::DstAlpha : BlendFactor::Constant;
    const BlendFactor inv = c == 0 ? BlendFactor::OneMinusSrcAlpha : c == 1 ? BlendFactor::OneMinusDstAlpha : BlendFactor::OneMinusConstant;
    if (t.k0 == 0 && t.k1 == 0) *f = BlendFactor::Zero;
    else if (t.k0 == 1 && t.k1 == 0) *f = BlendFactor::One;
    else if (t.k0 == 0 && t.k1 == 1) *f = plain;
    else if (t.k0 == 1 && t.k1 == -1) *f = inv;
    else return false;  // 1 + C, 2, ...
    return true;
}
}  // namespace

BlendDesc TranslateBlend(const gs::Alpha& alpha, bool abe) {
    BlendDesc d;
    if (!abe) return d;  // source replaces
    d.enable = true;
    d.constant = float(alpha.fix) / 128.0f;
    // A, B, D select 0 Cs, 1 Cd, 2 zero (3 is reserved: treated as zero)
    Term s, t;  // coefficients of Cs and Cd
    auto add = [&](uint32_t sel, int k0, int k1) {
        if (sel == 0) s.k0 += k0, s.k1 += k1;
        else if (sel == 1) t.k0 += k0, t.k1 += k1;
    };
    add(alpha.a, 0, 1);
    add(alpha.b, 0, -1);
    add(alpha.d, 1, 0);
    const uint32_t c = alpha.c > 2 ? 2 : alpha.c;
    bool sn = false, tn = false;
    const bool okS = FactorFor(s, c, &d.src, &sn), okT = FactorFor(t, c, &d.dst, &tn);
    if (!okS || !okT) {
        // not expressible (e.g. Cs * (1 + C) - Cd * C): keep the dominant term so the result stays close
        d.exact = false;
        if (!okS) d.src = BlendFactor::One;
        if (!okT) d.dst = BlendFactor::Zero;
    }
    if (sn && tn) {  // both negative: the result clamps to 0
        d.src = d.dst = BlendFactor::Zero;
        d.op = BlendOp::Add;
    } else if (sn) {
        d.op = BlendOp::ReverseSubtract;  // dst * fd - src * fs
    } else if (tn) {
        d.op = BlendOp::Subtract;  // src * fs - dst * fd
    }
    if (c == 2 && alpha.fix > 0x80 && (d.src == BlendFactor::Constant || d.dst == BlendFactor::Constant ||
                                       d.src == BlendFactor::OneMinusConstant || d.dst == BlendFactor::OneMinusConstant))
        d.exact = false;  // FIX > 1.0 (constants clamp to 1)
    return d;
}

CompareOp DepthCompare(const gs::Test& test) {
    if (!test.zte) return CompareOp::Always;
    switch (test.ztst) {
    case 0: return CompareOp::Never;
    case 2: return CompareOp::GreaterOrEqual;
    case 3: return CompareOp::Greater;
    default: return CompareOp::Always;
    }
}

AlphaTestDesc TranslateAlphaTest(const gs::Test& test) {
    AlphaTestDesc a;
    if (!test.ate) return a;
    // ATST 0 NEVER 1 ALWAYS 2 LESS 3 LEQUAL 4 EQUAL 5 GEQUAL 6 GREATER 7 NOTEQUAL: CompareOp's order
    a.test = CompareOp(test.atst & 7);
    a.ref = test.aref;
    a.fail = AlphaFail(test.afail & 3);
    return a;
}

TexFunc TranslateTexFunc(const gs::Tex0& tex0) { return TexFunc(tex0.tfx & 3); }

SamplerDesc TranslateSampler(const gs::Tex1& tex1, const gs::Clamp& clamp) {
    SamplerDesc s;
    s.mag = tex1.mmag ? Filter::Linear : Filter::Nearest;
    // MMIN: 0 NEAREST 1 LINEAR 2 NEAREST_MIPMAP_NEAREST 3 NEAREST_MIPMAP_LINEAR 4 LINEAR_MIPMAP_NEAREST
    // 5 LINEAR_MIPMAP_LINEAR
    s.min = (tex1.mmin == 1 || tex1.mmin == 4 || tex1.mmin == 5) ? Filter::Linear : Filter::Nearest;
    s.mipmap = tex1.mmin >= 2 && tex1.mxl > 0;
    s.mipLinear = tex1.mmin == 3 || tex1.mmin == 5;
    auto w = [](uint32_t m) { return m == 0 ? Wrap::Repeat : m == 1 ? Wrap::Clamp : m == 2 ? Wrap::RegionClamp : Wrap::RegionRepeat; };
    s.wrapU = w(clamp.wms);
    s.wrapV = w(clamp.wmt);
    return s;
}

void TranslateRegion(const gs::Clamp& clamp, float out[4]) {
    out[0] = float(clamp.minu);
    out[1] = float(clamp.maxu);
    out[2] = float(clamp.minv);
    out[3] = float(clamp.maxv);
}

MipLod TranslateLod(const gs::Tex1& tex1, int levels) {
    MipLod l;
    l.k = float(tex1.k) / 16.0f;
    l.lScale = float(1u << tex1.l);
    l.fixed = tex1.lcm != 0;
    l.mipmap = tex1.mmin >= 2 && tex1.mmin <= 5;
    const int top = levels > 0 ? levels - 1 : 0;
    l.maxLevel = l.mipmap ? float(int(tex1.mxl) < top ? int(tex1.mxl) : top) : 0.0f;
    l.nearestLevel = tex1.mmin == 2 || tex1.mmin == 4;
    return l;
}

void TranslateMaterial2D(uint64_t tex0, uint64_t tex1, uint64_t clamp, uint64_t alpha, uint64_t test, bool abe,
                         int levels, Material2D* m) {
    const gs::Tex0 t0 = gs::Tex0::decode(tex0);
    const gs::Tex1 t1 = gs::Tex1::decode(tex1);
    const gs::Clamp cl = gs::Clamp::decode(clamp);
    m->texFunc = TranslateTexFunc(t0);
    m->texAlpha = t0.tcc;
    m->sampler = TranslateSampler(t1, cl);
    TranslateRegion(cl, m->region);
    m->lod = TranslateLod(t1, levels);
    m->blend = TranslateBlend(gs::Alpha::decode(alpha), abe);
    const AlphaTestDesc at = TranslateAlphaTest(gs::Test::decode(test));
    m->alphaTest = at.test;
    m->alphaRef = uint8_t(at.ref);
    m->alphaFail = at.fail;
}

}  // namespace fsw::render
