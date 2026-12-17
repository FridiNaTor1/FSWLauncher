#pragma once
// The GXM mesh programs' transform (engine/platform/gxm/*.vp): one model -> clip matrix per object row instead of
// model -> view then view -> clip. The renderer's ring copy of a MeshUniforms row carries it in place of `proj`, with
// the frame offset (clip x / y minus frame.xy * w) and the 24-bit depth scale (z / 2^24) folded in; `modelView` stays
// for the fog's view depth. Other backends keep the two steps.
#include "render/mesh_uniforms.h"
#include <cstring>
#include <cstddef>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace fsw::render {

inline void ModelClip(const MeshUniforms& u, float out[4][4]) {
    // view -> clip with the offset and depth scale applied: P'k = (Pk.x - f.x Pk.w, Pk.y - f.y Pk.w, Pk.z / 2^24, Pk.w)
    float p[4][4];
    for (int k = 0; k < 4; ++k) {
        p[k][0] = u.proj[k][0] - u.frame[0] * u.proj[k][3];
        p[k][1] = u.proj[k][1] - u.frame[1] * u.proj[k][3];
        p[k][2] = u.proj[k][2] * (1.0f / 16777216.0f);
        p[k][3] = u.proj[k][3];
    }
    const auto& mv = u.modelView;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            out[r][c] = ((r == 3 ? p[3][c] + p[0][c] * mv[r][0] : p[0][c] * mv[r][0]) + p[1][c] * mv[r][1]) +
                        p[2][c] * mv[r][2];
}

// Writes the row's head (modelView, the model -> clip matrix, frame) to an uncached destination in one pass.
inline void WriteClipHead(MeshUniforms& dst, const MeshUniforms& src) {
    static_assert(offsetof(MeshUniforms, proj) == sizeof(src.modelView) &&
                  offsetof(MeshUniforms, frame) == offsetof(MeshUniforms, proj) + sizeof(src.proj) &&
                  offsetof(MeshUniforms, ambient) == offsetof(MeshUniforms, frame) + sizeof(src.frame),
                  "row head layout");
#if defined(__ARM_NEON)
    const float32x4_t m0 = vld1q_f32(src.modelView[0]), m1 = vld1q_f32(src.modelView[1]);
    const float32x4_t m2 = vld1q_f32(src.modelView[2]), m3 = vld1q_f32(src.modelView[3]);
    const float32x4_t frame = vld1q_f32(src.frame);
    // (f.x, f.y, 0, 0) and (1, 1, 2^-24, 1): the same products as ModelClip's scalar form
    const float32x4_t offset = vcombine_f32(vget_low_f32(frame), vdup_n_f32(0.0f));
    static const float scaleLanes[4] = {1.0f, 1.0f, 1.0f / 16777216.0f, 1.0f};
    const float32x4_t scale = vld1q_f32(scaleLanes);
    float32x4_t p[4];
    for (int k = 0; k < 4; ++k) {
        const float32x4_t row = vld1q_f32(src.proj[k]);
        p[k] = vmulq_f32(vmlsq_f32(row, offset, vdupq_n_f32(src.proj[k][3])), scale);
    }
    const float32x4_t c0 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(p[0], vgetq_lane_f32(m0, 0)), p[1], vgetq_lane_f32(m0, 1)),
                                       p[2], vgetq_lane_f32(m0, 2));
    const float32x4_t c1 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(p[0], vgetq_lane_f32(m1, 0)), p[1], vgetq_lane_f32(m1, 1)),
                                       p[2], vgetq_lane_f32(m1, 2));
    const float32x4_t c2 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(p[0], vgetq_lane_f32(m2, 0)), p[1], vgetq_lane_f32(m2, 1)),
                                       p[2], vgetq_lane_f32(m2, 2));
    const float32x4_t c3 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(p[3], p[0], vgetq_lane_f32(m3, 0)), p[1], vgetq_lane_f32(m3, 1)),
                                       p[2], vgetq_lane_f32(m3, 2));
    float* out = dst.modelView[0];
    vst1q_f32(out, m0);
    vst1q_f32(out + 4, m1);
    vst1q_f32(out + 8, m2);
    vst1q_f32(out + 12, m3);
    vst1q_f32(out + 16, c0);
    vst1q_f32(out + 20, c1);
    vst1q_f32(out + 24, c2);
    vst1q_f32(out + 28, c3);
    vst1q_f32(out + 32, frame);
#else
    struct Head { float modelView[4][4], clip[4][4], frame[4]; } head;
    std::memcpy(head.modelView, src.modelView, sizeof head.modelView);
    ModelClip(src, head.clip);
    std::memcpy(head.frame, src.frame, sizeof head.frame);
    std::memcpy(&dst, &head, sizeof head);
#endif
}

}  // namespace fsw::render
