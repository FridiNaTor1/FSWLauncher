#pragma once

#include "prepared/container.h"
#include "render/display_list.h"
#include "scene/mesh_data.h"
#include "scene/shadow_volume.h"

namespace fsw::prepared {
// Input and output use the engine's texture convention (0x80 = opaque).
bool encodeImage(const render::TextureImage& image, Buffer& out);
bool decodeImage(Bytes bytes, render::TextureImage& image);
// Publish the image only after the enclosing record passes its checksum.
bool readImage(Record& record, render::TextureImage& image);

// Order follows the original index runs. Vertices are sorted by first
// reference. Keep unused points for FlightBounds, which also reads them.
bool encodeMesh(const scene::MeshGeometry& geometry, const scene::MeshColours& colours, Buffer& out);
bool decodeMesh(Bytes bytes, scene::MeshGeometry& geometry, scene::MeshColours& colours);
bool encodeShadow(const scene::ShadowVolumeGeometry& shadow, Buffer& out);
bool decodeShadow(Bytes bytes, scene::ShadowVolumeGeometry& shadow);
}  // namespace fsw::prepared
