#pragma once
// High refresh presentation (QoL, owner 2026-12-17): the math of the frames between two simulation ticks
// (platform/frame_pacer.h decides when they are presented, DisplayList::writePose blends the draws).
//
// Matrices are row-vector 4 x 4 as everywhere in the renderer: model-view = world x view, clip = view-space x proj.
// Blend rigid transforms in world space. A skin palette maps from bind space, so its translation row is the
// transformed mesh origin. The joint itself can be far from that origin, particularly for hands and feet.
//
// Snaps (the newest state shown at once): a camera that cut (the game's own cut signal with any real move, or a
// move no camera makes in one tick), an object that jumped further than anything moves in one tick (a teleport,
// a respawn, a reused node).
#include "scene/anim.h"
#include <cmath>
#include <cstring>
#include <functional>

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

// A transform's way from one tick to the next, taken apart once for all the pictures in between. The joint (or a rigid
// object's origin) stays on its linear path while the rest rotates around it. A reflected view has the same handedness
// at both ends, so the reflection is factored out before extracting quaternions.
struct Motion {
    enum : uint8_t { Still, Rigid, Mirrored, Linear } kind = Still;  // Still: the newest pose all the time
    scene::Quat from, to;
    scene::Vec3 start, way, pivot;
};
inline Motion Prepare(scene::Mat4 a, scene::Mat4 b, scene::Vec3 pivot = {}) {
    using namespace scene;
    Motion out;
    if (!std::memcmp(a.m, b.m, sizeof a.m)) return out;
    const auto determinant = [](const Mat4& m) { return Dot(Cross(m.Row(0), m.Row(1)), m.Row(2)); };
    const float da = determinant(a), db = determinant(b);
    // Palette visibility is discrete. A null matrix collapses the part,
    // and interpolating to or from it would fly the part to the world origin.
    if (da == 0 || db == 0) {
        static constexpr float zero[4][4]{};
        if (!std::memcmp(a.m, zero, sizeof zero) || !std::memcmp(b.m, zero, sizeof zero)) return out;
    }
    auto rigid = [](const Mat4& m, float det) {
        constexpr float epsilon = 1e-3f;
        if (std::fabs(std::fabs(det) - 1) > epsilon) return false;
        for (int i = 0; i < 3; ++i)
            if (std::fabs(Dot(m.Row(i), m.Row(i)) - 1) > epsilon) return false;
        return true;
    };
    if (da * db <= 0 || !rigid(a, da) || !rigid(b, db)) {
        out.kind = Motion::Linear;  // scaled or sheared transforms are not rotations
        return out;
    }
    out.kind = da < 0 ? Motion::Mirrored : Motion::Rigid;
    out.pivot = pivot;
    out.start = TransformPoint(pivot, a), out.way = TransformPoint(pivot, b) - out.start;
    if (da < 0)
        for (int j = 0; j < 3; ++j) a.m[0][j] = -a.m[0][j], b.m[0][j] = -b.m[0][j];
    const Quat q = out.from = QuatFromMatrix(a), r = out.to = QuatFromMatrix(b);
    if (q.x*r.x + q.y*r.y + q.z*r.z + q.w*r.w < 0) out.to = {-r.x, -r.y, -r.z, -r.w};
    return out;
}
// The transform at `t`, 0 to 1; `a` and `b` as they were prepared
inline scene::Mat4 At(const Motion& way, const scene::Mat4& a, const scene::Mat4& b, float t) {
    using namespace scene;
    if (t <= 0) return a;
    if (t >= 1 || way.kind == Motion::Still) return b;
    if (way.kind == Motion::Linear) {
        Mat4 m = a;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) m.m[i][j] += (b.m[i][j] - a.m[i][j]) * t;
        return m;
    }
    const Quat &q = way.from, &r = way.to;
    Quat u{(1-t)*q.x + t*r.x, (1-t)*q.y + t*r.y, (1-t)*q.z + t*r.z, (1-t)*q.w + t*r.w};
    const float k = 1 / std::sqrt(u.x*u.x + u.y*u.y + u.z*u.z + u.w*u.w);
    Mat4 m = PoseMatrix({k*u.x, k*u.y, k*u.z, k*u.w}, {});
    if (way.kind == Motion::Mirrored)
        for (int j = 0; j < 3; ++j) m.m[0][j] = -m.m[0][j];
    const Vec3 p = way.start + way.way * t - TransformVector(way.pivot, m);
    m.m[3][0] = p.x, m.m[3][1] = p.y, m.m[3][2] = p.z;
    return m;
}
// Within a fifth of a millimetre and a hundred-thousandth of a turn
inline bool SamePlace(const scene::Mat4& a, const scene::Mat4& b) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 3; ++c)
            if (!(std::fabs(a.m[r][c] - b.m[r][c]) <= (r < 3 ? 1e-5f : 2e-4f))) return false;
    return true;
}
inline scene::Mat4 Pose(const scene::Mat4& a, const scene::Mat4& b, float t, scene::Vec3 pivot = {}) {
    return At(t > 0 && t < 1 ? Prepare(a, b, pivot) : Motion{}, a, b, t);
}

inline scene::Mat4 ToPose(const M4 m) {
    scene::Mat4 out;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 3; ++c) out.m[r][c] = float(m[r][c]);
    return out;
}

// The camera between two ticks: `correction` takes a model-view of the newest tick to the blended camera
// (model-view x correction = world x blended view); `proj` the blended projection. Valid unless the camera cut.
struct CameraStep {
    bool valid = false;
    M4 correction{}, proj{}, inverseView{}, inversePrevious{}, view{};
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
// A world point in GS pixels (false: at or behind the camera)
inline bool Project(double (&out)[2], const float (&at)[3], const M4 view, const M4 proj) {
    const double p[4] = {at[0], at[1], at[2], 1};
    double v[4], c[4];
    for (int i = 0; i < 4; ++i) v[i] = p[0] * view[0][i] + p[1] * view[1][i] + p[2] * view[2][i] + p[3] * view[3][i];
    for (int i = 0; i < 4; ++i) c[i] = v[0] * proj[0][i] + v[1] * proj[1][i] + v[2] * proj[2][i] + v[3] * proj[3][i];
    if (c[3] < 0.05) return false;
    out[0] = c[0] / c[3], out[1] = c[1] / c[3];
    return true;
}
inline bool PlaceCamera(CameraStep& s, const float (&prevView)[4][4], const float (&prevProj)[4][4],
                        const float (&view)[4][4], const float (&proj)[4][4], const M4 moved, double t) {
    M4 v0, v1, p0, p1;
    LoadAffine(v0, prevView), LoadAffine(v1, view), Load(p0, prevProj), Load(p1, proj);
    s.valid = Invert(s.inverseView, v1) && Invert(s.inversePrevious, v0);
    if (!s.valid) return false;
    Mul(s.view, moved, v1);
    Mul(s.correction, s.inverseView, s.view);
    Lerp(s.proj, p0, p1, t);
    return true;
}
inline CameraStep StepCamera(const float (&prevView)[4][4], const float (&prevProj)[4][4], const float (&view)[4][4],
                             const float (&proj)[4][4], bool signalled, double t) {
    CameraStep s;
    M4 v0, v1, p0, p1;
    LoadAffine(v0, prevView), LoadAffine(v1, view), Load(p0, prevProj), Load(p1, proj);
    if (!Invert(s.inverseView, v1) || !Invert(s.inversePrevious, v0)) return s;
    if (CameraCut(v0, v1, s.inversePrevious, s.inverseView, signalled)) return s;
    if (!std::memcmp(v0, v1, sizeof v0)) LoadAffine(s.view, view);
    else {
        M4 world;
        Load(world, Pose(ToPose(s.inversePrevious), ToPose(s.inverseView), float(t)).m);
        if (!Invert(s.view, world)) return s;
    }
    Mul(s.correction, s.inverseView, s.view);
    Lerp(s.proj, p0, p1, t);
    s.valid = true;
    return s;
}

// A camera placed for the very picture being made, newer than either tick (the mouse look, game/late_camera.h): the
// draws made with the view `view` are seen through moved x view instead of the blended camera. `place` sets it, with
// the blend fraction, as late as possible: just before the draws are posed.
struct LateCamera {
    bool valid = false;
    float view[4][4]{};
    M4 moved{};
    std::function<void(float)> place;
};
inline LateCamera late;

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
