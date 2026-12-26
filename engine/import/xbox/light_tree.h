#pragma once
// The level's static light tree, the pak memory file "level.ltr" of every version (FSW PS2: PerMissionInit 0x16a660 ->
// CSceneManager::LoadLightTree 0x1a8180 -> CLightTree::Load 0x30b560; Ten Hammers: 0x671310 -> 0x604480), into the
// neutral scene::LightTree. `packed`: the PC and Xbox layout, with a 16-bit count and one flag byte per segment.
//
//   u32 'LGT2' (0x3254474c), u32 segment count, then per segment 8 words: ZeroRenderDescriptor* (a main-block
//     pointer, relocated with the block), one word Load skips, min x, max x, min y, max y, min z, max z
//   s16 node count, then per node: u32 flags (bit 2 leaf, bit 0 split on x (else z), bits 3..22 the leaf's segment
//     count), f32 the split; an inner node then has s16 below, s16 above (node indices), a leaf its s16 segment indices
// Nodes follow each other without padding; node 0 is the root (CLightTree +0x10).
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "scene/light_tree.h"

namespace fsw {

// `primAt(descriptor offset, &mesh, &prim)`: the Scene primitive of a ZeroRenderDescriptor (false: none; the segment
// keeps mesh -1, which CollectSphere skips like the original's null descriptor)
bool DecodeLightTree(const uint8_t* data, size_t size, const std::function<bool(uint32_t, int*, int*)>& primAt,
                     scene::LightTree* out, std::string* error, bool packed = false);

}  // namespace fsw
