#pragma once
#include "platform/input_frame.h"
#include "render/stereo.h"
#include "scene/arm_ik.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace fsw::xr {
using namespace input;
using scene::Vec3;
using scene::Mat4;
enum class Shape { Rest, Point, Pinch, Fist, Blade, Spread, Down, Pair, V, Cup, Thumb, Scope };
struct Options {
    bool chase = false, seated = false, smooth = false, hands = false, controllers = false, classic = false;
};
inline Options options;
inline bool resting = false;  // a menu is in front and the game stands still: lower clocks will do
struct Hand {
    Shape shape = Shape::Rest;
    bool tracked = false;
    bool valid = false, pointing = false, squeeze = false;
    bool press = false;  // thumb and index finger together, or the trigger
    bool menu = false;   // a bare hand's sign for the menu of an app (the palm to the face, then a pinch): Start
    bool guessed = false;  // the cameras don't see all of its joints
    bool wide = false;     // they don't see it at all, and the runtime says where it is: only its place and joints count
    float reach = 0;     // from the palm to the fingertips, in palm widths: 0.7 for a fist, 1.3 at rest, 1.9 for a flat hand
    // From HandMemory (xr_memory.h), in seconds: not seen since (0: seen now), clearly open since, in this shape since. Metres a second.
    float unseen = 0, open = 0, since = 0;
    Vec3 speed, last, point;  // (last: where the wrist was seen last; an empty hand sinks from there. point: where its index fingertip was)
    float behind = 0;    // metres that it still has to glide to where it is seen
    // Known, although perhaps not seen now: what it holds goes on with it.
    bool there() const { return valid || unseen>0; }
    // From the palm to a fingertip, in palm widths, and how much farther the index finger's goes than the next two: 0 at ease, over .5 when it points alone
    float out(int fingertip) const {
        const auto to=joints[fingertip]-joints[0], across=joints[7]-joints[22];
        return std::sqrt(Dot(to,to)/std::max(.0009f,Dot(across,across)));
    }
    float indexOut() const { return out(10)-.5f*(out(15)+out(20)); }
    Mat4 grip, aim;
    Vec3 tip, joints[26];
    Vec3 from, way;      // the runtime's ray for menus (way 0: none)
    // The hand where it is seen, not where it is shown while it glides there.
    Hand settled() const {
        auto h=*this;
        if (behind<=0) return h;
        const auto off=last-grip.Translation();
        h.grip.m[3][0]+=off.x, h.grip.m[3][1]+=off.y, h.grip.m[3][2]+=off.z;
        for (auto& j:h.joints) j=j+off;
        h.tip=point;
        h.behind=0;
        return h;
    }
};
struct Sample {
    Mat4 head, reference;
    Hand hand[2];
    float sticks[4]{};
    uint16_t buttons = 0;
    bool focused = false;
    bool watch = false;  // the wrist's panel was up in the picture before
    bool busy = false;   // the left hand is about something that hangs on the player (handsBusy): the panel stays away
    double time = 0;
    int frame = 0;
};
// Wrist coordinates in metres. Buttons and touch volumes share the same face.
inline Sample displaySample;
// What a controller is to be felt like in that hand, until it has been: 0..1, and for so long
struct Pulse { float strength=0, seconds=0; };
inline Pulse pulses[2];
inline void feel(int hand, float strength, float seconds) {
    if (strength>pulses[hand].strength) pulses[hand]={strength,seconds};
}
inline int scopeHand=-1;
inline float magnification=1;
inline bool zoomLent=false;  // the game's camera zooms on for a lesson (Found, platform/xr_look.h), but not his eyes
// What his eyes have of the camera's zoom, once a picture: they go with it (.27 at a time), and back while it is lent
inline float ownZoom(float has,float camera) { return has+std::clamp((zoomLent ? 1 : camera)-has,-.3f,.3f); }
inline Mat4 readingPanel;
inline bool gpsOpen=false, indexButtons=false;
inline uint16_t stowButton=kR2;  // of the GPS that is hung back at the hip (a lesson may take BACK alone)
inline int radioHand = -1, gpsHand = 0;
// Something is chosen for a throw, or the place of the support: the game takes neither the map nor the handset then. So no hand takes them, and one that fetches the
// grenade from the belt or winds up beside his ear stays free for the throw.
inline bool loaded = false;
inline float calling = 0;  // a hand at the ear: this much of the way to the handset
// The keys of the display at the wrist: the five cells of the HUD's D-pad guide, whose middle one the original leaves
// empty, and round it what the guide has no cell for. Drawn by fsw/game/vr_wrist.cpp.
constexpr float kWristCell=.0385f, kWristPadY=-.0040f;
constexpr float kWristWide=.060f, kWristHigh=.0905f;  // from the middle to the outermost
constexpr float kWristClear=.006f;  // round the cross: a finger there means its cell
struct Tile { float x, y; uint16_t button; const char* label; int team=0; float w=kWristCell, h=kWristCell; };
constexpr Tile tiles[] = {{0,kWristPadY+kWristCell,kUp,"TL"},{0,kWristPadY-kWristCell,kDown,"G"},
    {-kWristCell,kWristPadY,kLeft,"AR"},{kWristCell,kWristPadY,kRight,"R"},{0,kWristPadY,kSquare,"AIM"},
    {-.0385f,.0750f,kTriangle,"ALPHA",1,.036f,.030f},{0,.0750f,kTriangle,"BRAVO",2,.036f,.030f},
    {.0385f,.0750f,kTriangle,"CHARLIE",3,.036f,.030f},
    // (OK: Cross with no cursor open, the one man fires. No sign of a hand means it then.)
    {-.0470f,-.0690f,kStart,"II",0,.022f,.0204f},{-.0418f,-.0430f,kR1,"ONE",0,.0325f,.027f},{.0418f,-.0430f,kCross,"OK",0,.0325f,.027f}};
// The view of one man (ONE): from one press of its key to the next, or until his team gets an order, the GPS opens or a film begins.
inline bool oneMan=false;
// The team in command has a mark (Marks, xr_orders.h): OK takes that away.
inline bool marked=false, wristClear=false;
inline bool charlie=false;
inline bool offered(int i) { return tiles[i].team!=3 || charlie; }
inline Tile tile(int i) {
    auto t=tiles[i];
    if (t.team && !charlie) t.x=t.team==1 ? -.029f : .029f, t.w=.055f;
    return t;
}
inline int currentTeam = 0;
inline Mat4 frame(Vec3 x, Vec3 y, Vec3 z, Vec3 p) {
    return {{{x.x,x.y,x.z,0},{y.x,y.y,y.z,0},{z.x,z.y,z.z,0},{p.x,p.y,p.z,1}}};
}
inline Mat4 yawFrame(Mat4 head) {
    return stereo::basis(head.Row(2) * -1, head.Translation());
}
// What the body that the player has (vr_body.h) wears, beside his head: the belt stays at his hips when he bends, crouches or looks about, and the
// binoculars lie on the front of his vest as it is drawn.
struct Worn {
    bool on=false, hung=false;
    Mat4 place;   // the belt: right, up, back; its middle from the head, in the room's axes
    Mat4 optics;  // the binoculars likewise, in their own axes: right, away from the chest, up along it
    static Mat4 beside(const Mat4& level,const Sample& s) {
        // (`reference` turns and moves only)
        const auto& to=s.reference;
        auto local=[&](Vec3 v) { return Vec3{Dot(v,to.Row(0)),Dot(v,to.Row(1)),Dot(v,to.Row(2))}; };
        return frame(local(level.Row(0)),local(level.Row(1)),local(level.Row(2)),local(level.Translation()-to.Translation())-s.head.Translation());
    }
    static Mat4 at(const Mat4& m,const Sample& s) { return frame(m.Row(0),m.Row(1),m.Row(2),m.Translation()+s.head.Translation()); }
    void put(const Mat4& belt,const Sample& s) { place=beside(belt,s); on=true; hung=false; }
    void hang(const Mat4& binoculars,const Sample& s) { optics=beside(binoculars,s); hung=true; }
};
inline Worn worn;
// Where the player's belt is: right, up, back from its middle. Without a body it hangs under the head.
inline Mat4 beltFrame(const Sample& s) {
    if (worn.on) return Worn::at(worn.place,s);
    return Mul(scene::PoseMatrix({},{0,-.61f,.07f}),yawFrame(s.head));
}
// The GPS hangs at the left hip.
inline Vec3 pocket(const Sample& s,bool seated) { return TransformPoint({-.22f,seated ? .21f : -.07f,-.13f},beltFrame(s)); }
// The middle of the binoculars, if this hand holds them.
inline Vec3 opticsIn(const Hand& h, const Mat4& head) { return h.grip.Translation()+head.Row(0)*.068f+head.Row(1)*.021f-head.Row(2)*.052f; }
// A hand that isn't seen, if it goes on as it was going when the cameras lost it: how close a point of it comes to a place, and the seconds until it is
// within `near` of that (0: it was never on its way there).
struct Going {
    float past=0, along=0, speed=0;
    Going(Vec3 way, Vec3 v) {
        speed=std::sqrt(Dot(v,v));
        along=speed>.16f ? std::max(0.f,Dot(way,v)/speed) : 0;
        const auto left=along>0 ? way-v*(along/speed) : way;
        past=std::sqrt(Dot(left,left));
    }
    // (`from`: the point where the hand is shown)
    Going(const Hand& h, Vec3 from, Vec3 to) : Going(to-from+h.grip.Translation()-h.last,h.speed) {}
    float arrives(float near) const { return along>0 && past<near ? std::clamp((along-near)/speed,.01f,.8f) : 0; }
};
// A hand on its way to something that hangs on the player, or there already. Who bends or looks round brings the thing to a hand that lies still, and who
// turns takes his hands along: neither reaches for anything. So only a hand counts that goes there in the room and seen from the thing.
struct Way {
    bool here=false;   // it has come there and hasn't left since
    Vec3 at, speed;    // of the hand as the cameras saw it last, in the thing's axes
    // Once a tick. `p`: the hand in the room; `in`: such a place in the thing's axes; `far`: how far one in them is from the thing; `near`: that is there
    template<class In, class Far> void operator()(const Hand& h, Vec3 p, In in, Far far, float near, float dt) {
        if (!h.there()) here=false, kept=0;
        gap+=dt;
        if (!h.valid || h.unseen>0) return;
        const auto q=in(p);
        speed=kept ? speed+((q-at)*(1/gap)-speed)*(1-std::exp(-gap/.05f)) : Vec3{};
        at=q;
        gap=0;
        const float d=far(q);
        if (d>near+.08f) here=false;
        else if (d<near) for (int i=0;i<kept;++i) here|=std::min(far(in(room[i])),far(seen[i]))-d>.08f;
        if (kept && (clock+=dt)<.1f) return;
        clock=0;
        for (int i=std::min(kept,kPast-1);i>0;--i) room[i]=room[i-1], seen[i]=seen[i-1];
        room[0]=p, seen[0]=q;
        kept=std::min(kept+1,kPast);
    }
    // One that isn't seen goes on as it was going: the seconds until it is there (0: it was never on its way). `from`, `to`: the hand and the thing.
    float arrives(const Hand& h, Vec3 from, Vec3 to, float near) const {
        const float a=Going(h,from,to).arrives(near), b=Going(at*-1,speed).arrives(near);
        return a>0 && b>0 ? std::max(a,b) : 0;
    }

private:
    static constexpr int kPast=10;
    Vec3 room[kPast], seen[kPast];  // where it was in the last second that it was seen, every tenth
    int kept=0;
    float clock=0, gap=0;
};
// Closed round something: a fist, or thumb and index finger that meet near the palm. (A click is a pinch with the index finger far out, and the thumb
// that lies along the index finger holds nothing either.)
inline bool grips(const Hand& h) {
    if (!h.tracked) return h.squeeze;
    const auto apart=h.joints[10]-h.joints[0], width=h.joints[7]-h.joints[22];
    return h.shape==Shape::Fist || (h.shape==Shape::Pinch && Dot(apart,apart)<1.3f*1.3f*Dot(width,width));
}
// The way out of its palm
inline Vec3 outOfPalm(const Hand& h, int side) {
    if (!h.tracked) return h.grip.Row(0)*(side ? -1.f : 1.f);
    return Normalize(Cross(h.joints[12]-h.joints[1],h.joints[22]-h.joints[7]))*(side ? 1.f : -1.f);
}
// Where a hand is, or was when it was seen last
inline Vec3 lastPlace(const Hand& h) { return h.wide || (h.valid && h.behind<=0) ? h.grip.Translation() : h.last; }
// The arms are crossed before the chest: each hand lies beyond the other one's wrist, its fingers going on that way. The left one takes nothing then.
struct Crossed {
    bool on=false;
    bool operator()(const Sample& s) {
        const auto &left=s.hand[0], &right=s.hand[1];
        if (!left.tracked || !right.tracked || !left.there() || !right.there()) return on=false;
        // (hands that aren't seen haven't left each other)
        if (!left.valid || !right.valid) return on;
        const auto apart=left.joints[1]-right.joints[1], low=left.joints[1]-s.head.Translation();
        const auto beyond=[](const Hand& h, Vec3 way) { return Dot(Normalize(h.joints[12]-h.joints[1]),way)>.02f; };
        return on=Dot(apart,apart)<.28f*.28f && low.y>-.60f && low.y<-.10f && beyond(left,apart) && beyond(right,apart*-1);
    }
};
// The cameras hardly see the belt and not the hip: a hand that went there with nothing in it when they lost it, and that is back closed before
// long, has closed on what hangs there.
struct Reach {
    struct Place { Vec3 from, to; float near=0; };  // (a point of the hand, and where that is when it takes the thing)
    Way way;
    bool gone=false;
    float back=0, aim=0, other=0;
    float stays=0;  // how long it has been there, seen or not, since it came
    // A hand that isn't seen was there when they lost it, or must be there by now.
    bool there(const Hand& h, const Place& at) const {
        const float t=way.arrives(h,at.from,at.to,at.near);
        return way.here || (t>0 && h.unseen>=t);
    }
    // `body`: what the thing hangs on, `rival`: what hangs beside it. The hand took what it went for and is back from.
    bool operator()(const Hand& h, const Place& at, const Mat4& body, float dt, const Place* rival=nullptr) {
        const auto length=[](Vec3 v) { return std::sqrt(Dot(v,v)); };
        const float apart=length(at.from-at.to);
        way(h,at.from,[&](Vec3 p) { return Vec3{Dot(p-at.to,body.Row(0)),Dot(p-at.to,body.Row(1)),Dot(p-at.to,body.Row(2))}; },length,at.near,dt);
        const bool here=h.there() && there(h,at);
        if (here) stays+=dt;
        else if (!gone) stays=0;
        if (!h.there() || h.unseen>2) gone=false;
        else if (!h.valid) {
            gone|=here && !grips(h);
            back=0;
            aim=Going(h,at.from,at.to).past;
            other=rival ? Going(h,rival->from,rival->to).past : 9;
        } else {
            const bool taken=gone && grips(h) && apart<.60f && (!rival || aim+apart<other+length(rival->from-rival->to));
            if (taken || (back+=dt)>.20f) gone=false;
            return taken;
        }
        return false;
    }
};
// The GPS hangs where an arm hangs too. A hand takes it that has closed on it and comes away with it within two seconds: `out`, up, or ahead of one who
// sits and has it beside his belly.
struct Pull {
    float time=0, loose=0;   // since it closed (0: it hasn't); since it has been seen without a grip
    float seen=0, least=0;   // how long it has been seen closed since, and has to be
    float room=0, beside=0;  // the least that it has been out since: in the room, and seen from the place
    float fastest=0;
    bool rested=false;       // it hung there anyway, as the arm does, and may go up for anything else
    void close(Vec3 p, Vec3 place, Vec3 out, bool rests=false, float lasts=0) { time=1e-3f, loose=0, room=Dot(p,out), beside=Dot(p-place,out), fastest=0, rested=rests, seen=0, least=lasts; }
    bool operator()(const Hand& h, Vec3 p, Vec3 place, Vec3 out, float away, float dt, Vec3 eyes={}, Vec3 palm={}) {
        if (time<=0) return false;
        loose=h.valid && !grips(h) ? loose+dt : 0;
        if ((time+=dt)>2 || loose>.2f || !h.there()) return time=0, false;
        if (!h.valid || loose>0) return false;
        seen+=dt;
        room=std::min(room,Dot(p,out)), beside=std::min(beside,Dot(p-place,out));
        const float speed=std::sqrt(Dot(h.speed,h.speed));
        fastest=std::max(fastest,speed);
        // (who straightens up or stands up moves the hand or the hip, not the one from the other)
        if (std::min(Dot(p,out)-room,Dot(p-place,out)-beside)<(rested ? .24f : away)) return false;
        if (seen<least) return false;
        // (what is read comes to rest below the chin, the palm to the eyes. The wrist is shown with the back of the hand, a fist goes on up)
        if (rested && eyes.y-p.y<.18f) return time=0, false;
        if (rested && (speed>.7f*fastest || Dot(palm,Normalize(eyes-p))<-.05f)) return false;
        time=0;
        return true;
    }
};
// The handset at the left ear. Hardly any camera sees a hand there, so one that went there and stays there takes it: after a moment that is longer than
// putting the headset right or a short scratch, while a ring fills (`calling`). One that is seen closed there takes it sooner.
struct Ear {
    float part=0;
    bool done=false;   // it has had it there, and hasn't been seen elsewhere since
    Way way;
    Vec3 own;          // how it went in the room when it was seen last, in the head's axes
    // How far a wrist is from where it is with the handset at the ear: the elbow down as with a telephone, or raised. And from where it is
    // when the hand is at the edge of the headset. In the head's own axes.
    static float off(Vec3 p, Vec3 a, Vec3 b) {
        const auto way=b-a, to=p-a;
        const auto d=to-way*std::clamp(Dot(to,way)/Dot(way,way),0.f,1.f);
        return std::sqrt(Dot(d,d));
    }
    static float ear(Vec3 p) { return off(p,{-.152f,-.138f,.041f},{-.18f,.08f,.01f}); }
    static float visor(Vec3 p) { return off(p,{-.15f,-.15f,-.10f},{-.13f,-.01f,-.12f}); }
    static bool at(Vec3 p, float more=0) { return ear(p)<.14f+more && ear(p)<visor(p); }
    // One that the cameras have lost goes on as it was going: the seconds until it is there (0: it goes elsewhere).
    static float arrives(Vec3 p, Vec3 speed) {
        const float v=std::sqrt(Dot(speed,speed)), most=std::min(.55f,.8f*v);
        if (v<.16f || at(p)) return 0;
        float close=9, aside=9, first=0;
        for (float way=0;way<most;way+=.01f) {
            const auto q=p+speed*(way/v);
            if (first==0 && at(q)) first=std::max(.01f,way/v);
            close=std::min(close,ear(q)), aside=std::min(aside,visor(q));
        }
        return close<aside+.03f ? first : 0;
    }
    // An arm goes in an arc about its elbow: up before the shoulder and past the headset's edge, and back to the ear only where nobody sees it.
    static bool curves(Vec3 p, Vec3 speed) {
        const float v=std::sqrt(Dot(speed,speed));
        return v>1 && speed.y>.35f*v && speed.z>.15f*v && p.x<-.05f && ear(p)<.36f && p.y<.06f;
    }
    // Once a tick. `may`: nothing speaks against it. `closes`: just now, as it was seen (a controller's grip says enough). True when it takes the handset.
    bool operator()(const Hand& h, const Mat4& head, bool may, bool closes, float dt) {
        Mat4 inv;
        if (!Inverse(head,&inv)) return false;
        float rate=0;  // (a second)
        way(h,h.grip.Translation(),[&](Vec3 p) { return TransformPoint(p,inv); },ear,.14f,dt);
        if (h.valid) {
            const bool here=at(TransformPoint(h.grip.Translation(),inv));
            if (!h.tracked) return may && here && closes;
            if (h.unseen<=0) own=TransformVector(h.speed,inv);
            if (!here) done=false;
            rate=here && way.here ? grips(h) ? 2 : -2 : -8;
        } else if (h.there() && h.unseen<4) {
            const float room=arrives(way.at,own), seen=arrives(way.at,way.speed), t=at(way.at) ? way.here ? .01f : 0 : room>0 && seen>0 ? std::max(room,seen) : 0;
            const auto is=TransformPoint(h.grip.Translation(),inv);
            const float beside=h.wide ? ear(is) : 0;
            // (it may as well have stopped at the headset's edge, unless the runtime sees where it is: that takes longer)
            const bool there=h.wide ? at(is) && ear(way.at)-beside>.08f : h.unseen<3 && curves(way.at,own) && curves(way.at,way.speed);
            rate=beside>.32f ? -8 : way.at.x<=-.08f && t>0 ? h.unseen<t ? -8 : beside>.22f ? 0 : grips(h) && h.since>.12f ? 2 : .45f : there ? h.wide && grips(h) && h.since>.12f ? 1 : .5f : -8;
        } else rate=-8;
        part=may && !done ? std::clamp(part+rate*dt,0.f,1.f) : 0;
        if (part<1) return false;
        part=0;
        return done=true;
    }
};
// Measured on the first visible skeleton. In headset yaw space so that
// controller hit tests can solve the same forearm before the next draw.
struct Fit { Vec3 shoulder; float upper=0,lower=0,most=1; };
inline Fit fit;
// A player who reaches out brings his shoulder along, and many have longer arms than the soldier: the drawn arm may be so much longer to be where
// the hand is.
constexpr float kReach=1.2f;
inline Vec3 elbowHint(Vec3 forward,Vec3 edge,const Mat4& basis,float side) {
    auto rest=TransformVector({side*.55f,-1,.35f},basis);
    // Turning the watch towards the eyes pulls the elbow out to the
    // side and straightens the wrist. Bias the pole towards that pose.
    auto watch=side<0 ? Dot(Normalize(Cross(forward,edge)),basis.Row(2)) : 0.f;
    float weight=std::clamp((watch-.35f)*1.45f,0.f,.94f);
    return rest*(1-weight)-Normalize(forward)*weight;
}
// Where the display at the left wrist would stand by the hand alone
inline Mat4 wristPlace(const Sample& s) {
    const auto& h = s.hand[0];
    // Left thumb edge down, knuckles towards the right when reading across the chest.
    Vec3 x = h.grip.Row(2)*-1, y = h.grip.Row(1)*-1;
    auto wrist = h.grip.Translation() - x*.065f;
    if (h.tracked) {
        wrist = h.joints[1];
        x = Normalize(h.joints[12]-wrist);
        y = Normalize(h.joints[22]-h.joints[7]);
    }
    const auto n = Normalize(Cross(x,y));
    Vec3 along=x;
    if (fit.upper>0) {
        auto axes=yawFrame(s.head);
        auto shoulder=TransformPoint(fit.shoulder,axes);
        const float longer=scene::ik::longer(shoulder,wrist,fit.upper+fit.lower,fit.most);
        auto arm=scene::ik::solve(shoulder,wrist,elbowHint(x,y,axes,-1),fit.upper*longer,fit.lower*longer);
        along=Normalize(arm.wrist-arm.elbow);
        wrist=arm.wrist;
    }
    // It stands above the back of the hand.
    auto centre=wrist-along*.040f;
    auto axis=Normalize(along*3+x);
    auto normal=Normalize(Cross(axis,y));
    if (Dot(normal,n)<.3f) axis=x, normal=n, centre=wrist;
    centre=centre+normal*(.072f+.09f*std::max(0.f,-Dot(normal,along)));
    // It is a picture in the air, which turns to the eyes.
    normal=Normalize(normal*.4f+Normalize(s.head.Translation()-centre)*.6f);
    axis=Normalize(axis-normal*Dot(axis,normal));
    // (a hand that is bent back tilts it: its rear edge keeps off the sleeve)
    return frame(axis,Cross(normal,axis),normal,centre);
}
// While a finger of the right hand is before it, it stands still in the room: the arm trembles, a finger that touches the panel hides the hand from the
// cameras, and what goes away from under a finger can't be pressed. It goes back to its arm when the finger does, or when that arm clearly goes elsewhere.
struct PanelHold {
    Mat4 at;
    Vec3 late;      // where its hand had it a tenth of a second ago: it doesn't stop before an arm that is still being raised
    float share=0;  // 1: it stands there, 0: at its hand
    bool on=false;
    static Mat4 between(const Mat4& a, const Mat4& b, float t) {
        const auto to=[&](int row) { return a.Row(row)*(1-t)+b.Row(row)*t; };
        const Vec3 z=Normalize(to(2)), x=Normalize(to(0)-z*Dot(to(0),z));
        return frame(x,Cross(z,x),z,a.Translation()*(1-t)+b.Translation()*t);
    }
    Mat4 shown(const Mat4& natural) const { return share<=0 ? natural : share>=1 ? at : between(natural,at,share*share*(3-2*share)); }
    // Once a picture. `up`: it was there in the one before
    void update(const Sample& s, bool up, float dt) {
        const auto& left=s.hand[0], &right=s.hand[1];
        if (!up || !left.there()) { on=false; share=std::max(0.f,share-dt/.15f); if (left.there()) late=wristPlace(s).Translation(); return; }
        const auto natural=wristPlace(s), now=shown(natural);
        late=late+(natural.Translation()-late)*(1-std::exp(-dt/.1f));
        if (!right.there()) { on=false; share=std::max(0.f,share-dt/.15f); return; }
        const auto lag=natural.Translation()-late;
        Mat4 inv;
        const Vec3 p=Inverse(now,&inv) ? TransformPoint(right.tip,inv) : Vec3{9,9,9};
        const bool near=std::abs(p.x)<.115f && std::abs(p.y)<.13f && p.z>-.07f && p.z<(on ? .16f : .13f);
        const bool seen=left.valid && left.unseen<=0 && !left.guessed;
        const auto off=[&](const Mat4& m) { const auto d=natural.Translation()-m.Translation(); return std::sqrt(Dot(d,d))+.2f*std::max(0.f,1-Dot(natural.Row(2),m.Row(2))); };
        if (!on && near && (!seen || off(now)<.02f) && Dot(lag,lag)<.025f*.025f) on=true, at=now, share=1;
        else if (on && (!near || (seen && off(at)>.10f))) on=false;
        if (!on) share=std::max(0.f,share-dt/.15f);
    }
};
inline PanelHold panelHold;
inline Mat4 wristFrame(const Sample& s) { return panelHold.shown(wristPlace(s)); }
inline bool wristVisible(const Sample& s) {
    const auto& h=s.hand[0];
    if (!s.focused || !h.there() || s.busy) return false;
    auto panel = wristFrame(s);
    if (!h.valid) {
        // The finger at its keys hides the hand from the cameras: the panel waits, also while that hand is lost for a moment as well.
        const auto& free=s.hand[1];
        const auto apart=free.tip-panel.Translation();
        return s.watch && (h.unseen<.5f || (h.unseen<2 && (free.valid || (free.there() && free.unseen<1.3f)) && Dot(apart,apart)<.25f*.25f));
    }
    // A finger that points ahead is about something else. (Across the chest it is a loose hand's.)
    if (h.tracked && h.shape==Shape::Point && Dot(Normalize(h.joints[10]-h.joints[7]),yawFrame(s.head).Row(2))<-.75f && (!s.watch || h.since>.15f))
        return false;
    auto dorsal=h.tracked ? Normalize(Cross(h.joints[12]-h.joints[1],h.joints[22]-h.joints[7])) : h.grip.Row(0)*-1;
    // (up, it stays up while the hand trembles)
    if (Dot(dorsal,Normalize(s.head.Translation()-h.grip.Translation()))<(s.watch ? .38f : .5f)) return false;
    auto v = s.head.Translation()-panel.Translation();
    return Dot(v,v)>.0256f && Dot(Normalize(v),panel.Row(2))>(s.watch ? .43f : .55f);
}
// The key under a fingertip, in the panel's axes. There is no glass: who presses goes on until the finger meets the arm. One that is `held` has
// a little more room, for a hand that trembles. Beside the cross its cells win, and outside, where nothing is beside it, a key has more room.
inline int tileUnder(Vec3 p,int held) {
    const auto rim=[](float v,float edge) { return std::abs(v)<edge+.005f ? std::clamp(v,.003f-edge,edge-.003f) : v; };
    p.x=rim(p.x,kWristWide), p.y=rim(p.y,kWristHigh);
    const auto on=[&](int i,float more) {
        const auto t=tile(i);
        return p.z>-.07f && p.z<.018f+more && std::abs(p.x-t.x)<t.w/2+more && std::abs(p.y-t.y)<t.h/2+more && offered(i);
    };
    if (held>=0 && on(held,.008f+.4f*std::max(0.f,-p.z))) return held;
    int cell=-1;
    float nearest=kWristClear;
    for (int i=0;i<5;++i) {
        const float off=std::max(std::abs(p.x-tiles[i].x),std::abs(p.y-tiles[i].y))-kWristCell/2;
        if (off<nearest && p.z>-.07f && p.z<.018f) cell=i, nearest=off;
    }
    if (cell>=0) return cell;
    for (int i=5;i<int(std::size(tiles));++i) if (on(i,0)) return i;
    return -1;
}
inline int tileAt(const Sample& s) {
    Mat4 inv;
    if (!wristVisible(s) || !s.hand[1].valid || !Inverse(wristFrame(s), &inv)) return -1;
    return tileUnder(TransformPoint(s.hand[1].tip, inv),-1);
}
// A fingertip before the face of a thing, in the thing's axes. It pokes if it comes from the front, more towards the thing than along it: not if it
// trembles there, passes by or comes through from behind. And the thing is held still: often a hand rests where it is lifted to.
struct Poke {
    Vec3 place, slow, quick, before, came;  // the thing and the tip a tenth of a second ago; the tip a little ago; a tick ago; when it was back
    float calm=-1, front=9, blind=0, gone=9, vague=0;  // seconds: held still; since the tip was in front; until it is where it is seen; unknown; `guessed`
    bool leapt=false;  // (somewhere else at once: it has been misread, now or before)
    bool hidden=false, anew=false;  // a tick ago nobody saw it; it is back
    bool back=false, begun=false;   // it is back from a hole; it was before the face not long before that,
    Vec3 from, at;                  // there, or where it was seen last; where it is back
    float away=0, hole=0;           // seconds that nobody has seen it, now and before it came back
    bool struck=false;              // it has poked meanwhile
    float holds=0;                  // so long such a press lasts at least
    float settles=.25f;             // so long the thing has to have been still
    Vec3 speed, last{9,9,9}, trail; // the tip's as it was seen last, metres a second; where that was; and a moment before
    float sight=0;                  // seconds that it has been seen without a hole
    Vec3 outside;                   // where it was seen last before the thing's face,
    float ago=9;                    // and seconds since then
    float lasts=0;                  // of a press that nobody has seen
    bool arrived=false;             // ... it has been decided
    float after=9;                  // seconds since a key was let go
    int aimed=-1, pressed=-1;
    // Once a tick, where the thing is, then the tip or `lost`
    void thing(Vec3 at,float dt) {
        if (calm<0) place=at;
        place=place+(at-place)*(1-std::exp(-dt/.1f));
        const auto lag=at-place;
        calm=calm>=0 && Dot(lag,lag)<.035f*.035f ? calm+dt : 0;
        after=pressed>=0 ? 0 : after+dt;
    }
    // (a key that is held outlasts a short hole)
    void lost(float dt) { gone+=dt, ago+=dt, away+=dt; sight=0; holds=std::max(0.f,holds-dt); struck=false; aimed=-1; if (gone>.35f) pressed=-1; }
    bool still() const { return calm>settles; }
    // `seen`: where the tip really is, while the hand glides there after a hole. `guessed`: the cameras don't see all of its joints; what they see is
    // believed sooner.
    bool operator()(Vec3 tip,Vec3 seen,float unseen,bool guessed,float dt) {
        const auto step=tip-before;
        const float most=.012f+1.5f*dt;
        leapt=gone>.4f || Dot(step,step)>most*most;
        if (leapt || (unseen<=0 && (hidden || gone>0) && !anew)) came=seen, anew=true;
        if (unseen<=0 && away>0) back=true, begun=ago<1.2f, from=begun ? outside : last, hole=away;
        away=unseen>0 ? away+dt : 0;
        holds=std::max(0.f,holds-dt);
        hidden=unseen>0;
        vague=guessed ? vague+dt : 0;
        blind=leapt ? (!guessed ? .04f : pressed<0 ? .12f : .2f) : hidden ? .08f : std::max(0.f,blind-dt);
        if (gone>.4f) slow=quick=tip, front=9;
        if (!hidden) arrived=false, lasts=0;
        ago+=dt;
        if (hidden) sight=0;
        else {
            // (where it really is, not where the hand still glides)
            if (!still()) sight=0;
            trail=sight<=0 ? seen : trail+(seen-trail)*(1-std::exp(-dt/.03f));
            sight+=dt;
            speed=(seen-trail)*(1/(.03f*(1-std::exp(-sight/.03f)))), last=seen;
            if (!still()) ago=9;
            else if (seen.z>.026f && sight>.04f && !guessed) outside=seen, ago=0;
        }
        if (blind<=0 && std::exchange(anew,false)) {
            // Its way began where it was first seen again: a hand that rises from the player's side and pokes at once has come half a metre meanwhile.
            const auto aside=[&](Vec3 from) { return std::hypot(tip.x-from.x,tip.y-from.y)>.10f; };
            if (aside(slow)) slow=quick=aside(came) ? tip : came;
            if (still() && came.z>.026f) front=0;
        }
        // It was before the face, and is back at it; or it came there while nobody saw it, and stays: it has poked meanwhile. (The thing has stood still
        // all the time. The hand still glides to where it is. One that is back before the face and goes on through it hasn't, nor one that sweeps past.)
        struck=false;
        if (back && !guessed && sight>.045f) {
            const auto went=seen-from;
            struck=calm>hole+settles && came.z<.030f && seen.z>-.05f && seen.z<.014f && std::hypot(speed.x,speed.y)<.35f &&
                   (begun ? went.z<-.03f && std::hypot(went.x,went.y)<.10f : hole>.25f && Dot(went,went)>.05f*.05f && Dot(speed,speed)<.2f*.2f);
            if (struck || sight>.2f) back=false;
            at=seen;
        }
        if (blind<=0) slow=slow+(tip-slow)*(1-std::exp(-dt/.1f)), quick=quick+(tip-quick)*(1-std::exp(-dt/.03f));
        gone=0;
        before=tip;
        if (blind<=0) front=tip.z>.026f ? 0 : front+dt;
        // (what comes to the finger isn't poked)
        if (!still()) slow=quick=tip, front=9;
        // (a slow one goes deeper before it counts)
        const auto way=tip-slow;
        return still() && blind<=0 && front<.25f && way.z<(tip.z>-.004f ? -.014f : -.008f) && std::hypot(way.x,way.y)<.006f-1.2f*way.z;
    }
    // A key is pressed where the finger stops or turns back, not where the hand goes on through the thing. `under`: the key at the tip, with a
    // little more room for the one that it is given.
    template<class Under> int key(bool pokes,Vec3 tip,Under under) {
        if (pressed>=0) {
            // (nor does a finger let go that has only been misread)
            const bool misread=vague>0 && vague<.35f && tip.z<.045f;
            if (blind<=0 && holds<=0 && !misread && under(tip,pressed)!=pressed) pressed=-1;
        }
        else if (struck && (pressed=under(at,-1))>=0) holds=.12f, aimed=-1, front=ago=9;
        else if (aimed>=0 && blind<=0) {
            if (tip.z<-.07f || std::hypot(tip.x-down.x,tip.y-down.y)>.05f) aimed=-1;
            else if (tip.z>.026f || tip.z-quick.z>-.0045f) pressed=std::exchange(aimed,-1), front=ago=9;
        } else if (pokes && (aimed=under(tip,-1))>=0) down=tip;
        return pressed;
    }
    // One that the cameras lose on its way to a key, close before it, goes on as it was going and presses that. Every tick that it isn't seen, for `unseen`
    // seconds now. (Before the face, and with one hand over the other, that is where they lose a hand. But one that has just pressed is on its way back,
    // and that leads down past the other keys.)
    template<class Under> int unseenKey(float unseen,float dt,Under under) {
        if (lasts>0) {
            if ((lasts-=dt)<=0) pressed=-1;
            return pressed;
        }
        if (pressed>=0 || arrived || after<.8f || !still() || ago>.3f || last.z>.055f || speed.z>-.14f) return pressed;
        const float there=std::max(0.f,last.z)/-speed.z;
        if (unseen<there || std::hypot(speed.x,speed.y)>-1.1f*speed.z) return pressed;
        arrived=true;
        if (there<.32f && (pressed=under({last.x+speed.x*there,last.y+speed.y*there,0},-1))>=0) lasts=.12f, aimed=-1, front=ago=9;
        return pressed;
    }
private:
    Vec3 down;
};
inline uint8_t stick(float x) { return uint8_t(std::clamp(std::lround(128 + x*128),0L,255L)); }
inline void axes(PadState& pad, const float* v) {
    if (v[0]) pad.lx = stick(v[0]);
    if (v[1]) pad.ly = stick(-v[1]);
    if (v[2]) pad.rx = stick(v[2]);
    if (v[3]) pad.ry = stick(-v[3]);
}
inline int wristKey=-1;   // the key at the wrist that is pressed
inline int wristNear=-1;  // the one that a finger is before
struct Controls {
    int contact = -1;
    Poke finger;
    float switchTime=0, slack=0, stowed=0;
    bool lifted=false;
    float empty[2]{1,1};  // seconds that a hand has been seen without a grip
    float looked=9;       // ... since he looked at his left hip
    bool blocked = false, clears = false;
    Reach reach[2];
    Pull pull[2];
    Ear ear[2];
    Crossed arms;
    const char *gps=nullptr, *radio=nullptr;  // (what happened to them in this tick, for the log)
    const char* missed=nullptr;               // (the key at the wrist that a finger came close to, `short_` metres before it, and didn't press)
    float short_=0, close=9;
    int closest=-1;
    bool rightClick = false, bothClicks = false;
    void update(const Sample& s, PadState& pad, int mode, bool seated, float dt=1.f/60) {
        gps=radio=nullptr;
        calling=0;
        if (!s.focused) { *this = {}; blocked = true; return; }
        if (blocked) {
            if (!s.buttons && !s.hand[0].squeeze && !s.hand[1].squeeze && tileAt(s) < 0) blocked = false;
            return;
        }
        auto buttons = s.buttons;
        // The right stick's click (FACE) counts when it is let go, so that the clicks of both sticks (Pause) give no order.
        if ((buttons & (kL3|kR3)) == (kL3|kR3)) {
            buttons = (buttons & ~(kL3|kR3)) | kStart;
            rightClick = false;
            bothClicks = true;
        } else if (buttons & kR3) {
            buttons &= ~kR3;
            rightClick = !bothClicks;
        } else {
            if (rightClick) buttons |= kR3;
            rightClick = bothClicks = false;
        }
        const bool map=mode==3;
        // (after a stow the soldier takes a moment)
        stowed=map ? std::max(0.f,stowed-dt) : 0;
        if (!map) lifted=false;
        int hit = -1;
        wristNear=-1;
        missed=nullptr;
        if (map || !wristVisible(s)) finger={}, close=9;
        else {
            finger.settles=.10f;  // (it stands still for the finger: PanelHold)
            const auto face=wristFrame(s);
            Mat4 inv;
            finger.thing(face.Translation(),dt);
            if (s.hand[1].valid && Inverse(face,&inv)) {
                const auto tip=TransformPoint(s.hand[1].tip,inv), seen=TransformPoint(s.hand[1].settled().tip,inv);
                if (tip.z<.05f && tip.z>-.03f) wristNear=tileUnder({tip.x,tip.y,0},wristNear);
                hit=finger.key(finger(tip,seen,s.hand[1].unseen,s.hand[1].guessed,dt),tip,tileUnder);
                if (s.hand[1].unseen>0) hit=finger.unseenKey(s.hand[1].unseen,dt,tileUnder);
                // (for the log: one that came close and pressed nothing)
                if (hit>=0) close=-9;
                else if (wristNear>=0 && close>-9 && finger.front<.3f && tip.z<close) close=tip.z, closest=wristNear;
                if (tip.z>.055f || wristNear<0) {
                    if (close<.018f && close>-9 && closest>=0) missed=tiles[closest].label, short_=close;
                    close=9;
                }
            } else {
                finger.lost(dt);
                hit=s.hand[1].there() ? finger.unseenKey(s.hand[1].unseen,dt,tileUnder) : finger.pressed;
            }
        }
        // ProcessSwitchButton consumes release for a tap, first repeat
        // for a hold. Latch the requested tab on entry, even on a brief
        // poke, and never retrigger under a stationary fingertip.
        if (hit>=0 && contact<0) {
            const int team=tiles[hit].team;
            if (team && team!=currentTeam && switchTime<=0)
                switchTime=team==3 || (currentTeam==3 && team==2) ? .56f : dt;
            if (tiles[hit].button==kR1) oneMan=!oneMan;
            clears=tiles[hit].button==kCross && marked;
            wristClear|=clears;
        }
        if (hit == -1 || contact < 0) contact = hit;
        if (switchTime>0) {
            buttons|=kTriangle;
            switchTime-=dt;
        } else if (hit>=0 && hit==contact && !tiles[hit].team && tiles[hit].button!=kR1 && !(clears && tiles[hit].button==kCross))
            buttons|=tiles[hit].button;
        wristKey=hit==contact ? hit : -1;
        if (!mode || map) oneMan=false;
        if (oneMan) buttons|=kR1;
        const auto pocket=xr::pocket(s,seated);
        looked=Dot(s.head.Row(2)*-1,Normalize(pocket-s.head.Translation()))>.6f ? 0 : looked+dt;
        const auto body=beltFrame(s);
        const auto out=seated ? Normalize(Vec3{0,1,0}-body.Row(2)) : Vec3{0,1,0};
        const bool folded=arms(s);
        for (int i=0; i<2; ++i) {
            const Hand h = s.hand[i].settled();
            const auto p = h.grip.Translation();
            const auto within = [](Vec3 v, float most) { return Dot(v,v)<most*most; };
            // (a hand that is just opening or closing is read as one and the other)
            const bool closed = grips(h), grab = closed && empty[i]>(h.tracked ? .15f : 0) && (i || !folded);
            // (both hands at the head put the headset right)
            const auto& other = s.hand[1-i];
            const bool alone = !other.there() || other.unseen>2 || !within(lastPlace(other)-s.head.Translation(),.32f);
            // (between the hip and the chest the left hand takes what is nearer)
            const auto chest = worn.optics.Translation()+s.head.Translation();
            const bool optics = !i && !map && worn.hung && Dot(p-chest,p-chest)<Dot(p-pocket,p-pocket);
            // (the right one comes across the body: only what is at the hip itself is that)
            const float reaches = i && h.tracked ? .15f : .20f;
            const Reach::Place hip{p,pocket,i ? .10f : .20f}, vest{opticsIn(h,s.head),chest,.20f};
            // (nor did one go there that is back with its arm crossed)
            const bool lost = reach[i](h,hip,body,dt,i || map || !worn.hung ? nullptr : &vest) && !folded, has = lost || (!optics && within(p-pocket,reaches) && grab);
            if (map) pull[i]={};
            // (who comes for it looks there. The left arm just hangs there as well, and goes up again to show the wrist or for the next sign: then it is
            // the GPS once the hand holds it up to be read. And one that is about to point looks like a fist for a moment)
            else if (has) {
                const bool rests=!i && (looked>.7f || reach[i].stays<=0 || reach[i].stays>1.5f);
                pull[i].close(lost && Dot(p-pocket,out)>(rests ? 0 : .12f) ? pocket : p,pocket,out,rests,.12f);
            }
            const bool taken = pull[i](h,p,pocket,out,.10f,dt,s.head.Translation(),outOfPalm(h,i)) || (has && !h.tracked);
            if (mode && contact < 0 && h.valid) {
                if (map && gpsHand==i && !stowed && !within(p-pocket,.28f)) lifted=true;
                if (map ? within(p-pocket,.20f) && (grab || (lifted && gpsHand==i && h.squeeze)) : taken && !loaded) {
                    if (!map) gpsHand=i, pull[i]={};
                    else stowed=1;
                    buttons|=map ? stowButton : uint16_t(kR2);
                    lifted=false;
                    gps=map ? "put away" : lost ? "taken (the hand was lost at the hip)" : "taken";
                }
            } else if (mode && contact < 0 && h.there() && h.unseen<1.2f) {
                // The cameras don't see the hip: a hand that was on its way there with the GPS when they lost it arrives.
                const float t=reach[i].way.arrives(h,p,pocket,.25f);
                if (map && gpsHand==i && lifted && t>0 && h.unseen>=t) {
                    buttons|=stowButton;
                    lifted=false;
                    stowed=1;
                    gps="put away (the hand was lost on its way)";
                }
            }
            if (ear[i](h,s.head,mode && !map && !loaded && contact<0 && alone && radioHand<0 && scopeHand!=i,grab,dt)) {
                buttons|=kL2;
                radioHand=i;
                radio=h.valid ? "taken" : "taken (the hand is at the ear, not seen)";
            }
            calling=std::max(calling,ear[i].part);
            if (radioHand == i) {
                // It stays in a hand that is lost or misread, and in a loose one at the ear; one that is seen open puts it back.
                Mat4 inv;
                slack = h.valid && !h.squeeze && !(Inverse(s.head,&inv) && Ear::ear(TransformPoint(p,inv))<.22f) ? slack+dt : 0;
                if (!mode || map || !h.there() || h.unseen>6 || (h.tracked ? h.open>.2f || slack>1 : !h.squeeze)) {
                    radio=h.valid ? "put back" : "put back (the hand isn't seen any more)";
                    radioHand=-1, slack=0;
                }
            }
            // A reacquired closed grip cannot trigger a new reach.
            empty[i] = !h.valid || closed ? 0 : empty[i]+dt;
        }
        axes(pad,s.sticks);
        if (map) {
            const auto& free=s.hand[1-gpsHand];
            if (free.valid && !free.tracked) {
                if (free.squeeze && !(buttons&kR2)) buttons|=kL1;
                if (gpsHand && (s.sticks[0] || s.sticks[1])) {
                    pad.rx=stick(s.sticks[0]);
                    pad.ry=stick(-s.sticks[1]);
                }
            }
        }
        pad.buttons |= buttons;
        SetPressuresFromButtons(pad);
    }
};
const Sample& sample();
void report(bool menus);  // HandReport's line, if something changed
bool left();  // nobody sees or steers: the headset was taken off, or its own menu is in front
void apply(PadState& pad, int mode, float dt);

} // namespace fsw::xr
