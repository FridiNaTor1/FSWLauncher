#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"

#include <algorithm>
#include <mutex>

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "render/gpu.h"

namespace fswth {

#ifndef __vita__  // (gxm/programs.h)
static const uint32_t s_ZeroVertex[] = {
#include "zero.vert.inc"
};
static const uint32_t s_ShadowVertex[] = {
#include "zero_shadow.vert.inc"
};
static const uint32_t s_ZeroFragment[] = {
#include "zero.frag.inc"
};
static const uint32_t s_ZeroSamples[] = {
#include "zero_samples.frag.inc"
};
static const uint32_t s_ShadowFragment[] = {
#include "zero_shadow.frag.inc"
};
#endif

static const struct {
    const char *name;
    const uint32_t *vertex;
    size_t vertexBytes;
    const uint32_t *fragment;
    size_t fragmentBytes;
} s_Shaders[GPU_SHADER_COUNT] = {
        {"none", nullptr, 0, nullptr, 0},
#ifdef __vita__
        {"zero", nullptr, 0, nullptr, 0},
        {"shadow", nullptr, 0, nullptr, 0},
#else
        {"zero", s_ZeroVertex, sizeof s_ZeroVertex, s_ZeroFragment, sizeof s_ZeroFragment},
        {"shadow", s_ShadowVertex, sizeof s_ShadowVertex, s_ShadowFragment, sizeof s_ShadowFragment},
#endif
};

XBShader::XBShader()
    : _pVSH(nullptr), _pPSH(nullptr), _Caps(0), _ID(0x60000000), _Key(0), _VSH(VSH_ILLEGAL), _PSH(PSH_ILLEGAL),
      _Programs() {}

void XBShader::CalcCaps() {
    _Caps = 0;
}

uint32_t XBShader::GetProgram(int alphaTest, int flatStage) {
    // The light of the sun has the alpha 0 anyway
    if (alphaTest & 16 && _pPSH && _pPSH->pixel == PIXEL_AMBIENT && (_pPSH->with & (WITH_SUN | WITH_BASE)) == WITH_SUN)
        alphaTest &= ~16;
    std::atomic<uint32_t> &program = _Programs[flatStage][alphaTest];
    if (const uint32_t made = program.load(std::memory_order_relaxed); made || !_pVSH || !_pPSH || !_pVSH->_pData)
        return made;
    const VertexProgram &v = *_pVSH->_pData;
    if (v.shader == GPU_SHADER_NONE || _pPSH->shader == GPU_SHADER_NONE)
        return 0;
    // While two threads draw (XBTwoLists) whoever needs it first makes it
    static std::mutex s_Mutex;
    const std::lock_guard lock(s_Mutex);
    if (const uint32_t made = program.load(std::memory_order_relaxed))
        return made;
    fsw::gpu::ProgramInfo info;
    char name[48];
    std::snprintf(name, sizeof name, "%s %d/%d (%08x)", s_Shaders[v.shader].name, _VSH, _PSH, _ID);
    info.name = name;
    info.vertex = s_Shaders[v.shader].vertex;
    info.vertexBytes = s_Shaders[v.shader].vertexBytes;
    info.fragment = s_Shaders[_pPSH->shader].fragment;
    info.fragmentBytes = s_Shaders[_pPSH->shader].fragmentBytes;
    const bool glows = alphaTest & 16 && IsShine();
    info.constants = {v.position, v.colour[0], v.colour[1], v.slot[0], v.slot[1], v.slot[2], v.slot[3], v.lights,
            _pPSH->pixel, _pPSH->with | (glows ? WITH_GLOW : 0), glows ? alphaTest & 15 : alphaTest, flatStage};
    if (flatStage == EVEN) {
        // The ambient light comes with what is baked. Whether the wall looks to the sun says the sign of the sun's light
        auto &c = info.constants;
        c[2] = v.colour[1] == COLOUR_LIGHT_FACING ? +COLOUR_ALL_LIGHT : v.colour[1] == COLOUR_FACING ? +COLOUR_NONE : +v.colour[1];
        c[6] = _pPSH->with & WITH_LIGHTMAP ? SLOT_SUNLIGHT : SLOT_SUNLIGHT_AMBIENT;
        c[11] = 0;
    }
#ifndef __vita__
    const auto *const last = v.slot + 4;
    if (_pPSH->shader == GPU_SHADER_ZERO && (alphaTest & 15 || _pPSH->pixel == PIXEL_FOG_QUAD || std::find(v.slot, last, SLOT_SCREEN) != last)) {
        info.perSample = s_ZeroSamples;
        info.perSampleBytes = sizeof s_ZeroSamples;
    }
#endif
    using fsw::gpu::Missing;
    // Without a vertex colour the diffuse is white and the light black
    info.inputs.assign(v.shader == GPU_SHADER_SHADOW ? 16 : 14, Missing::Zero);
    info.inputs[2] = Missing::One;
    info.inputs[13] = Missing::Integer;
    if (v.shader == GPU_SHADER_SHADOW)
        info.inputs[15] = Missing::Integer;
    program = fsw::gpu::Get().CreateProgram(std::move(info));
    return program;
}

uint32_t XBShader::WithoutFog(uint32_t nProgram) {
    fsw::gpu::ProgramInfo info = fsw::gpu::Get().GetProgram(nProgram);
    const auto &c = info.constants;
    if (c.size() != 12 || c[0] != POSITION_OBJECT || c[8] != PIXEL_WHOLE || c[9] & (WITH_POINT | WITH_NOTHING))
        return 0;
    info.constants.push_back(1);
    info.name += " without fog";
    return fsw::gpu::Get().CreateProgram(std::move(info));
}

int XBShader::FirstTextureStage(uint32_t stages) const {
    if (_pVSH && _pVSH->_pData)
        for (int i = 0; i < 4; i++)
            if (stages >> i & 1 && _pVSH->_pData->slot[i] >= SLOT_GROUND)
                return i + 1;
    return 0;
}

bool XBShader::HasEven() const {
    if (!_pVSH || !_pVSH->_pData || !_pPSH || _pPSH->pixel != PIXEL_WHOLE || (_pPSH->with & (WITH_BUMP | WITH_SHADE | WITH_ALPHA)) != WITH_BUMP)
        return false;
    const int light = _pVSH->_pData->colour[1];
    return _pPSH->with & WITH_SUN || light == COLOUR_LIGHT_FACING || light == COLOUR_FACING;
}

bool XBShader::IsShine() const {
    return _pPSH && _pPSH->shader == GPU_SHADER_ZERO && _pPSH->pixel == PIXEL_SPECULAR;
}

bool XBShader::HasFirstAlpha() const {
    return _pPSH && _pPSH->shader == GPU_SHADER_ZERO && _pPSH->pixel == PIXEL_TEXTURE && !(_pPSH->with & (WITH_BLEND | WITH_DISTANCE));
}

XBShaderFactory::XBShaderFactory() : _PixelShaders(g_PixelPrograms) {
    for (int i = 0; i < VSH_COUNT; i++)
        _VertexShaders[i] = XBVertexShader(&g_VertexPrograms[i], 0);
}

XBShaderFactory &XBShaderFactory::Get() {
    static XBShaderFactory factory;
    return factory;
}

XBShader *XBShaderFactory::CreateShader(uint32_t VSH, uint32_t PSH, uint32_t ID) {
    return CreateShader(VSH, PSH, &_VertexShaders[VSH], &_PixelShaders[PSH], ID);
}

// The shaders without light are kept in the order of their pixel and vertex programs: the place is the key the render
// items are sorted by. The others count on.
XBShader *XBShaderFactory::CreateShader(uint32_t VSH, uint32_t PSH, XBVertexShader *pVSH, const PixelProgram *pPSH,
        uint32_t ID) {
    auto *shader = new XBShader;
    shader->_ID = ID;
    shader->_VSH = static_cast<TVertexShader>(VSH);
    shader->_PSH = static_cast<TPixelShader>(PSH);
    shader->_pVSH = pVSH;
    shader->_pPSH = pPSH;
    auto &list = _pShaders[ID >> 28];
    short i = list.Add(shader);
    if (ID >> 28 == 0) {
        const auto before = [](const XBShader *a, const XBShader *b) {
            return a->_PSH != b->_PSH ? a->_PSH < b->_PSH : a->_VSH < b->_VSH;
        };
        for (; i > 0 && !before(list[i - 1], shader); i--) {
            list[i] = list[i - 1];
            list[i]->_Key = static_cast<uint32_t>(i);
        }
        list[i] = shader;
    }
    shader->_Key = static_cast<uint32_t>(i);
    return shader;
}

template <typename Test>
static XBShader *Find(ZeroDynArray<XBShader *,128> (&lists)[8], Test test) {
    for (auto &list : lists)
        for (short i = 0; i < list.GetCount(); i++)
            if (test(*list[i]))
                return list[i];
    return nullptr;
}

XBShader *XBShaderFactory::FindShader(uint32_t ShaderCode) {
    auto &list = _pShaders[ShaderCode >> 28];
    for (short i = 0; i < list.GetCount(); i++)
        if (list[i]->_ID == ShaderCode)
            return list[i];
    return nullptr;
}

XBShader *XBShaderFactory::FindShader(uint32_t VSH, uint32_t PSH) {
    return Find(_pShaders, [&](const XBShader &s) {
        return static_cast<uint32_t>(s._VSH) == VSH && static_cast<uint32_t>(s._PSH) == PSH;
    });
}

XBShader *XBShaderFactory::FindShader(const VertexProgram *pVSH, uint32_t PSH) {
    return Find(_pShaders, [&](const XBShader &s) {
        return s._pVSH->_pData == pVSH && static_cast<uint32_t>(s._PSH) == PSH;
    });
}

XBShader *XBShaderFactory::FindShader(const VertexProgram *pVSH, const PixelProgram *pPSH) {
    return Find(_pShaders, [&](const XBShader &s) { return s._pVSH->_pData == pVSH && s._pPSH == pPSH; });
}

XBShader *XBShaderFactory::FindShader(uint32_t VSH, const PixelProgram *pPSH) {
    return Find(_pShaders, [&](const XBShader &s) { return static_cast<uint32_t>(s._VSH) == VSH && s._pPSH == pPSH; });
}

void XBShaderFactory::InitShaders() {
    for (int i = 0; i < g_nShaderCodes; i++)
        CreateShader(g_ShaderCodes[i].vsh, g_ShaderCodes[i].psh, g_ShaderCodes[i].id);
}

void XBShaderFactory::Cleanup() {
    KnownMark::Forget();
    for (auto &list : _pShaders) {
        for (short i = 0; i < list.GetCount(); i++)
            list[i]->Release();
        list.SetCount(0);
    }
    _Whole.clear();
}

XBVertexShader *XBShaderFactory::GetVertexShader(uint32_t n) {
    return &_VertexShaders[n];  // inlined
}

const PixelProgram *XBShaderFactory::GetPixelShader(uint32_t n) {
    return &_PixelShaders[n];  // inlined
}

uint32_t XBShader::GetID() {
    return _ID;  // inlined
}

XBVertexShader *XBShader::GetVertexShader() {
    return _pVSH;  // inlined
}

const PixelProgram *XBShader::GetPixelShader() {
    return _pPSH;  // inlined
}

TVertexShader XBShader::GetVSH() {
    return _VSH;  // inlined
}

TPixelShader XBShader::GetPSH() {
    return _PSH;  // inlined
}

uint32_t XBShader::GetCaps() {
    return _Caps;  // inlined
}

void XBShader::SetCaps(uint32_t value) {
    _Caps = value;  // inlined
}

uint32_t XBShader::GetSortKey() {
    return _Key;  // inlined
}

void XBShader::SetSortKey(uint32_t value) {
    _Key = value;  // inlined
}

XBVertexShader::XBVertexShader(const VertexProgram *pData, uint32_t ZeroFmt) : _pData(pData), _ZeroFmt(ZeroFmt) {}

XBVertexShader::XBVertexShader() : _pData(nullptr), _ZeroFmt(0) {}

}  // namespace fswth
