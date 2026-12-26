#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIImage.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CUIImageControl : public CUIControl {
public:
    CUIImageControl(const CUIImageControl &) = default;
    CUIImageControl();
    virtual ~CUIImageControl();
    void SetTexture(CRC);
    void SetTileType(TTileType ttype);
    void SetFullScreen(bool flag);
    void SetUseDimensions(bool flag);
    virtual void SetColor(ZeroColor &color) override;
    virtual void SetAlpha(unsigned char alpha) override;
    void SetNumHorizontal(int);
    void SetNumVertical(int);
    void SetUV(float u0, float v0, float u1, float v1);
    CRC GetTextureCRC();
    int GetNumHorizontal();
    int GetNumVertical();
    bool GetUseDimensions();
    bool GetFullScreen();
    void GetUV(float &u0, float &v0, float &u1, float &v1);
    CUIImage &GetImage();
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    CUIImageControl &operator=(const CUIImageControl &) = default;

    CUIImage _image;
    bool _bValidImage;
    CRC _filename;
    bool _bFullScreen;
    bool _bUseDimensions;
    int _nNumHorizontal;
    int _nNumVertical;
    TTileType _tileType;
};

}  // namespace fswth
