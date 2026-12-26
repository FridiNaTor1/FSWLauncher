#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CUILineControl : public CUIControl {
public:
    CUILineControl(const CUILineControl &) = default;
    CUILineControl();
    virtual ~CUILineControl();
    void SetEndPoint(ZeroVector3);
    void SetStartPoint(ZeroVector3);
    ZeroVector3 GetStartPoint();
    ZeroVector3 GetEndPoint();
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    void DrawMyLine(ZeroCamera *pCam, ZeroColor, ZeroVector3 &, ZeroVector3 &, uint32_t);
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    CUILineControl &operator=(const CUILineControl &) = default;

    ZeroVector3 _vEndPoint;
    ZeroVector3 _vStartPoint;
    ZeroMaterial *_pMaterial;
};

}  // namespace fswth
