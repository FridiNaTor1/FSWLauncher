#pragma once
#include "fswth/fwd.h"

namespace fswth {

class HUDMatrix2D {
public:
    enum : int {
        ROWS = 3, COLUMNS = 2,
    };

    HUDMatrix2D();
    HUDMatrix2D &Translate(const ZeroVector2 &);
    HUDMatrix2D &Rotate(float angle);
    HUDMatrix2D &Scale(const ZeroVector2 &scale);
    HUDMatrix2D &SetIdentity();
    HUDMatrix2D &SetTranslate(const ZeroVector2 &t);
    HUDMatrix2D &SetRotate(float angle);
    HUDMatrix2D &SetScale(const ZeroVector2 &scale);
    HUDMatrix2D &operator*=(const HUDMatrix2D &);
    HUDMatrix2D operator*(const HUDMatrix2D &x) const;

    float _Array[3][2];
};

}  // namespace fswth
