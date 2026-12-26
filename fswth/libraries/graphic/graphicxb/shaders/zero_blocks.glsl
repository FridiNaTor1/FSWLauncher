// The constants of the frame, the light group, the surface and the object (GpuConstants.h has the same in C++).
struct PointLight {
    vec4 position;  // w: range
    vec4 colour;
};
// 1 + the stage whose normal map is only known by its mean (surface.position.zw): the Vita's levels have no normal maps.
// The directions stay in the world's space then, and the stage has the vertex normal.
layout(constant_id = 11) const int kFlat = 0;
layout(set = 0, binding = 0, std140) uniform Frame {
    vec4 clipRow[4];     // view * projection, by rows
    vec4 camera;         // the eye in the world; w: 0.01
    vec4 screenTexture;  // clip space -> coordinates in a copy of the screen: scale xy, offset zw
    vec4 fogColour;
    vec4 fogRange;       // start, end, density, FOG_*
    vec4 sunDirection;   // the way the light goes
    vec4 ambient;
    vec4 pixel;          // pixels of the target -> clip space: scale xy, offset zw
    vec4 air[2];         // the fog once more, as the Vita's corners take it (FrameConstants::SetFog)
} frame;
layout(set = 0, binding = 1, std140) uniform Lighting {
    vec4 sunColour;      // darker for objects in a shadow
    vec4 sunBump;        // the sun direction as the pixel programs have it: 0.5 - 0.5 * direction
    vec4 sun2Direction;
    PointLight light[4];
} lighting;
layout(set = 0, binding = 2, std140) uniform Surface {
    vec4 paint;
    vec4 damage;         // the band of alphas of the wounds that show
    vec4 scroll[4];      // xy each
    vec4 uvScale[2];     // UV set 0..5: scale
    vec4 uvOffset[2];    // and offset
    vec4 texel[2];       // the scale of the coordinates of each stage: 1, or 1 / size for textures addressed by texels
    vec4 position;       // x, y: scale and offset of the packed positions; z, w: mean length and alpha of a flat normal map
    vec4 direction;      // the same of the normal, and of the vectors of the tangent space
    vec4 param[4];       // what the material sets for its pixel program
    vec4 custom[12];     // water, grass, voxels
} surface;
