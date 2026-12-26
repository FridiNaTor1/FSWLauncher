#pragma once
#include <span>
#include <vector>
#include "render/display_list.h"
#include "scene/scene.h"

namespace fsw::game::prop {
// What a headset's player holds, made for his eyes (tools/vr-equipment; engine/platform/shaders/prop.vert, prop.frag)
enum Kind { Binoculars, Receiver, Handset, Gloves, Carbine, SupportGun, Marksman, Launcher, Trainer, kinds };
// At the start of the program: reads them on threads of their own
void begin();
// With the rest of a mission: the meshes and textures, which the first look at them would have to wait for
void prepare();
// The triangles of a part, three corners each, in metres in its own space
std::vector<scene::Vec3> corners(Kind kind, int part);
// Who has it, if it isn't the player: which thing it is in the pictures between two ticks (render::newThing), how much of him there is
// to see, the set of lights that falls on him, and the camera of the list that sees him (none: the headset's)
struct Wearer { uint32_t which=0; float alpha=1; int lighting=-1; uint16_t camera=0; };
// The gloves bend (tools/vr-glove): their mesh and what it is sewn from
constexpr int handBones=33;
std::span<const unsigned char> gloveSkin();  // the joints, five digits of four, as floats, and the bones and weights
// `bones`: bind -> world, the right hand's 33 and the left one's; `pivots`: the joints they turn about
void draw(render::DisplayList& list, std::span<const scene::Mat4,2*handBones> bones, std::span<const scene::Mat4,2*handBones> bind,
          const scene::Scene& scene, int node, const Wearer& other={});
// How much light falls on the man `node` there: 1 in the sun, .1 in a dark street
float brightness(const scene::Scene& scene, int node);
// `parts`: where each of its parts is in the world; what is more than it has parts are places of the last part, again.
// A part whose place is `gone` isn't drawn.
inline const scene::Mat4 gone{{{0,0,0,0},{0,0,0,0},{0,0,0,0},{0,0,0,0}}};
// `scene`: whose light falls on it, as it falls on the man `node` there.
void draw(render::DisplayList& list, Kind kind, std::span<const scene::Mat4> parts, const scene::Scene& scene, int node, const Wearer& other={});
}
