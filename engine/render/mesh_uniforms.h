#pragma once
// The mesh draw's data as the shaders read it (engine/platform/shaders/mesh.vert; the CPU reference of the same
// math is engine/scene/mesh_shading.h). Plain vectors and matrices: the camera, the object's model -> view
// transform, the chosen lights in model space, the colour combine of the original's mesh programs, the material
// colour, fog and the texture matrices. Layouts follow GLSL std430 (vec4 / ivec4 only).
#include <cstddef>
#include <cstdint>

namespace fsw::render {

// One vertex of a mesh (engine/scene/mesh_data.h has the meaning of every field)
struct MeshVertex {
    float pos[3] = {0, 0, 0};
    float normal[3] = {0, 0, 0};
    float uv[4] = {0, 0, 0, 0};      // first layer (x, y), second layer (z, w)
    float uvLightmap[2] = {0, 0};
    uint32_t flags = 0;              // kVertexUniformColour; bits 8..9 the number of bones (0: static)
    uint8_t bones[4] = {0, 0, 0, 0};
    float weights[2] = {0, 0};      // the third blend weight is 1 - w0 - w1 (exact: multiples of 1 / 32768)
};
static_assert(sizeof(MeshVertex) == 64, "mesh vertex layout");
inline constexpr uint32_t kVertexUniformColour = 1;  // the vertex's batch has one colour (the combine differs)

// The mesh shading paths (the original's VU1 programs, as math)
enum MeshProgram : int32_t {
    kMeshLit = 0,       // "vu1u": one layer
    kMeshDual = 1,      // "vu1dualfsw": one or two layers
    kMeshLightmap = 2,  // "vu1lightmapfsw": base, lightmap, base again
    kMeshShadow = 3,    // "vu1shadowvolume" program 0: a static shadow volume; a vertex whose normal faces the first
                        // directional light (dot >= 0 with dirAxis lane 0) moves material[0] units (the original:
                        // 50) away from it; no colour
};

struct MeshUniforms {
    float modelView[4][4];   // rows 0..2: the model axes in view space, row 3: the model origin (x y z used)
    float proj[4][4];        // view -> clip (frame pixels + 2048 offset in x / y, 24-bit depth in z, w = depth)
    float frame[4];          // x, y: the offset subtracted from clip x / y (2048 - 320, 2048 - 224); z, w: fog scale / offset
    float ambient[4];        // xyz
    float dirColour[4][4];   // the four directional lights' colours (xyz)
    float pointColour[4][4]; // the four point lights' colours (xyz)
    float atten[3][4];       // point light attenuation c0, c1, c2 (one lane per light)
    float dirAxis[3][4];     // directional light -direction x / y / z in model space (one lane per light)
    float pointAxis[3][4];   // point light position x / y / z in model space (one lane per light)
    float material[4];       // the material colour (x the layer colour)
    float texMatrix[3][4];   // first layer UV' = U * row0.xy + V * row1.xy + row2.xy
    float texMatrix2[3][4];  // second layer, same form
    int32_t mode[4];         // x MeshProgram, y pass (0..2), z flags (kMesh*), w bone matrix base (skinned)
    int32_t lights[4];       // x directional lights on (count), y point light count
};
static_assert(sizeof(MeshUniforms) == 36 * 16, "mesh uniform layout");
// MeshUniforms::mode.z
inline constexpr int32_t kMeshUnlit = 1;      // no lighting (the colour combine's unlit forms)
inline constexpr int32_t kMeshLightOnly = 2;  // the colour is the light alone
inline constexpr int32_t kMeshAdditive = 4;   // the light is added to the vertex colour
inline constexpr int32_t kMeshFog = 8;        // the fog factor is computed (else 0)
inline constexpr int32_t kMeshSkinned = 16;   // positions / normals through the bone matrices (world space)
// Pass 1 is the PC build's environment layer (VSH_T1_*_Env, FSW.dll): the first layer's U V (texMatrix) and, as the
// second coordinates, the sphere-map lookup of the reflection: R = 2 n (n . e) - e in view space (e the unit vector to
// the camera), turned into world space by texMatrix2's rows 0..2 (the view rotation's rows: world_j = R . row_j),
// normalised, then (R.x, R.y) x 0.5 + 0.5 (the PC's c31.w = 0.5). Colour 128 (the term is t0 x t1).
inline constexpr int32_t kMeshEnv = 32;

}  // namespace fsw::render
