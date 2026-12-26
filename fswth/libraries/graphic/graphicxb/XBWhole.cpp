// The passes of a lit thing in one draw, for a graphics chip that draws tile by tile and would work out the whole screen
// again for each pass (CSceneManager::RenderWhole). The programs are put together from those of the passes, so that the
// light, the textures and the way they lie on a thing are the original's: the light of the first pass, the lamps of the
// second, the texture and the fog of the last.
#include <algorithm>
#include <tuple>

#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/runtime/picture.h"

namespace fswth {

static auto Tie(const VertexProgram &v) {
    return std::tie(v.position, v.colour[0], v.colour[1], v.slot[0], v.slot[1], v.slot[2], v.slot[3], v.lights);
}

static auto Tie(const PixelProgram &p) {
    return std::tie(p.pixel, p.with, p.start[0], p.start[1], p.start[2], p.start[3]);
}

XBShader *XBShaderFactory::Whole(const VertexProgram &vertex, const PixelProgram &pixel) {
    const auto same = [&](const WholePrograms &w) { return Tie(w.vertex) == Tie(vertex) && Tie(w.pixel) == Tie(pixel); };
    if (const auto it = std::ranges::find_if(_Whole, same); it != _Whole.end())
        return it->shader;
    WholePrograms &w = _Whole.emplace_back(vertex, pixel);
    w.input = XBVertexShader(&w.vertex, 0);
    w.shader = CreateShader(VSH_ILLEGAL, PSH_ILLEGAL, &w.input, &w.pixel, PORT_SHADERS + static_cast<uint32_t>(_Whole.size()));
    return w.shader;
}

// The light of a decal is that of what it lies on, from the picture; only the light's colour comes from its own (none for
// foliage). The lamps light it once more by its corners, as in the passes
XBShader *XBShaderFactory::FindWholeDecal(const XBShader *pLit, const XBShader *pAmbient) {
    const int with = pLit->_pPSH->with, light = pAmbient ? pAmbient->_pPSH->with : 0;
    VertexProgram vertex = *pLit->_pVSH->_pData;
    const bool points = with & WITH_POINT && vertex.lights;
    if (!points)
        vertex.lights = 0;
    vertex.colour[1] = light & WITH_BAKED ? COLOUR_LIGHT : COLOUR_NONE;
    if (!(with & WITH_SECOND))
        vertex.slot[1] = SLOT_NONE;
    vertex.slot[2] = light & WITH_LIGHTMAP ? pAmbient->_pVSH->_pData->slot[2] : SLOT_NONE;
    vertex.slot[3] = points ? SLOT_POINT_LIGHTS : SLOT_NONE;
    PixelProgram pixel = *pLit->_pPSH;
    pixel.pixel = PIXEL_WHOLE;
    pixel.with = (with & WITH_SECOND) | WITH_ALPHA | (points ? WITH_POINT : 0) | (light & (WITH_BAKED | WITH_LIGHTMAP));
    return Whole(vertex, pixel);
}

XBShader *XBShaderFactory::FindWhole(const XBShader *pAmbient, const XBShader *pLit, const XBShader *pLamps, bool bDecal, bool bShade) {
    if (!pAmbient || !pLit)
        return nullptr;
    const VertexProgram &first = *pAmbient->_pVSH->_pData, &last = *pLit->_pVSH->_pData;
    const int light = pAmbient->_pPSH->with, with = pLit->_pPSH->with;
    const bool inPasses = pLit->_pPSH->pixel == PIXEL_TEXTURE;
    const int known = inPasses ? WITH_DISTANCE | WITH_SECOND : WITH_SCREEN | WITH_POINT | WITH_ALPHA | WITH_BUMP | WITH_SECOND;
    const bool sun = light & WITH_SUN, bump = light & WITH_BUMP, points = last.lights != 0;
    if (pAmbient->_pPSH->pixel != PIXEL_AMBIENT || light & ~(WITH_SUN | WITH_BAKED | WITH_LIGHTMAP | WITH_BUMP | WITH_BASE) ||
            (!inPasses && pLit->_pPSH->pixel != PIXEL_LIT) || with & ~known || !(with & (WITH_DISTANCE | WITH_SCREEN)) ||
            first.position != last.position || last.slot[0] < SLOT_UV || (points && bump && !sun))
        return nullptr;
    const int lamps = pLamps && pLamps->_pPSH->pixel == PIXEL_POINT_LIGHTS ? (pLamps->_pPSH->with >> WITH_POWER_SHIFT) + 1 : 0;

    if (bDecal)
        return FindWholeDecal(pLit, pAmbient);
    VertexProgram vertex = last;
    vertex.colour[1] = sun ? (points ? COLOUR_POINT_LIGHTS : COLOUR_NONE) : light & WITH_LIGHTMAP ? first.colour[1]
            : bump ? COLOUR_LIGHT_FACING : COLOUR_LIGHT;
    vertex.slot[1] = with & WITH_SECOND ? last.slot[1] : SLOT_NONE;
    vertex.slot[2] = light & WITH_LIGHTMAP ? first.slot[2] : SLOT_NONE;
    vertex.slot[3] = bump ? first.slot[1] : sun || lamps ? SLOT_NORMAL : points ? SLOT_POINT_LIGHTS : SLOT_NONE;
    // Its constants are the first pass': how bright each colour is, for the darker of two lights
    PixelProgram pixel = *pAmbient->_pPSH;
    pixel.pixel = lamps ? PIXEL_LAMPS : PIXEL_WHOLE;
    pixel.with = (with & WITH_SECOND) | (points ? WITH_POINT : 0) | (inPasses ? WITH_BRIGHTNESS : 0) |
                 (lamps ? (light & WITH_BUMP) | (lamps - 1) << WITH_POWER_SHIFT : 0) |
                 (bShade ? WITH_SHADE : light & (WITH_SUN | WITH_BAKED | WITH_LIGHTMAP | WITH_BUMP));
    return Whole(vertex, pixel);
}

// What a decal that hides a wall wants to know of it
XBShader *XBShaderFactory::FindCovered(const XBShader *pWhole) {
    if (!pWhole || !(pWhole->_pPSH->with & WITH_BRIGHTNESS))
        return nullptr;
    VertexProgram vertex = *pWhole->_pVSH->_pData;
    vertex.colour[0] = COLOUR_NONE;
    vertex.slot[0] = vertex.slot[1] = SLOT_NONE;
    PixelProgram pixel = *pWhole->_pPSH;
    pixel.with = (pixel.with & ~WITH_SECOND) | WITH_NOTHING;
    return Whole(vertex, pixel);
}

// Beside the passes, with the textures and states of version 8: for what is lit in passes (bucket 0) or at once (1), has
// holes (5) or is a decal (4). What has no light keeps its only program, and no shadow lies on it. CSkyDomeEnvironment
// changes those of what is far away.
void XBMaterial::SetupWhole(ZeroStateGroup *pStates, uint32_t Bucket, bool bSecond, ZeroSurface *pLightmap, ZeroSurface *pNormals) {
    _pTexGroups[8] = _pTexGroups[0];
    _pStateGroups[8] = _pStateGroups[0];
    if (!picture::g_Options.onePass || (Bucket != 0 && Bucket != 1 && Bucket != 4 && Bucket != 5))
        return;
    XBShaderFactory &factory = XBShaderFactory::Get();
    const XBShader *ambient = _ShaderGroup.getShader(GFXMODE_AMBIENT, 0);
    bool whole = true;
    for (uint32_t i = 0; i < 5; i++) {
        const XBShader *lit = _ShaderGroup.getShader(Bucket ? GFXMODE_COLOR_FB : GFXMODE_COLOR, i);
        const XBShader *lamps = !Bucket && i ? _ShaderGroup.getShader(GFXMODE_LIGHT, i) : nullptr;
        XBShader *shader = factory.FindWhole(ambient, lit, lamps, Bucket == 4, false);
        whole = whole && shader;
        _ShaderGroup.setShader(shader ? shader : _ShaderGroup.getShader(GFXMODE_NORMAL, i), GFXMODE_WHOLE, i);
        _ShaderGroup.setShader(Bucket == 4 ? nullptr : factory.FindWhole(ambient, lit, lamps, false, true), GFXMODE_SHADE, i);
        _ShaderGroup.setShader(Bucket ? nullptr : factory.FindCovered(shader), GFXMODE_COVERED, i);
    }
    if (!whole)
        return;
    if (_ShaderGroup.getShader(GFXMODE_WHOLE, 0)->HasEven())
        _dwFlags |= FLAG_EVEN;
    ZeroSurface *const *base = _pTexGroups[0]->_pTextures;
    ZeroTextureStage *const *own = pStates->_pTStates;
    ZeroSurface *second = bSecond ? base[1] : nullptr;
    const OwnGroups beside;
    ZeroSurface *const screen = fsw::gpu::Get().ReadsPicture() ? nullptr : XBVideo::GetVideo()->GetScreenCopy();
    _pTexGroups[8] = Bucket == 4 ? ZeroTexGroup::Create(base[0], second, pLightmap, screen)
                                 : ZeroTexGroup::Create(base[0], second, pLightmap, pNormals);
    _pStateGroups[8] = ZeroStateGroup::Create(8, pStates->_pRStates, own[0], bSecond ? own[1] : g_TexStatesClamp, g_TexStatesClamp,
            g_TexStatesWrap);
}

bool XBMaterial::IsEven(const ZeroRenderDescriptor &Desc) const {
    return _dwFlags & FLAG_EVEN && picture::g_Options.evenLight && Desc.cookie && static_cast<const XBRenderCookie *>(Desc.cookie)->IsEven(Desc);
}

}  // namespace fswth
