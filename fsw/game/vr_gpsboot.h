#pragma once
// What the held GPS shows from the moment it is in the player's hand until the soldier has unfolded his (the original's map comes then, 1.5 to
// 3 s later): its light comes up, it tests itself, finds satellites, draws the map's grid and its own place, and the map rolls out over that.
// Later in a mission it only finds its place again. A picture only: it follows the soldier's animation and nothing waits for it.
#include <functional>

#include "main/level.h"
#include "render/display_list.h"
#include "scene/scene_math.h"

namespace fsw::game::gpsboot {

// What the map will show
struct Map {
    float u0=0, v0=0, u1=1, v1=1;  // the part of its picture, whose green grid is at every quarter
    float x=0, y=0;                // the player's place on the screen, metres
    float up=0;                    // the map's middle over the screen's, metres
    int east=0, north=0;           // ... in metres of the level
    bool page=true;                // it is the map that comes, not the objectives
};

// How far it is, from 0 to 1. The original's map ends it.
class Boot {
public:
    // `wait`: seconds until the map as far as the soldier's animation tells, below 0 unknown yet. Returns whether there is something to draw.
    bool update(bool held,bool map,float wait,double time);
    float at=0;         // the way to the map, 0..1
    float after=0;      // seconds since the map came or the player put it away
    bool full=true;     // the first one in a mission
    bool shown=false;   // the map has come, `after` counts
    bool closed=false;  // put away before that
    double since=0;     // when it was taken
    float reached=0;    // `at` just before the map came
    bool running() const { return on; }
    void level() { *this={}; }
    bool fix();         // once in each start-up: the position is there now, time for its beep
private:
    double before=-1;
    bool on=false, known=false, told=false;
};
inline Boot boot;

// `roll`: draws the map's upper part, 0..1
void draw(render::DisplayList& list,const scene::Mat4& screen,const FontRef& font,const Map& map,const std::function<void(float)>& roll);

}
