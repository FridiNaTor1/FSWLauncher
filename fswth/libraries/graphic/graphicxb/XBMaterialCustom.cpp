#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"

namespace fswth {

void XBCustomMaterial::Create(const ZeroMaterialDesc &Desc) {
    _dwFlags = 4;
    ZeroMaterial::Create(Desc);
}

void XBCustomMaterial::AttachShader(uint32_t VSH, uint32_t PSH) {
    XBShader *shader = XBShaderFactory::Get().FindShader(VSH, PSH);
    if (!shader)
        shader = XBShaderFactory::Get().CreateShader(VSH, PSH, 0x60000000);
    AttachShader(shader, 0);
}

void XBCustomMaterial::AttachShader(const VertexProgram *pVSH, uint32_t PSH, uint32_t ZeroFmt) {
    XBShaderFactory &factory = XBShaderFactory::Get();
    XBShader *shader = factory.FindShader(pVSH, PSH);
    if (!shader)
        shader = factory.CreateShader(VSH_CUSTOM, PSH, new XBVertexShader(pVSH, ZeroFmt), factory.GetPixelShader(PSH),
                0x60000000);
    AttachShader(shader, 0);
}

void XBCustomMaterial::AttachShader(const VertexProgram *pVSH, const PixelProgram *pPSH, uint32_t ZeroFmt) {
    XBShaderFactory &factory = XBShaderFactory::Get();
    XBShader *shader = factory.FindShader(pVSH, pPSH);
    if (!shader)
        shader = factory.CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(pVSH, ZeroFmt), pPSH, 0x60000000);
    AttachShader(shader, 0);
}

void XBCustomMaterial::AttachShader(uint32_t VSH, const PixelProgram *pPSH, uint32_t ZeroFmt) {
    XBShaderFactory &factory = XBShaderFactory::Get();
    XBShader *shader = factory.FindShader(VSH, pPSH);
    if (!shader)
        shader = factory.CreateShader(VSH, PSH_CUSTOM, factory.GetVertexShader(VSH), pPSH, 0x60000000);
    AttachShader(shader, 0);
}

void XBCustomMaterial::AttachShader(XBShader *pShader, uint32_t Caps) {
    _ShaderGroup.setShader(pShader, GFXMODE_NORMAL, 0);
    UpdatePrio(1);
    _Caps[GFXMODE_NORMAL] = Caps;
}

void XBCustomMaterial::Render(const ZeroRenderDescriptor &Desc) {
    XBVideo::GetVideo()->Draw(Desc);
}

}  // namespace fswth
