#pragma once
// A new magazine by hand, as numbers: where it hangs, where it goes in, and the way of the support hand between the two. Whoever shows it (the instructor)
// and whoever reads it from the player's hands (xr_rifle.h) go by the same ones. Metres and seconds.
#include "scene/arm_ik.h"
#include <span>

namespace fsw::xr::reload {
using scene::Vec3;
// The rifle's axes, as those of all that hands hold (vr_grip.h): x to the right, y up, z towards the player; from the origin of the game's own model,
// which is at the root of the pistol grip.
struct Gun {
    Vec3 well;      // the middle of a seated magazine's upper end
    Vec3 down;      // the way out of it
    float deep;     // so far out it is free
};
enum Kind { Carbine, SupportGun, Marksman, kinds };
constexpr Gun guns[kinds]={
    {{0,.052f,-.139f},{0,-.985f,-.174f},.075f},
    {{0,.066f,-.125f},{0,-1,0},.080f},
    {{0,.056f,-.140f},{0,-.997f,-.075f},.075f},
};
// The pouch on the vest, in the axes of beltFrame (right, up, back), at the support hand's side, and how near a hand has to come
constexpr Vec3 pouch(bool leftHand) { return {leftHand ? -.15f : .15f,-.05f,-.28f}; }
constexpr float kReach=.15f;

// The way of the left hand of a man whose rifle is at his right shoulder (for the other one x is mirrored).
enum class At { Pouch, Hand, Gun };
struct Step {
    float at;           // seconds from the beginning
    bool belt;          // the places are in the belt's axes, else in the rifle's
    Vec3 palm;          // the middle of the palm,
    Vec3 along, back;   // the way of its fingers, and out of the back of the hand
    float curl;         // the fingers: 0 flat .. 1 a fist
    At magazine;        // where the new one is from here on
};
constexpr Step steps[]={
    {0,    false,{-.010f,.045f,-.270f},{.74f,.13f,-.66f},{.02f,-.99f,-.12f},.70f,At::Pouch},  // under the fore-end
    {.45f, true, {-.150f,-.03f,-.300f},{.20f,-.93f,-.31f},{-.30f,.20f,-.93f},.25f,At::Pouch}, // over the pouch
    {.62f, true, {-.150f,-.05f,-.290f},{.20f,-.93f,-.31f},{-.30f,.20f,-.93f},.80f,At::Hand},  // it has the magazine
    {1.10f,false,{-.022f,-.115f,-.165f},{.10f,.20f,-.97f},{-.98f,-.10f,-.12f},.80f,At::Hand}, // below the gun
    {1.24f,false,{-.022f,-.040f,-.152f},{.10f,.20f,-.97f},{-.98f,-.10f,-.12f},.80f,At::Gun},  // in, with a click
    {1.42f,false,{-.055f,.075f,-.105f},{.25f,.55f,-.80f},{-.97f,.10f,-.20f},.15f,At::Gun},    // the bolt goes home (by itself, or by a tap there)
    {1.80f,false,{-.010f,.045f,-.270f},{.74f,.13f,-.66f},{.02f,-.99f,-.12f},.70f,At::Gun},
};
constexpr float kIn=1.24f, kHome=1.42f;
}
