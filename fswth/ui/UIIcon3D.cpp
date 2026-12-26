#include "fswth/ui/UIIcon3D.h"

#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static const float g_HDTVARRatio = 0.75f;
[[maybe_unused]] static bool s_bStartZoom;
[[maybe_unused]] static bool s_bZoomIn;

CUIIcon3D::CUIIcon3D() {
    UNPORTED("CUIIcon3D::CUIIcon3D");  // no caller in the original
}

CUIIcon3D::~CUIIcon3D() {
    UNPORTED("CUIIcon3D::~CUIIcon3D");  // no caller in the original
}

void CUIIcon3D::CopyFrom(const CUIIcon3D &x) {
    UNPORTED("CUIIcon3D::CopyFrom");  // no menu has one
}

void CUIIcon3D::CopyFrom(const CUIIcon &x) {
    UNPORTED("CUIIcon3D::CopyFrom");  // no menu has one
}

void CUIIcon3D::NewMenuLaunched(bool bNew) {
    s_bStartZoom = true;
    s_bZoomIn = bNew;
}

void CUIIcon3D::Submit(ZeroCamera *pCam, const float wScale, const float hScale, bool bMenuBG, bool bBehindControls,
        bool bCurrMenu) {
    UNPORTED("CUIIcon3D::Submit");  // no caller in the original
}

void CUIIcon3D::SetPos(ZeroVector3 &position) {
    _position.x = position.x;
    _position.y = position.y;
    _position.z = position.z;
}

void CUIIcon3D::SetPosition(ZeroVector3 &position) {}

void CUIIcon3D::SetRotationAxis(ZeroVector3 &rotationAxis) {}

void CUIIcon3D::SetRotationAngle(float angle) {}

void CUIIcon3D::Scale(float scale) {}

void CUIIcon3D::SetParentObjectMatrix(ZeroMatrix &parentMat) {}

ZeroMatrix CUIIcon3D::GetMatrix() {
    UNPORTED_RETURN("CUIIcon3D::GetMatrix", ZeroMatrix);  // inlined
}

}  // namespace fswth
