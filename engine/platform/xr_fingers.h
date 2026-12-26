#pragma once
// A bare hand from its joints: what its fingers do
#include "platform/xr_input.h"

namespace fsw::xr {
struct Joints {
    Vec3 p[26]; // XR_HAND_JOINT_SET_DEFAULT_EXT order
    bool tracked[26]{};
    bool guessed = false;  // the runtime places some where it can't see them, as the fingertips of a fist
    bool wide = false;     // no camera sees this hand: the runtime places it by the rest of the body (WideHands)
};
inline float length(Vec3 v) { return std::sqrt(Dot(v,v)); }

struct Fingers {
    bool straight[4]{}, hammer = false, pinch = false;
    bool read(const Joints& j, Hand& h) {
        auto p = j.p;
        for (int i=0;i<26;++i)
            if (!j.tracked[i] || !(length(p[i]-p[0]) < .25f)) return false;
        const float w = length(p[7]-p[22]);
        if (w < .035f || w > .11f || length(p[0]-p[1]) < .018f) return false;
        for (int i=0;i<4;++i) {
            int t = 10+i*5;
            float arc = 0;
            for (int b=t-2;b<=t;++b) {
                const float d = length(p[b]-p[b-1]);
                if (d < .004f || d > .075f) return false;
                arc += d;
            }
            straight[i] = length(p[t]-p[t-3]) > (straight[i] ? .88f : .94f)*arc;
        }
        pinch = length(p[5]-p[10]) < (pinch ? .39f : .30f)*w;
        hammer = straight[0] && std::min(length(p[5]-p[8]),length(p[5]-p[9])) < (hammer ? .57f : .44f)*w;
        const auto spread = length(p[10]-p[15])/w;
        const auto normal = Normalize(Cross(p[7]-p[22],p[12]-p[1]));
        Shape shape = Shape::Rest;
        if (pinch) shape = Shape::Pinch;
        else if (straight[0] && !straight[1] && !straight[2] && !straight[3]) shape = Shape::Point;
        else if (straight[0] && straight[1] && !straight[2] && !straight[3])
            shape = spread > .67f ? Shape::V : Shape::Pair;
        else if (straight[0] && straight[1] && straight[2] && straight[3])
            shape = normal.y < -.70f ? Shape::Down : spread > .68f ? Shape::Spread : Shape::Blade;
        else if (!straight[0] && !straight[1] && !straight[2] && !straight[3]) {
            if (p[5].y-p[7].y > .7f*w) shape = Shape::Thumb;
            else if (length(p[10]-p[0]) < 1.22f*w) shape = Shape::Fist;
            else if (length(p[10]-p[0]) > 1.48f*w) shape = Shape::Cup;
        }
        h = {};
        h.shape = shape;
        h.valid = h.tracked = true;
        h.guessed = j.guessed;
        h.tip = p[10];
        std::copy_n(p,26,h.joints);
        for (int t=10;t<26;t+=5) h.reach += .25f*length(p[t]-p[0])/w;
        h.squeeze = pinch || hammer || shape==Shape::Fist;
        h.press = pinch;
        h.pointing = shape==Shape::Point;
        const auto back = Normalize(p[9]-p[10]);
        const auto side = Normalize(Cross(normal,back));
        const auto up = Cross(back,side);
        h.aim = {{{side.x,side.y,side.z,0},{up.x,up.y,up.z,0},{back.x,back.y,back.z,0},
                  {p[10].x,p[10].y,p[10].z,1}}};
        h.grip = scene::PoseMatrix({},p[1]);
        return true;
    }
};
// One that no camera sees (Joints::wide): its place counts, nothing that it seems to do.
inline Hand unseenHand(const Joints& j) {
    Hand hand;
    if (!Fingers().read(j,hand)) return {};
    hand.wide=true;
    hand.valid=hand.press=hand.squeeze=hand.pointing=false;
    return hand;
}
}
