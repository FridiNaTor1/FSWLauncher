#pragma once
// CPU reference of the full-screen effect passes (render/fs_effects.h) at the original's resolution, with the GS's
// pixel arithmetic: sprites cover pixels x0 <= p < x1, the texture coordinate interpolated at p, bilinear filtering
// with 4-bit weights on 8-bit values ((c00 (16 - fu)(16 - fv) + ...) >> 8), ALPHA (A - B) * C >> 7 + D clamped to
// 0..255 (COLCLAMP 1), the source alpha written, Z tests against the 24-bit Z buffer. Test-only: it checks the
// translation of the packets against PCSX2's output (tools/fx-ref) and the native backend against itself.
#include <cstdint>
#include <vector>

#include "render/fs_effects.h"

namespace fsw::ref {

struct FxImage {
    int width = 0, height = 0;
    std::vector<uint32_t> px;  // R | G << 8 | B << 16 | A << 24 (GS values)
};

// Runs `setup`'s passes on the frame (640 x 448 GS pixels: colour + its alpha byte) with its Z buffer (24-bit values);
// the render targets start black. Only the 4:3 frame (FxFrame 0..640). `targets`: the render targets afterwards.
void RunFxCpu(const render::FxSetup& setup, FxImage* frame, const std::vector<uint32_t>& z,
              std::vector<FxImage>* targetsOut = nullptr);

}  // namespace fsw::ref
