#include "scene/viewport.h"

#include <cmath>
#include <cstring>

namespace fsw::scene {

float TrigAtan(float x) {
    float a = std::fabs(x);
    if (a <= 1.0f) a = a / (a * 0.28f * a + 1.0f);
    else a = 1.5707964f - a / (a * a + 0.28f);
    return x >= 0.0f ? a : -a;
}

namespace {
// VU0 micro subroutine 0xd88: sine and cosine of the half angle
float TanHalf(float fov) {
    const float h = fov * 0.5f;
    return std::sin(h) / std::cos(h);
}
constexpr float kScaleX = 1.0f, kScaleY = 0.93333334f;  // VIEWPORT +0x180 / +0x184
}  // namespace

Mat4 SetPerspective(float l, float r, float t, float b, float n, float f, float fov, float ratio) {
    Mat4 m;
    std::memset(m.m, 0, sizeof m.m);
    const float s = ((r - l) * 0.5f) / TanHalf(fov);
    m.m[0][0] = s;
    m.m[1][1] = -s / ratio;
    m.m[2][0] = (r + l) * 0.5f + 2048.0f;
    m.m[2][1] = (t + b) * 0.5f + 2048.0f;
    m.m[2][2] = (f * 8192.0f - n * 16769023.0f) / (f - n);
    m.m[2][3] = 1.0f;
    m.m[3][2] = (f * n * 16760831.0f) / (f - n);
    return m;
}

Mat4 SetClip(float width, float height, float n, float f, float fov, float ratio) {
    Mat4 m;
    std::memset(m.m, 0, sizeof m.m);
    const float c = 1.0f / TanHalf(fov);
    m.m[0][0] = c;
    m.m[1][1] = (c * (height / width)) / ratio;
    m.m[2][2] = (f + n) / (f - n);
    m.m[2][3] = 1.0f;
    m.m[3][2] = (f * -2.0f * n) / (f - n);
    return m;
}

namespace {
float Ratio(const ViewportState& vp) {
    const float w = float(vp.targetW), h = float(vp.targetH);
    return (((w / h) * (h / kScaleY)) / (w / kScaleX)) / vp.aspect;
}
void SetMatrices(ViewportState* vp) {
    vp->proj = SetPerspective(vp->l, vp->r, vp->t, vp->b, vp->nearZ, vp->farZ, vp->fov, vp->ratio);
    vp->clip = SetClip(vp->r - vp->l, vp->b - vp->t, vp->nearZ, vp->farZ, vp->fov, Ratio(*vp));
}
}  // namespace

void ViewportSet(ViewportState* vp, float l, float r, float t, float b, float n, float f, float fov, uint32_t flags,
                 float aspect) {
    vp->flags = flags;
    vp->fov = fov;
    vp->nearZ = n;
    vp->farZ = f;
    vp->l = l * kScaleX;
    vp->r = r * kScaleX;
    vp->t = t * kScaleY;
    vp->b = b * kScaleY;
    vp->aspect = aspect;
    vp->ratio = Ratio(*vp);
    // the extents stay inside the target (integer tests of the original)
    const int hw = vp->targetW >> 1, hh = vp->targetH >> 1;
    if (hw + int(vp->l) < 0) vp->l = float(-hw);
    if (!(hw + int(vp->r) - 1 < vp->targetW)) vp->r = float(hw);
    if (hh + int(vp->t) < 0) vp->t = float(-hh);
    if (!(hh + int(vp->b) - 1 < vp->targetH)) vp->b = float(hh);
    SetMatrices(vp);
}

void XbSetCamera(ViewportState* vp, const ZeroCameraView& cam) {
    const float fovHalf = TrigAtan(1.0f / cam.proj.m[2][0]);
    ViewportSet(vp, -cam.halfW - 1.0f, cam.halfW + 1.0f, -cam.halfH - 1.0f, cam.halfH + 1.0f, cam.nearZ, cam.farZ,
                fovHalf + fovHalf, 0, 1.0f);
    const float sx = vp->proj.m[0][0], sy = vp->proj.m[1][1];
    if (cam.proj.m[0][0] != 0.0f) {  // projection offset (jitter) terms of the Zero matrix
        vp->proj.m[2][0] += cam.proj.m[0][0] * sx;
        vp->proj.m[2][1] += cam.proj.m[0][1] * sy;
        vp->proj.m[3][0] = cam.proj.m[3][0] * sx;
        vp->proj.m[3][1] = cam.proj.m[3][1] * sy;
    }
    vp->proj.m[0][0] = sx * cam.zoomX;
    vp->proj.m[1][1] = sy * cam.zoomY;
    // SetDirtyTransforms: every row of the Zero view times the x <-> z permutation
    for (int i = 0; i < 4; ++i) {
        vp->view.m[i][0] = cam.view.m[i][2];
        vp->view.m[i][1] = cam.view.m[i][1];
        vp->view.m[i][2] = cam.view.m[i][0];
        vp->view.m[i][3] = cam.view.m[i][3];
    }
    vp->fog.z = vp->nearZ;
    vp->fog.w = vp->farZ;
}

void FogLinear(float start, float end, float density, bool denser, float far, float out[2]) {
    const float far2 = far * far;
    const float d = denser ? density * 1.6f : density;
    out[0] = -d + start / far2;
    out[1] = end * (far / end + 1.5f) * 1.5f / (far2 * d);
}

void FogRow(bool fog, const float linear[2], float far, Vec4* row) {
    if (!fog) {
        row->x = 255.0f, row->y = 0.0f;
        return;
    }
    row->x = -255.0f / (far * (linear[1] - linear[0]));
    row->y = linear[1] * 255.0f / (linear[1] - linear[0]);
}

}  // namespace fsw::scene
