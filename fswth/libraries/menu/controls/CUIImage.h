#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

enum TTileType : int {
    eNoTile, eOnlyU, eOnlyV, eUV, eTileCount,
};

class CUIImage {
public:
    enum TFlags : int {
        NO_UICFLG, CENTER_HORIZ_UICFLG, CENTER_VERT_UICFLG,
    };

    CUIImage(const CUIImage &) = default;
    CUIImage();
    ~CUIImage();
    virtual void CopyFrom(const CUIImage &x);
    bool Load(CRC);
    void SetDimensions(float width, float height);
    void SetUV(float u0, float v0, float u1, float v1);
    void SetColor(ZeroColor &color);
    void SetMipMapLODBias(float bias);
    void SetFlags(int);
    void ClearFlags(int);
    bool IsSet(CUIImage::TFlags) const;
    void SetTileType(TTileType ttype);
    CRC GetFilename();
    float GetWidth();
    float GetHeight();
    CUITexture *GetTexture();
    float GetMipMapLODBias();
    ZeroColor GetColor() const;
    void GetUV(float &u0, float &v0, float &u1, float &v1);
    static void KeepShape(ZeroMatrix &mat, float x0, float x1);  // of what is drawn from x0 to x1 on a wide display
    void Submit(ZeroCamera *pCam, ZeroMatrix &mat);
    CUIImage &operator=(const CUIImage &) = default;

    CUITexture *_pTexture;
    CRC _filename;
    float _width;
    float _height;
    float _u0;
    float _v0;
    float _u1;
    float _v1;
    ZeroColor _color;
    int _flags;
    int _mipIndex;
    float _mipmapLODBias;
};

}  // namespace fswth
