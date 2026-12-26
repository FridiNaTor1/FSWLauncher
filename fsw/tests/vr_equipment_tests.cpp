#include "game/vr_gpsboot.h"
#include "platform/xr_equipment.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#x); return 1; } } while (0)

// The held GPS' start-up (game/vr_gpsboot.h): at its end exactly when the soldier's map comes, whatever the headset's rate and whenever the time
// that is left becomes known, always forwards, and away with the device
int startUp() {
    using fsw::game::gpsboot::Boot;
    Boot boot;
    double time=100;
    int openings=0;
    for (int rate:{72,90,120}) for (float takes:{.4f,1.5f,2.9f,6.f}) for (float tells:{0.f,.3f,1.2f}) {
        CHECK(!boot.running());
        const double start=time+=5;
        float at=0;
        int steps=0, beeps=0;
        for (;;time+=1./rate) {
            // (the game goes on 60 times a second)
            const float gone=std::floor(float(time-start)*60)/60, left=takes-gone;
            const bool map=left<=1e-4f;
            CHECK(boot.update(true,map,map || gone<std::min(tells,takes/2) ? -1 : left,time));
            CHECK(boot.at>=at && boot.at<=1 && (steps<2 || boot.at-at<.12f || map));
            beeps+=boot.fix();
            if (map) break;
            at=boot.at, ++steps;
        }
        CHECK(boot.shown && boot.reached>.94f && beeps==1 && !boot.fix() && boot.full==!openings);
        ++openings;
        while (time+=1./rate, boot.update(true,true,-1,time)) CHECK(boot.after<.35f);
        for (int i=0;i<5;++i) { time+=1./rate; CHECK(!boot.update(i<3,true,-1,time)); }
        // Put away half way, and taken again at once
        for (int i=0;i<rate/2;++i) { time+=1./rate; CHECK(boot.update(true,false,2,time)); }
        time+=1./rate;
        CHECK(boot.update(false,false,2,time) && boot.closed && !boot.fix());
        time+=1./rate;
        CHECK(boot.update(true,false,2,time) && !boot.closed && boot.at<.02f);
        CHECK(boot.update(false,false,2,time));
        while (time+=1./rate, boot.update(false,false,-1,time)) CHECK(boot.after<.35f);
    }
    boot.level();
    CHECK(boot.update(true,false,2,1) && boot.full);
    return 0;
}

int main() {
    if (startUp()) return 1;
    using namespace fsw::xr;
    for (int holder:{0,1}) for (bool tracked:{false,true}) {
        gpsHand=holder;
        Sample s;
        s.focused=true;
        s.hand[holder].valid=true;
        s.hand[holder].grip=fsw::scene::PoseMatrix({},{holder ? .175f : -.175f,-.295f,-.45f});
        auto& free=s.hand[1-holder];
        free.valid=true;
        free.tracked=tracked;
        Receiver r;
        // In front of the panel by `z`
        auto tick=[&](int part,bool grip=false,float angle=0.f,float z=.02f) {
            s.time+=1/60.;
            s.buttons=0;
            for (auto& v:s.sticks) v=0;
            auto p=r.parts[part];
            free.grip=Mul(fsw::scene::PoseMatrix({0,0,std::sin(angle/2),std::cos(angle/2)},{p.x,p.y,z}),receiverFrame(s));
            free.tip=free.grip.Translation();
            free.joints[7]=free.grip.Row(0)*.07f;
            free.shape=grip ? Shape::Pinch : Shape::Point;
            free.squeeze=grip;
            return r.update(s,true);
        };
        // A key wants a tip that comes from the front and stops on it: how often it is pressed on the way
        auto poke=[&](int part) {
            int pressed=0;
            for (int i=0;i<30;++i) if (tick(part,false,0,.07f-.005f*std::clamp(i-10,0,13))) pressed+=s.buttons==r.parts[part].key;
            return pressed;
        };
        for (int i=3;i<7;++i) {
            for (int k=0;k<20;++k) CHECK(tick(i) && !s.buttons);  // (one that is there at once was misread before)
            CHECK(poke(i)==1);
            CHECK(tick(i,false,0,.005f) && !s.buttons);
        }
        for (int i=0;i<4;++i) {
            poke(Receiver::rocker+i);
            for (int held=0;held<2;++held) {
                CHECK(tick(Receiver::rocker+i,false,0,.005f) && !s.buttons);
                CHECK(s.sticks[2]==(i==0 ? -1 : i==1 ? 1 : 0));
                CHECK(s.sticks[3]==(i==3 ? -1 : i==2 ? 1 : 0));
            }
            free.tip=TransformPoint({0,-.211f,.005f},receiverFrame(s));
            // (a jump is waited for, the finger may have been misread)
            for (int k=0;k<4;++k) s.time+=1/60., s.sticks[2]=s.sticks[3]=0, r.update(s,true);
            CHECK(r.contact==-1 && !s.sticks[2] && !s.sticks[3]);
        }
        for (int i=0;i<2;++i) {
            CHECK(tick(i,true) && s.sticks[2+i]==0);
            CHECK(tick(i,true,.6f) && s.sticks[2+i]<-.55f);
            CHECK(tick(i,true,-.6f) && s.sticks[2+i]>.55f);
            CHECK(tick(i) && s.sticks[2+i]==0);
        }
        CHECK(tick(2,true) && !s.buttons);
        CHECK(tick(2,true,-.4f) && s.buttons==kL1);
        CHECK(tick(2) && s.buttons==kL1);
        CHECK(tick(2,true) && tick(2,true,.4f) && !s.buttons);
        s.focused=false;
        CHECK(!r.update(s,true) && r.contact==-1 && !r.zoom);
    }
    for (bool seated:{false,true}) for (bool tracked:{false,true}) {
        Sample s;
        s.focused=true;
        auto& h=s.hand[0];
        h.valid=true;
        h.tracked=tracked;
        Binoculars b;
        const Vec3 belt=Binoculars::belt(s,seated)-Vec3{.068f,.021f,-.052f};
        // A tick, or as long as a hand has to be seen for it
        const auto tick=[&](Vec3 p,bool grab,int ticks=1) {
            h.squeeze=grab;
            h.shape=grab ? Shape::Fist : Shape::Spread;
            h.grip=fsw::scene::PoseMatrix({},p);
            h.joints[0]=p;
            for (int i=0;i<ticks;++i) {
                h.open=tracked && !grab ? h.open+1/60.f : 0;
                b.update(s,true,seated);
            }
        };
        const Vec3 eye{-.095f,-.045f,-.10f}, chest{-.15f,-.25f,-.36f};
        // From the eyes as an arm does it: a hand that is down from one picture to the next is one that the cameras have read wrongly
        const auto takeDown=[&](bool grab) { for (int i=1;i<=15;++i) tick(eye+(chest-eye)*(i/15.f),grab); };
        tick(belt,true);
        CHECK(!b.held);
        tick(eye,false,20);
        tick(eye,true);
        CHECK(!b.viewing && !b.held);
        tick(belt,false,20);
        tick(belt,true);
        CHECK(b.held!=tracked);  // (a hand has them once it comes away with them)
        tick(belt+Vec3{0,.08f,0},true);
        CHECK(b.held && !b.viewing && !b.hideModel(s));
        tick(chest,true);
        CHECK(b.held && !b.viewing && !b.hideModel(s));
        tick(eye,true);
        CHECK(b.viewing && b.mask);
        // The cameras lose the hand there, or read its fingers wrongly
        h.valid=false;
        h.unseen=3;
        b.update(s,true,seated);
        CHECK(b.viewing && b.held);
        h.valid=true;
        h.unseen=0;
        if (tracked) tick(eye,false,60);
        CHECK(b.viewing && b.held);
        takeDown(true);
        tick(chest,true,12);
        CHECK(!b.viewing && b.held && !b.hideModel(s));
        tick(belt,true);
        CHECK(b.held);  // (it may only pass there)
        tick(belt,true,7);
        CHECK(!b.held);
        tick(belt,true,20);
        CHECK(!b.held);
        tick(belt,false,20);
        tick(belt,true);
        tick(chest,true);
        tick(eye,true);
        CHECK(b.viewing);
        // Let go: a controller at once, a hand when it is seen open away from the face
        tick(eye,false);
        CHECK(b.held==tracked);
        takeDown(false);
        tick(chest,false,20);
        CHECK(!b.viewing && !b.held);
        tick(belt,false,20);
        tick(belt,true);
        tick(chest,true);
        tick(eye,true);
        s.focused=false;
        b.update(s,true,seated);
        CHECK(!b.viewing && !b.held);
    }
}
