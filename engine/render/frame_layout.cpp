#include "render/frame_layout.h"
#include "render/stereo.h"

#include <algorithm>
#include <cmath>

namespace fsw::render {

namespace {
bool g_stretched = false;
double aspect = 0;
}

Viewport SplitViewport(int width, int height, SplitLayout layout, bool second) {
    if (layout == SplitLayout::Automatic)
        layout = width * 9 >= height * 21 ? SplitLayout::SideBySide : SplitLayout::TopBottom;
    if (layout == SplitLayout::SideBySide) {
        const int mid = width / 2;
        return second ? Viewport{mid, 0, width - mid, height} : Viewport{0, 0, mid, height};
    }
    const int mid = height / 2;
    return second ? Viewport{0, mid, width, height - mid} : Viewport{0, 0, width, mid};
}

void SetOutputAspect(double ratio) { aspect = ratio; }

void SetStretchedFrameLayout(bool stretched) { g_stretched = stretched; }

FrameLayout ComputeFrameLayout(int outW, int outH) {
    FrameLayout l;
    l.outW = outW;
    l.outH = outH;
    if (outW <= 0 || outH <= 0) return l;
    // Asymmetric eye tangents already account for the physical aspect.
    const bool full=g_stretched || stereo::current;
    const double w = aspect && !full ? std::min(double(outW), double(outH) * aspect) : outW;
    const double h = aspect && !full ? std::min(double(outH), outW / aspect) : outH;
    double rw, rh;
    if (full) {
        rw = w;
        rh = h;
    } else if (w * 3.0 >= h * 4.0) {  // 4:3 or wider: full height
        rh = h;
        rw = h * 4.0 / 3.0;
    } else {  // narrower: full width, letter-boxed
        rw = w;
        rh = w * 3.0 / 4.0;
    }
    l.rectW = float(rw);
    l.rectH = float(rh);
    l.rectX = float((outW - rw) * 0.5);
    l.rectY = float((outH - rh) * 0.5);
    l.scaleX = float(rw / kFrameWidth);
    l.scaleY = float(rh / kFrameHeight);
    l.centreX = float(outW * 0.5);
    l.centreY = float(outH * 0.5);
    l.hExtend = float(w / rw);
    return l;
}

int SideBarWidth(const FrameLayout& l) {
    return std::max(0, int(std::lround((l.outW - l.rectW * l.hExtend) * 0.5f)));
}

Viewport WorldViewport(const FrameLayout& l) {
    const int left = int(l.centreX - l.outW * .5f);
    const int top = int(l.centreY - l.outH * .5f);
    const int inset = SideBarWidth(l);
    // Round each edge in view-local coordinates just like the world scissor.
    const float half = kFrameHeight * .5f * l.scaleY;
    const int first = std::clamp(int(l.outH * .5f - half + .5f), 0, l.outH);
    const int end = std::clamp(int(l.outH * .5f + half + .5f), 0, l.outH);
    return {left + inset, top + first, l.outW - 2 * inset, end - first};
}

float AnchorOffsetX(const FrameLayout& l, Anchor anchor, float hudAspect) {
    const float width = hudAspect > 0 ? std::clamp(hudAspect * 0.75f, 1.0f, l.hExtend) : l.hExtend;
    const float extra = kFrameWidth * 0.5f * (width - 1.0f);
    return anchor == Anchor::Left ? -extra : anchor == Anchor::Right ? extra : 0.0f;
}

}  // namespace fsw::render
