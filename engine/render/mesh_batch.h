#pragma once

namespace fsw::render {
// The indexed vertex shader can select a different transform for each
// object in an immutable mesh. Stream renderers shade each source directly.
inline bool indexedMeshTransforms = false;
// A bounded backend binds one bone palette per draw and an array
// of this many rigid transforms. Zero allows unrestricted indexing.
inline unsigned meshBatchLimit = 0;
// The device can gather bounded rigid batches straight from their sources.
inline bool streamRigidBatches = false;
inline constexpr unsigned shortMeshLimit = 64000;
// Backends that can expand individual layers at bind time can keep
// a single uniform block for all passes of a lightmapped batch.
inline bool shareLightmapUniforms = false;
// The GXM recorder can gather ordered uniforms from the finished view.
inline bool deferBatchUniforms = false;
inline constexpr unsigned meshTransformShift = 10;
// With a bounded window: a small mesh drawn whole for consecutive objects (scorch marks) joins one draw of its
// repeated copies (scene.cpp, DisplayList::extendMeshDraw). [vita] repeat_meshes = 0 turns it off.
inline bool repeatMeshes = true;  // below this are colour and bone flags
// Per-primitive viewport rejection on the handheld. Keep desktop
// interpolation free to move a piece back onto the screen between ticks.
inline bool clipRigidMeshes = false;
}  // namespace fsw::render
