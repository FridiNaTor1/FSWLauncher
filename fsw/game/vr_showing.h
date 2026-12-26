#pragma once
// What the instructor's hands do with a thing while he shows how it is taken and used, by the second. Where the thing is and how his hands lie on it is
// what the player sees of his own hands (vr_grip.h).
#include "game/vr_grip.h"
#include "platform/xr_performer.h"
#include "platform/xr_reload.h"
#include <optional>

namespace fsw::game::instructor {
using scene::Mat4;
using scene::Vec3;
namespace act=xr::performer;

enum class Deed {
    None,
    Optics,   // the binoculars from the chest to the eyes
    Map,      // the GPS from the left hip before the eyes
    Talk,     // the radio's handset at the left ear
    Raise,    // the rifle comes to the shoulder
    Shoot,    // ... and is fired
    Press,    // a key of the display at the left wrist
    Recon,    // the GPS before the eyes, and the right index finger presses a key on it
    Reload,   // the left hand brings a new magazine from the pouch into the rifle
};

// The man: where his head is, where the things hang on him, and how his hands lie when they do nothing
struct Wears {
    Mat4 head;               // right, up, back; between his eyes
    Mat4 chest, hip;         // the binoculars, the GPS
    Vec3 hook, strap;        // the handset on his back, and where its cord goes over the shoulder
    Mat4 rest[2];            // his gloves
    const grip::Rifle* rifle=nullptr;
    Mat4 vest;               // right, up, back: the pouch hangs in it as the player's does in xr::beltFrame
    float ground=0;
};
// One moment of it
struct Holds {
    grip::Hand hand[2];
    std::optional<Mat4> optics, map, handset, gun;
    float works=0;           // his face: 0 to the player, 1 to `looks`
    Vec3 looks;
    float cheek=0;           // on the rifle's stock
    float pull=0, bolt=0;    // the rifle's trigger, and its bolt: 0..1, back
    bool loaded=true, round=true;                // a magazine is in it, and there is something in that
    std::optional<Mat4> pouch, brings, dropped;  // one that hangs at his belt, the one in his hand, the old one
    float lies=0;            // so much of the old one is there to be seen
};

inline Mat4 inverse(const Mat4& m) { Mat4 to; Inverse(m,&to); return to; }
// From one pose to another: both only turn and move. (A left hand's glove is a mirror: its first axis goes the other way meanwhile.)
inline Mat4 between(Mat4 a,Mat4 b,float t) {
    const auto mirrored=[](const Mat4& m) { return Dot(Cross(m.Row(0),m.Row(1)),m.Row(2))<0; };
    const auto flip=[](Mat4& m) { for (int k=0;k<3;++k) m.m[0][k]*=-1; };
    const bool left=mirrored(a);
    if (left) flip(a);
    if (mirrored(b)) flip(b);
    const auto p=a.Translation(), q=b.Translation();
    auto m=scene::PoseMatrix(scene::Interpolate(scene::QuatFromMatrix(a),scene::QuatFromMatrix(b),t),p+(q-p)*t);
    if (left) flip(m);
    return m;
}
inline float part(float t,float from,float takes) { return act::evenly((t-from)/takes); }

// The hand of a side goes with a thing that is at `at`: round it so far, and it has it so far (its own fingers otherwise)
inline void lead(Holds& out,int side,const grip::Hold& grip,const Mat4& at,float weight,float shut) {
    auto& h=out.hand[side];
    h.bound=true;
    h.palm=Mul(grip.palm,at);
    h.weight=weight;
    for (int k=0;k<15;++k) h.ways[k]=grip::mixed(grip.open[k],grip.shut[k],shut);
}

// The left hand takes a thing from its place, has it for a while where it is used, and brings it back
struct Take {
    static constexpr float reach=.60f, shut=.16f, lift=.70f, stays=2.3f;
    static constexpr float has=reach+shut, there=has+lift, back=there+stays, home=back+lift, free=home+shut, length=free+.55f;
    // `over`: how far out its way bends between the two places
    static bool at(Holds& out,std::optional<Mat4>& thing,const grip::Hold& grip,const Wears& man,const Mat4& place,const Mat4& use,Vec3 over,float t) {
        if (t<=0 || t>=length) { thing=place; return false; }
        const auto mine=Mul(inverse(grip.palm),man.rest[0]);
        const auto bent=[&](Mat4 m,float s) {
            const Vec3 off=over*(4*s*(1-s));
            for (int k=0;k<3;++k) m.m[3][k]+=k==0 ? off.x : k==1 ? off.y : off.z;
            return m;
        };
        const bool held=t>=reach+.5f*shut && t<home+.5f*shut;
        float s;
        Mat4 goes;
        if (t<reach) s=part(t,0,reach), goes=bent(between(mine,place,s),s);
        else if (t<has) goes=place;
        else if (t<there) s=part(t,has,lift), goes=bent(between(place,use,s),s);
        else if (t<back) goes=use;
        else if (t<home) s=part(t,back,lift), goes=bent(between(use,place,s),s);
        else if (t<free) goes=place;
        else s=part(t,free,.55f), goes=bent(between(place,mine,s),s);
        const float near=std::min(part(t,.15f,.35f),1-part(t,free,.4f)), closed=std::min(std::clamp((t-reach)/shut,0.f,1.f),1-std::clamp((t-home)/shut,0.f,1.f));
        lead(out,0,grip,goes,near,closed);
        thing=held ? goes : place;
        return held;
    }
};

// A new magazine, by the steps of xr_reload.h, slower than one does it who knows how
struct Change {
    static constexpr float begins=.7f, pace=.55f, takes=.62f;
    static constexpr float length=begins+xr::reload::steps[std::size(xr::reload::steps)-1].at/pace+.8f;
    static float step(float t) { return (t-begins)*pace; }
    // The rifle stays at his shoulder, a little lower: so he sees what he does there.
    static Mat4 gun(const Mat4& head,float t);
    // His left arm. `off`: where his shoulder is beside that of `who`
    static act::ArmPose arm(const act::Man& who,Vec3 off,const Mat4& belt,const Mat4& gun,float t) {
        using namespace xr::reload;
        constexpr int last=int(std::size(steps))-1;
        const float s=std::clamp(step(t),0.f,steps[last].at);
        const auto pose=[&](const Step& at) {
            const auto& axes=at.belt ? belt : gun;
            const auto own=[&](Vec3 v) { v=TransformVector(v,axes); return Vec3{-Dot(v,who.body.Row(0)),Dot(v,who.body.Row(1)),Dot(v,who.body.Row(2))}; };
            act::ArmPose p;
            p.fingers=own(at.along), p.palm=own(at.back*-1), p.curl=at.curl;
            return act::reach(who,0,p,TransformPoint(at.palm,axes)-off,0);
        };
        int i=0;
        while (i+2<=last && steps[i+1].at<=s) ++i;
        return act::mix(pose(steps[i]),pose(steps[i+1]),act::evenly((s-steps[i].at)/(steps[i+1].at-steps[i].at)));
    }
};

inline float length(Deed deed) {
    switch (deed) {
    case Deed::Optics: case Deed::Map: case Deed::Recon: return Take::length;
    case Deed::Talk: return 4.2f;
    case Deed::Raise: return 4.2f;
    case Deed::Shoot: return 2.4f;
    case Deed::Press: return 2.9f;
    case Deed::Reload: return Change::length;
    default: return 0;
    }
}

// Where the GPS is read
inline Mat4 readAt(const Mat4& head) {
    const auto middle=TransformPoint({.02f,-.27f,-.40f},head);
    const auto z=Normalize(head.Translation()-middle+Vec3{0,.10f,0}), x=Normalize(Cross({0,1,0},z));
    return xr::frame(x,Cross(z,x),z,middle+Cross(z,x)*.13f);
}
// The handset at the left ear, as the player has it (vr_grip.cpp)
inline Mat4 atEar(const Mat4& head) {
    const auto towards=Normalize(Vec3{1,0,-.10f});
    auto up=Vec3{-.10f,.60f,.78f};
    up=Normalize(up-towards*Dot(up,towards));
    return Mul(xr::frame(Cross(up,towards),up,towards,Vec3{-.088f,-.030f,.088f}-up*.078f-towards*.030f),head);
}
// The rifle at his right shoulder, its sights before the eye, or `down` radians lower: round its butt
inline Mat4 shouldered(const Mat4& head,float down,float kick=0) {
    constexpr Vec3 place{.052f,-.150f,-.165f}, butt{0,.045f,.275f};
    const Vec3 right=head.Row(0), up=head.Row(1)*std::cos(down)-head.Row(2)*std::sin(down), back=head.Row(2)*std::cos(down)+head.Row(1)*std::sin(down);
    const Vec3 stays=TransformPoint(place+butt+Vec3{0,-.05f*std::min(1.f,down*2),0},head);
    return xr::frame(right,up,back,stays-up*butt.y-back*(butt.z-kick));
}

inline Mat4 Change::gun(const Mat4& head,float t) { return shouldered(head,.22f*std::min(part(step(t),.05f,.40f),1-part(step(t),1.45f,.35f))); }
// The old magazine, `since` seconds after it has left the rifle at `from`: it falls, turns, and lies on its side
inline Mat4 falls(const Mat4& from,float since,float ground) {
    constexpr Vec3 middle{0,-.035f,-.135f};
    constexpr float down=.6f, flat=.012f;
    const Vec3 was=TransformPoint(middle,from);
    const float high=std::max(0.f,was.y-ground-flat), whole=(std::sqrt(down*down+2*9.81f*high)-down)/9.81f, t=std::min(since,whole), a=-1.6f*t;
    const auto turned=Mul(scene::PoseMatrix({std::sin(a),0,0,std::cos(a)},{}),from);
    auto x=turned.Row(0), y=turned.Row(1);
    if (since>=whole) x={0,1,0}, y=Normalize(Vec3{y.x,0,y.z}+turned.Row(2)*1e-3f), y=Normalize(Vec3{y.x,0,y.z});
    const auto lies=xr::frame(x,y,Cross(x,y),{});
    return xr::frame(x,y,Cross(x,y),was-Vec3{0,down*t+.5f*9.81f*t*t,0}-TransformPoint(middle,lies));
}

inline Holds holds(Deed deed,const Wears& man,float t) {
    Holds out;
    const auto& head=man.head;
    const auto ahead=[&](float far,float up) { return TransformPoint({0,up,-far},head); };
    switch (deed) {
    case Deed::Optics: {
        const auto eyes=xr::frame(head.Row(0),head.Row(1),head.Row(2),TransformPoint({0,-.012f,-.115f},head));
        Take::at(out,out.optics,grip::hold(grip::Binoculars),man,man.chest,eyes,head.Row(2)*-.05f,t);
        const bool grabs=t<Take::has || t>Take::back+.3f;
        out.works=std::min(part(t,.1f,.3f),1-part(t,Take::home,.4f));
        out.looks=grabs ? man.chest.Translation()+head.Row(2)*-.25f : ahead(9,0);
        break;
    }
    case Deed::Map: case Deed::Recon: {
        const auto before=readAt(head);
        const bool held=Take::at(out,out.map,grip::hold(grip::Receiver,0),man,man.hip,before,head.Row(2)*-.06f-head.Row(0)*.05f,t);
        // (at the hip it is in its pocket)
        if (!held) out.map.reset();
        out.works=std::min(part(t,.1f,.3f),1-part(t,Take::home,.4f));
        out.looks=held ? before.Translation() : man.hip.Translation();
        break;
    }
    case Deed::Talk: {
        constexpr float comes=.62f, talks=2.6f, goes=comes+talks;
        const auto ear=atEar(head);
        const auto& grip=grip::hold(grip::Handset,0);
        const auto mine=Mul(inverse(grip.palm),man.rest[0]);
        const auto place=xr::frame(head.Row(0),head.Row(1),head.Row(2),man.hook);
        if (t>0 && t<length(deed)) {
            const float s=t<goes ? part(t,0,comes) : 1-part(t,goes+.10f,.6f);
            auto at=between(mine,ear,s);
            const Vec3 off=(head.Row(2)*-.10f-head.Row(0)*.08f)*(4*s*(1-s));
            at.m[3][0]+=off.x, at.m[3][1]+=off.y, at.m[3][2]+=off.z;
            lead(out,0,grip,at,s,std::min(std::clamp((t-comes+.10f)/.16f,0.f,1.f),1-std::clamp((t-goes)/.12f,0.f,1.f)));
        }
        // Over the shoulder into the hand, and back
        const float c=std::min(part(t,comes-.26f,.30f),1-part(t,goes+.04f,.34f));
        auto at=between(place,ear,c);
        const Vec3 over=(man.strap-(place.Translation()+ear.Translation())*.5f)*(4*c*(1-c));
        at.m[3][0]+=over.x, at.m[3][1]+=over.y, at.m[3][2]+=over.z;
        out.handset=at;
        out.works=.0f;
        break;
    }
    case Deed::Raise: case Deed::Shoot: {
        if (!man.rifle) break;
        constexpr float low=.85f;
        float up=1, pull=0, kick=0;
        if (deed==Deed::Raise) up=std::min(part(t,.35f,.55f),1-part(t,3.3f,.6f));
        else for (float at:{.55f,1.10f,1.65f}) {
            const float since=t-at;
            pull=std::max(pull,since<0 ? std::clamp(1+since/.12f,0.f,1.f) : std::clamp(1-(since-.08f)/.14f,0.f,1.f));
            if (since>=0 && since<.22f) kick=.016f*std::exp(-since*16)*std::min(1.f,since/.017f+.3f);
            if (since>=0) out.bolt=std::max(out.bolt,1-std::fabs(since/.035f-1));
        }
        out.pull=pull;
        const auto gun=shouldered(head,low*(1-up),kick);
        out.gun=gun;
        const auto& hold=*man.rifle;
        lead(out,1,hold.trigger[1],gun,1,1);
        for (int k=0;k<3;++k) out.hand[1].ways[3+k]=grip::mixed(out.hand[1].ways[3+k],hold.pull[1][k],act::evenly(pull));
        lead(out,0,hold.fore[0],gun,1,1);
        out.cheek=up;
        out.works=1;
        out.looks=ahead(9,-7*low*(1-up)*.35f);
        break;
    }
    case Deed::Reload: {
        if (!man.rifle) break;
        using namespace xr::reload;
        const float s=Change::step(t);
        const auto gun=Change::gun(head,t);
        const auto& hold=*man.rifle;
        const auto& well=xr::reload::guns[xr::reload::Carbine];
        out.gun=gun;
        lead(out,1,hold.trigger[1],gun,1,1);
        out.cheek=std::max(1-part(s,0,.3f),part(s,1.5f,.3f));
        out.works=1;
        out.looks=ahead(9,-7*.22f*std::min(part(s,.05f,.40f),1-part(s,1.45f,.35f)));
        // The bolt is back behind the empty one until the new one is in.
        out.bolt=s<kHome ? 1 : std::max(0.f,1-(s-kHome)/.03f);
        out.loaded=s<Change::takes || s>=kIn, out.round=s>=kIn;
        auto& left=out.hand[0];
        const auto& rest=man.rest[0];
        if (s<.16f || s>=1.58f) {
            const float on=std::max(1-part(s,0,.16f),part(s,1.58f,.20f));
            lead(out,0,hold.fore[0],gun,on,1);
            left.palm=between(rest,left.palm,on);
        }
        const auto upside=xr::frame(man.vest.Row(0)*-1,man.vest.Row(1)*-1,man.vest.Row(2),{});
        const auto hangs=xr::frame(upside.Row(0),upside.Row(1),upside.Row(2),TransformPoint(pouch(true),man.vest)-TransformVector({0,-.05f,-.135f},upside));
        if (s<Change::takes || s>=1.6f) out.pouch=hangs;
        if (!hold.brings) break;
        const auto& grip=hold.magazine[0];
        if (s>=.50f && s<Change::takes) {
            lead(out,0,grip,gun,part(s,.50f,.12f),part(s,.52f,.10f));
            left.palm=rest;
        } else if (s>=Change::takes && s<kIn) {
            // It turns in his hand on its way up; then it goes in, and the hand with it.
            const auto mine=Mul(inverse(grip.palm),rest);
            const auto below=[&](float share) { return Mul(scene::PoseMatrix({},well.down*(well.deep*share)),gun); };
            const float turns=part(s,Change::takes,.22f), goes=(s-1.10f)/(kIn-1.10f);
            auto at=between(hangs,mine,turns);
            if (goes>0) at=between(at,below(std::clamp((1-goes)/.45f,0.f,1.f)),act::evenly(goes/.55f));
            out.brings=at;
            lead(out,0,grip,at,1,1);
            if (turns<1) left.palm=rest;
        } else if (s>=kIn && s<kIn+.12f) {
            const float on=1-part(s,kIn,.12f);
            lead(out,0,grip,gun,on,1);
            left.palm=between(rest,left.palm,on);
        }
        if (s>=Change::takes) {
            out.dropped=falls(Change::gun(head,Change::begins+Change::takes/Change::pace),(s-Change::takes)/Change::pace,man.ground);
            out.lies=1-part(t,Change::length,.5f);
        }
        break;
    }
    default: break;
    }
    return out;
}
}
