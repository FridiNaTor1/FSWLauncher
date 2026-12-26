#pragma once
// The satellite pictures of the menus and the loading screen, rebuilt from free imagery up to 32:9 (notes/MAPS.md
// "The port's pictures"). They stand in for the install's pictures of the same look: the pack knows what each original
// looks like (8 x 8 mean colours), so every release finds its picture and a mod's own picture stays as it is. An install may carry its
// own as port/ui/map-<name>.png or .jpg, any width, the original's part in its middle.
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "render/display_list.h"

namespace fsw::maps {

inline constexpr int kScreenSlot = 4;  // a menu's background; 0..3: the pictures of the map zoom

// The pack (fsw/data/maps/maps.pack), which the program hands over at its start. It must outlive the program's use.
// Without one (most tests) no picture is found and everything stays as the install has it.
void SetPack(std::span<const uint8_t> pack);
// The Vita's pack (tools/vita/map_pack.cpp makes it from the other one): the pictures ready for its screen as DXT1 blocks in
// the GPU's order. Only its head is read here, a picture when it is wanted.
bool SetFile(const std::string& path);
bool HavePack();
bool Threads();  // the pictures are built (on threads), not read ready made

// The picture that stands in for `original`, or -1.
int Find(int slot, const render::TextureImage& original);
int Find(int slot, int width, int height, const uint32_t* rgba);
const char* Name(int picture);
// How light `original` is beside the copy the picture was made after (the PS2's menu picture is darker than the PC's).
float Light(int picture, const render::TextureImage& original);
int Count();

struct Picture {
    render::TextureImage image;  // with its mip levels, opaque (alpha 0x80)
    // The picture's width in widths of the original's: 1 at 4:3, up to 2.67 at 32:9. The height is the original's.
    float extent = 1;
    // of the Vita's pack instead of texels: every level's blocks (`image.levels` are empty, one for each)
    render::PreparedTexture blocks;
};
// The picture as a texture; 0 when there is no memory for it.
render::TextureId Create(Picture&& picture);
// The middle `extent` widths of the picture for a screen of `lines` rows. Any thread. Empty on a bad pack.
Picture Build(int picture, float extent, int lines, float light = 1);
// The same from the install's own port/ui/map-<name> bytes.
Picture FromFile(std::span<const uint8_t> bytes, float extent, bool screen);

// How many widths of the original the output shows (1 at 4:3 and narrower), and its rows; from the last frame's size.
float OutputExtent();
int OutputLines();

}  // namespace fsw::maps
