#pragma once
// Development and tests: somebody who wears a headset, as real players are and no two of them alike. His arms go from where they are to a movement of
// xr_performer.h, slowly or in a hurry, not quite the right way, with trembling and half-closed hands; they reach for things and point at places; his head
// turns, and his chest comes after it. What the cameras make of that is PlayedCameras' (xr_played.h); a left hand may be lost as often as real ones were.
#include "platform/xr_performer.h"
#include <random>
#include <utility>

namespace fsw::xr::performer {
struct Chance {
    std::mt19937 engine;
    explicit Chance(unsigned seed) : engine(seed) {}
    float operator()(float low, float high) { return low+(high-low)*float(engine()>>8)/16777216.f; }
    float about(float spread) { return ((*this)(-1,1)+(*this)(-1,1)+(*this)(-1,1))*spread*.6f; }  // (to 1.8 times as much, seldom)
    bool in(float part) { return (*this)(0,1)<part; }
};
// How somebody makes his movements, this time
struct Manner {
    Man man;
    float tempo=1, out=0, up=0, far=1, curl=0, roll=0, bend=0, tremor=1;
    float yaw=0, pitch=0;  // the head's, degrees: to the right of his chest, up
    double at=0;
};
// `how`: 0 by the book .. 1 as careless as people are
inline Manner manner(Chance& chance, float how) {
    Manner m;
    m.man.tall=chance(1.46f,1.90f);
    m.man.arm=chance(.93f,1.10f);
    m.man.hand=chance(.86f,1.06f);
    m.tempo=chance(1-.35f*how,1+.45f*how);
    m.out=chance.about(9*how), m.up=chance.about(6*how);
    m.far=1-chance(0,.14f*how);
    m.curl=chance(0,.30f*how);
    m.roll=chance.about(20*how), m.bend=chance.about(9*how);
    m.tremor=chance(.5f,1.f+1.5f*how);
    m.yaw=chance.about(20*how), m.pitch=chance(-24*how,6);
    m.at=chance(0,100);
    return m;
}
inline ArmPose as(ArmPose p, const Manner& m) {
    const float raised=std::clamp((p.up+70)/40,0.f,1.f);
    p.out+=m.out*raised, p.up+=m.up*raised;
    p.far*=1+(m.far-1)*raised;
    if (p.curl<.5f) p.curl=std::min(.6f,p.curl+m.curl);
    // (the palm not quite that way, nor the fingers)
    const Vec3 f=Normalize(p.fingers), side=Normalize(Cross(f,p.palm)+Vec3{0,1e-4f,0});
    p.palm=Normalize(p.palm)*std::cos(m.roll*deg)+side*std::sin(m.roll*deg);
    p.fingers=f*std::cos(m.bend*deg)+Normalize(p.palm)*std::sin(m.bend*deg);
    return p;
}

struct Actor {
    float yaw=0, pitch=0, toYaw=0, toPitch=0;  // the head's, and where he wants to look: degrees to the right of LOCAL's -Z, and up
    bool planted=false;                        // his chest stays while he looks aside
    Vec3 eyes;                                 // LOCAL, metres
    Joints joints[2];
    bool seen[2]{true,true};
    bool loses=false;                          // the left hand is lost every one or two seconds, for up to one
    float careless=1;
    Chance chance;
    Manner manner;

    explicit Actor(unsigned seed=1, bool loses=false) : loses(loses), chance(seed*7919+13), manner(performer::manner(chance,1)) {
        // (an arm at ease hangs, or it is bent and the hand hovers)
        for (auto& a:arm) {
            a.home=chance.in(.5f) ? ArmPose{} : ArmPose{7,-50,.66f,{-.2f,-.1f,-1},{-.7f,-.6f,0},.33f};
            a.now=a.home;
        }
    }
    double now() const { return time; }
    // Between his eyes, as his chest faces
    Man who() const {
        Man man=manner.man;
        const float a=chest*deg;
        man.body=frame({std::cos(a),0,std::sin(a)},{0,1,0},{-std::sin(a),0,std::cos(a)},stands);
        return man;
    }
    // Every movement is another one
    void vary() {
        const auto man=manner.man;
        const float tremor=manner.tremor;
        manner=performer::manner(chance,careless);
        manner.man=man, manner.tremor=tremor;
    }
    bool busy(int side) const { return !arm[side].keys.empty() && time<arm[side].began+arm[side].keys.back().at; }
    // From where the arm is, and home again after it unless it `stays`
    void make(int side, const Movement& m, bool stays=false) {
        vary();
        auto& a=arm[side];
        a.keys={{0,a.now}};
        for (size_t i=1;i<m.keys.size();++i) a.keys.push_back({m.keys[i].at*manner.tempo,as(m.keys[i].pose,manner)});
        if (!stays) a.keys.push_back({a.keys.back().at+.7f*manner.tempo,a.home});
        a.began=time;
        a.live=false;
    }
    void go(int side, const ArmPose& to, float seconds) {
        auto& a=arm[side];
        a.keys={{0,a.now},{seconds,to}};
        a.began=time;
        a.live=false;
    }
    void home(int side, float seconds=.6f) { go(side,arm[side].home,seconds); }
    // The arm comes after `to`, which may change all the time
    void follow(int side, const ArmPose& to) { arm[side].live=true, arm[side].keys.clear(), arm[side].to=to; }
    const ArmPose& pose(int side) const { return arm[side].now; }
    // Directions of LOCAL as a pose has them, and the pose that brings a joint of the hand (0 the palm, 1 the wrist, 10 the index finger's tip) to a place
    Vec3 body(int side, Vec3 way) const {
        const auto b=who().body;
        const float x=Dot(way,b.Row(0));
        return {side ? x : -x,way.y,Dot(way,b.Row(2))};
    }
    ArmPose reach(int side, const ArmPose& p, Vec3 place, int joint=1) const { return performer::reach(who(),side,p,place,joint); }
    // A place beside his eyes as tools/vr/hands.py names them, for the left hand: right, up, back
    ArmPose place(int side, Vec3 wrist, Vec3 fingers, Vec3 back, float curl) const {
        const auto b=who().body;
        const auto to=[&](Vec3 v) { return Vec3{-v.x,v.y,v.z}; };
        ArmPose p;
        p.fingers=to(fingers), p.palm=to(back)*-1, p.curl=curl;
        return reach(side,p,TransformPoint(side ? to(wrist) : wrist,b),1);
    }
    // Once a picture
    void update(double t) {
        const float dt=time>0 && t>time ? std::min(.1f,float(t-time)) : 0;
        time=t;
        const auto turn=[&](float& is, float to, float most) { is+=std::clamp((to-is)*(1-std::exp(-dt/.11f)),-most*dt,most*dt); };
        turn(yaw,toYaw,260), turn(pitch,toPitch,200);
        if (dt==0) chest=yaw;
        // The chest turns so far that the head is at ease on it.
        const float aside=yaw-chest;
        if (!planted) chest+=aside*(1-std::exp(-dt/(std::abs(aside)>40 ? .25f : .7f)));
        const float w=float(t+manner.man.tall*10);
        stands={.010f*std::sin(.9f*w),.003f*std::sin(1.7f*w),.007f*std::sin(1.1f*w)};
        const float a=(yaw+1.f*std::sin(.7f*w))*deg, e=(pitch+.8f*std::sin(1.3f*w))*deg;
        looks={a,e};
        const Vec3 ahead{std::sin(a),0,-std::cos(a)}, up=ahead*-std::sin(e)+Vec3{0,std::cos(e),0}, back=ahead*-std::cos(e)-Vec3{0,std::sin(e),0};
        // (the head turns on the neck)
        eyes=stands+Vec3{0,-.10f,0}-ahead*.085f+up*.10f-back*.085f;
        const auto man=who();
        for (int i:{0,1}) {
            auto& r=arm[i];
            if (r.live) r.now=mix(r.now,r.to,1-std::exp(-dt/.08f));
            else if (!r.keys.empty()) r.now=performer::at(r.keys,float(t-r.began));
            joints[i]=performer::joints(man,r.now,i);
            const float f=w*6.2831853f, k=.0011f*manner.tremor;
            const Vec3 shakes{k*std::sin(8.7f*f+i)+2*k*std::sin(1.1f*f),k*std::sin(9.6f*f+2*i)+2.5f*k*std::sin(.7f*f+i),k*std::sin(7.9f*f)+2*k*std::sin(.9f*f)};
            for (auto& p:joints[i].p) p=p+shakes;
        }
        if (loses) {
            if (t>=next) gone=t+chance(.3f,1.f), next=gone+chance(1,2.5f);
            seen[0]=t>=gone;
        }
    }
    // The head as the runtime would give it: radians to the right and up
    std::pair<float,float> look() const { return looks; }

private:
    struct Arm { ArmPose now, home, to; std::vector<Key> keys; double began=0; bool live=false; } arm[2];
    std::pair<float,float> looks{};
    float chest=0;
    Vec3 stands;
    double time=0, next=0, gone=0;
};
// The one who plays instead of a player (FSW_DEV_XR_PUPIL), or null
inline Actor* actor=nullptr;
}
