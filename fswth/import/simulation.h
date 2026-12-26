#pragma once
// What the simulation reads of a level, cut into named units: the content number (content_number.h) is made of them, and
// the corrections that make every release's levels the same (canonical.h) replace them. A unit holds nothing that is
// only seen or heard, so releases with other pictures, models and sounds have the same units.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "import/level.h"
#include "import/leveldata.h"
#include "import/wld.h"

namespace fswth::import {
enum class SimPart : uint32_t {
    World,      // everything placed: one unit of the world file's chunks
    Cells,      // level.cell
    Collision,  // the static world, one unit per mesh (LevelCollision::Mesh); of the objects its triangles belong to only the props
    Bodies,     // bodies, shapes and joints, one unit per model
    Models,     // the objects of a named mesh: bones, wheels, places
    Props,      // a static prop that is cover, can break, can move or is named by a script or a scene
    Clips,      // an animation set's skeleton; one unit per clip
    Voices,     // which lines there are
    Scenes,     // the script of a scene (cinematic.h) that a release has otherwise; not of the pak
    Count
};
struct SimUnit {
    SimPart part;
    uint32_t name;  // CRC, or the number of the collision mesh
    uint32_t set;   // Clips: the set's name; Scenes: the file's; Props: 0 or TileSet
    std::vector<uint8_t> data;
    uint64_t number() const;  // over the data
};

// One object of a model or prop, in the order parent, children, next sibling
struct SimNode {
    uint32_t name;
    static constexpr int kLimitShift = 24;
    // TObjType | depth << 8 | has a mesh << 16 | the health at which it breaks off or is seen (CGameObject::ActivateHavok) << 24
    uint32_t kind;
    uint32_t flags;
    float local[16], size[4], centre[3];
    int16_t health, maxHealth, originalHealth;
    uint16_t damage;
    uint32_t meshCrc;
    float extents[4], offset[3];  // of its mesh; with Object::kExtents of the skins that have it as a bone
    uint32_t body;  // the name of the body it moves with; 0: none
};
static_assert(sizeof(SimNode) == 148);
struct SimProp {
    static constexpr uint32_t kTile = ~0u;
    StaticPropDescriptor record;  // `prop` is 0
    uint32_t above;               // how many of the objects are its parents, the first one a root
    // kTile: no prop but a piece of the level with something below it that moves with a body; of the record only the name
};  // then the objects, behind the prop the ones below it that lead to a body; of these only where they are, and how large
    // the prop is if it can break
// Voices: the lines said in several ways and how many, then the others
struct SimVoices {
    struct Several { uint32_t key, count; };
    std::vector<Several> several;
    std::vector<uint32_t> single;
};

// What the scenes of a level say of its static props: that a man goes to a place below one or plays a clip there
// (MOVE_TO_LOCATOR, ANIMATE_FROM_LOCATOR), or only the prop's name (`place` 0). The scenes lie in other files than the level,
// so the tool that makes the corrections (corrections.h) reads them, from the common game, and they are among those.
struct ScenePlace {
    uint32_t prop, place;
    auto operator<=>(const ScenePlace&) const = default;
};

// `level`: the name of the level's world file. False when something of the pak can't be read.
bool ReadSimulation(const WldPak& pak, std::string_view level, std::vector<SimUnit>& out, std::string* error = nullptr);
// Which objects move with a body: the physics looks for the name that their records have at kBodyName.
constexpr uint32_t kBodyName = 0x1c;
constexpr uint32_t kLimit = 0xcc;  // the lowest seven bits; the next nine: which ZeroPaletteMeshExtents, 0: none
using BodyNames = std::unordered_set<uint32_t>;
BodyNames ReadBodyNames(const WldPak& pak);
// The nodes of a model (its named object and that one's siblings) or, for a prop, the parents, the object below them and
// what leads to a body or, with the prop's `name`, to a place of a scene; `objects`: which object each one is. An object that only this copy has (Object::kOwn) and what is
// below it is left out.
void ReadNodes(const WldPak& pak, const ObjectTree& tree, const BodyNames& bodies, int object, bool prop, std::vector<SimNode>& out,
               std::vector<int>& objects, uint32_t name = 0);
SimVoices ReadVoices(const WldPak& pak);
// The static props that count, by their number in the pak
std::vector<uint32_t> SimulatedProps(const WldPak& pak, std::string_view level, const std::vector<StaticProp>& props);
// The objects that every copy has, once it has the common units: those of the models, of the props that count and of the
// pieces with bodies, in the order of their names. By their number in ObjectTree.
std::vector<uint32_t> CommonObjects(const WldPak& pak, std::string_view level);
Vec3 PlaceOf(const ObjectTree& tree, int object);
// The pieces of the level that something moves in
std::vector<int> TilesWithBodies(const WldPak& pak, const ObjectTree& tree, const BodyNames& bodies);
uint32_t TileSet(const ObjectTree& tree, int object);  // several may have one name: never 0, made of its place
// The level's name when the pak is one ("" for the menu's): its world file is packed under it.
std::string_view LevelName(const WldPak& pak);
std::span<const std::string_view> LevelNames();
bool SimulatedChunk(uint32_t tag);
}  // namespace fswth::import
