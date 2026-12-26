#pragma once
// A level's drawables as the GPU takes them: one block of vertices and one of indices for all render descriptors, every
// attribute at a multiple of four bytes, triangle lists. Made from the pak at load, or once by the launcher
// (fswth/prepared/level.h).
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "import/mesh.h"
#include "render/gpu.h"

namespace fswth::import {
// The attributes of a vertex in their order in memory: visit(input, fsw::gpu::Attribute, bytes). The inputs are those of
// shaders/zero.vert; 16 + n: a UV set, 32 + n: a tangent space vector. The UV map has four bits for each texture stage:
// the UV set it reads. Only the sets that are read are there.
int CountUvSets(uint32_t format, uint32_t uvMap);
template <class Visit>
void ForEachAttribute(uint32_t f, uint32_t uvMap, Visit visit) {
    using fsw::gpu::Attribute;
    const bool packed = f & kFvfPackedPosition;
    if (f & kFvfShadow) {
        // shaders/zero_shadow.vert: the three corners, their weights (12, 14), their bones (13, 15, and as
        // fractions 1, the place the rigid volumes have their normal)
        for (int input : {0, 4, 5}) packed ? visit(input, Attribute::Snorm16x4, 8) : visit(input, Attribute::Float3, 12);
        visit(12, Attribute::Unorm8x4, 4);
        visit(14, Attribute::Unorm8x4, 4);
        for (int input : {13, 15, 1}) visit(input, input == 1 ? Attribute::Unorm8x4 : Attribute::Uint8x4, 4);
        return;
    }
    if (f & kFvfPosition4) visit(0, Attribute::Float4, 16);
    else if (f & kFvfSkin || !(f & kFvfNoPosition)) packed ? visit(0, Attribute::Snorm16x4, 8) : visit(0, Attribute::Float3, 12);
    if (!(f & kFvfPosition4) && f & kFvfSkin) {
        visit(12, Attribute::Unorm8x4, 4);
        visit(13, Attribute::Uint8x4, 4);
    }
    if (f & kFvfNormal) f & kFvfPackedNormal ? visit(1, Attribute::Unorm8x4, 4) : visit(1, Attribute::Float3, 12);
    if (f & kFvfDiffuse) visit(2, Attribute::Unorm8x4Bgra, 4);
    if (f & kFvfLight) visit(3, Attribute::Unorm8x4Bgra, 4);
    for (int i = 0, n = CountUvSets(f, uvMap); i < n; ++i) {
        const bool shorts = f & kFvfPackedUv;
        if (f & 0x1000u << i) shorts ? visit(16 + i, Attribute::Snorm16x4, 8) : visit(16 + i, Attribute::Float3, 12);
        else shorts ? visit(16 + i, Attribute::Snorm16x2, 4) : visit(16 + i, Attribute::Float2, 8);
    }
    for (int i = 0; i < int(f >> kFvfBasisShift & 3); ++i) packed ? visit(32 + i, Attribute::Unorm8x4, 4) : visit(32 + i, Attribute::Float3, 12);
}
uint32_t VertexStride(uint32_t format, uint32_t uvMap);

struct GpuStream {
    uint32_t format, uvMap, stride, count, at;  // `at`: in GpuMeshes::vertices
};
struct GpuDraw {  // of the render descriptor with the same index
    int32_t stream[2];        // the one of the placed mesh first, if it has one; -1: none
    uint32_t vertices;        // without `indices` drawn one after the other
    uint32_t first, indices;  // in GpuMeshes::indices
    uint32_t codec;           // ZeroRenderDescriptor::_Codec: the ranges of the packed attributes
    int32_t place;            // in GpuMeshes::places: the vertices stand where the object does; -1: around its origin
};
// Where an object stood when its vertices were put into the world. While it does, the draws of one group (GpuStill) that lie
// one after the other in the indices are a single one.
struct GpuPlace {
    float rest[3][4];  // rows of the object's world matrix
};
// A thing that stays where it is, for GpuMeshOptions::still
struct GpuStill {
    int32_t material = -1;  // -1: not one of them
    uint32_t object = 0;
    float rest[3][4]{};
};
struct GpuMeshOptions {
    // Packs what a copy has as floats the way the Xbox's meshes are (positions, normals, UVs); `keep`: not these descriptors.
    bool pack = false;
    std::vector<bool> keep;
    bool vectors = true;      // false: without the tangents, for normal maps that are flat
    std::vector<GpuStill> still;  // by descriptor: their vertices go into the world, those with one material next to each other
    std::vector<int8_t> flat;  // the texture stage a descriptor's material needs no UVs for, -1: none
};
struct GpuMeshes {
    static constexpr uint32_t kAlign = 16;  // of a stream
    std::vector<GpuStream> streams;
    std::vector<GpuDraw> draws;
    std::vector<uint8_t> vertices;
    std::vector<uint16_t> indices;
    std::vector<GpuPlace> places;
};
// Descriptors that share vertices or indices in the pak share them here too.
bool BuildMeshes(const WldPak& pak, GpuMeshes& out, const GpuMeshOptions& options = {}, std::string* error = nullptr);
}  // namespace fswth::import
