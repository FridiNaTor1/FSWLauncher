#include "fswth/hud/hud_util/HUDMatrix2D.h"

#include <cmath>

#include "fswth/libraries/zero/ZeroVector2.h"

namespace fswth {

HUDMatrix2D HUDMatrix2D::operator*(const HUDMatrix2D &x) const {
    HUDMatrix2D r;
    for (int i = 0; i < ROWS; i++)
        for (int j = 0; j < COLUMNS; j++)
            r._Array[i][j] = _Array[i][0] * x._Array[0][j] + _Array[i][1] * x._Array[1][j] + (i == 2 ? x._Array[2][j] : 0.0f);
    return r;
}

HUDMatrix2D &HUDMatrix2D::Scale(const ZeroVector2 &scale) {
    for (auto &row : _Array) {
        row[0] *= scale.x;
        row[1] *= scale.y;
    }
    return *this;
}

HUDMatrix2D &HUDMatrix2D::SetIdentity() {
    *this = HUDMatrix2D();
    _Array[1][1] = 1.0f;
    _Array[0][0] = 1.0f;
    return *this;
}

HUDMatrix2D &HUDMatrix2D::SetTranslate(const ZeroVector2 &t) {
    SetIdentity();
    _Array[2][0] = t.x;
    _Array[2][1] = t.y;
    return *this;
}

HUDMatrix2D &HUDMatrix2D::SetRotate(float angle) {
    const float s = std::sin(angle), c = std::cos(angle);
    _Array[0][0] = c;
    _Array[0][1] = s;
    _Array[1][0] = -s;
    _Array[1][1] = c;
    _Array[2][0] = 0.0f;
    _Array[2][1] = 0.0f;
    return *this;
}

HUDMatrix2D &HUDMatrix2D::SetScale(const ZeroVector2 &scale) {
    *this = HUDMatrix2D();
    _Array[0][0] = scale.x;
    _Array[1][1] = scale.y;
    return *this;
}

HUDMatrix2D::HUDMatrix2D() : _Array{} {}

HUDMatrix2D &HUDMatrix2D::Translate(const ZeroVector2 &t) {
    _Array[2][0] += t.x;
    _Array[2][1] += t.y;
    return *this;
}

HUDMatrix2D &HUDMatrix2D::operator*=(const HUDMatrix2D &x) {
    return *this = *this * x;
}

HUDMatrix2D &HUDMatrix2D::Rotate(float angle) {
    return *this *= HUDMatrix2D().SetRotate(angle);
}

}  // namespace fswth
