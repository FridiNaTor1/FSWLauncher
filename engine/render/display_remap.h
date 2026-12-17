#pragma once
// The display output of a frame: MMI::DISPLAY::EndFrame 0x3dd328 -> MMI::RGBREMAP::DoRemap 0x3da148.
//
// The original draws into a 640 x 448 PSMCT32 target (block 0xa00) but the PCRTC shows a 640 x 512 PSMCT16 buffer
// (block 0). PS2RENDER::Init 0x3d68d8 allocates both (the display PSMCT16 at +0x44, the targets PSMCT32 at +0x48 /
// +0x4c) and makes `gFullScreenRemap` 0x711674 = RGBREMAP::Create(+0x48 -> +0x44, flags 0x80, regs null). With
// those flags DoRemap takes its first branch every frame: it calls the DMA chain RGBREMAP::Setup 0x3d8fb0 built once (`this + 0x10`): sprites in 32-pixel columns, TEX0 = the target (PSMCT32,
// DECAL, TCC 0, nearest, CLAMP), RGBAQ 0x80808080, no blending, ZMSK, DTHE 1 (the display is 16-bit and flag 0x10 is
// clear), UV 0.5 .. 448.5 over the 512 display lines. So every shown pixel is the target's colour plus the DIMX dither
// value of its display pixel (gDitherMatrix 0x501230, DISPLAY::BeginFrame), clamped (COLCLAMP 1), cut to 5 bits per
// channel; the PCRTC shows a 5-bit channel as c << 3 (no low-bit fill: the PCSX2 output's values are multiples of 8).
// The gamma / monochrome CLUT path (flags 0x100 / 0x20, GammaRegs 0x531ec0) is never selected in this build: no code
// sets those flags on gFullScreenRemap (CUIFunctionHelper::AdjustGammaLevel 0x1c7e40 is an empty function).
//
// PCRTC (PS2RENDER::Init, `DispRegs` 0x533f90, read in the language_select state): PMODE 0x9067 = both circuits, ALP
// 0x90, DISPFB1 = DISPFB2 = the display buffer, circuit 2 one line lower (DBY 1, DH - 1): the interlace deflicker
// (0.565 * line y + 0.435 * line y + 1 per field). Not reproduced: it only exists for the interlaced TV signal (SMODE2
// INT 1, FFMD 0); the port outputs progressive frames, as PCSX2's default PCRTC anti-blur shows it (no vertical blur
// in the reference shots).
#include <cstdint>


namespace fsw::render {

// The display buffer the PCRTC shows (PS2RENDER::Init's +0x44 texture: 640 x 512 PSMCT16 in the language_select state).
inline constexpr int kDisplayWidth = 640, kDisplayHeight = 512;

// The frame's way to the screen.
enum class FrameOutput : uint8_t {
    Remap16,  // EndFrame: the PSMCT32 target through RGBREMAP into the dithered PSMCT16 display buffer
    Direct,   // the picture was written into the display buffer itself (SplashScreen 0x3f7640, LoadImage frames)
};

// The dither matrix of DISPLAY::BeginFrame (gDitherMatrix 0x501230): the value added at display pixel (x & 3, y & 3)
inline constexpr int8_t kDitherMatrix[4][4] = {{-4, 2, -3, 3}, {0, -2, 1, -1}, {-3, 3, -4, 2}, {1, -1, 0, -2}};

// One channel through the remap: target value -> the value the display outputs, at display pixel (x, y).
inline uint8_t Remap16Channel(uint8_t c, int x, int y) {
    int v = int(c) + kDitherMatrix[y & 3][x & 3];
    v = v < 0 ? 0 : v > 255 ? 255 : v;
    return uint8_t(v & 0xf8);
}

// The PC version's display gamma ramp (FSW.dll, the PC's own contrast). FUN_1019f5e0 (the Video menu's Gamma slider,
// ADJUST_GAMMA_LEVEL; GameState::SetGameOptions with the profile's value) builds one 256-entry ramp for R, G and B and
// hands it to IDirect3DDevice9::SetGammaRamp (FUN_1045b130, vtable +0x54): index i <= 12 (DAT_106dc714) -> 0, i >= top
// -> 0xffff, between them with t = (i - 12) / (top - 12):
//     v = min(0.5 t (t + 1) + 0.08 (sin(2 pi (t - 0.25)) + 1), 1),  ramp = (u16)(v * 65535)
// (x87 at 0x1019f658: constants 0.25 0x10600e24, 2 pi 0x10601e04, 1.0 0x105f901c, 0.08 0x106076cc, 0.5 0x105f9030,
// 65535 0x10613094). `top` is the profile's gamma: 230 in a new profile (FUN_101c4c30 option +0xc, also the static
// DAT_106dc718), slider 145..255 in 10 steps (Shell.pak VideoMenu GammaButton), 250 after the menu's Restore Defaults
// (FUN_1019ff40). While the game window is inactive the ramp is rebuilt with 250 (FUN_101c1d10). The PS2 has no such
// stage (the gamma CLUT path above is unused), so the PC picture is the PS2-like frame pushed through this S-curve:
// darker shadows (34 -> 18), brighter lights (154 -> 170), the same black and white points.
inline constexpr int kPcGammaLow = 12, kPcGammaTop = 230;
uint16_t PcGammaRamp(int index, int top = kPcGammaTop);
// The 8-bit value the DAC shows for a frame value (the ramp's high byte).
inline uint8_t PcGammaChannel(uint8_t c, int top = kPcGammaTop) { return uint8_t(PcGammaRamp(c, top) >> 8); }

// Display pixel row of target row `ty` (0..447) as DoRemap's sprite maps it (nearest, V = 0.5 + 448 / 512 * line):
// the first display line showing that row.
int RemapFirstLine(int ty);
// Target row shown on display line `line` (0..511).
int RemapTargetRow(int line);

}  // namespace fsw::render
