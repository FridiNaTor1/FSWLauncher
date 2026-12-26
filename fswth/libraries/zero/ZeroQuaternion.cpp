#include "fswth/libraries/zero/ZeroQuaternion.h"

#include "fswth/runtime/unported.h"

namespace fswth {

ZeroQuaternion Interpolate(const ZeroQuaternion &a, const ZeroQuaternion &b, float t) {
    ZeroQuaternion to = b;
    float dot = a.DotProduct(b);
    if (dot < 0.0f) {
        to.Negative();
        dot = 0.0f - dot;
    }
    float from = 1.0f - t;
    if (1.0f - dot >= 1.1920929e-07f) {
        const float angle = Zero_atan2(Zero_sqrt((1.0f - dot) * (1.0f + dot)), dot), inv = 1.0f / Zero_sin(angle);
        from = Zero_sin((1.0f - t) * angle) * inv;
        t = Zero_sin(angle * t) * inv;
    }
    ZeroQuaternion r = a.Scale(from);
    r += to.Scale(t);
    return r;
}

ZeroQuaternion::ZeroQuaternion(const ZeroMatrix &matrix) {
    const float trace = matrix[0][0] + matrix[1][1] + matrix[2][2];
    if (trace > 0.0f) {
        const float root = Zero_sqrt(trace + 1.0f), k = 0.5f / root;
        Set(root * 0.5f, (matrix[1][2] - matrix[2][1]) * k, (matrix[2][0] - matrix[0][2]) * k,
                (matrix[0][1] - matrix[1][0]) * k);
        return;
    }
    int i = matrix[0][0] < matrix[1][1] ? 1 : 0;
    if (matrix[i][i] < matrix[2][2])
        i = 2;
    const int j = (i + 1) % 3, k = (i + 2) % 3;
    const float root = Zero_sqrt(matrix[i][i] - (matrix[j][j] + matrix[k][k]) + 1.0f), scale = 0.5f / root;
    float v[3];
    v[i] = root * 0.5f;
    v[j] = (matrix[j][i] + matrix[i][j]) * scale;
    v[k] = (matrix[k][i] + matrix[i][k]) * scale;
    Set((matrix[j][k] - matrix[k][j]) * scale, v[0], v[1], v[2]);
}

ZeroQuaternion::ZeroQuaternion(CLoadData *) : ZeroQuaternion() {
    UNPORTED("ZeroQuaternion::ZeroQuaternion");  // inlined
}

}  // namespace fswth
