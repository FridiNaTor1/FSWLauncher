#pragma once
// The camera as the VU1 mesh programs see it: MMI::VIEWPORT (Bolt3d) as XBVideo drives it.
//
//   XBVideo::SetProjMatrix 0x404198   from the Zero projection (ZeroCamera's, x = depth) and the camera's half
//                                     extents (cam+0x90 / +0x94), near / far (+0xb4 / +0xb8):
//                                     VIEWPORT::Set(-(hw + 1), hw + 1, -(hh + 1), hh + 1, near, far,
//                                     fov = 2 * Trig_Atan(1 / proj[2][0]), flags 0, aspect 1.0), then the GS
//                                     projection's x scale * 1.1 and y scale * 1.07 (ZeroCameraView zoomX / zoomY) (and the projection's offset
//                                     terms proj[0][0..1] / proj[3][0..1] added when proj[0][0] != 0)
//   MMI::VIEWPORT::Set 0x3caca8       stores the extents * (+0x180, +0x184) (1.0, 0.93333: 448 / 480 lines),
//                                     clamps them to the target (640 x 448), SetAspectRatio
//   VIEWPORT::SetAspectRatio 0x3cb070 +0x110 = ((W / H) * (H / s184)) / (W / s180) / aspect
//   VIEWPORT::SetMatrices 0x3caec8    MATRIX::SetPerspective 0x3c8c58 -> +0x80 (VU rows 2..5, the GS projection:
//                                     x, y in GS primitive units centred on 2048, z for the 24-bit Z buffer, w =
//                                     depth) and MATRIX::SetClip 0x3c8e40 -> +0xc0 (rows 6..9, the clip test)
//   XBVideo::SetDirtyTransforms 0x409458  the view (rows 10..13, vp+0x13c) = the Zero view with x and z swapped in
//                                     every row (Zero cameras keep depth in x, Bolt in z)
//   Fog row 14: (scale, offset, near, far) of VIEWPORT::SetFogLinear; F = clamp(z * scale + offset, 0, 255).
//
// Wide outputs: the picture keeps the original's vertical extent and shows more world to the sides (the projection
// is unchanged, the display list's `wide` draws reach the output's edges, render/frame_layout.h); only the culling
// frustum widens (scene/frustum.h).
#include <cstdint>

#include "scene/scene_math.h"

namespace fsw::scene {

float TrigAtan(float x);  // MMI::Trig_Atan 0x3ca860: x / (1 + 0.28 x^2) (|x| <= 1), pi/2 - x / (x^2 + 0.28) beyond

struct ViewportState {
    // VIEWPORT fields
    float l = 0, r = 0, t = 0, b = 0;  // +0x120..+0x12c (after the 1.0 / 0.93333 scale and the target clamp)
    float nearZ = 0.1f, farZ = 1500.0f;  // +0x118 / +0x11c
    float fov = 1.0f;                    // +0x10c
    float aspect = 1.0f;                 // +0x114
    float ratio = 1.0f;                  // +0x110
    uint32_t flags = 0;                  // +0x108 (8 = orthographic: not used by the 3D scene)
    int targetW = 640, targetH = 448;    // the draw target (+0x190)
    // results
    Mat4 proj;   // +0x80: rows 2..5
    Mat4 clip;   // +0xc0: rows 6..9
    Mat4 view;   // +0x13c: rows 10..13
    Vec4 fog{255.0f, 0.0f, 0.0f, 0.0f};  // row 14
};

// MATRIX::SetPerspective / SetClip as standalone functions (exposed for tests)
Mat4 SetPerspective(float l, float r, float t, float b, float n, float f, float fov, float ratio);
Mat4 SetClip(float width, float height, float n, float f, float fov, float ratio);

// RenderViewport 0x403318's VIEWPORT::SetFogLinear arguments from g_FogStart / g_FogEnd / g_FogDensity and the
// viewport's far distance (+0x11c): (-d + start / far^2, end (far / end + 1.5) 1.5 / (far^2 d)), d = the density x 1.6
// when `denser` (g_TrainingLevel or g_ParticleStorm)
void FogLinear(float start, float end, float density, bool denser, float far, float out[2]);
// VIEWPORT::Render 0x3dc118's fog row from them (+0x164 / +0x168, viewport flag 0x10 set): scale -255 / (far (b - a)),
// offset 255 b / (b - a); without the flag (255, 0)
void FogRow(bool fog, const float linear[2], float far, Vec4* row);

// VIEWPORT::Set (with SetAspectRatio / SetMatrices)
void ViewportSet(ViewportState* vp, float l, float r, float t, float b, float n, float f, float fov, uint32_t flags,
                 float aspect);

// The Zero side of the camera XBVideo reads
struct ZeroCameraView {
    Mat4 proj;          // XBVideo+0x10 (ZeroCamera's projection: depth in x; proj[2][0] = cot(fov / 2))
    Mat4 view;          // XBVideo+0x50
    float halfW = 319.99f, halfH = 239.99f;  // cam+0x90, +0x94
    float nearZ = 0.1f, farZ = 1500.0f;      // cam+0xb4, +0xb8
    // XBVideo::SetProjMatrix 0x404198's x / y scales (the PS2 build's overscan margin; the PC's FSW.dll has none).
    // The game camera's Field of view option changes them (fsw/game/pc_options.h); everything else keeps 1.1 / 1.07.
    float zoomX = 1.1f, zoomY = 1.07f;
};
// XBVideo::SetProjMatrix + SetDirtyTransforms
void XbSetCamera(ViewportState* vp, const ZeroCameraView& cam);

}  // namespace fsw::scene
