#pragma once
// The one place where the output's aspect ratio enters the picture.
//
// The original draws into a 640 x 448 frame (DISPLAY::BeginFrame: FRAME_1 at block 0xa00, PSMCT32) that the TV shows
// as a 4:3 picture. The port renders at the output resolution, never stretched:
//   - the frame's 448 rows map to the output height (letter-boxed instead when the output is narrower than 4:3),
//     its 640 columns to the 4:3 width of that height, centred: frame pixels are not square (640 / 448 for 4:3);
//   - pure 2D screens (splash, menus drawn in frame coordinates) stay in that centred 4:3 rectangle (pillar-boxed);
//   - 3D shows more to the sides: the projection hook widens the horizontal view by `hExtend` (the 3D renderer
//     multiplies its horizontal projection scale by 1 / hExtend; vertical field of view unchanged);
//   - HUD elements anchored to a screen edge move by `AnchorOffsetX` (frame units) to that edge of the wide output.
namespace fsw::render {

inline constexpr float kFrameWidth = 640.0f, kFrameHeight = 448.0f;

enum class SplitLayout { Automatic, SideBySide, TopBottom };
struct Viewport {
    int x, y, width, height;
};
Viewport SplitViewport(int width, int height, SplitLayout layout, bool second);

struct FrameLayout {
    int outW = 0, outH = 0;
    // frame pixel (x, y) -> output pixel: (x - 320) * scaleX + centreX, (y - 224) * scaleY + centreY
    float scaleX = 1, scaleY = 1, centreX = 320, centreY = 224;
    // the centred 4:3 rectangle (output pixels): where the whole frame lands
    float rectX = 0, rectY = 0, rectW = 0, rectH = 0;
    // output width / the 4:3 width: > 1 on wide outputs (16:9 = 1.333, 32:9 = 2.667), 1 for 4:3 and narrower
    float hExtend = 1;
};

// Symmetric side bars in local viewport pixels, shared by world draws and full-size effects.
int SideBarWidth(const FrameLayout& layout);
// World scissor in target pixels, including any split viewport offset.
Viewport WorldViewport(const FrameLayout& layout);
FrameLayout ComputeFrameLayout(int outW, int outH);
// Tools (model-view --gs-pixels): the frame stretched over the whole output (an output of 640 x 448 is then the GS's
// own pixel grid, for comparisons with GS memory dumps); hExtend stays 1.
void SetOutputAspect(double ratio);  // zero follows the output
void SetStretchedFrameLayout(bool stretched);

enum class Anchor { Centre, Left, Right };
// Frame-unit x offset that moves an element anchored to an edge to that edge of the output.
float AnchorOffsetX(const FrameLayout& l, Anchor anchor, float hudAspect = 0);

inline void FrameToOutput(const FrameLayout& l, float fx, float fy, float* ox, float* oy) {
    *ox = (fx - kFrameWidth * 0.5f) * l.scaleX + l.centreX;
    *oy = (fy - kFrameHeight * 0.5f) * l.scaleY + l.centreY;
}

}  // namespace fsw::render
