#pragma once
#include "game/vr_grip_solve.h"
#include "platform/xr_equipment.h"

// How the player's hands hold his things: a grip for each, with its fingers on the surface, and the way from where the thing hangs into the
// hand and back. Only what is drawn: when something is taken, held or let go is said in xr_equipment.h and xr_input.h.
namespace fsw::game::grip {
struct Hold {
    Mat4 palm;        // the glove's axes in the thing's
    Ways open, shut;  // before it closes, and round the thing (in the glove's axes)
};
enum Thing { Binoculars, Receiver, Handset, things };  // (as prop::Kind)
// (the binoculars are the left hand's)
const Hold& hold(Thing thing, int side=0);
// At the start of the program: on a thread of its own the fingers find the surface of every thing
void begin();

// Where a hand's glove is, in the axes of the room: x away from the thumb, y along the palm, z out of its back (the left hand's is a mirror)
Mat4 glove(const xr::Hand& hand, int side);

// What a grip makes of a hand. avatar::skin draws it so.
struct Hand {
    float weight=0;     // its fingers: 0 as the player has them, 1 as `ways`
    Ways ways{};
    bool bound=false;   // its glove is at `palm`, not where the player has it (an arm that is held out too far is shorter all the same)
    Mat4 palm;
    Vec3 missed;        // from there to where the arm lets it be: what it holds comes along
};
inline Hand hands[2];

// A thing on its way: from where it hangs to the hand that takes it, and back. In between it goes evenly from where it was, seen from where it goes.
class Carry {
public:
    // `held`: it belongs at `hand`, else at `place`. `jump`: at once. `over`: it goes by this point
    Mat4 operator()(const Mat4& place,const Mat4& hand,bool held,double time,bool jump,const Vec3* over=nullptr);
    // 0 where it hangs, 1 in the hand
    float in() const { return gripped ? done : 1-done; }
    bool moves() const { return done<1; }
    Mat4 at;
private:
    Mat4 from;
    bool gripped=false;
    float done=1, takes=.13f;
    double before=-1;
};

// The player's own rifle, in the axes that the other things have: x to the right, y up, z towards him. Its grip is in the palm of the hand that pulls the
// trigger, the other hand lies under its fore-end as long as the player's own is near.
struct Rifle {
    Hold trigger[2], fore[2];  // for either hand
    Vec3 pull[2][3];           // the index finger at the trigger
    Hold magazine[2];          // and round a new magazine that it brings
    bool brings=false;         // (one is known)
    float ahead=0, back=0;     // how far along the fore-end the hand may lie from there
};
struct Gun {
    bool on=false;      // it is up,
    uint32_t kind=0;    // this one,
    int trigger=1;      // with this hand at the trigger; how far its finger has pulled
    float pulls=0;
    Vec3 line{0,0,-1};  // where it points, in the axes of the room
    Mat4 at;            // where it is there (update)
    bool sights=false;  // it has some that he can look through, from this place in its axes ahead,
    Vec3 sight;
    float relief=.085f; // the eye is so far behind that then
    float aimed=0;      // and does, 0..1
    float eye=1;        // how far that is beside the line of sight, metres
    float kick=0, climbs=0;  // a shot has it so far back, metres, and its muzzle up, radians
    enum class New { None, Hand, Seats } fresh=New::None;  // the new magazine: in his other hand, or going in
    float since=0;      // for so long, seconds
    Vec3 out;           // the way out of the well, as far as it takes to be free
    Mat4 magazine;      // where the new one is in the axes of the room (update)
};
inline Gun gun;
// From the triangles of a kind of rifle, in its axes, a thread finds how hands hold it. `fore`: about there the other hand lies under the fore-end.
void learn(uint32_t kind,std::vector<Vec3> corners,float fore=-.27f,std::vector<Vec3> magazine={});
bool learned(uint32_t kind);  // (it has begun)
const Rifle* rifle(uint32_t kind);  // null: it isn't done

// Once a picture before the player's body is drawn; again it changes nothing.
void update(const xr::Sample& sample);
// Where they are drawn, in the axes of the room. The last two only while the player has them or they are on their way back.
inline Mat4 binoculars, receiver, handset;
inline bool receiverShown=false, handsetShown=false;

// The radio on the back of the soldier whose eyes the player has, in the axes of the room: only a team's leader has one (avatar::self).
struct Radio {
    bool on=false;
    Vec3 hook, shoulder;  // where the handset hangs; the left shoulder, over which its cord goes
};
inline Radio radio;
}
