#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

class CUITexture : public ZeroUnknown {
public:
    static CUITexture *CreateTexture(CRC);
    static void Cleanup();
    CUITexture(const CUITexture &) = default;
    CUITexture();
    CUITexture(CRC);
    virtual ~CUITexture();
    bool IsValid();
    ZeroMaterial *GetMaterial3D();
    ZeroMaterial *GetMaterial2D();
    int GetHeight();
    int GetWidth();
    void SaveMipMapLODBias();
    void RestoreMipMapLODBias();
    void SetMipMapLODBias(float bias);
    float GetMipMapLODBias();
    void SetTileType(TTileType ttype);
    CUITexture &operator=(const CUITexture &) = default;

    CRC _filename;
    ZeroMaterial *_pMaterial3D;
    ZeroMaterial *_pMaterial2D;
    ZeroStateGroup *_pStateGroup[4];
    ZeroTexGroup *_pTexGroup;
    int _width;
    int _height;
    bool _isValid;
    uint32_t _lastMipMapLODBias;
    static ZeroTree<CUITexture *,CRC> _textureDatabase;
};

extern float bias;

}  // namespace fswth
