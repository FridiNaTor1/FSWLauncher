#pragma once
// Where a headset's player stands: the soldier's place without his animation. Only a tick's picture asks.
#include "scene/body_pose.h"

namespace fsw::game::stand {
using scene::Vec3;

// The heights of the original's stances (sld1_std_idle0, sld1_knl_idle0), eyes above the ground
inline constexpr float kStanding=1.66f, kKneeling=1.13f;

struct Stand {
    int man=-1;
    Vec3 feet,before;            // the ground that carries the player, now and a tick ago
    float seat=kStanding,seatBefore=kStanding;  // the eyes of one who sits
    bool jumped=true;            // he is at another place all at once

    // `root`: the soldier on his ground. `eyes`: his animated ones. `down`: he fell, his animation says nothing.
    void Update(int who,Vec3 root,Vec3 eyes,bool down,float dt) {
        const Vec3 step=root-lastRoot;
        jumped=who!=man || Dot(step,step)>1.5f*1.5f;
        Vec3 aside{eyes.x-root.x,0,eyes.z-root.z};
        if (Dot(aside,aside)>.8f*.8f) aside=aside*(.8f/std::sqrt(Dot(aside,aside)));
        const float up=eyes.y-root.y;
        lastRoot=root;
        if (jumped) {
            man=who;
            offset=down ? Vec3{} : aside;
            offsetSpeed={};
            drift=false;
            ground=root.y;
            groundSpeed=0;
            tall=up>1.30f || down;
            wait=0;
            seat=tall ? kStanding : kKneeling;
            seatSpeed=0;
        } else if (dt>0) {
            // His head's place beside his feet (round a corner, over a wall): slowly, and nothing of his breathing
            const Vec3 off=aside-offset;
            const float far=Dot(off,off);
            if (down || far<.03f*.03f) drift=false;
            else if (far>.10f*.10f) drift=true;
            Spring(offset.x,offsetSpeed.x,drift ? aside.x : offset.x,5,dt);
            Spring(offset.z,offsetSpeed.z,drift ? aside.z : offset.z,5,dt);
            // Kerbs and stairs
            Spring(ground,groundSpeed,root.y,14,dt);
            // Up or down for good, not for the length of a gesture
            const bool now=down ? tall : tall ? up>1.24f : up>1.40f;
            wait=now==tall ? 0 : wait+dt;
            if (wait>.25f) tall=now, wait=0;
            Spring(seat,seatSpeed,tall ? kStanding : kKneeling,5,dt);
        }
        before=jumped ? Vec3{root.x+offset.x,ground,root.z+offset.z} : feet;
        feet={root.x+offset.x,ground,root.z+offset.z};
        seatBefore=jumped ? seat : lastSeat;
        lastSeat=seat;
    }
private:
    Vec3 lastRoot,offset,offsetSpeed;
    float ground=0,groundSpeed=0,seatSpeed=0,lastSeat=kStanding,wait=0;
    bool drift=false,tall=true;
    // Critically damped, exact for any step
    static void Spring(float& x,float& v,float to,float w,float dt) {
        const float d=x-to, e=std::exp(-w*dt), c=(v+w*d)*dt;
        x=to+(d+c)*e;
        v=(v-w*c)*e;
    }
};
inline Stand local;
} // namespace fsw::game::stand
