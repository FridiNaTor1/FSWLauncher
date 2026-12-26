#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

class CUIIconImage : public ZeroUnknown {
public:
    typedef ZeroTree<CUIIconImage *,CRC> DatabaseType;

    static CUIIconImage *CreateUIIconImage(CRC);
    ZeroMaterial *GetMaterial();
    ZeroMaterial *GetMaterial2D();
    int GetWidth() const;
    int GetHeight() const;
    CUIIconImage(const CUIIconImage &) = default;
    CUIIconImage();
    CUIIconImage(CRC);
    virtual ~CUIIconImage();
    CUIIconImage &operator=(const CUIIconImage &) = default;

    CRC _BitmapFilenameCRC;
    ZeroMaterial *_pMaterial;
    ZeroMaterial *_pMaterial2D;
    int _Width;
    int _Height;
    static ZeroTree<CUIIconImage *,CRC> _Database;
};

}  // namespace fswth
