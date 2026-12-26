#pragma once
// The visible part of a picture quad. Smoke, dust and fire are quads whose textures are empty round the edge, and in front
// of the face they cover the screen many times over: more than half of those pixels only meet the alpha test. A polygon
// round what can pass it gives the same picture, and the GPU never shades the rest.
#include <cstdint>
#include <iterator>
#include <memory>
#include <vector>

#include "render/display_list.h"

namespace fsw::render {

// Triangles that are quads (0 1 2, 1 2 3), each with the whole texture from (0, 0) to (1, 1), one colour (0x80 at most)
// and one fog: what Scene::RenderQuadList makes of particles.
bool WholeQuads(const Vertex* v, size_t n);

// What can be seen of a texture without mip levels, worked out once
class Cutout {
public:
    struct Shape {
        int count = 0;  // corners, in order round the shape; 0: nothing
        float at[8][2]{};
    };
    // `alpha`: the texels', 0..255, row by row. Null when there is nothing to gain: what can be seen fills the quad.
    static std::shared_ptr<const Cutout> make(int width, int height, const uint8_t* alpha);
    // The part of the picture where the filtered alpha can come to `least` (1..)
    const Shape& shape(unsigned least) const;
    int width() const { return m_width; }
    int height() const { return m_height; }

private:
    static constexpr unsigned kLeast[] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256};
    int m_width = 0, m_height = 0;
    Shape m_shapes[std::size(kLeast)];
};

// `n` vertices of WholeQuads, ready for the screen, appended to `out` with every large one cut to what its alpha test lets
// through: a pixel's alpha is texel * colour / 0x80, whole numbers, and passes from `passes` (at least 1) on. `scaleX`,
// `scaleY`: output pixels per frame pixel. False when nothing was cut (`out` is as it was).
bool CutQuads(const Vertex* v, size_t n, const Cutout& cutout, unsigned passes, float scaleX, float scaleY,
              std::vector<Vertex>& out);

}  // namespace fsw::render
