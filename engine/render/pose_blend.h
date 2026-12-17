#pragma once
// High refresh presentation (QoL, owner 2026-12-17): the math of the frames between two simulation ticks
// (platform/frame_pacer.h TickWindow decides when they are presented, DisplayList::writePose blends the draws).
//
// Matrices are row-vector 4 x 4 as everywhere in the renderer: model-view = world x view, clip = view-space x proj.
// The blend is linear in the matrix elements (the existing pose blend; at one tick's rotation the shrink of a blended
// rotation is far below a pixel), so an object blended by its own two model-views and the same object held still and
// seen through the blended camera land on the same pixels: no cracks between matched and unmatched geometry.
//
// Snaps (the newest state shown at once): a camera that cut (the game's own cut signal with any real move, or a
// move no camera makes in one tick), an object that jumped further than anything moves in one tick (a teleport,
// a respawn, a reused node).
#include <cmath>
#include <cstring>

namespace fsw::render::blend {

// One tick at 60 Hz: anything faster than these is a jump, not motion (world units are metres: the cameras' own cut
// distances, camera.ini _CutDist 30 / _FlybyCutDist 2, are in them).
constexpr double kJumpDistance = 3.0;      // 180 m/s
constexpr double kCutAngle = 0.5235987756;  // 30 degrees in a tick (1800 degrees a second)
// The game signalled a cut (camera.cpp CCameraPhysics::Cut, CCamera::CutTo, a switch of the viewed camera): it
// snaps when the view moved at all
constexpr double kSignalledDistance = 0.01, kSignalledAngle = 0.0017453293;  // 1 cm, 0.1 degree

using M4 = double[4][4];

inline void Load(M4 out, const float (&m)[4][4]) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[r][c] = m[r][c];
}
// A view or model-view as the mesh programs read it: rows 0..2 the axes, row 3 the translation, the fourth column
// ignored (the scene leaves it 0): loaded as the affine matrix it stands for
inline void LoadAffine(M4 out, const float (&m)[4][4]) {
    Load(out, m);
    out[0][3] = out[1][3] = out[2][3] = 0;
    out[3][3] = 1;
}
inline void Mul(M4 out, const M4 a, const M4 b) {
    M4 t;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) t[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + a[r][3] * b[3][c];
    std::memcpy(out, t, sizeof t);
}
inline void Lerp(M4 out, const M4 a, const M4 b, double t) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[r][c] = a[r][c] + (b[r][c] - a[r][c]) * t;
}
// General 4 x 4 inverse (Gauss-Jordan, partial pivoting); false when singular
inline bool Invert(M4 out, const M4 m) {
    double a[4][8];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 8; ++c) a[r][c] = c < 4 ? m[r][c] : (c - 4 == r ? 1.0 : 0.0);
    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        for (int r = col + 1; r < 4; ++r)
            if (std::fabs(a[r][col]) > std::fabs(a[pivot][col])) pivot = r;
        if (std::fabs(a[pivot][col]) < 1e-12) return false;
        if (pivot != col)
            for (int c = 0; c < 8; ++c) std::swap(a[pivot][c], a[col][c]);
        const double inv = 1.0 / a[col][col];
        for (int c = 0; c < 8; ++c) a[col][c] *= inv;
        for (int r = 0; r < 4; ++r) {
            if (r == col || a[r][col] == 0) continue;
            const double f = a[r][col];
            for (int c = 0; c < 8; ++c) a[r][c] -= f * a[col][c];
        }
    }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[r][c] = a[r][c + 4];
    return true;
}
// A point (row vector, w = 1) through m: the translation row plus the rows weighted by x, y, z
inline void Point(double out[3], const double p[3], const M4 m) {
    for (int c = 0; c < 3; ++c) out[c] = m[3][c] + p[0] * m[0][c] + p[1] * m[1][c] + p[2] * m[2][c];
}
inline double Distance(const double a[3], const double b[3]) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
// The angle between two views' orientations (their upper 3 x 3, rows normalised: the original's views may carry an
// axis swap but no scale that matters here)
inline double TurnAngle(const M4 a, const M4 b) {
    double ra[3][3], rb[3][3];
    for (int r = 0; r < 3; ++r) {
        double la = 0, lb = 0;
        for (int c = 0; c < 3; ++c) la += a[r][c] * a[r][c], lb += b[r][c] * b[r][c];
        la = la > 0 ? 1.0 / std::sqrt(la) : 0, lb = lb > 0 ? 1.0 / std::sqrt(lb) : 0;
        for (int c = 0; c < 3; ++c) ra[r][c] = a[r][c] * la, rb[r][c] = b[r][c] * lb;
    }
    // trace(ra^T rb) = 1 + 2 cos(angle)
    double trace = 0;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) trace += ra[r][c] * rb[r][c];
    const double cosine = (trace - 1) * 0.5;
    return std::acos(cosine > 1 ? 1 : cosine < -1 ? -1 : cosine);
}

// The camera between two ticks: `correction` takes a model-view of the newest tick to the blended camera
// (model-view x correction = world x blended view); `proj` the blended projection. Valid unless the camera cut.
struct CameraStep {
    bool valid = false;
    M4 correction{}, proj{}, inverseView{}, inversePrevious{};
};
// prevView / view: the two ticks' views, `signalled`: the game cut its camera in between
inline bool CameraCut(const M4 prevView, const M4 view, const M4 inversePrev, const M4 inverseView, bool signalled) {
    // the camera's world position: the inverse view's translation row
    const double a[3] = {inversePrev[3][0], inversePrev[3][1], inversePrev[3][2]};
    const double b[3] = {inverseView[3][0], inverseView[3][1], inverseView[3][2]};
    const double moved = Distance(a, b), turned = TurnAngle(prevView, view);
    if (signalled) return moved > kSignalledDistance || turned > kSignalledAngle;
    return moved > kJumpDistance || turned > kCutAngle;
}
inline CameraStep StepCamera(const float (&prevView)[4][4], const float (&prevProj)[4][4], const float (&view)[4][4],
                             const float (&proj)[4][4], bool signalled, double t) {
    CameraStep s;
    M4 v0, v1, p0, p1;
    LoadAffine(v0, prevView), LoadAffine(v1, view), Load(p0, prevProj), Load(p1, proj);
    if (!Invert(s.inverseView, v1) || !Invert(s.inversePrevious, v0)) return s;
    if (CameraCut(v0, v1, s.inversePrevious, s.inverseView, signalled)) return s;
    M4 vt;
    Lerp(vt, v0, v1, t);
    Mul(s.correction, s.inverseView, vt);
    Lerp(s.proj, p0, p1, t);
    s.valid = true;
    return s;
}

// A frame-space vertex (render::Vertex: x - 1728 w, y - 1824 w, z / 2^24, w of the GS clip position, display_list.h)
// of the newest tick seen through the blended camera: K = A^-1 P^-1 V^-1 Vt Pt A, A the clip -> frame mapping.
inline bool FrameCorrection(M4 out, const CameraStep& step, const float (&proj)[4][4], double frameX, double frameY) {
    if (!step.valid) return false;
    M4 a{}, inverseA{}, p, inverseP;
    a[0][0] = a[1][1] = a[3][3] = 1;
    a[2][2] = 1.0 / 16777216.0;
    a[3][0] = -frameX, a[3][1] = -frameY;
    Load(p, proj);
    if (!Invert(inverseA, a) || !Invert(inverseP, p)) return false;
    M4 k;
    Mul(k, inverseA, inverseP);
    Mul(k, k, step.correction);
    Mul(k, k, step.proj);
    Mul(out, k, a);
    return true;
}

}  // namespace fsw::render::blend
