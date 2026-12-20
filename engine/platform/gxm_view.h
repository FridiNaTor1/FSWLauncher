#pragma once

#include "render/display_list.h"
#include <algorithm>
#include <array>

namespace fsw::gxm {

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

}  // namespace fsw::gxm
