# Ten Hammers' common levels

`levels.tsc` makes the levels of every release of Full Spectrum Warrior: Ten Hammers the same for the
simulation, so that players with an Xbox, a PC and a PS2 copy can play together. The Xbox USA release is the
measure. Every client has the file built in; it is applied when a level is read, or once when the launcher
prepares an installation. Every player still needs an installed game of their own.

It holds only what another release lacks or has otherwise, as differences to that release's own data:

- walls and objects: the collision triangles and their materials (without trees), the walk map, the footprints of
  the props; which bodies, props and moving parts there are, with their places, sizes, weights, health and the
  health at which a part breaks off, and which body and which triangles belong to which object; the places below a prop
  that a scene sends men to
- the steps (keys) of the men's animations
- which spoken lines a level has and in how many wordings, by number
- the scripts of four scenes, which the Japanese PS2 release has in an older version: 02f21db2 and 50b13aac of
  ac_artscenter, f5b765ae of ot_oldtownridealong, c9f3de4d of hb_houseboats. A script is a table of text (who does what
  after what); with it go the triggers and conditions it uses and the numbers of its spoken lines, not their words.
  A line that the release has no recording of is silent there (`fswth/import/scene_corrections.cpp`)

It holds no shapes to draw, no pictures, sounds, films, subtitles or hints, and no other scripts. What a release cannot draw takes the
picture of something alike from the same release (`fswth/import/level_corrections.cpp`, `level_pictures.cpp`).
Mistakes in the scripts of a level's objects are mended by rules in the program, for every release (`level_rules.cpp`).

`fswth/import/simulation.h` says what the simulation reads and cuts it into named units. The number of a level's
content, which two players compare before a game, is made of the same units (`content_number.h`); raise
`kCanonicalVersion` there when this file or the rules change.

## Making it anew

From an installed copy of every release, in the repository's root; the order is Xbox USA, the output, then the others.
The earlier ones of these are what later ones may be corrected through, so begin with one for each machine:

```sh
cmake -S . -B build/rel -G Ninja
cmake --build build/rel --target th-simulation -j4
build/rel/bin/th-simulation "$XBOX_USA_INSTALL" fswth/data/simulation/levels.tsc "$PC_INSTALL" "$PS2_USA_INSTALL" \
  "$PS2_EUROPE" "$PS2_GERMANY" "$PS2_JAPAN" "$PS2_KOREA" "$XBOX_EUROPE" "$XBOX_GERMANY" "$GOG_INSTALL"
```

Xbox Europe and Germany add nothing, their units are Xbox USA's, and GOG's are Steam's. The PS2's five releases differ from
one another in most levels. `build/rel/bin/th-compare --patched XBOX_USA COPY...` shows that every unit is the same
with the file built in. A release that is not among them keeps what it has otherwise and gets another number of its
own: it cannot play with the others until it is added here.

## TSC2

`TSC2`, the unpacked size (u32), then one zlib stream. Numbers are unsigned, seven bits to a byte, the lowest
first. A row of 16-bit words is stored as all low bytes, then all high bytes.

1. For each part (`SimPart`, 0 to `Count`): the number of corrections; for each one the 64-bit number of the
   release's unit it belongs to, the size of the common unit in bytes, and how many keys, steps, differences and
   plain words it has. Then the steps of all of them, then the rows of keys, of differences and of plain words.
   The size is doubled; its lowest bit says that the result is not yet the common unit but another release's, whose own
   correction comes next. Part `Count` holds the names of a level's units, where a release has others. Where
   the same unit of a release becomes different ones in different levels, the number is mixed with the level's
   (`Corrections::inLevel`) and each level has its own.
2. The number of units that a release lacks; for each one part, set, name and size, then its data.
   Among them, as one of part `Count`, is for each level what its scenes say of its props: pairs of the prop's name and the
   place below it that a man is sent to (0: only the prop is named). `th-simulation` reads them from Xbox USA's scenes
   (`ReadScenePlaces`), so nothing is listed by hand; such props and places count for the simulation in every release.

A step is {plain dwords, dwords from the release's unit, how far to jump in it (signed, zigzag)}. Differences are
added to the release's 16-bit words (zigzag). A clip is first brought to the common number of keys, given for each
track, by a curve through its own (whole numbers only: the result is the same on every machine).
