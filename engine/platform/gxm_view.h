#pragma once

#include "render/display_list.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace fsw::gxm {

// CScript::RenderBorders (0x2eb700) leaves at least nine guard rows
// between a full 32-pixel tile and the picture. The half-size bloom
// reaches four mask texels each way plus the final bilinear sample.
// Never clip scene copies, split screens or other postprocessing.
inline size_t ClippedWorldEnd(const render::DisplayList& list, int width, int height, size_t copyAt,
                              size_t firstEffect, bool halfBloom) {
    if (!list.cinematicBorders || list.split || width != 960 || height != 544 || copyAt != list.draws().size()) return 0;
    // Without postprocessing the bars themselves end the covered region.
    if (list.effects().empty()) return *list.cinematicBorders;
    if (halfBloom && list.effects().size() == 1 && list.effects()[0].effect == render::FsEffect::Bloom &&
        list.effects()[0].passes.size() == 10 && firstEffect < *list.cinematicBorders)
        return firstEffect;
    return 0;
}

// Leave the initial sky fill in place under the bars. The world
// before bloom or the bars shares one region for mesh and vertex draws.
constexpr int WorldTileInset(size_t draw, size_t end, bool fullHeight) {
    return fullHeight && draw > 0 && draw < end ? 32 : 0;
}

// The last uncovered row (502) bilinearly samples up to row 251
// at half size. Even the outermost blur tap cannot read past 255.
// Only the bottom edge saves a tile row on the 480 x 272 target.
constexpr int HalfBloomRows(int rows, bool covered) {
    return covered && rows == 272 ? 256 : rows;
}

// Draws in a geometry scene usually share the same projection and
// scissor. Store view-local coordinates so the other half of a split
// view can use the same calculation at a different screen origin.
// Reset at scene boundaries, including changes in output aspect.
struct DrawView {
    render::FrameLayout layout;
    float offset = 0;
    int left = 0, top = 0, right = 0, bottom = 0;
    std::array<float, 4> mapping{};

    void update(render::Viewport view, const render::DrawState& s, float aspect) {
        using namespace render;
        if (layout.outW != view.width || layout.outH != view.height)
            layout = ComputeFrameLayout(view.width, view.height);
        else if (anchor == s.anchor && wide == s.wide && scissor == s.scissor && hudAspect == aspect)
            return;

        anchor = s.anchor;
        wide = s.wide;
        scissor = s.scissor;
        hudAspect = aspect;
        offset = AnchorOffsetX(layout, anchor, aspect);
        float x0, y0, x1, y1;
        FrameToOutput(layout, scissor.x0 + offset, scissor.y0, &x0, &y0);
        FrameToOutput(layout, scissor.x1 + 1 + offset, scissor.y1 + 1, &x1, &y1);
        if (wide && !scissor.x0 && scissor.x1 >= 639) {
            x0 = SideBarWidth(layout);
            x1 = view.width - x0;
        }
        left = std::clamp(int(x0 + 0.5f), 0, view.width);
        top = std::clamp(int(y0 + 0.5f), 0, view.height);
        right = std::clamp(int(x1 + 0.5f), 0, view.width);
        bottom = std::clamp(int(y1 + 0.5f), 0, view.height);
        const float sx = 2 * layout.scaleX / view.width, sy = -2 * layout.scaleY / view.height;
        mapping = {sx, sy, (offset - 319.5f) * sx, -223.5f * sy};
    }

private:
    render::ScissorRect scissor;
    render::Anchor anchor = render::Anchor::Centre;
    bool wide = false;
    float hudAspect = 0;
};

// Each indexed heat emitter samples the same scene snapshot (PC
// CParticleHeatTextureRenderer::Render, 0x101eec20). Omit the copy only
// when every emitter misses the view. Preserve the original copy point
// if any later draw needs it. Split views have separate snapshots.
inline bool OutsideSceneReads(const render::DisplayList& list, size_t first, int width, int height) {
    using namespace render;
    if (list.split || first >= list.draws().size()) return false;
    DrawView view;
    for (size_t i = first; i < list.draws().size(); ++i) {
        const auto& draw = list.draws()[i];
        if (draw.state.texture != kSceneColour) continue;
        if (draw.kind != DrawKind::Vertices || !draw.indexCount) return false;
        view.update({0, 0, width, height}, draw.state, list.hudAspect);
        const auto& m = view.mapping;
        // Same clip coordinates as draw.vp, with a guard strip of
        // 1/256 of the target size outside each edge. Require one
        // common separating plane for the entire draw.
        unsigned outside = 15;
        for (unsigned j = 0; j < draw.count; ++j) {
            const auto& v = list.vertices()[draw.first + j];
            const float x = v.x * m[0] + m[2] * v.w;
            const float y = v.y * m[1] + m[3] * v.w;
            const float edge = v.w + std::abs(v.w) / 128;
            outside &= (x < -edge) | (x > edge) << 1 | (y < -edge) << 2 | (y > edge) << 3;
            if (!outside) return false;
        }
    }
    return true;
}

}  // namespace fsw::gxm
