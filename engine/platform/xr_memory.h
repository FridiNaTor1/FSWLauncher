#pragma once
#include "platform/xr_input.h"

namespace fsw::xr {
// The cameras of a headset lose a hand again and again: close to the face, behind the other hand, at the edge of their view, for some
// pictures or for seconds. A short hole doesn't show, the hand stays as it was. After that it isn't `valid`, but still `there`: what it
// holds stays with it (xr_equipment.h), an empty one sinks to the player's side. A hand that is back glides to its place.
// Where the runtime says where such a hand is (Hand::wide) it goes there after the hole; what it does stays as it was seen last.
class HandMemory {
public:
    static constexpr float hole=.15f;
    // Once a picture. `holds`: something is in this hand. `touched`: the other hand's finger works on it. That finger hides this hand again and again, and
    // a place that is only guessed would move the thing away under it.
    void update(Hand& h, int side, const Mat4& head, double time, bool holds, bool touched=false) {
        const float dt=at<0 || time<=at ? 0.f : std::min(.1f,float(time-at));
        at=time;
        if (h.valid) see(h,dt);
        else if (last.valid || h.wide) keep(h,side,head,dt,holds,touched ? 1.5f : hole);
    }

private:
    Hand last;               // as it was seen last
    Vec3 shown[26], off[26]; // the joints of the picture before; how far the hand was from there when it came back
    Vec3 from[26];           // where it began to sink
    float unseen=0, sunk=0, glide=0;
    bool wide=false;
    double at=-1;

    void see(Hand& h, float dt) {
        const bool again=last.valid && last.tracked==h.tracked;
        if (again) {
            // (after a hole, over the whole of it)
            const float time=dt+unseen;
            const auto speed=time>0 ? (h.grip.Translation()-last.grip.Translation())*(1/time) : last.speed;
            h.speed=last.speed+(speed-last.speed)*(1-std::exp(-time/.05f));
        }
        h.since=again && h.shape==last.shape ? last.since+dt : 0;
        // (what it closes round it doesn't let go because it has been open before)
        const bool closed=h.shape==Shape::Fist || h.shape==Shape::Pinch;
        h.open=!again || closed ? 0 : h.tracked && h.reach>1.5f ? std::min(.5f,last.open+(h.guessed ? .4f : 1.f)*dt) : std::max(0.f,last.open-2*dt);
        h.last=h.grip.Translation(), h.point=h.tip;
        last=h;
        if (h.tracked) {
            if (again && unseen>0) {
                for (int i=0;i<26;++i) off[i]=shown[i]-h.joints[i];
                glide=1;
            }
            glide=again ? glide*std::exp(-dt/.04f) : 0;
            if (glide>.01f) {
                for (int i=0;i<26;++i) h.joints[i]=h.joints[i]+off[i]*glide;
                h.tip=h.joints[10];
                h.grip=scene::PoseMatrix({},h.joints[1]);
                h.aim=Mul(h.aim,scene::PoseMatrix({},off[10]*glide));
                h.behind=glide*std::sqrt(Dot(off[1],off[1]));
            }
            std::copy_n(h.joints,26,shown);
        }
        unseen=sunk=0;
        wide=false;
    }
    void keep(Hand& h, int side, const Mat4& head, float dt, bool holds, float still) {
        unseen=std::max(1e-4f,unseen+dt);
        Hand now=h;
        if (now.wide && !(last.valid && last.tracked)) {
            // (not seen yet)
            last=now;
            last.valid=true;
            last.shape=Shape::Rest;
            last.last=now.joints[1], last.point=now.joints[10];
            unseen=std::max(unseen,1.01f*hole);
            std::copy_n(now.joints,26,shown);
        }
        now.wide&=unseen>still;
        h=last;
        if (now.wide) {
            if (!wide) {
                for (int i=0;i<26;++i) off[i]=shown[i]-now.joints[i];
                glide=1;
            }
            glide*=std::exp(-dt/.1f);
            for (int i=0;i<26;++i) shown[i]=now.joints[i]+off[i]*glide;
            h.aim=Mul(now.aim,scene::PoseMatrix({},off[10]*glide));
            sunk=0;
        }
        wide=h.wide=now.wide;
        if (h.tracked) std::copy_n(shown,26,h.joints), h.tip=shown[10], h.grip=scene::PoseMatrix({},shown[1]);
        h.unseen=unseen;
        if (unseen<=hole) {
            // (lost again while it glides, it is still on its way)
            if (h.tracked) h.behind=std::sqrt(Dot(shown[1]-h.last,shown[1]-h.last));
            return;
        }
        h.valid=h.press=h.squeeze=h.pointing=h.menu=false;
        h.way={};
        // (nobody knows what it does now; how long it is open counts anew when it is back)
        h.open=last.open=0;
        if (holds || wide) return;
        if (sunk==0) std::copy_n(shown,26,from);
        if (unseen>.5f) sunk=std::min(1.f,sunk+dt/.6f);
        if (!h.tracked) {
            if (sunk>=1) h=Hand(), last=Hand();
            return;
        }
        if (sunk>0) hang(h,side,head);
    }
    // To where the arm of a player without a tracked hand hangs (game/avatar.h): the fingers down, the thumb ahead.
    void hang(Hand& h, int side, const Mat4& head) {
        const auto axes=[](Vec3 fingers, Vec3 edge, Vec3 wrist) {
            const auto n=Normalize(Cross(fingers,edge));
            return frame(fingers,Cross(n,fingers),n,wrist);
        };
        const auto& j=from;
        const auto body=yawFrame(head);
        const float out=side ? 1.f : -1.f;
        const auto wrist=fit.upper>0 ? Vec3{out*std::abs(fit.shoulder.x),fit.shoulder.y-fit.upper-fit.lower,fit.shoulder.z} : Vec3{out*.2f,-.75f,.04f};
        const auto was=axes(Normalize(j[12]-j[1]),j[7]-j[22],j[1]), rest=axes({0,-1,0},body.Row(2)*-1,TransformPoint(wrist,body));
        const float t=sunk*sunk*(3-2*sunk);
        Mat4 inv;
        if (!Inverse(was,&inv)) return;
        const auto move=Mul(inv,scene::PoseMatrix(scene::Interpolate(scene::QuatFromMatrix(was),scene::QuatFromMatrix(rest),t),
                                                  was.Translation()*(1-t)+rest.Translation()*t));
        for (int i=0;i<26;++i) h.joints[i]=shown[i]=TransformPoint(j[i],move);
        h.tip=h.joints[10];
        h.grip=scene::PoseMatrix({},h.joints[1]);
        h.aim=Mul(h.aim,move);
    }
};
}
