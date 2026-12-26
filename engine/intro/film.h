#pragma once
// The start-up film of both games, drawn live: a bad signal with the gas mask in it, Pandemic's plate, and the plate that
// turns into the WarriorSpy badge. A picture is a function of the film's time alone, so it runs at any rate and in any size.
// It goes through render/gpu.h: the same pieces on a computer, on a headset's screen and on the PS Vita.
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "render/gpu.h"

namespace fsw::intro {

inline constexpr float kLength = 12.0f;      // seconds; the sound stops at 11.86, the picture with it (film_times.h)

struct Quality {
    int rows = 270;       // lines that can be pulled sideways on their own
    int sides = 10;       // slices of the plate's side
    int shutter = 8;      // pictures of the plate while it comes in
    bool glow = true;
    bool small = false;   // fewer steps a pixel (film_kinds.h)
};
// The PS Vita's: 544 lines, drawn two by two (four by four for the tears), and a chip that counts every step
constexpr Quality kSmallQuality{136, 4, 2, true, true};
#ifdef __vita__
constexpr Quality kQuality = kSmallQuality;
#else
constexpr Quality kQuality{};
#endif

struct Pixels {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    bool swizzled = false;                    // in the order of the PS Vita's graphics chip
};
// shapes, extra0, extra1, words, change (engine/intro/data), and MakeNoise
constexpr int kPictures = 6;
// Noise that can be laid side by side. r: dashes along the lines, g: soft spots (snow, cut hard by the shader), b: clouds,
// a: every texel on its own
Pixels MakeNoise();
Pixels Smaller(const Pixels& picture);        // half as wide and high; distances stay what they are

#ifdef __vita__
std::span<const uint8_t> CompiledPrograms();  // gxm/film.fswp: with the renderer's own, for a program that has no others
#endif

class Film {
public:
    explicit Film(gpu::Device& device) : device_(device) {}
    ~Film() { Release(); }
    // Textures and programs; false if a picture is missing
    bool Load(const std::array<Pixels, kPictures>& pictures, const Quality& quality = kQuality);
    // One picture of width x height: a whole frame of the device, from Begin to End. `part`: the film fills only this of it, all
    // around is black
    void Record(float time, int width, int height, const gpu::Rect& part = {});
    void Release();

private:
    gpu::Handle Program(int kind);
    void Size(int width, int height, int outerWidth, int outerHeight);
    gpu::Device& device_;
    Quality quality_;
    std::array<gpu::Handle, kPictures> pictures_{};
    gpu::Handle stage_ = 0, screen_ = 0, back_ = 0, near_[2]{}, far_[2]{};
    std::array<gpu::Handle, 21> programs_{};
    uint16_t layout_ = 0;
    int width_ = 0, height_ = 0;
    gpu::Rect part_;
    int outer_ = 0, outerHeight_ = 0;
    bool warm_ = false;
    friend class Painter;
};

}  // namespace fsw::intro
