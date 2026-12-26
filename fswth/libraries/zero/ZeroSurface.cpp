#include "fswth/libraries/zero/ZeroSurface.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"

namespace fswth {

InternalSurface::SurfaceLoader *InternalSurface::SurfaceLoader::loader;
bool ZeroTexGroup::_bUseGroup2;
ZeroDynArray<ZeroTexGroup *,16> ZeroTexGroup::_TexGroups1;
ZeroDynArray<ZeroTexGroup *,256> ZeroTexGroup::_TexGroups2;
bool ZeroTexGroup::_bOwn;
ZeroDynArray<ZeroTexGroup *,256> ZeroTexGroup::_OwnGroups[2];

InternalSurface::SurfaceLoader::SurfaceLoader() {
    SetDefualtFormats();
}

InternalSurface::SurfaceLoader *InternalSurface::GetLoader() {
    static InternalSurface::SurfaceLoader loader;
    return &loader;
}

void InternalSurface::Startup() {
    GetLoader();
}

ZeroSurface::ZeroSurface(CRC fileName)
    : ZeroUnknown(fileName), locksCount(0), mipMapLevels(0), widthInPixels(0), heightInPixels(0), depthInPixels(0),
      pixelFormat(), flags(0) {}

ZeroSurface::ZeroSurface(const char *fileName, const ZeroTextureDesc *context) {
    UNPORTED("ZeroSurface::ZeroSurface");  // no caller in the original
}

ZeroSurface::ZeroSurface(int widthArg, int heightArg, const ZeroTextureDesc *context)
    : locksCount(0), mipMapLevels(0), widthInPixels(widthArg), heightInPixels(heightArg), depthInPixels(1),
      pixelFormat(), flags(0) {}

ZeroSurface::ZeroSurface(CLoadData *data) {
    UNPORTED("ZeroSurface::ZeroSurface");  // no caller in the original
}

ZeroSurface::~ZeroSurface() {}

void ZeroSurface::UpdateLoader(const ZeroSurfaceDriverLoader &Loader) {
    InternalSurface::SurfaceLoader *loader = InternalSurface::GetLoader();
    if (!loader->UpdateResourceLoader(Loader))
        loader->AddResourceLoader(Loader);
}

ZeroTexGroup *ZeroTexGroup::Create(CRC Tex1, CRC Tex2, CRC Tex3, CRC Tex4) {
    const CRC names[4] = {Tex1, Tex2, Tex3, Tex4};
    ZeroSurface *pTextures[4] = {};
    int nCount = 0;
    for (int i = 0; i < 4; i++) {
        if (names[i] != CRC()) {
            pTextures[i] = ZeroVideo::GetVideo()->UseSurface(names[i]);
            nCount = i + 1;
        }
    }
    ZeroTexGroup *pGroup = Create(pTextures, nCount);
    for (ZeroSurface *pTexture : pTextures)
        if (pTexture)
            pTexture->Release();
    return pGroup;
}

ZeroTexGroup *ZeroTexGroup::Create(ZeroSurface *pTex1, ZeroSurface *pTex2, ZeroSurface *pTex3, ZeroSurface *pTex4) {
    ZeroSurface *const pTextures[4] = {pTex1, pTex2, pTex3, pTex4};
    int nCount = 0;
    for (int i = 0; i < 4; i++)
        if (pTextures[i])
            nCount = i + 1;
    return Create(pTextures, nCount);
}

void ZeroTexGroup::Init(ZeroSurface *pTex1, ZeroSurface *pTex2, ZeroSurface *pTex3, ZeroSurface *pTex4) {
    ZeroSurface *const pTextures[4] = {pTex1, pTex2, pTex3, pTex4};
    _nTextures = 0;
    for (int i = 0; i < 4; i++) {
        _pTextures[i] = pTextures[i];
        if (pTextures[i])
            _nTextures = i + 1;
    }
    _ID = -1;
}

ZeroTexGroup *ZeroTexGroup::Create(ZeroSurface *const *pTextures, int nCount) {
    const auto find = [&](auto &groups) -> ZeroTexGroup * {
        for (short i = 0; i < groups.GetCount(); i++)
            if (groups[i]->_nTextures == nCount && std::equal(pTextures, pTextures + nCount, groups[i]->_pTextures))
                return groups[i];
        return nullptr;
    };
    auto &own = _OwnGroups[_bUseGroup2];
    ZeroTexGroup *pGroup = _bUseGroup2 ? find(_TexGroups2) : find(_TexGroups1);
    if (!pGroup && _bOwn)
        pGroup = find(own);
    if (pGroup)
        return pGroup;
    pGroup = new ZeroTexGroup;
    pGroup->_ID = _bOwn ? own.Add(pGroup) : _bUseGroup2 ? _TexGroups2.Add(pGroup) : _TexGroups1.Add(pGroup);
    pGroup->_nTextures = nCount;
    for (int i = 0; i < 4; i++) {
        pGroup->_pTextures[i] = i < nCount ? pTextures[i] : nullptr;
        if (pGroup->_pTextures[i])
            pGroup->_pTextures[i]->AddRef();
    }
    return pGroup;
}

void ZeroTexGroup::Cleanup() {
    KnownMark::Forget();
    for (auto *pGroups : {&_TexGroups2, &_OwnGroups[1]}) {
        for (short i = 0; i < pGroups->GetCount(); i++) {
            for (ZeroSurface *pTexture : (*pGroups)[i]->_pTextures)
                if (pTexture)
                    pTexture->Release();
            delete (*pGroups)[i];
        }
        pGroups->Reset();
    }
}

ZeroSurface *ZeroTexGroup::GetTexture(int i) {
    return _pTextures[i];  // inlined
}

ZeroSurface *const *ZeroTexGroup::GetTextures() const {
    return _pTextures;  // inlined
}

int ZeroTexGroup::GetNumTextures() {
    return _nTextures;  // inlined
}

short ZeroTexGroup::GetID() {
    return _ID;  // inlined
}

void ZeroTexGroup::UseGroup2() {
    _bUseGroup2 = true;  // inlined
}

void ZeroSurface::SetName(const char *name) {}

int ZeroSurface::GetWidth() const {
    return widthInPixels;  // inlined
}

int ZeroSurface::GetHeight() const {
    return heightInPixels;  // inlined
}

int ZeroSurface::GetDepth() const {
    return depthInPixels;  // inlined
}

void *ZeroSurface::GetData() {
    return nullptr;
}

void *ZeroSurface::Lock(unsigned int level) {
    return nullptr;
}

void ZeroSurface::Unlock(unsigned int level) {}

void ZeroSurface::SetPixel(int x, int y, ZeroColor) {}

bool ZeroSurface::LoadBitmap(void *const, int) {
    UNPORTED_RETURN("ZeroSurface::LoadBitmap", bool);  // inlined
}

bool ZeroSurface::LoadBitmap() {
    UNPORTED_RETURN("ZeroSurface::LoadBitmap", bool);  // the import tools'
}

void ZeroSurface::CreateMipMaps() {}

void InternalSurface::SurfaceLoader::SetDefualtFormats() {
    UNPORTED("InternalSurface::SurfaceLoader::SetDefualtFormats");  // inlined
}

ZeroColor ZeroSurface::GetPixel(int x, int y) const {
    return ZeroColor(0u);
}

const ZeroPixelFormat &ZeroSurface::GetPixelFormat() const {
    return pixelFormat;
}

}  // namespace fswth
