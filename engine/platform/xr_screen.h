#pragma once
// Where the flat screen of films and menus stands: before the player's eyes, wherever he looks at the moment it opens. There it stays.
#include "platform/xr_input.h"

namespace fsw::xr {
// The way a head looks along the ground, also of one that looks down at its feet or lies on its back
inline Vec3 lookAlong(const Mat4& head) {
    const Vec3 ahead=head.Row(2)*-1, up=head.Row(1);
    const float level=std::sqrt(std::max(0.f,1-ahead.y*ahead.y));
    const Vec3 flat{ahead.x*level-up.x*ahead.y,0,ahead.z*level-up.z*ahead.y};
    return Dot(flat,flat)>1e-6f ? Normalize(flat) : Vec3{0,0,-1};
}
// From one level way to the other, radians to the right; and a way that is turned so far
inline float turnTo(Vec3 from, Vec3 to) { return std::atan2(from.x*to.z-from.z*to.x,from.x*to.x+from.z*to.z); }
inline Vec3 turnedBy(Vec3 way, float right) {
    const float c=std::cos(right), n=std::sin(right);
    return {way.x*c-way.z*n,0,way.z*c+way.x*n};
}

struct Screen {
    static constexpr float kFar=2;         // metres from the eyes to its middle
    static constexpr float kBeside=.44f;   // radians: a new film or menu opens anew if he looks so far beside it
    static constexpr float kBehind=1.2f;   // and what is so far out of his look comes to him after a while
    Mat4 place=scene::PoseMatrix({},{0,0,-kFar});  // LOCAL: right, up, towards the player, and its middle
    Vec3 way{0,0,-1};  // from the player to it, level
    bool open=false;

    // Once for each picture of it. `thing`: what stands on it now, a film or the menus
    void update(const Mat4& head, int thing, float dt) {
        const float beside=std::abs(turnTo(way,lookAlong(head)));
        away=beside>kBehind || std::abs(head.Translation().y-height)>.45f ? away+dt : 0;
        if (!open || (thing!=shown && beside>kBeside) || away>1.2f) stand(head);
        shown=thing;
    }
    // From LOCAL into its own axes: right, up, towards the player, from its middle
    Vec3 at(Vec3 p) const { return along(p-place.Translation()); }
    Vec3 along(Vec3 v) const { return {Dot(v,place.Row(0)),Dot(v,place.Row(1)),Dot(v,place.Row(2))}; }

private:
    float height=0, away=0;
    int shown=-1;
    void stand(const Mat4& head) {
        open=true;
        away=0;
        way=lookAlong(head);
        height=head.Translation().y;
        // At the height of his eyes. Who lies back has it higher; who only looks down at his wrist hardly lower.
        const float pitch=std::asin(std::clamp(-head.Row(2).y,-1.f,1.f));
        const float tilt=std::copysign(std::clamp(std::abs(pitch)-.21f,0.f,pitch>0 ? .52f : .09f),pitch);
        const Vec3 to{way.x*std::cos(tilt),std::sin(tilt),way.z*std::cos(tilt)}, right{-way.z,0,way.x};
        place=frame(right,Cross(to*-1,right),to*-1,head.Translation()+to*kFar);
    }
};
inline Screen screen;

// Which way of his room is straight ahead when the world is there (again). A pause doesn't turn it: the player goes on seeing what he saw. After a film
// he looks ahead as the game's camera does, wherever the film stood. From one man to the next he goes on looking the same way.
struct Ahead {
    // `forward`: the level way of the game's camera. The way in the level that the room's straight ahead (LOCAL -Z) has now.
    Vec3 enter(const Mat4& head, int man, Vec3 feet, Vec3 forward, bool screened) {
        const auto look=lookAlong(head);
        const auto way=feet-stood;
        const bool same=known && man==who && Dot(way,way)<1 && std::abs(turnTo(faced,forward))<.35f;
        if (!known || (screened && !same)) {
            const auto to=screened && std::abs(turnTo(screen.way,look))<.61f ? screen.way : look;
            start=turnedBy(forward,-turnTo({0,0,-1},to));
        } else if (screened && std::abs(turnTo(looked,look))>.61f) start=turnedBy(start,-turnTo(looked,look));
        known=true;
        who=man;
        return start;
    }
    // Once for each picture of the world: what a pause has to bring back. `now`: the room's straight ahead, which the player may have turned
    void keep(const Mat4& head, Vec3 feet, Vec3 forward, Vec3 now) { looked=lookAlong(head), stood=feet, faced=forward, start=now; }
    void lost() { known=false; }  // (the room has a new middle)

private:
    bool known=false;
    int who=-1;
    Vec3 stood, faced{0,0,-1}, looked{0,0,-1}, start{0,0,-1};
};
}
