// What a vertex program puts into each of its outputs. Shared by the GLSL (specialisation constants) and the C++ tables
// (ShaderPrograms.cpp): plain "const int" is valid in both.
#ifndef FSWTH_ZERO_MODES_H
#define FSWTH_ZERO_MODES_H

// How the position is made
const int POSITION_OBJECT = 0;   // one object matrix
const int POSITION_PALETTE = 1;  // ZeroPaletteMesh: the vertex names its object
const int POSITION_SKIN = 2;     // three bones
const int POSITION_SCREEN = 3;   // already on the screen, in pixels
const int POSITION_WATER = 4;    // four waves over x and z move the point along its normal
const int POSITION_WATER_FLAT = 5;   // the same over x and y (without a mirror; a slip in the original's programs)
const int POSITION_MIRROR = 6;       // mirrored at the height of the water
const int POSITION_MIRROR_SKIN = 7;

// The number of point lights, and: the third and fourth light are the second again (a slip in the original's programs)
const int LIGHTS_FROM_TWO = 8;

// The four texture coordinates
const int SLOT_NONE = 0;
const int SLOT_NORMAL = 1;
const int SLOT_SUN = 2;           // to the sun
const int SLOT_SUN_TANGENT = 3;   // the same in the space of the normal map
const int SLOT_SUN2_TANGENT = 4;
const int SLOT_HALF = 5;          // between the sun and the eye
const int SLOT_HALF_TANGENT = 6;
const int SLOT_EYE = 7;           // to the eye
const int SLOT_HALF_TANGENT_FRONT = 8;  // normalised, and (-1, -1, -1) where the normal looks away from the sun
const int SLOT_LIGHT = 9;           // the baked vertex light
const int SLOT_LIGHT_AMBIENT = 10;  // the same with the ambient light and the point lights
const int SLOT_POINT_LIGHTS = 11;
const int SLOT_SCREEN = 12;         // where the point is in a copy of the screen, times w
const int SLOT_REFLECT = 13;        // the mirrored eye as a place in the picture of the surroundings
const int SLOT_SUNLIGHT = 14;       // the sun's light on a flat face: below 0 where it looks away. Alpha: how bright (by Surface.param[2])
const int SLOT_SUNLIGHT_AMBIENT = 15;  // the same, and in the colour the ambient light as well
const int SLOT_RANGE = 16;          // + light: the way from the light in units of its range, packed into 0..1
const int SLOT_RANGE_TANGENT = 20;  // + light: the way to the light, in the space of the normal map
const int SLOT_GROUND = 24;         // + layer: the place over the ground, scaled and moved by SKY_FLAT_LAYER
const int SLOT_WATER = 26;          // the water's five: the scrolled UV sets 0 and 3,
const int SLOT_WATER_SECOND = 27;
const int SLOT_WATER_MIRROR = 28;   // the place in the mirror's picture, moved by the waves, times w
const int SLOT_WATER_BEHIND = 29;   // the same in the screen's copy
const int SLOT_WATER_HEIGHT = 30;   // how high over the water (what is drawn into the mirror)
const int SLOT_VOXEL = 31;          // the slot's layer of the noise: turned and moved by VOXEL_SCROLL
const int SLOT_UV = 32;             // + UV set (0..5) + 8 * scroll (0: none, 1..4: Surface.scroll)

// The two colours
const int COLOUR_NONE = 0;
const int COLOUR_PAINT_DIFFUSE = 1;
const int COLOUR_PAINT_RED = 2;            // the red of the vertex colour for all three
const int COLOUR_PAINT = 3;
const int COLOUR_PAINT_DIFFUSE_SOLID = 4;  // without the vertex' alpha
const int COLOUR_PAINT_GREEN_ALPHA = 5;    // the vertex' green is the alpha
const int COLOUR_PAINT_ALPHA = 6;          // of the vertex colour only the alpha
const int COLOUR_DIFFUSE = 7;
const int COLOUR_LIGHT = 8;
const int COLOUR_NORMAL = 9;
const int COLOUR_RIM = 10;     // 1 - eye * normal, squared in the alpha
const int COLOUR_WOUND = 11;   // figures: the vertex colour only where its alpha is in the band of the damage
const int COLOUR_BACK = 12;    // black, white on back faces
const int COLOUR_LIGHT_FACING = 13;  // the baked light, alpha: how much the face looks to the sun
const int COLOUR_FACING = 14;        // that alpha alone
const int COLOUR_EYE = 15;     // eye * normal in all four
const int COLOUR_SUN_TANGENT = 16;
const int COLOUR_SUN2_TANGENT = 17;
const int COLOUR_LIGHT_AMBIENT = 18;
const int COLOUR_SCATTER = 19;       // the sunlight the air between here and the eye scatters to the eye
const int COLOUR_HALF = 20;          // between the sun and the eye
const int COLOUR_TO_EYE = 21;
const int COLOUR_HEIGHT = 22;        // alpha: how high over the water, 1 at the height where the mirror is darkest
const int COLOUR_POINT_LIGHTS = 23;  // as SLOT_POINT_LIGHTS
const int COLOUR_ALL_LIGHT = 24;     // the baked light and the ambient light, not limited to 1

// What a pixel program computes
const int PIXEL_TEXTURE = 0;      // the base texture without light
const int PIXEL_AMBIENT = 1;      // the light alone (the first pass)
const int PIXEL_LIT = 2;          // the base texture in the light
const int PIXEL_REFLECTIVE = 3;   // the same with a cube of the surroundings
const int PIXEL_SPECULAR = 4;     // the shine of the sun alone
const int PIXEL_SKIN = 5;         // the shine and the rim of skin
const int PIXEL_POINT_LIGHTS = 6; // one to four point lights by the pixel, alone
const int PIXEL_RAMP = 7;         // the light from a table by the angles to the sun and the eye
const int PIXEL_COLOUR = 8;       // the ambient light as a flat colour (the darkening of the shadows)
const int PIXEL_FOG_QUAD = 9;     // the fog over the screen, by the alpha the scene left there
const int PIXEL_FONT = 10;
const int PIXEL_BLACK = 11;       // shadow volumes
const int PIXEL_COPY = 12;        // the texture as it is
const int PIXEL_SKY_DOME = 13;    // the sky's texture, its light, the scattered light and the lights behind the horizon
const int PIXEL_SKY_FLAT = 14;    // two layers of clouds
const int PIXEL_SKY_PLANET = 15;
const int PIXEL_GAMMA = 16;       // the finished picture through the display's gamma ramp
const int PIXEL_BLOOM_COPY = 17;  // the screen made small
const int PIXEL_BLOOM_BLUR = 18;  // one step of the blur along a diagonal
const int PIXEL_BLOOM_ADD = 19;   // the shine over the screen
const int PIXEL_WATER = 20;
const int PIXEL_MIRROR = 21;      // what the water mirrors: nothing below it, darker with the height
const int PIXEL_SEPIA = 22;       // the brightness in one colour
const int PIXEL_HEAT_MAP = 23;    // how far hot air moves what is behind it: the pattern, stronger with the depth
const int PIXEL_HEAT = 24;        // the screen through that
const int PIXEL_DECAL = 25;       // fades into the fog
const int PIXEL_SCATTERED = 27;   // far away things: the light the air scatters joins the fog
const int PIXEL_VOXEL = 26;       // three layers of noise where the texture has no alpha
const int PIXEL_CURVE = 28;       // what PIXEL_GAMMA looks up, worked out
const int PIXEL_BLOOM_AXIS = 29;  // the steps of the blur in two passes, along the rows and along the columns
const int PIXEL_WHOLE = 30;       // the passes of a lit thing in one draw: its light, the texture in it, the fog
const int PIXEL_LAMPS = 31;       // the same with one to four point lights by the pixel

// with which light and texture stages
const int WITH_SUN = 1;
const int WITH_SUN2 = 2;
const int WITH_BAKED = 4;       // the light of the vertices
const int WITH_LIGHTMAP = 8;
const int WITH_SCREEN = 16;     // the light the first pass left in a copy of the screen
const int WITH_POINT = 32;      // point lights of the vertex program
const int WITH_BUMP = 64;       // a normal map
const int WITH_SECOND = 128;    // a second base texture, multiplied
const int WITH_BLEND = 256;     // a second base texture that takes over by the angle to the eye
const int WITH_ALPHA = 512;     // the alpha is the base texture's
const int WITH_DISTANCE = 1024; // the alpha is the fog's
const int WITH_MAP = 2048;      // the shine has the colour of the base texture
const int WITH_CLEAR = 2048;    // PIXEL_TEXTURE: it is known that there is no fog
const int WITH_GLOSS = 4096;    // and is as strong as its alpha
const int WITH_BASE = 8192;     // the first pass: the alpha is the base texture's
const int WITH_BRIGHT = 16384;  // the light is doubled and cut off before the texture
const int WITH_BEHIND = 32768;  // water: the screen's copy shows through
const int WITH_SHADE = 32768;   // PIXEL_WHOLE and PIXEL_LAMPS: in a shadow, where only the ambient light and the lamps are left
const int WITH_BRIGHTNESS = 1024;  // the same two: the alpha is how bright the light is, for the decals that lie on it
const int WITH_NOTHING = 256;   // and is all that is wanted, for one of them hides the rest
const int WITH_SCENE = 16;      // PIXEL_BLOOM_ADD: over the scene in the second stage; PIXEL_CURVE: of the picture where it lies (PS Vita)
const int WITH_LIMIT = 32;      // PIXEL_CURVE: the range ends far below the brightest level
const int WITH_GLOW = 512;      // PIXEL_SPECULAR (PS Vita), PIXEL_SKY_DOME: only the alpha is wanted
const int WITH_AMBIENT = 8;     // PIXEL_SCATTERED: the ambient light joins that of the second stage
const int WITH_POWER_SHIFT = 16; // + 0, 1, 2: the exponent 1, 2, 16 of the shine; 0..3: point lights - 1; 0..3: skin

// The places in Surface.custom
const int WATER_FREQUENCY_S = 0;
const int WATER_FREQUENCY_T = 1;
const int WATER_MISC = 2;     // distortion, 0, 2 pi, time
const int WATER_SPEED = 3;
const int WATER_HEIGHT = 4;
const int WATER_SCROLL = 5;
const int WATER_REFRACT = 6;  // the screen's copy: scale xy, distortion zw
const int VOXEL_SCROLL = 0;   // three layers
const int SKY_FLAT_LAYER = 0; // two layers: offset xy, scale z
const int SKY_FLAT_FADE = 2;  // by the distance: scale, offset
const int BLOOM_OFFSETS = 0;  // the blur: from the first and from the third place to the middle; the copy: half a pixel, the first and the last line
const int CURVE_RANGE = 0;    // the factor and what is added: from the darkest to the brightest level becomes 0 to 1
const int SCATTER_SUN = 0;    // colour, intensity
const int SCATTER_RAYLEIGH_DASH = 1;
const int SCATTER_MIE_DASH = 2;
const int SCATTER_SUM = 3;    // what the air takes away on a metre, Rayleigh and Mie
const int SCATTER_INVERSE_SUM = 4;
const int SCATTER_PHASE = 5;  // 1 - g * g, 1 + g, 2 * g
const int SCATTER_SCALE = 6;  // extinction, in-scattering
#endif