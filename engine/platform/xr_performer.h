#pragma once
// Arms and hands that make a movement: the instructor's, who shows a sign in the lessons, and those that the tests and a run without a player use. Where a
// wrist goes is given as one would tell a man: from the shoulder, so far outward from straight ahead, so far up, so much of his arm's length.
#include "platform/xr_fingers.h"
#include <initializer_list>
#include <span>

namespace fsw::xr::performer {
constexpr float deg=.01745329f;

struct ArmPose {
    float out=12, up=-78, far=.93f;            // of the wrist from its shoulder: degrees outward, degrees up (above 90 behind the head), arm's lengths
    Vec3 fingers{0,-1,-.15f}, palm{-1,0,0};    // where the hand points and what the palm faces: outward, up, back
    float curl=.33f;                           // the fingers: 0 flat, 1 a fist
    float index=-1;                            // the index finger's own
    float thumb=.4f;                           // 0 beside the index finger, 1 away from the hand
    float pinch=0;                             // 1: thumb and index finger meet
};
// Along the arm, as an open hand on a straight arm is; `roll`: of the palm, degrees from down (or ahead, when the arm is up) towards the other hand
inline ArmPose straight(float out, float up, float far, float roll=0, float curl=.06f) {
    ArmPose p{out,up,far};
    const float a=out*deg, e=up*deg, r=roll*deg;
    const Vec3 to{std::cos(e)*std::sin(a),std::sin(e),-std::cos(e)*std::cos(a)};
    const Vec3 below{std::sin(e)*std::sin(a),-std::cos(e),-std::sin(e)*std::cos(a)}, in=Cross(to,below);
    p.fingers=to;
    p.palm=below*std::cos(r)+in*std::sin(r);  // (in: towards the other hand, for the right one)
    p.curl=curl;
    p.thumb=.2f;
    return p;
}
inline Vec3 turnTowards(Vec3 a, Vec3 b, float t) {
    a=Normalize(a), b=Normalize(b);
    const float c=std::clamp(Dot(a,b),-1.f,1.f), angle=std::acos(c);
    if (angle<.01f || angle>3.1f) return Normalize(a*(1-t)+b*t+Vec3{0,0,1e-4f});
    return (a*std::sin((1-t)*angle)+b*std::sin(t*angle))*(1/std::sin(angle));
}
inline ArmPose mix(const ArmPose& a, const ArmPose& b, float t) {
    const auto to=[t](float x, float y) { return x+(y-x)*t; };
    const auto index=[](const ArmPose& p) { return p.index<0 ? p.curl : p.index; };
    ArmPose p{to(a.out,b.out),to(a.up,b.up),to(a.far,b.far),turnTowards(a.fingers,b.fingers,t),turnTowards(a.palm,b.palm,t),
              to(a.curl,b.curl),to(index(a),index(b)),to(a.thumb,b.thumb),to(a.pinch,b.pinch)};
    return p;
}
// A hand moves evenly: slowly off, slowly there
inline float evenly(float t) { t=std::clamp(t,0.f,1.f); return t*t*t*(10+t*(6*t-15)); }

struct Key { float at; ArmPose pose; };
inline ArmPose at(std::span<const Key> keys, float time) {
    if (keys.empty()) return {};
    size_t i=0;
    while (i+1<keys.size() && keys[i+1].at<=time) ++i;
    if (i+1==keys.size() || time<=keys[0].at) return keys[i].pose;
    return mix(keys[i].pose,keys[i+1].pose,evenly((time-keys[i].at)/(keys[i+1].at-keys[i].at)));
}

// The man: where his shoulders are and how long his arms, from his eyes
struct Man {
    Mat4 body=scene::PoseMatrix({},{});  // right, up, back; between his eyes
    float tall=1.66f;                    // eyes above the floor
    float arm=1;                         // times what a man of this height has
    float hand=1;
    float length() const { return .355f*tall*arm; }
    Vec3 shoulder(int side) const { return TransformPoint({side ? .178f : -.178f,-.235f,.085f},body); }
    Vec3 wrist(const ArmPose& p, int side) const {
        const float a=p.out*deg, e=p.up*deg;
        Vec3 to{std::cos(e)*std::sin(a),std::sin(e),-std::cos(e)*std::cos(a)};
        if (!side) to.x=-to.x;
        return shoulder(side)+TransformVector(to,body)*(p.far*length());
    }
};

// The joints of a hand, in XR_HAND_JOINT_SET_DEFAULT_EXT order
inline Joints joints(const Man& man, const ArmPose& pose, int side) {
    Joints j{};
    for (auto& t:j.tracked) t=true;
    const auto here=[&](Vec3 v) { return TransformVector(side ? v : Vec3{-v.x,v.y,v.z},man.body); };
    const Vec3 f=Normalize(here(pose.fingers));
    Vec3 n=here(pose.palm);
    n=Normalize(n-f*Dot(n,f)+Vec3{0,1e-5f,0});
    const Vec3 e=side ? Cross(f,n) : Cross(n,f);  // towards the thumb's side
    auto* p=j.p;
    const float k=man.hand;
    p[1]=man.wrist(pose,side);
    constexpr float beside[]{.031f,.008f,-.014f,-.035f}, root[]{.090f,.094f,.088f,.075f}, fan[]{.05f,0,-.05f,-.11f};
    constexpr float length[][3]{{.040f,.023f,.020f},{.045f,.027f,.021f},{.0415f,.026f,.021f},{.033f,.019f,.019f}};
    constexpr float bend[]{1.42f,1.86f,1.18f};
    for (int d=0;d<4;++d) {
        const int m=6+5*d;
        const float curl=std::clamp(d || pose.index<0 ? pose.curl : pose.index,0.f,1.f), side_=fan[d]*(1-curl);
        const float pinched=d ? 0 : pose.pinch;
        p[m]=p[1]+(e*(beside[d]*.55f)+f*.026f)*k;
        p[m+1]=p[1]+(e*beside[d]+f*root[d])*k;
        const Vec3 out=Normalize(f+e*side_);
        float turn=0;
        for (int i=0;i<3;++i) {
            constexpr float meets[]{.72f,.62f,.30f};
            turn+=bend[i]*curl*(1-pinched)+meets[i]*pinched;
            p[m+2+i]=p[m+1+i]+(out*std::cos(turn)+n*std::sin(turn))*(length[d][i]*k);
        }
    }
    p[0]=(p[1]+p[12])*.5f;
    // The thumb: beside the hand or away from it, over the fingers of a fist or up from it, or at the index finger's tip
    p[2]=p[1]+(e*.022f+f*.018f+n*.008f)*k;
    constexpr float segments[]{.046f,.032f,.025f};
    const float fist=std::clamp((pose.curl-.6f)*2.5f,0.f,1.f), away=std::clamp(pose.thumb,0.f,1.f);
    const Vec3 across[]{e*.29f+f*.79f+n*.54f,e*-.36f+f*.25f+n*.90f,e*-.865f+f*.47f+n*.175f};
    for (int i=0;i<3;++i) {
        const Vec3 open=e*(.42f+.42f*away)+f*(.88f-.30f*away)+n*.22f;
        const Vec3 up=e+f*(i==0 ? .9f : i==1 ? .25f : .05f);
        const Vec3 way=Normalize(open)*(1-fist)+Normalize(across[i])*(fist*(1-away))+Normalize(up)*(fist*away);
        p[3+i]=p[2+i]+Normalize(way)*(segments[i]*k);
    }
    if (pose.pinch>0) {
        const Vec3 tip=p[10]+(n*.004f-f*.004f)*k, was[]{p[3],p[4],p[5]};
        for (int i=0;i<3;++i) {
            constexpr float part[]{.42f,.72f,1};
            const Vec3 meets=p[2]+(tip-p[2])*part[i]+e*((i==0 ? .010f : i==1 ? .007f : 0)*k);
            p[3+i]=was[i]+(meets-was[i])*pose.pinch;
        }
    }
    return j;
}

// The pose with which a joint of the hand (0 the palm, 1 the wrist, 10 the index finger's tip) is at a place, the hand held as `p` has it
inline ArmPose reach(const Man& man, int side, ArmPose p, Vec3 place, int joint=1) {
    const auto j=joints(man,p,side);
    const Vec3 to=place-(j.p[joint]-j.p[1])-man.shoulder(side);
    const float out=(side ? 1 : -1)*Dot(to,man.body.Row(0)), up=Dot(to,man.body.Row(1)), back=Dot(to,man.body.Row(2)), far=std::max(.01f,length(to));
    p.far=std::min(1.04f,far/man.length());
    p.up=std::asin(std::clamp(up/far,-1.f,1.f))/deg;
    p.out=std::atan2(out,-back)/deg;
    return p;
}
// One arm of a man who holds a rifle that isn't there, `right` and `up` degrees from straight ahead: the trigger hand (its side) before the shoulder, the other
// one `apart` metres farther out under the fore-end. `pull`: 1, the trigger is pulled. `close`: how tight the hands are. `aims`: 1, he has brought it up before
// the eye of that side and looks over it.
inline ArmPose rifle(const Man& man, int side, int trigger, float right, float up, float apart=.32f, float pull=0, float close=.5f, float aims=0) {
    const float a=right*deg, e=up*deg, in=trigger ? -1.f : 1.f;
    const auto room=[&](Vec3 v) { return TransformVector(v,man.body); };
    const Vec3 way=room({std::cos(e)*std::sin(a),std::sin(e),-std::cos(e)*std::cos(a)}), above=room({0,1,0});
    Vec3 grip=man.shoulder(trigger)+room({in*.035f,-.06f,-.03f})+way*.25f;
    if (aims>0) grip=grip+(man.body.Translation()+room({-in*.032f,-.165f,0})+way*.12f-grip)*aims;
    ArmPose p;
    if (side==trigger) {
        p.fingers={-.18f,.10f,-1}, p.palm={-1,0,-.15f};
        p.curl=.45f+.4f*close, p.index=.22f+.2f*close+.45f*pull, p.thumb=.4f;
        return reach(man,side,p,grip,0);
    }
    p.fingers={-.45f,.35f,-.8f}, p.palm={-.2f,.95f,.3f};
    p.curl=.2f+.5f*close, p.thumb=.8f;
    return reach(man,side,p,grip+way*apart+above*.025f,0);
}

// The Army's signs (TC 3-21.60, Visual Signals) and what else the game asks of an arm, as one man makes them. `times` stretches the way to the pose, `again`:
// how often a sign that is repeated goes to and fro.
struct Movement {
    std::vector<Key> keys;
    float length() const { return keys.empty() ? 0 : keys.back().at; }
    Movement& then(float after, const ArmPose& pose) { keys.push_back({length()+(keys.empty() ? 0 : after),pose}); return *this; }
    Movement& hold(float seconds) { return then(seconds,keys.back().pose); }
};
inline Movement rest(const ArmPose& hangs={}) { return Movement{{{0,hangs}}}; }
// 2-18, advance or move out: "swing the arm overhead and forward in the direction of movement (hold at the horizontal), palm down"
inline Movement moveOut(const ArmPose& hangs={}, float top=100) {
    return rest(hangs).then(.35f,straight(24,15,.85f)).then(.35f,straight(14,top,.90f)).then(.12f,straight(12,top,.92f)).then(.45f,straight(5,0,.95f)).hold(.7f);
}
// 1-25, halt: "raise hand to head level, fingers extended and joined"; 1-32, freeze: "raise the fist to head level"
inline Movement halt(bool fist=false, const ArmPose& hangs={}) {
    ArmPose up{26,32,.47f,{.08f,1,-.12f},{0,.12f,-1},fist ? 1.f : .05f};
    up.thumb=.1f;
    return rest(hangs).then(.5f,up).hold(.9f);
}
// 1-23, take cover: "extend the arm at a 45-degree angle from the side, above the horizontal, palm down, and then lower the arm to the side"
inline Movement takeCover(const ArmPose& hangs={}) { return rest(hangs).then(.5f,straight(65,42,.95f)).hold(.25f).then(.5f,straight(48,-62,.95f)).hold(.4f); }
// 1-26, 1-27: from there or from the chest the flat hand presses down, "palm toward the ground"
inline Movement getDown(int again=2, const ArmPose& hangs={}) {
    const ArmPose level{4,-28,.60f,{-.1f,.05f,-1},{0,-1,-.05f},.06f}, low{8,-56,.78f,{-.1f,-.05f,-1},{0,-1,0},.06f};
    auto m=rest(hangs).then(.5f,level);
    for (int i=0;i<again;++i) { m.then(.32f,low); if (i+1<again) m.then(.32f,level); }
    return m.hold(.3f);
}
// 1-41, change direction: hand and arm in the new direction; held
inline Movement face(float out=0, const ArmPose& hangs={}) { return rest(hangs).then(.6f,straight(out,2,.95f,20)).hold(1.2f); }
// 1-40, commence firing: "extend the arm in front of the body, palm down, and move it through a wide horizontal arc several times"
inline Movement fire(int again, Movement from) {
    from.then(.5f,straight(38,-14,.85f));
    for (int i=0;i<again;++i) from.then(.38f,straight(-34,-14,.82f)).then(.38f,straight(38,-14,.85f));
    return from.hold(.1f);
}
inline Movement fire(int again=2, const ArmPose& hangs={}) { return fire(again,rest(hangs)); }
// 1-43, cease firing: "raise the hand in front of the forehead, palm to the front, and swing the hand and forearm up and down several times"
inline Movement ceaseFire(int again=2, const ArmPose& hangs={}) {
    const ArmPose high{-16,40,.62f,{-.35f,.93f,-.1f},{0,.1f,-1},.05f}, low{-14,6,.55f,{-.45f,.55f,-.7f},{0,-.5f,-.85f},.05f};
    auto m=rest(hangs).then(.5f,high);
    for (int i=0;i<again;++i) m.then(.28f,low).then(.28f,high);
    return m.hold(.1f);
}
// 2-14, bounding overwatch: "extend one arm to a 45-degree angle. Bend the arm and tap the helmet. Repeat."
inline Movement coverMyMove(int again=2, const ArmPose& hangs={}) {
    const ArmPose out=straight(40,42,.93f), helmet{-10,72,.64f,{-.8f,.5f,-.1f},{-.35f,-.9f,0},.10f};
    auto m=rest(hangs).then(.5f,out);
    for (int i=0;i<again;++i) { m.then(.35f,helmet).hold(.12f); if (i+1<again) m.then(.35f,out); }
    return m.hold(.2f);
}
// 1-38, message acknowledged: "hold the fist out and thumb up"
inline Movement thumbUp(const ArmPose& hangs={}) {
    ArmPose up{4,-16,.66f,{-.1f,.1f,-1},{-1,0,0},1};
    up.thumb=1;
    return rest(hangs).then(.5f,up).hold(.9f);
}
// A grenade: the fist back beside the head and forward, where the fingers let go
inline Movement throwing(Movement from) {
    ArmPose back{16,118,.56f,{.1f,.75f,.65f},{-.3f,.3f,-.9f},.85f}, gone=straight(4,14,.94f,0,.10f);
    back.thumb=.6f;
    return from.then(.5f,back).hold(.18f).then(.24f,gone).hold(.45f);
}
inline Movement throwing(const ArmPose& hangs={}) { return throwing(rest(hangs)); }
// The arms' wrists crossed over the head or before the chest (2-28, disregard previous command): both arms make it
inline Movement crossed(bool overhead=true, const ArmPose& hangs={}) {
    ArmPose over{-64,56,.80f,{-.55f,.80f,-.1f},{0,.1f,-1},.1f}, chest{-44,-8,.62f,{-.72f,.62f,-.3f},{0,-.3f,-1},.1f};
    return rest(hangs).then(.6f,overhead ? over : chest).hold(1.f);
}
// Points along the line from the shoulder and marks what is there: `whole`, the arm with a relaxed hand, else the index finger of a bent arm
inline Movement mark(float out, float up, bool whole=false, const ArmPose& hangs={}, float hold=.12f) {
    ArmPose to=straight(out,up,whole ? .92f : .66f,25,whole ? .25f : .85f);
    if (!whole) to.index=.05f, to.thumb=.5f;
    ArmPose closed=to;
    closed.pinch=1;
    return rest(hangs).then(.55f,to).hold(.5f).then(.16f,closed).hold(hold).then(.16f,to).hold(.25f);
}
}
