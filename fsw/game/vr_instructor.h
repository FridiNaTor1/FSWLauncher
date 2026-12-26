#pragma once
// The instructor of the lessons in a headset: a soldier in a light of his own, who stands beside what the player has to look at and makes the movement that
// is asked for until the player has made it. Only for the picture. A phone's package goes without him (vr_instructor_none.cpp), and the Vita.
namespace fsw::render { class DisplayList; }
namespace fsw::game { class CSoldier; }
namespace fsw::game::instructor {
#ifdef __vita__
inline void dress(CSoldier&) {}
inline void update() {}
inline void draw(render::DisplayList&) {}
inline void forget() {}
#else
// While a lesson loads: his gloves and sleeves, which he has from this man
void dress(CSoldier& man);
// Once a tick, when the player's view stands
void update();
void draw(render::DisplayList& list);
// Whether he can stand beside a page of the menus: a level is there with the man whose uniform he has
bool there();
// On a flat page of the menus, while a level is there: what `prompt` (xr::lesson::Prompt) asks for, over and over. He stands at `x` with his feet at `floor`
// (shares of the 4:3 picture, from the left and from the top), and a metre is so much of its height. False: nobody can show that now.
bool page(render::DisplayList& list, int prompt, float x, float floor, float metre);
// Before the level goes
void forget();
#endif
}
