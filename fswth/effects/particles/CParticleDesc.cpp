#include "fswth/effects/particles/CParticleDesc.h"

#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

CParticleDesc::CParticleDesc(CLoadData *) {
    _pRenderer = nullptr;
}

void CParticleDesc::Cleanup() {
    if (_pRenderer)
        _pRenderer->Release();
    _pRenderer = nullptr;
    if (_pChainedDesc)
        _pChainedDesc->Cleanup();
    _pChainedDesc = nullptr;
    if (_pNestedDesc)
        _pNestedDesc->Cleanup();
    _pNestedDesc = nullptr;
}

void CParticleDesc::SetTexture(CRC texture) {
    if (!_pRenderer)
        _pRenderer = CParticleTextureRenderer::Get(texture, static_cast<unsigned int>(_lBlendMode), _eType);
}

void CParticleDesc::SetMesh(CRC mesh) {
    if (!_pRenderer)
        _pRenderer = CParticleMeshRenderer::Get(mesh, static_cast<unsigned int>(_lBlendMode), _eType);
}

CRC CParticleDesc::GetNameCRC() const {
    return _lName;  // inlined
}

CParticleDesc *CParticleDesc::GetNestedDesc() const {
    return _pNestedDesc;  // inlined
}

CParticleDesc *CParticleDesc::GetChainedDesc() const {
    return _pChainedDesc;  // inlined
}

// Before CParticleManager::Setup the renderer's place holds this: 0 a mesh, 1 a texture
int CParticleDesc::GetGeometryType() {
    return static_cast<int>(reinterpret_cast<intptr_t>(_pRenderer));  // inlined
}

CRC CParticleDesc::GetGeometryCRC() const {
    return _crcGeometry;  // inlined
}

CParticleRenderer *CParticleDesc::GetRenderer() const {
    return _pRenderer;  // inlined
}

float CParticleDesc::GetRotation() const {
    return _fRotation;  // inlined
}

}  // namespace fswth
