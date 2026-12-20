# Soldier simulation channels

FSM1 is a little-endian sparse correction table. The header contains the
four ASCII magic bytes and a u32 decompressed size. One zlib stream follows.
Each record has two u32 name CRCs (clip, bone), then two u16 counts
(position, rotation). A count of 65535 leaves that channel untouched.
Otherwise position consists of the absolute f32 scale and signed 16-bit XYZ
triples, then rotation consists of signed 16-bit XYZW quaternions. Sampling
uses the installed clip duration. The file has no events, names, hierarchy,
bind pose, skin, finger animation or GPS grab locators.

The 23 channels per clip are the ground, centre of gravity, pelvis, spine,
neck and limb chains for movement, sight, bounds and body physics, including
the two inputs to the left arm IK calculation. The generator compares
decoded channels by CRC because local bone indices differ. The PAL source
supplies every replacement. The PC comparison determines which channels
need one. Training adds 22 clips absent from the campaign. Common and
mission cinematic files also supply soldier clips, including those used for
carrying casualties. Equal names must have identical channel values.

Regenerate from private installations with the native developer tool.
The normal build only reads the tracked file.

```
cmake --build build/rel --target motion-patch -j4
python3 tools/motion-patch/generate.py build/rel/bin/motion-patch "$PAL" "$PC" fsw/data/motion/soldier.fsm
cmake --build build/rel --target motion-patch -j4
python3 tools/motion-patch/generate.py --verify build/rel/bin/motion-patch "$PAL" "$PC" "$XBOX"
```

The verification compares every included channel after applying the embedded
patch to the unpatched PAL export. It also checks the visual tracks against
the unmodified input, including fingers and grab locators. Xbox ends at
Chapter 11.
