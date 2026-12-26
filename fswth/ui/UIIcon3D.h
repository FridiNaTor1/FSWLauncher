#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/ui/UIIcon.h"

namespace fswth {

class CUIIcon3D : public CUIIcon {
public:
    CUIIcon3D(const CUIIcon3D &) = default;
    CUIIcon3D();
    ~CUIIcon3D();
    virtual void CopyFrom(const CUIIcon &x);
    virtual void CopyFrom(const CUIIcon3D &x);
    void Submit(ZeroCamera *pCam, const float wScale, const float hScale, bool bMenuBG, bool bBehindControls,
            bool bCurrMenu);
    void SetPos(ZeroVector3 &position);
    void SetPosition(ZeroVector3 &position);
    void SetRotationAxis(ZeroVector3 &rotationAxis);
    void SetRotationAngle(float angle);
    void Scale(float scale);
    void SetParentObjectMatrix(ZeroMatrix &parentMat);
    ZeroMatrix GetMatrix();
    static void NewMenuLaunched(bool bNew);
    CUIIcon3D &operator=(const CUIIcon3D &) = default;

    ZeroVector3 _position;
};

}  // namespace fswth
