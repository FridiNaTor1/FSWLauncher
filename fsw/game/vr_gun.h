#pragma once
// The rifles that a headset's player holds in his own hands: which of them are made for his eyes (tools/vr-equipment), where on them is what, and how their
// parts move. In the axes of all that hands hold (vr_grip.h): x to the right, y up, z towards him, from the root of the pistol grip, where the game's own
// model has its origin too. The other men keep the game's.
#include "game/vr_clicks.h"
#include "game/vr_prop.h"
#include "platform/xr_rifle.h"
#include <array>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace fsw::game::guns {
using scene::Vec3;
using scene::Mat4;
enum Part { Body, Bolt, Handle, Trigger, Selector, Magazine, Round, parts };  // (a machine gun: its cover is the handle, its belt the round)
struct Model {
    prop::Kind kind;
    Vec3 sight;      // the hole that one looks through; from there the line of sight goes straight ahead
    Vec3 muzzle;
    Vec3 port;       // where the brass comes out
    Vec3 pin;        // which the trigger turns about, and how far
    float pull;
    float travel;    // of the bolt
    float fore;      // where the other hand lies
    Vec3 middle;     // of the magazine, and how high that is above the ground when it lies on its side
    float lies;
    float back;      // a shot moves it so far, metres, and its muzzle up, radians
    float climbs;
    float box;       // on the training ground: so far behind the muzzle is the middle of what sends the beam
    bool belt=false; // a machine gun: rounds on a belt from the box, below a cover that turns about this
    Vec3 hinge{};
    float relief=.085f;  // (grip::Gun; farther where a cover goes on behind the hole)
};
inline const Model* of(uint32_t type) {
    static constexpr Model carbine{prop::Carbine,{0,.1684f,-.027f},{0,.1026f,-.579f},{.016f,.103f,-.128f},{0,.061f,-.058f},.17f,.068f,-.245f,{0,-.035f,-.135f},.012f,.007f,.012f,.116f};
    static constexpr Model launcher=[] { auto m=carbine; m.fore=-.33f, m.back=.0065f, m.climbs=.010f; return m; }();  // (heavier)
    static constexpr Model machineGun{prop::SupportGun,{0,.183f,.050f},{0,.156f,-.680f},{.019f,.106f,-.068f},{0,.062f,-.049f},.17f,0,-.265f,{0,0,-.125f},.027f,.0035f,.004f,.190f,true,{0,.143f,.092f},.096f};
    // (its telescope: one looks right through the tube)
    static constexpr Model marksman{prop::Marksman,{0,.154f,-.030f},{0,.089f,-.641f},{.016f,.099f,-.131f},{0,.060f,-.057f},.17f,.055f,-.30f,{0,.024f,-.143f},.0118f,.006f,.012f,.190f,false,{},.125f};
    switch (type) {
    case 0x44ee7983: return &carbine;     // M4
    case 0x2b2b4a49: return &launcher;    // and the M203
    case 0x3d5c0e39: return &machineGun;  // M249
    case 0xc6cf8dc3: return &marksman;    // the third team's
    // on the training ground
    case 0xe4e3865e: return &carbine;
    case 0x8dea7aba: return &launcher;
    case 0xab99537c: return &machineGun;
    default: return nullptr;
    }
}
// What else is on it: the grenade launcher, and what a rifle wears on the training ground: a box on its barrel, a block on its muzzle
struct Wears { bool launcher=false, trains=false; };
inline Wears wears(uint32_t type) {
    return {type==0x2b2b4a49 || type==0x8dea7aba,type==0xe4e3865e || type==0x8dea7aba || type==0xab99537c};
}
struct Moves {
    float trigger=0, bolt=0;  // 0..1: pulled, back
    bool loaded=true, round=true;  // a magazine is in it, and a cartridge on top of that
    float cover=0, feeds=0;        // 0..1: open; the belt is so far from its next step
};
inline std::array<Mat4,parts> place(const Model& m, const Moves& moves, const Mat4& gun) {
    std::array<Mat4,parts> at;
    at.fill(gun);
    if (moves.trigger>0) {
        const float half=-.5f*m.pull*std::min(moves.trigger,1.f);
        at[Trigger]=Mul(Mul(scene::PoseMatrix({},m.pin*-1),scene::PoseMatrix({std::sin(half),0,0,std::cos(half)},m.pin)),gun);
    }
    if (!moves.loaded) at[Magazine]=prop::gone;
    if (!moves.loaded || !moves.round) at[Round]=prop::gone;
    if (m.belt && moves.cover>0) {
        const float half=.55f*moves.cover;
        at[Handle]=Mul(Mul(scene::PoseMatrix({},m.hinge*-1),scene::PoseMatrix({std::sin(half),0,0,std::cos(half)},m.hinge)),gun);
    }
    if (m.belt && moves.loaded && moves.round && moves.feeds>0) at[Round]=Mul(scene::PoseMatrix({},{-.0079f*moves.feeds,-.0079f*moves.feeds,0}),gun);
    if (moves.bolt>0) at[Bolt]=Mul(scene::PoseMatrix({},{0,0,m.travel*moves.bolt}),gun);
    return at;
}
inline std::array<Mat4,2> trainer(const Model& m,const Mat4& gun) {
    // (a machine gun's sights are low over its barrel: there the box hangs at the right of that)
    const float half=m.belt ? -.96f : 0;
    return {Mul(scene::PoseMatrix({0,0,std::sin(half),std::cos(half)},{0,m.muzzle.y,m.muzzle.z+m.box}),gun),Mul(scene::PoseMatrix({},m.muzzle),gun)};
}
// What it wears, drawn with it
inline void dress(render::DisplayList& list,uint32_t type,const Model& m,const Mat4& gun,const scene::Scene& scene,int node,const prop::Wearer& other={}) {
    const auto has=wears(type);
    if (has.launcher) prop::draw(list,prop::Launcher,std::array<Mat4,3>{gun,gun,gun},scene,node,other);
    if (has.trains) prop::draw(list,prop::Trainer,trainer(m,gun),scene,node,other);
}
// The triangles that hands lie on
inline std::vector<Vec3> surface(uint32_t type) {
    std::vector<Vec3> all;
    const auto put=[&](prop::Kind kind,std::initializer_list<int> some) {
        for (int part:some) for (const auto& c:prop::corners(kind,part)) all.push_back(c);
    };
    const auto* m=of(type);
    if (m) put(m->kind,{Body,Trigger});
    if (m && wears(type).launcher) put(prop::Launcher,{0,1,2});
    return all;
}
// A magazine alone, there
inline std::array<Mat4,parts> alone(const Mat4& at,bool round) {
    std::array<Mat4,parts> all;
    all.fill(prop::gone);
    all[Magazine]=at;
    if (round) all[Round]=at;
    return all;
}

// What becomes of the rifle in his hands from picture to picture: a shot sends the bolt back and the gun into the shoulder, an empty magazine falls to the
// ground and lies there for a while.
struct InHands {
    Moves moves;
    float kick=0, climbs=0;     // (grip::Gun)
    bool falls=false, spent=false;
    Mat4 fallen;                // in the level
    // `rounds`: that it has fired so far; `well`: the magazine's place in the level; `ground`: how high that is at his feet
    void update(const Model& model,double time,unsigned rounds,const xr::Magazine& m,const xr::Rounds& has,float trigger,const Mat4& well,float ground) {
        const float dt=before>=0 && time>before && time-before<.3 ? float(time-before) : 0;
        const bool fresh=dt<=0;
        before=time;
        moves.trigger=trigger;
        const bool shot=!fresh && rounds!=fired;
        fired=rounds;
        cycle=shot ? 0 : cycle+dt;
        // A critically damped spring: at its farthest after a 28th of a second
        constexpr float w=28, e=2.7183f;
        const auto spring=[&](float& at,float& speed,float push) {
            speed+=push*w*e;
            const float in=speed+w*at, fades=std::exp(-w*dt);
            at=(at+in*dt)*fades, speed=in*fades-w*at;
        };
        spring(kick,pushes,shot ? model.back : 0), spring(climbs,lifts,shot ? model.climbs : 0);
        if (std::abs(kick)<1e-5f && std::abs(climbs)<1e-5f && std::abs(pushes)<1e-3f) kick=climbs=pushes=lifts=0;
        // The bolt goes with every shot, stays back behind the last one, and slams home.
        const float to=m.open ? 1 : 0;
        bolt=to>bolt ? std::min(to,bolt+dt/.03f) : std::max(to,bolt-dt/.035f);
        moves.bolt=std::max(bolt,cycle<.07f ? 1-std::abs(cycle/.035f-1) : 0.f);
        using At=xr::Magazine::At;
        moves.loaded=m.at==At::Gun;
        // (a machine gun's cover is up until the new belt lies in it)
        const float up=m.at==At::Gun || (m.at==At::Seats && m.since>.12f) ? 0 : 1;
        moves.cover=up>moves.cover ? std::min(up,moves.cover+dt/.16f) : std::max(up,moves.cover-dt/.11f);
        moves.feeds=std::max(0.f,1-cycle/.05f);
        moves.round=!m.open && !(has.known() && has.clip<=1);
        // (what of it he feels, where controllers can)
        const int side=xr::Rifle::side();
        if (shot) xr::feel(side,.9f,.045f), xr::feel(1-side,.45f,.035f);
        if (!fresh) {
            if (m.seated!=seated) xr::feel(1-side,.8f,.03f), xr::feel(side,.3f,.03f);
            if (m.home!=home) xr::feel(side,.5f,.025f);
            if (m.clicked!=clicked) xr::feel(side,.25f,.015f);
            if (m.fell!=fell) clicks::play(clicks::Out), falls=true, spent=m.open, lies=0, fallen=well, drop=well.Row(1)*-.6f, turns=Normalize(well.Row(0)+well.Row(2)*.4f);
            if (m.seated!=seated) clicks::play(clicks::In);
            if (m.home!=home) clicks::play(clicks::Home);
            if (m.clicked!=clicked) clicks::play(clicks::Empty);
        }
        fell=m.fell, seated=m.seated, home=m.home, clicked=m.clicked;
        if (falls && (lies+=dt)>25) falls=false;
        if (falls && drop.y!=0) {
            drop.y-=9.81f*dt;
            const auto middle=TransformPoint(model.middle,fallen);
            auto next=middle+drop*dt;
            const float a=-3.2f*dt*.5f;
            const auto turned=Mul(fallen,scene::PoseMatrix({turns.x*std::sin(a),turns.y*std::sin(a),turns.z*std::sin(a),std::cos(a)},{}));
            fallen=turned;
            if (next.y<=ground+model.lies) {
                // (on its side)
                next.y=ground+model.lies, drop={};
                auto along=Vec3{turned.Row(1).x,0,turned.Row(1).z};
                along=Dot(along,along)>1e-4f ? Normalize(along) : Vec3{1,0,0};
                const Vec3 up{0,1,0}, back=Cross(up,along);
                for (int k=0;k<3;++k) fallen.m[0][k]=k==1 ? 1.f : 0.f, fallen.m[1][k]=k==0 ? along.x : k==1 ? along.y : along.z, fallen.m[2][k]=k==0 ? back.x : k==1 ? back.y : back.z;
            }
            const auto off=next-TransformPoint(model.middle,fallen);
            fallen.m[3][0]+=off.x, fallen.m[3][1]+=off.y, fallen.m[3][2]+=off.z;
        }
    }
private:
    double before=-1;
    unsigned fired=0;
    float cycle=1, bolt=0, pushes=0, lifts=0, lies=0;
    int fell=0, seated=0, home=0, clicked=0;
    Vec3 drop, turns;
};
inline InHands hands;
}
