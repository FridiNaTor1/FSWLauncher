#pragma once
#include "platform/xr_input.h"

namespace fsw::xr {
// Device axes in LOCAL space, from the middle of the map: right, up, towards the player. The palm that holds it is at the handle at its side,
// wherever the head looks, and it faces the eyes, leant back from there as a book is held. Its frame is also the basis of every fingertip hit test.
inline Mat4 receiverFrame(const Sample& s) {
    const auto palm=s.hand[gpsHand].grip.Translation(), way=s.head.Translation()-palm;
    // (from the palm to the eyes in the device's own axes)
    Vec3 to{gpsHand ? -.177f : .177f,.321f,0};
    to.z=std::sqrt(std::max(.03f,Dot(way,way)-to.x*to.x-to.y*to.y));
    const float tilt=std::asin(std::clamp(way.y/std::hypot(to.y,to.z),-1.f,1.f))-std::atan2(to.y,to.z)+.30f;
    const float c=std::cos(tilt), n=std::sin(tilt);
    const float turn=std::atan2(way.x,way.z)-std::atan2(to.x,to.z*c-to.y*n);
    const Vec3 x{std::cos(turn),0,-std::sin(turn)}, z{std::sin(turn)*c,n,std::cos(turn)*c};
    const auto y=Cross(z,x);
    return frame(x,y,z,palm+x*to.x+y*to.y+z*.045f);
}

struct Receiver {
    struct Part { float x,y,r; uint16_t key; const char16_t* label; };
    static constexpr Part parts[]={
        {-.074f,-.295f,.027f,0,u"X"}, {0,-.295f,.027f,0,u"Y"}, {.074f,-.295f,.027f,0,u"ZOOM"},
        {-.101f,-.357f,.0275f,kCross,u"PAGE"}, {-.040f,-.357f,.026f,kTriangle,u"HELP"},
        {.035f,-.357f,.0415f,kSquare,u"REQUEST RECON"}, {.105f,-.357f,.021f,kCircle,u"EXIT"},
        {-.024f,-.211f,.016f,0,nullptr}, {.024f,-.211f,.016f,0,nullptr},
        {0,-.187f,.016f,0,nullptr}, {0,-.235f,.016f,0,nullptr}
    };
    static constexpr int rocker=7, count=sizeof(parts)/sizeof(Part);
    static constexpr float wide=.137f, high=.0934f;  // half of the map on the screen
    int contact=-1;
    float start=0, angle=0;
    bool zoom=false, grabbed=false, consumed=false;
    // The map is a touch screen: a finger takes the spot under it along, a tap zooms in on it or out again.
    bool touched=false;
    double since=0;
    float off=0;   // how far it has been from where it came down
    Vec3 finger, down, came, late, moved, drag;  // (metres to the right and up; the game takes the last, CHUDGPS::Drag)
    Poke poke;     // (a key, a lobe and the map want one)
    double time=-1;
    // True while the free hand is working the panel. Never also send
    // the pinch as Page or the grip as Zoom.
    bool update(Sample& s,bool active) {
        if (!active || !s.focused || !s.hand[gpsHand].there()) { *this={}; return false; }
        auto& h=s.hand[1-gpsHand];
        const float dt=time<0 ? 0.f : std::clamp(float(s.time-time),0.f,.1f);
        time=s.time;
        const auto at=receiverFrame(s);
        poke.thing(at.Translation(),dt);
        Mat4 inv;
        if (!h.valid || !Inverse(at,&inv)) {
            contact=-1;
            grabbed=consumed=touched=false;
            poke.lost(dt);
            if (zoom) s.buttons|=kL1;
            return false;
        }
        auto tip=TransformPoint(h.tip,inv);
        const bool pokes=poke(tip,TransformPoint(h.settled().tip,inv),h.unseen,h.guessed,dt);
        if (poke.leapt && s.time-since<.12) touched=false;
        bool grip=h.tracked ? h.shape==Shape::Pinch : h.squeeze;
        auto axis=TransformVector(h.tracked ? h.joints[7]-h.joints[22] : h.grip.Row(0),inv);
        float roll=std::atan2(axis.y,axis.x);
        const auto under=[](Vec3 p,int held) {
            const auto on=[&](int i,float more) {
                const auto& part=parts[i];
                const float dx=p.x-part.x, dy=p.y-part.y;
                return p.z>-.07f && p.z<.022f+more && (i>=rocker ? std::hypot(dx,dy)<part.r+more : std::abs(dx)<part.r+more && std::abs(dy)<.018f+more);
            };
            if (held>=0 && on(held,.004f)) return held;
            for (int i=3;i<count;++i) if (on(i,0)) return i;
            return -1;
        };
        int knob=-1;
        for (int i=0;i<3;++i) if (tip.z>-.012f && tip.z<.052f && std::hypot(tip.x-parts[i].x,tip.y-parts[i].y)<parts[i].r) knob=i;
        if (grabbed) {
            auto part=parts[contact];
            if (!grip || std::hypot(tip.x-part.x,tip.y-part.y)>.073f || std::abs(tip.z)>.085f) {
                grabbed=false;
                contact=-1;
            } else {
                angle=std::clamp(std::remainder(roll-start,6.2831853f),-1.f,1.f);
                if (std::abs(angle)>.12f) {
                    // HandleAxes applies DeadzoneHelper on axis 2. Axis 4
                    // is a two-position switch with .55/.45 hysteresis.
                    if (contact==2) zoom=angle<0;
                    else s.sticks[2+contact]=-std::copysign(.58f+.42f*std::abs(angle),angle);
                }
            }
        } else {
            // (a finger goes from lobe to lobe without leaving them)
            const int was=poke.pressed, next=was>=rocker ? under(tip,-1) : -1;
            if (next>=rocker) poke.pressed=next;
            const int key=poke.key(pokes,tip,under);
            if (key>=0 && key<rocker && was<0) s.buttons|=parts[key].key;
            contact=key>=0 ? key : poke.still() ? knob : -1;
            if (contact>=rocker) {
                // The four lobes hold the same pan axes as the dials.
                int direction=contact-rocker;
                s.sticks[2+direction/2]=(direction==0 || direction==3) ? -1.f : 1.f;
            }
            if (contact>=0 && contact<3 && grip) {
                start=roll;
                angle=0;
                grabbed=true;
            }
        }
        // (while the finger isn't seen it stays where it was; the map comes along when it is back)
        const bool on=poke.blind>0 ? touched :
                      !grabbed && (touched || pokes) && std::abs(tip.x)<wide && std::abs(tip.y)<high &&
                      tip.z>(touched ? -.09f : -.03f) && tip.z<(touched ? .028f : .014f);
        if (on && !touched) since=s.time, off=0, moved={}, down=came=late=finger=tip;
        else if (poke.blind>0) since+=dt;
        else if (on) {
            off=std::max(off,std::hypot(tip.x-down.x,tip.y-down.y));
            if (off>.014f) {
                const Vec3 step{tip.x-finger.x,tip.y-finger.y,0};
                moved=moved+step, drag=drag+step;
            }
            finger=tip;
            if (s.time-since<.05) came=came+(tip-came)*.5f;
            if (tip.z<down.z+.004f) late=late+(tip-late)*(1-std::exp(-dt/.03f));
        } else if (touched && tip.z>0 && off<.04f && s.time-since<.6 && std::hypot(late.x-came.x,late.y-came.y)<.012f && std::hypot(tip.x-down.x,tip.y-down.y)<.05f) {
            // (a finger comes at a slant and goes some way through what isn't there: a tap leaves where it came)
            zoom=!zoom;
            drag=drag-moved;
            if (zoom) drag=drag-Vec3{came.x,came.y,0};
        }
        touched=on;
        if (zoom) s.buttons|=kL1;
        const bool near=tip.z>-.04f && tip.z<.085f && std::abs(tip.x)<.15f && tip.y<high+.03f && tip.y>-.417f;
        consumed=near || grabbed || touched || (consumed && grip);
        return consumed;
    }
};
inline Receiver receiver;

// One rule for them: the left hand takes them at the belt, and they stay with it although the cameras lose it or misread its fingers. At the
// eyes they belong to the head until the hand is seen away from the face. They go back when it brings them to the belt, when it was lost on its
// way there and has nothing in it when it is back, or when it is seen clearly open for a moment, away from the face. (A controller lets go with
// its grip.)
// With them at the eyes: has the hand taken them down? What the cameras make of one so near to them trembles, and now and then it is somewhere else at once
// for a moment, most of all when it is back after a hole: that isn't one that goes. One that goes is seen on its way, a step farther and another one. It has
// gone then, also when it ends where no camera sees it.
struct Leaving {
    // `at`: the palm before the head; `face`: how far it is from where it holds them there
    void start(Vec3 at,float face) { *this={}, was=at, from=face; }
    bool operator()(const Hand& hand,Vec3 at,float face,float dt) {
        leapt=std::max(0.f,leapt-dt);
        since+=dt;
        if (hand.valid && !hand.unseen) {
            back=std::max(0.f,back-dt);
            const auto way=at-was;
            if (const float far=std::sqrt(Dot(way,way)); far>.02f) {
                goes=since<.2f && last>0 && face>from && Dot(way,step)>.9f*far*last;
                if (goes) leapt=0;
                else if (hand.tracked && back<=0 && far>.10f && from<.27f) leapt=.45f;
                was=at, step=way, last=far, from=face, since=0;
            }
            away=leapt<=0 && face>.27f ? away+dt*(goes ? 4 : face<.31f || hand.guessed ? 1 : back>0 ? 1.6f : 4) : 0;
        } else if (goes && from>.27f) away+=4*dt;
        else if (from>.45f) away+=dt;
        // (the runtime makes out from the rest of the body that the arm is down)
        else if (hand.wide && face>.55f) away+=.5f*dt;
        else {
            if (away<=0) back=.4f;
            if (hand.unseen>.3f) away=0;
        }
        return away>=.48f;
    }

private:
    Vec3 was, step;         // where it was seen last, and how it came there
    float from=0, last=0;   // how far that was from the eyes; the step's length
    float since=0, leapt=0, back=0, away=0;  // seconds: since that step; for which a leap or a hole makes it doubtful; that it has been away
    bool goes=false;
};
struct Binoculars {
    bool held=false, viewing=false, lifted=false, mask=false, hung=false;
    float empty=0, home=0, loose=0;  // seconds that the hand has been without a grip; with them at the belt; with none after it
    bool passes=false;               // it may only pass them
    Reach reach;
    Pull pull;
    Way view;  // to the eyes
    Leaving down;   // from there
    Crossed arms;
    const char* event=nullptr;  // (what happened in this tick, for the log)

    // A hand has closed at them and may have them: that shows when it comes away
    bool taking() const { return pull.time>0; }
    // On the front of the vest, where they are drawn. Without a body they hang under the head, where one sees them well.
    static Vec3 belt(const Sample& s,bool seated) {
        if (worn.hung) return worn.optics.Translation()+s.head.Translation();
        return TransformPoint({-.045f,seated ? .24f : 0.f,-.365f},beltFrame(s));
    }
    // How far a hand is from them there: from where it would hold them, or with its palm on them
    static float fromBelt(const Sample& s,bool seated) {
        const auto held=centre(s,seated,true)-belt(s,seated), touch=palm(s)-belt(s,seated);
        const float way=std::sqrt(Dot(held,held));
        return worn.hung ? std::min(way,std::sqrt(Dot(touch,touch))) : way;
    }
    static Vec3 palm(const Sample& s) { return s.hand[0].tracked ? s.hand[0].joints[0] : s.hand[0].grip.Translation(); }
    static Vec3 centre(const Sample& s,bool seated,bool holding) {
        if (!holding) return belt(s,seated);
        return opticsIn(s.hand[0],s.head);
    }
    // From where the hand is when it holds them at the eyes, with a headset on: round the left of its front.
    static constexpr Vec3 kEyes{-.07f,-.03f,-.10f};
    static Vec3 eyes(const Sample& s) { return TransformPoint(kEyes,s.head); }
    static float fromEyes(const Sample& s,Vec3 hand) { return std::sqrt(Dot(hand-eyes(s),hand-eyes(s))); }
    // The display pose can reach the eyes one frame before the input tick
    // engages L1. Hide the prop and its hand together even on that frame.
    // On the way down both are there again while the view still opens.
    bool hideModel(const Sample& s) const { return viewing || (mask && (!held || magnification>2.5f)) || (held && s.hand[0].valid && fromEyes(s,palm(s))<.17f); }
    void update(const Sample& sample,bool active,bool seated,float dt=1.f/60) {
        auto s=sample;
        s.hand[0]=sample.hand[0].settled();
        const auto& left=s.hand[0];
        const bool had=held, up=viewing;
        if (!active || !s.focused || (held && !left.there())) {
            *this={};
            if (had) event="put away";
            return;
        }
        event=nullptr;
        const bool seen=left.valid && !left.unseen, grip=grips(left), folded=arms(s);
        const float d=fromBelt(s,seated), face=fromEyes(s,palm(s));
        // (on the vest the player's own chest is where the hand stops: a hand beside them is enough)
        // (Controls::update gives the GPS at the hip the hands that are nearer to it)
        const auto wrist=left.grip.Translation(), here=wrist-belt(s,seated), hip=wrist-pocket(s,seated);
        const bool mine=!worn.hung || held || Dot(here,here)<Dot(hip,hip);
        const bool near=seen && mine && d<(worn.hung ? held ? .15f : .20f : .122f);
        const Reach::Place vest{centre(s,seated,true),belt(s,seated),worn.hung ? .20f : .17f}, side{wrist,pocket(s,seated),.20f};
        if (folded) reach={};
        const auto body=beltFrame(s);
        const bool taken=reach(left,vest,body,dt,worn.hung ? &side : nullptr);
        Mat4 inv;
        if (!Inverse(s.head,&inv)) return;
        view(left,palm(s),[&](Vec3 p) { return TransformPoint(p,inv)-kEyes; },[](Vec3 v) { return std::sqrt(Dot(v,v)); },.17f,dt);
        if (held) {
            lifted|=seen && d>(worn.hung ? .23f : .21f);
            const auto at=TransformPoint(palm(s),inv);
            if (viewing) viewing=!down(left,at,face,dt);
            else {
                // Lost on the way there: it goes on and arrives.
                const float t=!left.valid && left.unseen<1.2f && face<.45f ? view.arrives(left,palm(s),eyes(s),.17f) : 0;
                lifted|=viewing=face<.17f || (t>0 && left.unseen>=t);
                down.start(at,face);
            }
            if (!left.valid) hung|=reach.there(left,vest);
            else if (grip) hung=false;
            loose=hung && seen && face>.27f ? loose+dt : 0;
            const bool open=left.tracked ? !viewing && (loose>.17f || (seen && left.open>.25f && face>.27f)) : left.valid && !left.squeeze;
            if (viewing!=up) event=!viewing ? "away from the eyes" : left.valid ? "at the eyes" : "at the eyes (the hand was lost on its way)";
            // (one that only passes the belt goes on)
            home=lifted && near && !viewing ? home+dt : 0;
            if (open || home>.1f || (!viewing && left.unseen>4)) {
                event=loose>.17f ? "back at the belt (the hand was lost there)" : open ? "let go" : left.valid ? "back at the belt" :
                      "back at the belt (the hand isn't seen any more)";
                held=viewing=lifted=hung=false;
                home=loose=0;
            }
        } else {
            // (they hang where a hand lies on the lap: one has them that has closed on them and comes away with them, up or ahead)
            const auto out=Normalize(Vec3{0,1,0}-body.Row(2));
            const bool closes=grip && near && empty>(left.tracked ? .17f : 0);
            // (one that is back from there may have come away already)
            if (taken || closes) {
                pull.close(taken && Dot(vest.from-vest.to,out)>.12f ? wrist-out*.1f : wrist,vest.to,out);
                passes=taken || d>.13f || std::sqrt(Dot(left.speed,left.speed))>.5f;
            }
            // (Has it stopped at them and closed there, they come along at once. An arm that hangs beside them, or was lost there, goes up for a sign as well:
            // then it has them when it brings them to the eyes)
            const bool up=pull.time>0;
            held=pull(left,wrist,vest.to,out,passes && face>.26f ? 9 : .05f,dt) || (closes && !left.tracked);
            if (up && passes && !left.valid && left.unseen<1.2f && face<.45f) {
                const float t=view.arrives(left,palm(s),eyes(s),.17f);
                held|=t>0 && left.unseen>=t;
            }
            if (held) event=taken ? "taken (the hand was lost at the belt)" : "taken", pull={};
        }
        // (closing, it may be lost for a moment)
        empty=folded ? 0 : seen ? grip ? 0 : empty+dt : left.unseen<1 ? empty : 0;
        mask=viewing || (mask && magnification>1);
    }
};
inline Binoculars binoculars;

// Since something was taken or put back
struct Handled {
    float since=9;
    void tick(bool now,float dt) { since=now ? 0 : std::min(9.f,since+dt); }
};
inline Handled handled;
// The left hand is about something that hangs on the player: it has it (`holds`), has just taken it or put it back, or is where it hangs. The display at its
// wrist stays away then. (One that is up already stays until something is taken.)
inline bool handsBusy(const Sample& s,bool seated,bool holds) {
    if (holds || calling>.25f || handled.since<.4f) return true;
    const auto h=s.hand[0].settled();
    if (!h.valid || s.watch) return false;
    const auto wrist=h.grip.Translation(), hip=wrist-pocket(s,seated), vest=opticsIn(h,s.head)-Binoculars::belt(s,seated);
    Mat4 inv;
    return Dot(hip,hip)<.22f*.22f || Dot(vest,vest)<.20f*.20f || (Inverse(s.head,&inv) && Ear::at(TransformPoint(wrist,inv),.03f));
}
// The sign for the menu of an app (Hand::menu) is Start. A hand that closes round something at the ear or on the chest makes it too. So it counts where it
// begins held up in front, with nothing in the hands, and not just after something was taken or put back.
struct PauseSign {
    bool was[2]{}, good[2]{};
    Crossed arms;
    bool operator()(const Sample& s,int mode,bool holds) {
        const auto body=yawFrame(s.head);
        const bool folded=arms(s);
        bool out=false;
        for (int i:{0,1}) {
            const auto& h=s.hand[i];
            const auto p=h.settled().grip.Translation()-s.head.Translation();
            const bool may=mode!=3 && !holds && !folded && handled.since>.5f && calling<=0;
            if (h.menu && !was[i]) good[i]=may && h.valid && Dot(p,body.Row(2))<-.17f && p.y>-.50f && p.y<.20f;
            was[i]=h.menu;
            good[i]&=h.menu && may;
            out|=good[i];
        }
        return out;
    }
};

}
