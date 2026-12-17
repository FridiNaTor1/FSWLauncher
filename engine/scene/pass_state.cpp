#include "scene/pass_state.h"

namespace fsw::scene {

using namespace fsw::render;

int AlphaFromFloat(float v) {
    const int i = int(v * 128.0f);
    return i - (i > 0 ? 1 : 0);
}

PassBlend BlendTypeState(int type, float alphaRef, float fix, bool depthTest) {
    PassBlend p;
    using F = BlendFactor;
    const float f = float(AlphaFromFloat(fix) & 0xff) / 128.0f;  // the constant factor
    const uint8_t ref = uint8_t(AlphaFromFloat(alphaRef) & 0xff);
    // blend: src factor, dst factor, op, constant; test: none / >= / >
    enum Test { None, Ge, Gt };
    auto set = [&](Test t, F src, F dst, BlendOp op, float constant) {
        p.known = true;
        p.blend.enable = true;
        p.blend.src = src;
        p.blend.dst = dst;
        p.blend.op = op;
        p.blend.constant = constant;
        p.alphaTest = t == Ge ? CompareOp::GreaterOrEqual : t == Gt ? CompareOp::Greater : CompareOp::Always;
        p.alphaRef = t == None ? 0 : ref;
    };
    const BlendOp add = BlendOp::Add, rsub = BlendOp::ReverseSubtract;
    switch (type) {
    case 0x0: set(Gt, F::SrcAlpha, F::OneMinusSrcAlpha, add, 0.0f); break;
    case 0x1: set(Ge, F::Constant, F::Zero, add, 1.0f); break;
    case 0x2: set(None, F::DstAlpha, F::OneMinusDstAlpha, add, 0.0f); break;
    case 0x3: set(Gt, F::SrcAlpha, F::One, add, 0.0f); break;
    case 0x4: set(None, F::DstAlpha, F::One, add, 0.0f); break;
    case 0x5: set(Ge, F::Constant, F::Zero, add, f); break;
    case 0x6: set(Ge, F::Constant, F::One, add, f); break;
    case 0x7: set(Ge, F::Constant, F::OneMinusConstant, add, f); break;
    case 0x8: set(Ge, F::Zero, F::SrcAlpha, add, 0.0f); break;
    case 0x9: set(Gt, F::SrcAlpha, F::One, rsub, 0.0f); break;
    case 0xa: set(Gt, F::OneMinusSrcAlpha, F::SrcAlpha, add, 0.0f); break;
    case 0xb: set(Gt, F::Constant, F::Constant, rsub, f); break;
    case 0xc: set(Gt, F::One, F::SrcAlpha, add, 0.0f); break;
    case 0xd: set(Ge, F::SrcAlpha, F::Zero, add, 1.0f); break;
    case 0xe:  // the alpha test always passes; the destination alpha test (not reproduced) decides
        set(None, F::Zero, F::Constant, add, f);
        break;
    case 0xf:
        set(Gt, F::SrcAlpha, F::OneMinusSrcAlpha, add, 0.0f);
        p.alphaFail = AlphaFail::ColourOnly;
        break;
    case 0x10: set(None, F::One, F::Constant, add, f); break;
    case 0x11: set(None, F::Constant, F::Constant, rsub, 1.0f); break;
    case 0x12: set(None, F::One, F::Constant, add, 1.0f); break;
    default:  // the state is left as it was: the frame's defaults (source alpha blend, no test, depth always)
        p.blend.enable = true;
        p.blend.src = F::SrcAlpha;
        p.blend.dst = F::OneMinusSrcAlpha;
        p.blend.constant = 0.0f;
        return p;
    }
    p.depthTest = depthTest ? CompareOp::GreaterOrEqual : CompareOp::Always;
    return p;
}

void LayerTexture(const TextureSampling& t, uint16_t flags, DrawState* s) {
    s->texFunc = TexFunc::Modulate;
    s->texAlpha = (flags & kLayerNoTextureAlpha) == 0;
    SamplerDesc& sd = s->sampler;
    MipLod& lod = s->lod;
    sd.mag = Filter::Linear;
    lod.k = float(t.k) / 16.0f;
    lod.lScale = float(1u << (t.l & 3));
    lod.fixed = false;
    lod.gradients = t.gradients;
    if (flags & kLayerRenderTexture) {
        sd.min = Filter::Nearest;
        sd.mipmap = false;
        sd.mipLinear = true;
        sd.wrapU = sd.wrapV = Wrap::Repeat;
        lod.mipmap = true;
        lod.maxLevel = 0.0f;
        lod.nearestLevel = false;
        return;
    }
    const int top = t.levels > 1 ? t.levels - 1 : 0;
    const int filter = t.filter & 7;
    sd.min = (filter == 1 || filter == 4 || filter == 5) ? Filter::Linear : Filter::Nearest;
    sd.mipmap = filter >= 2 && top > 0;
    sd.mipLinear = filter == 3 || filter == 5;
    sd.wrapU = (flags & kLayerRepeatU) ? Wrap::Repeat : Wrap::Clamp;
    sd.wrapV = (flags & kLayerRepeatV) ? Wrap::Repeat : Wrap::Clamp;
    lod.mipmap = filter >= 2 && filter <= 5;
    lod.maxLevel = lod.mipmap ? float(top) : 0.0f;
    lod.nearestLevel = filter == 2 || filter == 4;
}

}  // namespace fsw::scene
