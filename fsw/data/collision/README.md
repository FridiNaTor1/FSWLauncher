# PAL collision reference

Every client embeds the 14 tracked FSC2 files here, including cross builds.
The lobby compares the decoded collision and navigation data. Epilogue 3
uses its local PS2 geometry. Every level still requires its installed world.

To regenerate from an installed PS2 Europe copy, run these commands at
the repository root using a native build. The extractor links the importer
without the reference and runs once per mission with a private home.

```sh
cmake -S . -B build/rel -G Ninja
cmake --build build/rel --target collision-patch -j4
python3 tools/collision-patch/generate.py build/rel/bin/collision-patch "$FSW_PAL_INSTALL" fsw/data/collision
```

## FSC2

All numbers are little-endian. The header contains ASCII `FSC2` and a
u32 uncompressed byte count followed by a single zlib stream. Every array
starts with a u32 count. Vectors contain three IEEE binary32 values.
Matrices contain four rows of four binary32 values with translation last.
IDs and flags are u32, indices and types are i32 unless stated otherwise.
No coordinates are quantized.

The decompressed fields in order are

1. Vertex vector array and triangle array. Each triangle consists of three
   u16 vertex indices in winding order and a u16 material.
2. Byte array containing the portable CELL map described in
   `game/ai_cellmap.h`, including planes, portals and edge flags.
3. Prototype array. Each record contains a name CRC and an edge array.
   Each edge contains two vectors, a binary32 parameter and flags.
4. Prop placements and static placements, each an array of name CRC
   (zero for static), prototype index and world matrix. Vehicle indices
   are resolved by prototype CRC using the local vehicle table.
5. Body array. Each record contains ID, template and object CRCs,
   binary32 mass, matrix and an array of shape CRCs.
6. Shape array. Each record contains name and body CRCs, type, material,
   binary32 mass, matrix, half-extents vector, binary32 radius, vertex
   vector array and plane array (four binary32 coefficients per plane).
7. Hinge array. Each record contains two endpoints (u32 body index and
   pivot, axis and reference plane vectors) then two binary32 angle limits.

Character skeletons stay with the local models. No scene nodes, visual
meshes, sound or texture data enter this format.
