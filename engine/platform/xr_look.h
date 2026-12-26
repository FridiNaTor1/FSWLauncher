#pragma once
// The game's camera looks where the player looks. It goes there by the right stick, pushed as a thumb would push it, dead zone and all: what reaches the
// game is a pad's input. A recording has it too, and partners get what they would get from a pad.
#include "scene/scene_math.h"
#include <algorithm>
#include <cmath>
#include <span>

namespace fsw::xr {
// A stick on its way to the game's camera: the pad's library makes 31 steps a side of it, of which a stick to the right or up reaches 30, and the game
// cuts at a half (DeadzoneHelper) after it has squared the circle twice (SquareUpInput).
struct Thumb {
    static constexpr int most=30;
    static constexpr float step=896/32768.f;
    // What the camera gets of so many steps, 0..reach
    static float got(int k) { return std::max(0.f,(k*step-.5f)*2); }
    static constexpr float reach=(most*step-.5f)*2;
    // The stick, -1..1, that makes so many of them
    static float pushed(int k) { return std::copysign(std::ceil(std::abs(k)*128/31.f)/128,float(k)); }
    static float square(float x, float y) {
        const float xx=x*x, yy=y*y;
        if (xx<1e-6f || yy<1e-6f) return x;
        return std::min(1.f,yy<xx ? std::sqrt(xx+yy) : x*std::sqrt(xx+yy)/std::abs(y));
    }
    // The steps for `want` (-1..1 of the camera's), beside so many of the other axis
    static int steps(float want, int beside=0) {
        const float w=std::min(std::abs(want),reach), y=beside*step;
        if (w<.02f) return 0;
        int best=0;
        float off=9;
        for (int k=1;k<=most;++k) {
            const float value=square(square(k*step,y),y), at=(value-.5f)*2;
            if (value>.5f && std::abs(at-w)<off) best=k, off=std::abs(at-w);
        }
        return want<0 ? -best : best;
    }
};

struct LookStick {
    // The camera behind the team as it is now: radians, to the right and up, and seconds
    struct Camera {
        float azimuth=0, turning=0, inclination=0;  // what the stick moves
        float heading=0, pitch=0;                   // where its picture looks, which walls and its height over the men change a little
        float accel=20, resist=7;                   // of the stick, and what slows the turn
        float rest=-.2f, lowest=-.8f, highest=.54f; // the inclinations of a stick at rest and at its ends
        float tilting=1.5f;                         // a second, in the zoom
        bool zoom=false, across=false, over=false;  // whether the options turn it round: to the sides, up and down
    };
    float x=0, y=0;  // the stick, -1..1, right and up
    float left=0;    // how far the picture still is from the way it was given

    // Once a tick. A pitch of 0 is the stick's middle, where the camera has its own. False: the stick is at rest.
    bool update(const Camera& c, float heading, float pitch, float dt) {
        const auto wrap=[](float a) { return std::remainder(a,6.2831853f); };
        // How far the picture looks beside what the stick turns: read while neither moves, as it lags behind.
        const float aside=wrap(c.heading-c.azimuth), above=c.pitch-c.inclination;
        const float moved=std::abs(wrap(c.heading-was[0]))+std::abs(c.pitch-was[1]);
        still=!fresh && std::abs(c.turning)<.1f && moved<.1f*dt && up==stood ? still+dt : 0;
        was[0]=c.heading, was[1]=c.pitch, stood=up;
        if (fresh || still>.05f) {
            const float k=fresh ? 1 : 1-std::exp(-dt/.12f);
            off+=wrap(aside-off)*k, lift+=(above-lift)*k;
        }
        fresh=false;
        left=wrap(heading-c.heading);
        const float to=wrap(heading-off-c.azimuth);
        // A head is never quite still: up to two degrees are none of the camera's business.
        if (!turns && std::abs(to)>.035f) turns=true;
        else if (turns && std::abs(to)<.012f && std::abs(c.turning)<.08f) turns=false;
        float push=0;
        if (turns) {
            const float half=c.zoom ? .5f : 1, most=.97f*Thumb::reach*half*c.accel/c.resist, speed=std::clamp(9*to,-most,most);
            push=((speed-c.turning)/.05f+c.resist*c.turning)/(c.accel*half);
            // (its smallest push rather than none while there is a way to go)
            if (std::abs(push)<.02f && push*to>0) push=std::copysign(.02f,push);
            if (c.across) push=-push;
        }
        const float want=std::clamp(pitch-lift,c.lowest,c.highest);
        float tilt;
        if (c.zoom) tilt=std::abs(want-c.inclination)<.006f ? 0 : 8*(want-c.inclination)/c.tilting;
        else tilt=pitch==0 ? 0 : want>c.rest ? (want-c.rest)/(c.highest-c.rest) : (want-c.rest)/(c.rest-c.lowest);
        // (up on the stick looks up, unless the option turns that round)
        if (c.over) tilt=-tilt;
        // (a head's trembling is not worth a stick's)
        const int next=Thumb::steps(tilt);
        if (c.zoom || next==0 || up==0 || (next>0)!=(up>0) || std::abs(std::abs(tilt)-Thumb::got(std::abs(up)))>1.4f*Thumb::step) up=next;
        x=Thumb::pushed(Thumb::steps(push,up)), y=Thumb::pushed(up);
        return x!=0 || y!=0;
    }
    void rest() { *this={}; }

private:
    float off=0, lift=0, still=0, was[2]{};
    int up=0, stood=0;
    bool fresh=true, turns=false;
};

// What a lesson measures the camera by: a direction, or a man on a roof. Nobody holds his head by the compass: who looks roughly that way looks there, and
// through the binoculars who has it anywhere in their picture. It is the way from his own eyes that counts, as the game's camera stands some metres behind him.
// That camera takes its time to turn: he goes on looking there until he has looked elsewhere for a while, and what he has had in the picture for half a second he
// has seen, even if he takes the binoculars down before the camera is there. It looks on for him then.
struct Found {
    static constexpr float kWay=.90f, kPicture=.978f, kWayKept=.64f, kPictureKept=.94f;  // 26, 12, 50 and 20 degrees
    static constexpr float kLeave=2, kSeen=.5f, kLent=4;
    scene::Vec3 at;
    bool on=false;
    bool lent=false;  // it looks on for him: the zoom is held in his place

    // `zoom`: he has the binoculars at his eyes
    bool update(std::span<const scene::Vec3> places, scene::Vec3 eye, scene::Vec3 look, bool zoom, float dt) {
        const auto same=[&](const scene::Vec3& p) { return p.x==at.x && p.y==at.y && p.z==at.z; };
        const auto off=[&](const scene::Vec3& p) { return Dot(Normalize(p-eye),look); };
        if (std::none_of(places.begin(),places.end(),same)) on=false;
        if (!on) inside=0;
        const bool seen=inside>=kSeen;
        if (zoom!=was) {
            was=zoom, down=0;
            // (what the bare eye has found is still to be found in the picture)
            if (!seen) on=false, inside=0;
        }
        lent=seen && !zoom && (down+=dt)<kLent;
        if (lent) return true;
        away=on && off(at)<(zoom ? kPictureKept : kWayKept) ? away+dt : 0;
        if (away>(seen ? kLent : kLeave)) on=false;
        float best=zoom ? kPicture : kWay;
        for (const auto& p : places)
            if (const float o=off(p); o>=best) {
                if (!same(p)) inside=0;
                best=o, at=p, on=true;
            }
        if (on && zoom && off(at)>=kPicture) inside+=dt;
        return on;
    }

private:
    bool was=false;
    float away=0, inside=0, down=0;
};
}
