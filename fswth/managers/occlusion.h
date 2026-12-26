#pragma once
// What stands behind the level's walls gets no draws. The original drew a mesh of coarse houses ("level.occ") into the depth
// buffer, asked the graphics chip for each object's box whether it has pixels there and used the answer a picture later; here
// a small depth picture on the CPU (engine/scene/occlusion.h) answers at once, and errs to one side only. It has the walls that
// the level draws itself and not those houses: they stick out of their walls here and there, and what leans on such a wall or
// is seen past its corner would be missing.
// The same for what lies beside the picture: the original's own culling asks only for the sphere around an object, and only
// whether it is before the camera and between the picture's sides, not whether it is above or below them.
// Only the drawing asks: what the game itself takes for visible stays the view volume.
#include <cstdint>
#include <span>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth::occlusion {

void Open();  // for a level that comes now
void Clear();

// The box around a thing, along the axes of the world
struct Bounds {
    ZeroVector3 centre, half;
};

// The walls are whatever the level draws solid, from the side that it is drawn from. Once it is loaded, each of
// its things comes here with all that is below it (Finish: that was all). From then on a node of it is known by the boxes around
// its parts, and by the piece of the depth picture that its walls are; but only while it draws the same meshes at the same place
struct LevelNode {
    static constexpr uint16_t NONE = 0xffff;
    const ZeroObject *object;
    const ZeroMesh *mesh;
    const Bounds *parts;  // as many as the mesh has
    uint16_t walls;       // NONE: nothing of it hides anything
};
void AddLevel(ZeroObject &Root);
void Finish();
const LevelNode *FindLevelNode(const ZeroObject &Object);

// These walls as the video's camera sees them, for the picture that comes next: only what is drawn in that very picture hides
// anything in it. With picture::Options::beside Prepare starts it on another core as soon as
// the camera stands still, with the walls of the picture before; when one of them that is in it is gone since, it is drawn anew
void Prepare(std::span<const uint16_t> walls);
// Questions to the prepared picture before it is this one's turn: ask(data, 0), ask(data, 1) ... on that core, from the time on when
// the step needs it no longer. EndAhead ends it and returns how many of them are through
void AskAhead(void (*pAsk)(void *pData, uint32_t nPiece), void *pData, uint32_t nPieces);
uint32_t EndAhead();
// True: the prepared picture is the one, and what it was asked holds
bool Begin(std::span<const uint16_t> walls);
// Of these objects, a bit for each, those that no pixel of the picture can come from. nReaching: which of them have limbs that
// reach out of their box, like men, who hold something in their hands as well. nNew: those that nobody has kept the centre of (ZeroObject::GetCentre). Two threads may ask at the
// same time, the game's (0) and one beside it (1), so nothing is written into the objects
constexpr int MOST_ASKED = 32;
uint32_t FindHidden(const ZeroObject *const *papObjects, int nCount, uint32_t nReaching, uint32_t &nNew, int nAsker);

// A part of what stands, and whether no pixel of the picture can come from it
struct Room {
    float x, y, z, radius, half[3], none;  // the ball and the box around it
    Room() = default;
    explicit Room(const Bounds &bounds);
    Bounds GetBounds() const { return {{x, y, z}, {half[0], half[1], half[2]}}; }
};
// Of these parts, by their numbers. As with FindHidden two threads may ask at the same time. nTurn: `hidden` still has the last
// picture's answers, and what was seen there is asked about again in one picture of four only: it stays seen meanwhile
constexpr int ASK_ALL = -1;
void FindHiddenParts(const Room *rooms, std::span<const uint16_t> parts, uint8_t *hidden, int nAsker, int nTurn = ASK_ALL);

// False: nobody has measured the thing. bReaches: something below it has bones, and limbs reach out of their box
bool GetBounds(const ZeroObject &object, Bounds &bounds, bool bReaches = false);
// May a pixel of the picture come from inside these? For the game's thread, after Begin. fMore: so much larger on each side
bool IsSeen(const Bounds &bounds, float fMore = 0.0f);

// Water shows the mirrored scene at its own place on the screen, which the waves move a little. So a thing can be seen in
// it only where its mirrored box lies over water that no wall hides. After Begin, for each water of the picture that
// mirrors: the boxes around its parts when it is calm, how high its waves are, the height that none of them gets above, and
// how far they move the place, as a part of the screen at one metre (false: no part is to be seen). Before the first one
// nothing is in the water; where nothing is known, everything is
void BeginWater(float fClipHeight);
bool AddWater(std::span<const Bounds> parts, float fWaves, float fTop, float fShift);
void AddUnknownWater();
void EndWater();
bool HasWater();
bool IsInWater(const Bounds &bounds);
// (Quicker for one that keeps its centre: ZeroObject::GetCentre)
bool IsInWater(const ZeroObject &object, bool bReaches = false);

// For ZeroObject::Render of a hidden one: only what drawing changes in the object itself
constexpr uint32_t RENDER_NOTHING = 0x20;

struct Count {
    uint32_t faces, objects, hidden, parts, hiddenParts;
};
Count GetCount();  // of the last picture
void Report();     // of all, when the program ends

}  // namespace fswth::occlusion
