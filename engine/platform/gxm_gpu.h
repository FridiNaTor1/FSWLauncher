#pragma once
// The PS Vita's side of render/gpu.h: uploads new textures and buffers and replays the shown frame into the display's
// next buffer. The game's thread hands a frame over (submit) and goes on; a thread of its own makes the commands, the
// graphics chip draws them while that one waits for the next frame.
//
// GXM draws in tiles: a target's picture is loaded and stored for each scene, so commands are looked at ahead: what a
// clear at a scene's beginning sets is not loaded, a depth buffer nobody needs again is not stored, and the texture
// that goes to the display is the display's own buffer from the start.
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

#include "platform/gxm_display.h"
#include "render/gpu.h"

namespace fsw::gxmgpu {

using ProgramKey = std::array<uint64_t, 2>;                 // the vertex program's number, the pixel program's
struct Options {
    std::filesystem::path programs;                         // the compiled programs, all in one file
    ProgramKey (*key)(const gpu::ProgramInfo&) = nullptr;   // a program's numbers in it, unless it brings compiled ones
    const char* const* inputs = nullptr;                    // the vertex programs' 16 inputs by location
    std::span<const uint8_t> pack = {};                     // the file's bytes, instead of `programs`
};
// Numbers of the backend's own programs in the file (platform/gxm_gpu)
constexpr uint64_t kQuad = 1ull << 62, kFill = kQuad | 1, kCopy = kQuad | 2;

bool init(gxm::Display& display, const Options& options);  // after Display::init(false)
void shutdown();
void release();  // everything goes: another renderer goes on with the display

// The device's shown frame goes to the display. Waits until the one before is recorded.
void submit();
// Until no recorded frame is read any more: the device writes over them in turn, so at every one that is not submitted
void settle();
// And until the graphics chip is done
void finish();
// For tests in an emulator that drops the pixels of a switched-off pixel program before the stencil buffer counts them (an
// empty program runs for them instead), and that never uses the front faces' depth and stencil states for the back faces
void setEmulated(bool on);
// The last submitted picture, RGBA8
bool screenshot(std::vector<uint8_t>& rgba, int& width, int& height);

struct Stats {
    uint32_t frames = 0, draws = 0, scenes = 0, programs = 0, textures = 0;
    uint64_t uniformBytes = 0, vertexBytes = 0;
    uint64_t recordUs = 0, waitUs = 0;  // the replay's own time, and what it waited for the graphics chip
};
Stats takeStats();  // since the last call
uint64_t videoBytes();  // textures and buffers

}  // namespace fsw::gxmgpu
