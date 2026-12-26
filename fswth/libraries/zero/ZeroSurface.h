#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroPixels.h"
#include "fswth/libraries/zero/ZeroResource.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

namespace InternalSurface {

class SurfaceLoader : public ResourceLoader<ZeroSurfaceDriverLoader> {
public:
    SurfaceLoader(const InternalSurface::SurfaceLoader &) = default;
    SurfaceLoader();
    void SetDefualtFormats();
    SurfaceLoader &operator=(const SurfaceLoader &) = default;

    static InternalSurface::SurfaceLoader *loader;
};

InternalSurface::SurfaceLoader *GetLoader();
void Startup();

}  // namespace InternalSurface

struct ZeroSurfaceDriverLoader {
    char *ext;
    bool (*GetInfo)(const char *, int &, int &, int &);
    bool (*Load)(const char *, unsigned char *, int, int &, int &, ZeroPixelFormat &, int &);
};

class ZeroSurface : public ZeroUnknown {
public:
    ZeroSurface(const ZeroSurface &) = default;
    ZeroSurface(CLoadData *data);
    ZeroSurface(const char *fileName, const ZeroTextureDesc *context);
    ZeroSurface(int widthArg, int heightArg, const ZeroTextureDesc *context);
    ZeroSurface(CRC);
    static void UpdateLoader(const ZeroSurfaceDriverLoader &Loader);
    virtual void SetName(const char *name) override;
    int GetWidth() const;
    int GetHeight() const;
    int GetDepth() const;
    virtual void *GetData();
    virtual void *Lock(unsigned int level);
    virtual void Unlock(unsigned int level);
    virtual void SetPixel(int x, int y, ZeroColor);
    virtual ZeroColor GetPixel(int x, int y) const;
    virtual bool LoadBitmap(void *const, int);
    virtual bool LoadBitmap();
    virtual void CreateMipMaps();
    virtual const ZeroPixelFormat &GetPixelFormat() const;
    virtual ~ZeroSurface();
    ZeroSurface &operator=(const ZeroSurface &) = default;

    int locksCount;
    int mipMapLevels;
    int widthInPixels;
    int heightInPixels;
    int depthInPixels;
    ZeroPixelFormat pixelFormat;
    int flags;
};

class ZeroTexGroup {
public:
    typedef ZeroDynArray<ZeroTexGroup *,16> GroupArray1;
    typedef ZeroDynArray<ZeroTexGroup *,256> GroupArray2;

    static ZeroTexGroup *Create(ZeroSurface *pTex1, ZeroSurface *pTex2, ZeroSurface *pTex3, ZeroSurface *pTex4);
    static ZeroTexGroup *Create(ZeroSurface *const *pTextures, int nCount);
    static ZeroTexGroup *Create(CRC, CRC, CRC, CRC);
    void Init(ZeroSurface *pTex1, ZeroSurface *pTex2, ZeroSurface *pTex3, ZeroSurface *pTex4);
    ZeroSurface *GetTexture(int);
    ZeroSurface *const *GetTextures() const;
    int GetNumTextures();
    short GetID();
    static void UseGroup2();
    static void Cleanup();

    ZeroSurface *_pTextures[4];
    int _nTextures;
    short _ID;
    static bool _bUseGroup2;
    static ZeroDynArray<ZeroTexGroup *,16> _TexGroups1;
    static ZeroDynArray<ZeroTexGroup *,256> _TexGroups2;
    // Those the port has beside the original's (OwnGroups in ZeroVideo.h), of both kinds
    static bool _bOwn;
    static ZeroDynArray<ZeroTexGroup *,256> _OwnGroups[2];
};

}  // namespace fswth
