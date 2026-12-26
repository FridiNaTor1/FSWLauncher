#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CUIRectangle : public CUIControl {
public:
    CUIRectangle(const CUIRectangle &) = default;
    CUIRectangle();
    virtual ~CUIRectangle();
    void SetBottomRight(ZeroVector3);
    ZeroVector3 GetBottomRight();
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    CUIRectangle &operator=(const CUIRectangle &) = default;

    ZeroVector3 _vBottomRight;
    ZeroMaterial *_pMaterial;
};

}  // namespace fswth
