// What the hands hold when the cameras lose them, misread them and see them tremble, as they do close to the face, behind the other hand and at the edge
// of their view: played-back real hands (xr_poses.h) through PlayedCameras, HandMemory and the things themselves, at several rates.
#include "platform/xr_memory.h"
#include "platform/xr_actor.h"
#include "platform/xr_played.h"
#include "platform/xr_equipment.h"
#include "platform/xr_rifle.h"
#include "scene/body_pose.h"
#include "xr_poses.h"
#include <cstdio>
#include <string>
#include <vector>
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%s:%d: %s\n",what,__LINE__,#c); return 1; } } while (0)

using namespace fsw::xr;
namespace {
enum Pose { Grab, Flat, Open, Pinch, Poke, Victory };
bool wide=false;  // the runtime says where a hand is that the cameras don't see (Hand::wide)
constexpr float degrees=57.29578f;

// The hand with its wrist at a place, its fingers that way and its back this way.
Joints placed(const Vec3 (&pose)[26], int side, Vec3 wrist, Vec3 fingers, Vec3 back) {
    Joints j;
    Vec3 q[26];
    for (int k=0;k<26;++k) {
        q[k]=pose[k]-pose[1];
        if (!side) q[k].x=-q[k].x;
    }
    const auto f=Normalize(q[12]);
    auto e=q[7]-q[22];
    e=Normalize(e-f*Dot(e,f))*(side ? -1.f : 1.f);
    const auto u=Cross(e,f), F=Normalize(fingers), U=Normalize(back-F*Dot(back,F)), R=Cross(F,U);
    for (int k=0;k<26;++k) {
        j.p[k]=wrist+R*Dot(q[k],e)+U*Dot(q[k],u)+F*Dot(q[k],f);
        j.tracked[k]=true;
    }
    return j;
}
struct Key { float time; int pose; Vec3 wrist, fingers, back; bool head=false; };  // (`head`: beside the head, and goes with it)
// Where the head is: how far it looks up, to the left, where it leans to. `turn`: the whole player to the left, his hands with him.
struct Look { float time, pitch, yaw=0; Vec3 at{}; float turn=0; };

// A player: the head and the hands move from key to key, the headset gives a picture at `rate`, the game ticks sixty times a second.
struct Player {
    std::vector<Key> hand[2];
    std::vector<std::pair<float,float>> gone[2];  // the cameras don't see it from .. to, wherever it is
    std::vector<Look> look;
    int rate=90;
    float takes=0, drops=0;  // the cameras' own pictures a second (0: a new one for each of the headset's); how many of them don't show the hand
    bool trouble[2]{true,true}, seated=false;
    unsigned seed=1;

    PlayedCameras cameras;
    Fingers fingers[2];
    HandMemory memory[2];
    bool watch=false, receiving=false, seen[2]{};
    bool signs=false;  // (any fist or pinch with the palm to the face is the headset's sign for the menu)
    Sample s;
    double tick=0;
    Player() { panelHold={}; }

    double shot=-1;
    unsigned next=1;
    bool dropped=false;
    float taken(float time) {
        const double t=takes>0 ? std::floor(time*takes)/takes : time;
        if (t!=shot) shot=t, next=next*1664525u+1013904223u, dropped=float(next>>8)/16777216.f<drops;
        return float(t);
    }
    bool lost(int side, float time) const {
        for (auto [from,to]:gone[side]) if (time>=from && time<to) return true;
        return false;
    }
    static float smooth(float t) { t=std::clamp(t,0.f,1.f); return t*t*(3-2*t); }
    bool joints(int side, float time, Joints& out) const {
        const auto& keys=hand[side];
        if (keys.empty() || time<keys[0].time) return false;
        size_t i=0;
        while (i+1<keys.size() && time>=keys[i+1].time) ++i;
        const auto& a=keys[i];
        const auto& b=keys[std::min(i+1,keys.size()-1)];
        const float t=i+1<keys.size() ? smooth((time-a.time)/(b.time-a.time)) : 0;
        Vec3 pose[26];
        // (the fingers close or open in a sixth of a second)
        const float c=i ? smooth((time-a.time)/.16f) : 1;
        for (int k=0;k<26;++k) pose[k]=(poses[keys[i ? i-1 : 0].pose][k]-poses[keys[i ? i-1 : 0].pose][1])*(1-c)+(poses[a.pose][k]-poses[a.pose][1])*c;
        const Mat4 room[]{turned(where(time).turn),head(time)};
        const auto mix=[&](Vec3 u, Vec3 v) { return u*(1-t)+v*t; };
        const auto& of=room[a.head], &to=room[b.head];
        out=placed(pose,side,mix(TransformPoint(a.wrist,of),TransformPoint(b.wrist,to)),mix(TransformVector(a.fingers,of),TransformVector(b.fingers,to)),
                   mix(TransformVector(a.back,of),TransformVector(b.back,to)));
        return true;
    }
    Look where(float time) const {
        if (look.empty()) return {0,0};
        size_t i=0;
        while (i+1<look.size() && time>=look[i+1].time) ++i;
        const auto& a=look[i];
        const auto& b=look[std::min(i+1,look.size()-1)];
        const float t=i+1<look.size() ? smooth((time-a.time)/(b.time-a.time)) : 0, u=1-t;
        return {time,a.pitch*u+b.pitch*t,a.yaw*u+b.yaw*t,a.at*u+b.at*t,a.turn*u+b.turn*t};
    }
    // About his neck
    static Mat4 turned(float yaw) {
        const float half=yaw/degrees/2;
        return Mul(fsw::scene::PoseMatrix({},{0,0,-.08f}),fsw::scene::PoseMatrix({0,std::sin(half),0,std::cos(half)},{0,0,.08f}));
    }
    Mat4 head(float time) const {
        const auto l=where(time);
        const float up=l.pitch/degrees/2, aside=l.yaw/degrees/2;
        return Mul(Mul(fsw::scene::PoseMatrix({std::sin(up),0,0,std::cos(up)},{}),fsw::scene::PoseMatrix({0,std::sin(aside),0,std::cos(aside)},l.at)),turned(l.turn));
    }
    // One picture; `on` is called for each tick of the game that it has.
    template<class On> void picture(int number, int holds, On on) {
        const double time=number/double(rate);
        s=Sample();
        s.head=head(float(time));
        s.focused=true;
        s.time=time+100;
        s.frame=number;
        Joints j[2];
        bool there[2];
        const float at=taken(float(time));
        for (int i:{0,1}) there[i]=joints(i,at,j[i]);
        const Vec3 palm[]{j[0].p[0],j[1].p[0]};
        for (int i:{0,1}) {
            seen[i]=there[i] && !dropped && !lost(i,float(time)) && (!trouble[i] || cameras(j[i],i,s.head,there[1-i] ? &palm[1-i] : nullptr,time)) && fingers[i].read(j[i],s.hand[i]);
            if (!seen[i]) s.hand[i]={}, fingers[i]={};
            else if (signs) {
                auto& h=s.hand[i];
                const auto palm=Normalize(Cross(h.joints[7]-h.joints[22],h.joints[12]-h.joints[1]))*(i ? 1.f : -1.f);
                h.menu=(h.shape==Shape::Fist || h.press) && Dot(palm,Normalize(s.head.Translation()-h.joints[0]))>.5f;
            }
            if (wide && there[i] && !seen[i]) cameras.guess(j[i],i), s.hand[i]=unseenHand(j[i]);
            // (as openxr.cpp: the GPS and the panel at the wrist are under the other hand's finger)
            const bool touched=(receiving && gpsHand==i) || (!i && watch);
            memory[i].update(s.hand[i],i,s.head,s.time,(holds>>i&1) || touched,touched);
        }
        s.watch=watch;
        s.busy=handsBusy(s,seated,holds&5);
        panelHold.update(s,watch,1.f/rate);
        watch=wristVisible(s);
        for (;tick<=time;tick+=1/60.) on();
    }
    int pictures() const {
        float end=0;
        for (const auto& h:hand) if (!h.empty()) end=std::max(end,h.back().time);
        return int(end*rate);
    }
};

// Where a wrist has to be so that the binoculars at the belt are in the hand (the fingers point ahead and to the right).
Vec3 atBelt(bool seated, float pitch) {
    Sample s;
    const float half=pitch/degrees/2;
    s.head=fsw::scene::PoseMatrix({std::sin(half),0,0,std::cos(half)},{});
    s.hand[0].valid=true;
    return Binoculars::belt(s,seated)-Binoculars::centre(s,seated,true);
}
constexpr Vec3 ahead{.45f,-.15f,-.85f}, up{.18f,.8f,-.55f}, left{-1,.1f,.1f}, above{-.3f,.95f,0};

// `vest`: they lie on the chest of the body that the player has, not under his head.
int binocularTests(bool vest) {
    const char* what=vest ? "binoculars on the vest" : "binoculars";
    if (vest) {
        worn.on=worn.hung=true;
        worn.place=fsw::scene::PoseMatrix({},{0,-.60f,.18f});
        worn.optics=frame({1,0,0},{0,0,-1},{0,1,0},{-.03f,-.47f,-.02f});
    }
    int missed=0;
    for (int rate:{72,90,120}) for (bool seated:{false,true}) for (unsigned seed=1;seed<=60;++seed) for (int story=0;story<4;++story) {
        Player p;
        p.rate=rate, p.seated=seated, p.seed=seed;
        p.cameras=PlayedCameras(seed*7919+rate);
        // (one that has been held flat before it closes; and cameras that miss nothing)
        const int empty=seed%2 ? Open : Flat;
        p.trouble[0]=seed%4>1;
        const auto belt=atBelt(seated,-48);
        const Vec3 chest{-.16f,-.30f,-.36f}, eyes{-.11f,-.11f,-.09f};
        p.look={{0,-48},{1.f,-48},{1.6f,0}};
        // 0: looks through them for four seconds, lowers them and opens the hand. 1: puts them back to the belt. 2: the cameras lose the hand on its way up and
        // see it again when it comes down. 3: holds them in front of the chest only.
        p.hand[0]={{0,empty,belt,ahead,above},{.5f,Grab,belt,ahead,above},{1.f,Grab,belt,ahead,above},{1.6f,Grab,chest,up,left}};
        if (story!=3) {
            if (story==2) p.gone[0]={{1.85f,6.5f}};
            p.hand[0].push_back({2.2f,Grab,eyes,up,left});
            p.hand[0].push_back({6.2f,Grab,eyes,up,left});
            p.hand[0].push_back({6.8f,Grab,chest,up,left});
        }
        const float down=story==3 ? 5.f : 7.4f;
        if (story==1) p.look.insert(p.look.end(),{{down-.4f,0},{down,-48}}), p.hand[0].insert(p.hand[0].end(),{{down,Grab,chest,ahead,above},{down+.6f,Grab,belt,ahead,above}});
        else p.hand[0].insert(p.hand[0].end(),{{down,Flat,chest,up,left}});
        p.hand[0].push_back({down+1.6f,story==1 ? Grab : Flat,story==1 ? belt : chest,story==1 ? ahead : up,story==1 ? above : left});
        Binoculars b;
        bool was=false;
        float took=-1, gave=-1, first=-1, last=-1, gap=0;
        int changes=0;
        for (int n=0;n<p.pictures();++n) {
            const float time=n/float(rate);
            p.picture(n,b.held,[&] {
                b.update(p.s,true,seated,1/60.f);
                if (b.held!=was) {
                    ++changes;
                    (b.held ? took : gave)=time;
                    was=b.held;
                }
                if (b.viewing) {
                    if (first<0) first=time;
                    else if (time-last>.05f) gap=std::max(gap,time-last);
                    last=time;
                }
            });
        }
        if (took<0) { std::fprintf(stderr,"rate %d seed %u story %d: not taken\n",rate,seed,story); return 1; }
        const bool good=changes==2 && gave>=down && gave<down+1.3f && gap==0 &&
                        (story==3 ? first<0 : first>1.6f && first<2.6f && last>6.2f && last<(story==2 ? 7.5f : 7.3f));
        if (!good && story==2 && first<0) {
            ++missed;
            continue;
        }
        if (!good) {
            std::fprintf(stderr,"rate %d seated %d seed %u story %d: %d changes, taken %.2f, back %.2f, at the eyes %.2f to %.2f, gap %.2f\n",rate,seated,seed,story,
                         changes,took,gave,first,last,gap);
            return 1;
        }
    }
    // (lost just as it begins to move, a hand doesn't tell where it goes)
    CHECK(missed<=4);
    return 0;
}

// He looks through them for twenty seconds, before cameras that see the hand there and now and then see it elsewhere: they stay, and end when he takes them down.
int stayTest() {
    int off=0;
    float slowest=0;
    for (int rate:{72,90,120}) for (bool seated:{false,true}) for (unsigned seed=1;seed<=40;++seed) {
        Player p;
        p.rate=rate, p.seated=seated, p.seed=seed;
        p.cameras=PlayedCameras(seed*3571+rate);
        p.cameras.close=true;
        const auto belt=atBelt(seated,-48);
        const Vec3 chest{-.16f,-.30f,-.36f}, eyes{-.11f,-.11f,-.09f};
        p.look={{0,-48},{1.f,-48},{1.6f,0}};
        p.hand[0]={{0,Open,belt,ahead,above},{.5f,Grab,belt,ahead,above},{1.f,Grab,belt,ahead,above},{1.6f,Grab,chest,up,left},{2.2f,Grab,eyes,up,left},
                   {22.2f,Grab,eyes,up,left},{22.7f,Grab,chest,up,left},{24,Grab,chest,up,left}};
        Binoculars b;
        float last=-1;
        bool was=false;
        for (int n=0;n<p.pictures();++n) {
            const float time=n/float(rate);
            p.picture(n,b.held,[&] {
                b.update(p.s,true,seated,1/60.f);
                if (was && !b.viewing && time<22.2f) ++off;
                was=b.viewing;
                if (b.viewing) last=time;
            });
        }
        if (last<22.2f) { std::fprintf(stderr,"rate %d seed %u: at the eyes until %.2f\n",rate,seed,last); return 1; }
        slowest=std::max(slowest,last-22.2f);
    }
    std::printf("the binoculars left the eyes %d times in 80 minutes, and are down %.2f s after the hand begins to go at the latest\n",off,slowest);
    return off>80 || slowest>1.3f;
}

// He takes them down, fast or slowly, to his chest, to the belt, to his lap or to where the arm hangs and no camera sees it; the cameras give thirty pictures a
// second and lose some. The view through them ends as he does it, and doesn't stay because the hand is out of sight.
int downTest() {
    const Vec3 to[]{{-.16f,-.30f,-.36f},{-.10f,-.62f,-.30f},{-.16f,-.55f,-.38f},{-.24f,-.72f,-.02f}};
    const Vec3 fingers[]{up,ahead,{.1f,.1f,-1},{0,-1,-.1f}}, backs[]{left,above,{-.3f,.9f,.2f},left};
    float longest[2]{};
    int tries[2]{}, slow[2]{}, stays=0;
    for (float drops:{0.f,.2f}) for (int t=0;t<4;++t) for (float time:{.15f,.25f,.35f,.50f}) for (int rate:{72,90,120}) for (unsigned seed=1;seed<=40;++seed) {
        Player p;
        p.rate=rate, p.seed=seed, p.takes=30, p.drops=drops, p.next=seed*7177+rate+t;
        p.cameras=PlayedCameras(seed*3571+rate+t*17);
        p.cameras.close=p.trouble[0]=drops>0;
        const auto belt=atBelt(false,-48);
        const Vec3 chest{-.16f,-.30f,-.36f}, eyes{-.11f,-.11f,-.09f};
        const float from=4+seed*.0137f;
        p.look={{0,-48},{1.f,-48},{1.6f,0}};
        p.hand[0]={{0,Open,belt,ahead,above},{.5f,Grab,belt,ahead,above},{1.f,Grab,belt,ahead,above},{1.6f,Grab,chest,up,left},{2.2f,Grab,eyes,up,left},
                   {from,Grab,eyes,up,left},{from+time,Grab,to[t],fingers[t],backs[t]},{from+3,Grab,to[t],fingers[t],backs[t]}};
        Binoculars b;
        float gone=-1, last=-1;
        bool before=false;
        for (int n=0;n<p.pictures();++n) {
            const float now=n/float(rate);
            Joints j;
            if (gone<0 && now>from && p.joints(0,now,j)) {
                const auto off=j.p[0]-TransformPoint(Binoculars::kEyes,p.head(now));
                if (Dot(off,off)>.27f*.27f) gone=now;
            }
            p.picture(n,b.held,[&] {
                b.update(p.s,true,false,1/60.f);
                if (b.viewing) last=now, before|=now<from;
            });
        }
        if (!before) continue;
        const float after=last-gone;
        ++tries[drops>0];
        if (after>2) ++stays;
        else longest[drops>0]=std::max(longest[drops>0],after), slow[drops>0]+=after>.6f;
    }
    std::printf("taken down, they leave the eyes %.2f s after the hand at the latest; with pictures lost %.2f s, %d of %d after more than .6 s, and %d stay\n",
                longest[0],longest[1],slow[1],tries[1],stays);
    // (those whose way to where the arm hangs no picture shows; with hands out of view the runtime knows it)
    return longest[0]>.2f || slow[1]*25>tries[1] || stays*25>(wide ? 0 : tries[1]);
}

// What the game does with it, as `apply` of openxr.cpp: the GPS opens and closes by R2.
struct Game {
    Controls controls;
    Receiver device;
    Binoculars optics;
    PauseSign pause;
    bool wears=false;  // (the binoculars)
    int taken=0;
    int mode=1;
    uint16_t was=0;
    std::vector<std::pair<float,uint16_t>> pressed;
    float turn=0;
    Game() { gpsHand=0, radioHand=-1, handled={}, calling=0, oneMan=wristClear=false; }
    int holds() const { return (mode==3)<<gpsHand | (radioHand>=0 ? 1<<radioHand : 0) | optics.held | optics.taking()<<2; }
    uint16_t tick(Sample s, bool seated, uint16_t also=0) {
        constexpr float dt=1/60.f;
        s.buttons|=also;
        const auto seen=s;
        const bool had=optics.held;
        if (wears) optics.update(s,mode!=3,seated,dt);
        if (optics.held) s.hand[0]={};
        taken+=optics.held && !had;
        PadState pad;
        if (pause(seen,mode,had || optics.held || radioHand>=0)) pad.buttons|=kStart;
        if (device.update(s,mode==3)) s.hand[1-gpsHand]={};
        controls.update(s,pad,mode,seated,dt);
        handled.tick(optics.event || controls.gps || controls.radio,dt);
        const uint16_t fresh=pad.buttons&~was;
        was=pad.buttons;
        for (int b=0;b<16;++b) if (fresh>>b&1) pressed.push_back({float(s.time-100),uint16_t(1<<b)});
        // (the soldier takes a moment to unfold it)
        if (fresh&kR2) turn=.3f;
        else if (turn>0 && (turn-=dt)<=0) mode=4-mode;
        return pad.buttons;
    }
    int count(uint16_t button, float from=0, float to=99) const {
        int n=0;
        for (auto [t,b]:pressed) n+=b==button && t>=from && t<to;
        return n;
    }
};
constexpr Vec3 down{0,-.95f,-.3f}, front{0,.3f,-.95f}, rest{-.2f,-.40f,-.36f};

// (after binocularTests(true): the body is still there)
int vestTests() {
    const char* what="vest";
    // A hand that closes round them from any side has them, one at the hip has the GPS, never both. A fist held before the chest has nothing.
    for (bool seated:{false,true}) for (bool tracked:{false,true}) for (int side=0;side<8;++side) {
        const Vec3 from[]{{-.09f,0,0},{.09f,0,0},{0,.09f,0},{0,-.09f,0},{0,0,-.09f},{-.06f,-.06f,-.05f},{-.084f,-.082f,-.133f},{-.05f,.02f,-.30f}};
        Sample s;
        s.focused=true;
        auto at=[&](Vec3 p,bool grab) {
            auto& h=s.hand[0];
            h.valid=true, h.tracked=tracked, h.squeeze=grab, h.shape=grab ? Shape::Fist : Shape::Spread;
            h.grip=fsw::scene::PoseMatrix({},p), h.joints[0]=p;
        };
        for (bool hip:{false,true}) {
            if (hip && side) continue;
            // (he looks at his hip: without that the GPS waits until it is held up to be read, see gpsTests)
            const auto turned=[](float x,float y) { return fsw::scene::PoseMatrix({std::sin(x),std::sin(y),0,std::cos(x+y)},{}); };
            s.head=hip ? Mul(turned(-25/degrees,0),turned(0,12/degrees)) : turned(0,0);
            // (they hang where hands lie on the lap, and the GPS where an arm does: they come with a hand that comes up, not for a fist that stays)
            for (bool up:{false,true}) {
                Binoculars b;
                Game game;
                const Vec3 p=hip ? pocket(s,seated) : Binoculars::belt(s,seated)+from[side], eyes=Binoculars::eyes(s)-p-Vec3{0,.16f,0};
                // (one that closes farther from them may only pass them: it has them where it brings them to the eyes)
                const bool far=!hip && side==6;
                for (int n=0;n<(far ? 100 : 70);++n) {
                    at(p+Vec3{-.01f,.01f,-.01f}*float(std::clamp(26-n,0,16))+(up ? Vec3{0,.008f*std::clamp(n-40,0,20),0}+eyes*(std::max(0,n-69)/30.f) : Vec3{}),n>=30);
                    s.time=100+n/60.;
                    b.update(s,true,seated), game.tick(s,seated);
                }
                CHECK(b.held==(!hip && side<7 && (up || !tracked)) && game.count(kR2)==(hip && (up || !tracked)));
            }
        }
        // He bends down, and the vest comes to a hand that lies still: he has them there as well if he takes them.
        if (tracked) for (bool up:{false,true}) {
            Binoculars b;
            s.head=fsw::scene::PoseMatrix({},{});
            const Vec3 p=Binoculars::belt(s,seated)+from[side%7]*.7f+Vec3{0,0,-.4f};
            for (int n=0;n<80;++n) {
                s.head=fsw::scene::PoseMatrix({},Vec3{0,0,-.4f}*std::clamp((n-10)/20.f,0.f,1.f));
                at(p+Vec3{0,up ? .008f*std::clamp(n-45,0,20) : 0,0},n>=35);
                b.update(s,true,seated);
                CHECK(!b.held || n>45);
            }
            CHECK(b.held==up);
        }
    }
    // The right hand reaches across to the GPS, wherever the left one is.
    for (bool seated:{false,true}) for (bool tracked:{false,true}) for (const Vec3 left:{Vec3{-.2f,-.40f,-.36f},Vec3{-.06f,-.28f,-.26f},Vec3{-.24f,-.75f,0},Vec3{-.10f,-.45f,-.22f},
                                                                                         Vec3{.02f,-.35f,-.20f}})
        for (const Vec3 off:{Vec3{},Vec3{.05f,.05f,-.05f},Vec3{0,.10f,-.05f},Vec3{.08f,0,-.08f}}) {
            Sample s;
            s.focused=true;
            const auto put=[&](int side,Vec3 p,bool grab) {
                auto& h=s.hand[side];
                h.valid=true, h.tracked=tracked, h.squeeze=grab, h.shape=grab ? Shape::Fist : Shape::Rest;
                h.grip=fsw::scene::PoseMatrix({},p), h.joints[0]=p;
            };
            Game game;
            game.wears=true;
            for (int n=0;n<70;++n) {
                put(0,left,false), put(1,pocket(s,seated)+off+Vec3{0,.008f*std::clamp(n-40,0,20),0},n>=30);
                s.time=100+n/60.;
                game.tick(s,seated);
            }
            CHECK(game.count(kR2)==1 && gpsHand==1 && !game.taken);
        }
    worn={};
    return 0;
}

// The GPS is taken at the hip, seen or not, stays in a hand that is lost for three seconds, and goes back to the hip, seen or not.
int gpsTests() {
    const char* what="GPS";
    for (int rate:{72,90,120}) for (bool seated:{false,true}) for (unsigned seed=1;seed<=30;++seed) for (bool blind:{false,true}) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*104729+rate);
        const int empty=seed%2 ? Open : Flat;
        p.trouble[0]=seed%4>1;
        const Vec3 hip{-.22f,seated ? -.40f : -.68f,-.06f}, read{-.12f,-.34f,-.40f};
        p.look={{0,0},{.5f,blind ? 0.f : -50.f},{1.3f,blind ? 0.f : -50.f},{1.8f,-15}};
        p.hand[0]={{0,empty,rest,ahead,above},{.5f,empty,rest,ahead,above},{1.f,empty,hip,down,left},{1.1f,Grab,hip,down,left},{1.35f,Grab,hip,down,left},
                   {1.9f,Grab,read,front,left},{6.5f,Grab,read,front,left},{7.1f,Grab,hip,down,left},{7.6f,Open,hip,down,left},{9.f,Open,hip,down,left}};
        p.gone[0]={{2.8f,5.8f}};
        if (blind) p.gone[0].push_back({.80f,1.42f}), p.gone[0].push_back({6.85f,7.5f});
        Game game;
        for (int n=0;n<p.pictures();++n) p.receiving=game.mode==3, p.picture(n,game.holds(),[&] { game.tick(p.s,seated); });
        // (who doesn't look at his hip has it when the hand is there to be read)
        const bool good=game.count(kR2)==2 && game.count(kR2,.9f,blind ? 2.1f : 1.75f)==1 && game.count(kR2,6.7f,7.8f)==1 && !game.count(kL2) && game.mode==1;
        if (!good) {
            std::fprintf(stderr,"%s: rate %d seated %d seed %u blind %d:",what,rate,seated,seed,blind);
            for (auto [t,b]:game.pressed) std::fprintf(stderr," %04x at %.2f",b,t);
            std::fprintf(stderr,"\n");
            return 1;
        }
    }
    return 0;
}

// Its map under a finger, and its keys. What the finger does happens once or, seldom, not at all, and nothing else happens.
int mapTests() {
    const char* what="GPS map";
    enum Act { Drag, Tap, Nudge, Page, Exit };
    int missed[5]{};
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=60;++seed) for (int act:{Drag,Tap,Nudge,Page,Exit}) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*86028121+rate);
        p.look={{0,-15}};
        // (its hand is held out: the map is half a metre from the eyes)
        const Vec3 read{-.12f,-.34f,-.47f}, fingers{-.15f,.35f,-.92f}, back{.3f,.9f,.3f};
        p.hand[0]={{0,Grab,read,front,left},{5.f,Grab,read,front,left}};
        // (a player aims at the thing that they see, here the finger goes to where it is without the trembling)
        Sample calm;
        calm.focused=true;
        calm.head=fsw::scene::PoseMatrix({std::sin(-7.5f/degrees),0,0,std::cos(-7.5f/degrees)},{});
        CHECK(Fingers().read(placed(poses[Grab],0,read,front,left),calm.hand[0]));
        const auto at=receiverFrame(calm);
        const auto finger=[&](float x,float y,float z) { return TransformPoint({x,y,z},at)-placed(poses[Poke],1,{},fingers,back).p[10]; };
        const Vec3 on[]{{.05f,-.01f,0},{.03f,.02f,0},{.01f,-.02f,0},{-.101f,-.357f,0},{.105f,-.357f,0}};
        const Vec3 to=act==Drag ? Vec3{-.04f,.03f,0} : act==Nudge ? on[Nudge]+Vec3{.03f*std::cos(float(seed)),.03f*std::sin(float(seed)),0} : on[act];
        const float stays=act==Drag ? .9f : act==Tap ? .06f+.15f*(seed%3) : act==Nudge ? .15f : .2f;
        // It comes at a slant, up to 26 degrees from any side, and goes up to 2.4 cm through: nothing stops it.
        const float turn=seed*2.399963f, slant=.12f*(seed%5), deep=-.004f-.01f*(seed%3);
        const auto from=[&](Vec3 p,float z) { return finger(p.x+slant*z*std::cos(turn),p.y+slant*z*std::sin(turn),z); };
        p.hand[1]={{0,Poke,from(on[act],.10f),fingers,back},{1.5f,Poke,from(on[act],.10f),fingers,back},
                   {1.75f,Poke,from(on[act],deep),fingers,back},{1.75f+stays,Poke,from(to,deep),fingers,back},
                   {2.f+stays,Poke,from(to,.10f),fingers,back},{5.f,Poke,from(to,.10f),fingers,back}};
        Game game;
        game.mode=3;
        for (int n=0;n<p.pictures();++n) p.receiving=game.mode==3, p.picture(n,game.holds(),[&] { game.tick(p.s,false); });
        const uint16_t key=act==Page ? kCross : act==Exit ? kCircle : act==Tap ? kL1 : 0;
        const auto drag=game.device.drag;
        const auto left=act==Drag ? drag-(to-on[Drag]) : act==Nudge ? (game.device.zoom ? drag+on[Nudge] : drag-(to-on[Nudge])) : act==Tap && game.device.zoom ? drag+on[Tap] : drag;
        const float off=std::hypot(left.x,left.y);
        const bool done=act==Drag ? off<.075f : act==Nudge ? !game.device.zoom : game.count(key)==1;
        missed[act]+=!done;
        // (a stroke that the cameras lose on its way moves the map less, never further or elsewhere; a slanting tap may become a short one)
        if (game.pressed.size()!=size_t(act==Nudge ? !done : key && done) || off>(act==Drag ? .11f : act==Nudge ? .05f : act==Tap && !done ? .055f : .035f)) {
            std::fprintf(stderr,"%s: rate %d seed %u act %d, drag %.3f %.3f:",what,rate,seed,act,drag.x,drag.y);
            for (auto [t,b]:game.pressed) std::fprintf(stderr," %04x at %.2f",b,t);
            std::fprintf(stderr,"\n");
            return 1;
        }
    }
    // (of 180: a hand that the cameras lose just then; a short stroke may be taken for a tap)
    CHECK(missed[Drag]<=2 && missed[Tap]<=18 && missed[Nudge]<=24 && missed[Page]<=2 && missed[Exit]<=2);
    // A free hand that rests where the thing is lifted to, trembling before a key all the time, and one that sinks past the keys to the player's side.
    int wrong=0;
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=30;++seed) for (int spot=0;spot<10;++spot) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*49979687+rate+spot);
        p.look={{0,-15}};
        const Vec3 read{-.12f,-.34f,-.47f}, low{-.20f,-.52f,-.20f}, side{.2f,-.40f,-.26f}, fingers{-.45f,-.15f,-.85f}, back{.3f,.95f,0};
        Sample calm;
        calm.focused=true;
        calm.head=fsw::scene::PoseMatrix({std::sin(-7.5f/degrees),0,0,std::cos(-7.5f/degrees)},{});
        CHECK(Fingers().read(placed(poses[Grab],0,read,front,left),calm.hand[0]));
        const auto at=receiverFrame(calm);
        const auto finger=[&](float x,float y,float z) { return TransformPoint({x,y,z},at)-placed(poses[Open],1,{},fingers,back).p[10]; };
        if (spot<5) {
            const auto rests=spot<4 ? finger(Receiver::parts[3+spot].x,Receiver::parts[3+spot].y,.004f*(int(seed)%7-3)) : finger(.02f,-.03f,.01f);
            p.hand[0]={{0,Grab,low,front,left},{.5f,Grab,low,front,left},{1.2f,Grab,read,front,left},{6.f,Grab,read,front,left}};
            p.hand[1]={{0,Open,rests,fingers,back},{6.f,Open,rests,fingers,back}};
        } else {
            const float from=.05f*(spot-7);
            p.hand[0]={{0,Grab,read,front,left},{6.f,Grab,read,front,left}};
            p.hand[1]={{0,Open,finger(from,0,.08f),fingers,back},{2.f,Open,finger(from,0,.08f),fingers,back},{2.5f+.1f*(seed%6),Open,side,fingers,back},
                       {4.f,Open,side,fingers,back},{4.5f+.1f*(seed%6),Open,finger(from,.05f,.09f),fingers,back},{6.f,Open,finger(from,.05f,.09f),fingers,back}};
        }
        Game game;
        game.mode=3;
        for (int n=0;n<p.pictures();++n) p.receiving=game.mode==3, p.picture(n,game.holds(),[&] { game.tick(p.s,false); });
        const auto drag=game.device.drag;
        if (!game.pressed.empty() || drag.x || drag.y || game.device.zoom) {
            if (++wrong<=3) continue;
            std::fprintf(stderr,"%s: rate %d seed %u at rest %d, drag %.3f %.3f:",what,rate,seed,spot,drag.x,drag.y);
            for (auto [t,b]:game.pressed) std::fprintf(stderr," %04x at %.2f",b,t);
            std::fprintf(stderr,"\n");
            return 1;
        }
    }
    return 0;
}

// The cameras don't see the ear. The handset is taken by the hand that went there and stays there, once, and is put back by a hand that is seen open. A fist has
// it soon, one that only closes there, where nobody sees it, waits for two seconds.
int radioTests() {
    const char* what="radio";
    int late=0;
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=30;++seed) for (int story=0;story<6;++story) for (bool low:{false,true}) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*15485863+rate);
        p.trouble[0]=seed%4!=0;
        // (with the elbow raised, or down as with a telephone)
        const Vec3 ear=low ? Vec3{-.15f,-.14f,.04f} : Vec3{-.17f,.01f,.02f}, visor{-.12f,-.02f,-.10f}, along=low ? Vec3{-.15f,.97f,-.2f} : up;
        // 0: to the ear and back. 1: only as far as the shoulder. 2: both hands put the headset right. 3: as 0, and a flat hand goes there. 4: as 0, with a
        // fist. 5: only for a moment.
        const bool takes=story==0 || story==3 || story==4, brief=story==5;
        const Vec3 goal=story==1 ? Vec3{-.24f,-.22f,-.20f} : story==2 ? visor : ear;
        const int empty=story==3 ? Flat : Open, comes=story==4 ? Grab : empty, there=story==1 || story==2 || brief ? Open : Grab;
        const float stays=brief ? .5f : 4;
        p.hand[0]={{0,empty,rest,ahead,above},{.5f,comes,rest,ahead,above},{1.1f,comes,goal,along,left},{1.2f,there,goal,along,left},{1.1f+stays,there,goal,along,left},
                   {1.7f+stays,there,rest,along,left},{2.6f+stays,Flat,rest,along,left},{4.1f+stays,Flat,rest,along,left}};
        if (story==2) for (auto k:p.hand[0]) p.hand[1].push_back({k.time,k.pose,{-k.wrist.x,k.wrist.y,k.wrist.z},{-k.fingers.x,k.fingers.y,k.fingers.z},{-k.back.x,k.back.y,k.back.z}});
        Game game;
        float first=-1, last=-1, gap=0;
        for (int n=0;n<p.pictures();++n) p.picture(n,game.holds(),[&] {
            game.tick(p.s,false);
            if (radioHand) return;
            const float time=float(p.s.time-100);
            if (first<0) first=time;
            else gap=std::max(gap,time-last);
            last=time;
        });
        const bool good=takes ? game.count(kL2)==1 && first>(story==4 ? 1.f : 1.3f) && first<3.7f && last>6.5f && last<7.8f && gap<.03f && radioHand<0 : !game.count(kL2) && first<0;
        late+=story==4 && first>2;
        if (!good || game.count(kR2)) {
            std::fprintf(stderr,"%s: rate %d seed %u story %d low %d, in the hand %.2f to %.2f:",what,rate,seed,story,low,first,last);
            for (auto [t,b]:game.pressed) std::fprintf(stderr," %04x at %.2f",b,t);
            std::fprintf(stderr,"\n");
            return 1;
        }
    }
    CHECK(late<=6);  // (of 180: lost before it closed)
    // A flat hand at the ear whose thumb lies along the index finger holds nothing, however often that reads as a grip.
    {
        Sample s;
        s.focused=true;
        Fingers fingers;
        HandMemory memory;
        Game game;
        int grips=0;
        for (int n=0;n<180;++n) {
            auto j=placed(poses[Flat],0,{-.17f,.01f,.02f},up,left);
            if (n%40>9) j.p[5]=j.p[8]+(j.p[4]-j.p[8])*.3f, j.p[4]=j.p[7]+(j.p[4]-j.p[7])*.5f;
            CHECK(fingers.read(j,s.hand[0]) && s.hand[0].shape==Shape::Blade);
            grips+=s.hand[0].squeeze;
            s.time=100+n/60.;
            memory.update(s.hand[0],0,s.head,s.time,false);
            game.tick(s,false);
            CHECK(radioHand<0);
        }
        CHECK(grips>90 && game.pressed.empty());
    }
    return 0;
}

// The binoculars on the vest of a body as avatar.h gives the player one
void dress() {
    worn.on=worn.hung=true;
    worn.place=fsw::scene::PoseMatrix({},{0,-.60f,.18f});
    worn.optics=frame({1,0,0},{0,0,-1},{0,1,0},{-.03f,-.47f,-.02f});
}

// The body that the player has in the game (vr_body.h), under his head and after it
void wear(fsw::scene::body::Body& body, const Sample& s) {
    fsw::scene::body::Input in;
    in.head=s.head;
    in.ground=-fsw::scene::body::kStandingEyes;
    body.Update(in,1/60.f);
    auto belt=body.belt;  // (left, up, forward)
    for (int j=0;j<3;++j) belt.m[0][j]*=-1, belt.m[2][j]*=-1;
    const auto& chest=body.bone[fsw::scene::body::Thorax];
    worn.put(belt,s);
    worn.hang(frame(chest.Row(0)*-1,chest.Row(2),chest.Row(1),TransformPoint({.045f,-.10f,.21f},chest)),s);
}

// Cameras that miss a hand for up to a second just where things are taken and put back, and a player who does as anybody would: what didn't happen they do
// again. All of it succeeds, mostly at once, and nothing else happens: no pause for a hand that closes before the face, no display at its wrist.
int poorTests(unsigned seeds, bool print) {
    const char* what="cameras that miss a lot";
    // (where his wrist is with the binoculars in his hand as he looks down at them)
    Vec3 belt;
    {
        fsw::scene::body::Body body;
        Sample s;
        s.head=fsw::scene::PoseMatrix({std::sin(-20/degrees),0,0,std::cos(-20/degrees)},{});
        s.hand[0].valid=true;
        for (int n=0;n<240;++n) wear(body,s);
        belt=Binoculars::belt(s,false)-Binoculars::centre(s,false,true);
    }
    enum Want { Optics, Down, Map, Away, Phone, Hung, Wants };
    constexpr const char* name[]{"binoculars to the eyes","binoculars back","GPS out","GPS away","handset to the ear","handset back"};
    int runs=0, tries[Wants]{}, most[Wants]{}, wrong[Wants]{}, shown[Wants]{};
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=seeds;++seed) {
        Player p;
        p.rate=rate;
        p.signs=true;
        p.cameras=PlayedCameras(seed*2750161+rate,true);
        const Vec3 hip{-.22f,-.68f,-.06f}, read{-.12f,-.34f,-.40f}, ear=seed%2 ? Vec3{-.17f,.01f,.02f} : Vec3{-.15f,-.14f,.04f}, eyes{-.11f,-.11f,-.09f};
        float next=.5f, pitch=0;
        p.hand[0]={{0,Open,rest,ahead,above},{next,Open,rest,ahead,above}};
        p.look={{0,0}};
        const auto go=[&](float after,int pose,Vec3 at,Vec3 fingers,Vec3 back) { p.hand[0].push_back({next+=after,pose,at,fingers,back}); };
        const auto look=[&](float to) { p.look.push_back({next,pitch}), p.look.push_back({next+.4f,pitch=to}); };
        // (one closes on the way there, others hover over the thing for up to three seconds first, the hand relaxed)
        const float waits=(seed%4)*(seed%4)/3.f;
        const auto grasp=[&](Vec3 at,Vec3 fingers) {
            if (waits>0) go(.6f,Open,at,fingers,fingers.y<-.5f ? left : above), go(waits,Open,at,fingers,fingers.y<-.5f ? left : above);
            go(waits>0 ? .2f : .6f,Grab,at,fingers,fingers.y<-.5f ? left : above), go(.3f,Grab,at,fingers,fingers.y<-.5f ? left : above);
        };
        Game game;
        game.wears=true;
        fsw::scene::body::Body body;
        const auto& b=game.optics;
        int want=0, turn=0;
        size_t pressed=0;
        bool shows=false;
        for (int n=0;;++n) {
            const float time=n/float(rate);
            if (time>=next) {
                if (turn) {
                    const bool done[]{b.viewing,!b.held,game.mode==3 || game.turn>0,game.mode==1,radioHand==0,radioHand<0};
                    const uint16_t button=want==Map || want==Away ? kR2 : want==Phone ? kL2 : 0;
                    // (what it takes: one press if it was successful)
                    size_t others=0, right=0;
                    for (;pressed<game.pressed.size();++pressed) (game.pressed[pressed].second==button ? right : others)++;
                    if (others || right!=size_t(button && done[want])) ++wrong[want];
                    if (done[want]) turn=0, ++want;
                    if (want==Wants) break;
                }
                ++tries[want];
                most[want]=std::max(most[want],++turn);
                if (turn>20) break;
                const auto from=p.hand[0].back();
                switch (want) {
                case Optics:
                    look(-40);
                    if (turn>1) go(.2f,Open,from.wrist,from.fingers,from.back), go(.5f,Open,rest,ahead,above);
                    grasp(belt,ahead);
                    look(0);
                    go(.7f,Grab,eyes,up,left), go(.4f,Grab,eyes,up,left);
                    break;
                case Down:
                    if (turn<2) go(1.5f,Grab,eyes,up,left);
                    look(-40);
                    go(.7f,Grab,belt,ahead,above), go(.35f,turn>1 ? Flat : Open,belt,ahead,above), go(.3f,turn>1 ? Flat : Open,belt,ahead,above);
                    look(0);
                    go(.5f,Open,rest,ahead,above), go(.6f,Open,rest,ahead,above);
                    break;
                case Map:
                    look(-50);
                    if (turn>1) go(.2f,Open,from.wrist,from.fingers,from.back), go(.5f,Open,rest,ahead,above);
                    grasp(hip,down);
                    look(-15);
                    go(.6f,Grab,read,front,left), go(.8f,Grab,read,front,left);
                    break;
                case Away:
                    look(-50);
                    go(.6f,Grab,hip,down,left), go(.35f,Open,hip,down,left), go(.2f,Open,hip,down,left);
                    look(0);
                    go(.6f,Open,rest,ahead,above), go(.6f,Open,rest,ahead,above);
                    break;
                case Phone:
                    if (turn>1) go(.2f,Open,from.wrist,from.fingers,from.back), go(.5f,Open,rest,ahead,above);
                    go(.6f,Grab,ear,up,left), go(2.6f,Grab,ear,up,left);
                    break;
                case Hung:
                    go(.6f,Grab,rest,ahead,above), go(.2f,Flat,rest,ahead,above), go(.9f,Flat,rest,ahead,above);
                    break;
                }
            }
            p.receiving=game.mode==3;
            p.picture(n,game.holds(),[&] { wear(body,p.s), game.tick(p.s,false); });
            shown[want]+=p.watch && !shows;
            shows=p.watch;
        }
        ++runs;
    }
    for (int i=0;i<Wants;++i) {
        if (print) std::fprintf(stderr,"%s: %s: %.2f tries, at most %d, %d wrong, the display at the wrist came up %d times\n",what,name[i],tries[i]/double(runs),most[i],wrong[i],shown[i]);
        else CHECK(!wrong[i] && most[i]<=5 && tries[i]<=(i==Optics || i==Hung ? 1.4f : 1.15f)*runs);
    }
    worn={};
    return 0;
}

// Hands that want nothing, seen by cameras that miss a lot: they take nothing, ask for no report, make no pause and press no key.
int idleTests(unsigned seeds, bool print) {
    const char* what="idle hands";
    dress();
    fit={{-.2f,-.25f,.05f},.30f,.27f};
    enum Story { Lap, Seated, Standing, Crossed, Scratch, Strap, Low, Clap, Before, Watch, Fist, Orders, Stories };
    constexpr const char* names[]{"on the lap","hanging, seated","hanging, standing","arms crossed","scratching the ear","putting the headset right with one hand",
                                  "pointing and pinching low","clapping","held before the belly","hanging, and up to show the wrist","hanging, and a fist beside the shoulder",
                                  "one order after the other"};
    // What the head does meanwhile: up and down; it looks round and leans; the whole player turns
    constexpr const char* moves[]{"",", looking round",", turning"};
    int bad=0, rare=0, gps=0, optics=0;
    for (int story=0;story<Stories;++story) for (int move=0;move<3;++move) for (bool poor:{false,true}) {
        int things[3]{}, pauses=0, keys=0;
        float minutes=0;
        // (by how long it scratches, in steps of a quarter of a second: how often, and how often that was taken for a call)
        int scratched[8]{}, called[8]{};
        for (int rate:{72,90,120}) for (unsigned seed=1;seed<=(move && !print ? seeds*2/5 : seeds);++seed) {
            unsigned r=seed*7349u+story*104729u+move*15485863u+rate;
            const auto chance=[&] { r=r*1664525u+1013904223u; return float(r>>8)/16777216.f; };
            const auto any=[&](float a,float b) { return a+(b-a)*chance(); };
            const auto near=[&](Vec3 v,float d) { return v+Vec3{any(-d,d),any(-d,d),any(-d,d)}; };
            Player p;
            p.rate=rate;
            p.signs=true;
            p.seated=story==Lap || story==Seated || (story!=Standing && seed%2);
            p.cameras=PlayedCameras(seed*15487469+rate,poor);
            float t[2]{};
            std::vector<std::pair<float,float>> scratches;
            const auto key=[&](int side,float after,int pose,Vec3 at,Vec3 fingers,Vec3 back,bool head=false) {
                const auto turn=[&](Vec3 v) { return side ? Vec3{-v.x,v.y,v.z} : v; };
                p.hand[side].push_back({t[side]+=after,pose,turn(at),turn(fingers),turn(back),head});
            };
            const auto one=[&](std::initializer_list<int> of) { return of.begin()[int(chance()*of.size())]; };
            constexpr float all=40;
            for (int side:{0,1}) {
                // (left ones; the right hand's are mirrored)
                const auto away=[&](float after) { key(side,after,one({Open,Open,Flat}),near(rest,.04f),ahead,above); };
                key(side,0,Open,rest,ahead,above);
                while (t[side]<all) switch (story) {
                case Lap: key(side,any(.4f,1),one({Open,Open,Flat,Grab}),near({-.13f,-.58f,-.22f},.05f),{.35f,-.1f,-.9f},{-.1f,1,0}), t[side]+=any(.5f,4); break;
                case Seated: key(side,any(.4f,1),one({Open,Open,Grab}),near({-.30f,-.72f,.02f},.04f),down,left), t[side]+=any(.5f,4); break;
                case Standing: key(side,any(.4f,1),one({Open,Open,Grab}),near({-.25f,-.70f,-.02f},.04f),down,left), t[side]+=any(.5f,4); break;
                case Crossed: {
                    // (the right arm over the left one: closer to the chest and higher)
                    const Vec3 on=side ? Vec3{.05f,-.38f,-.17f} : Vec3{.05f,-.44f,-.20f};
                    key(side,any(.6f,1),one({Open,Flat}),near(on,.03f),{1,.25f,.1f},{0,.2f,-1});
                    for (int k=0;k<3;++k) key(side,any(.3f,1.5f),one({Grab,Open,Flat}),near(on,.02f),{1,.25f,.1f},{0,.2f,-1});
                    away(any(.5f,1)), t[side]+=any(.5f,2);
                    break; }
                case Scratch:
                    if (side) { away(any(1,3)); break; }
                    key(side,any(.4f,.8f),one({Open,Poke,Pinch}),near({-.15f,.0f,.02f},.03f),up,left,true);
                    scratches.push_back({t[side],0});
                    for (float most=any(.2f,1.6f);most>0;most-=.2f) key(side,.2f,one({Poke,Pinch,Open}),near({-.15f,.0f,.02f},.02f),up,left,true);
                    scratches.back().second=t[side];
                    away(any(.4f,.8f)), t[side]+=any(.5f,3);
                    break;
                case Strap:
                    if (side!=int(seed%4==3)) { away(any(1,3)); break; }
                    key(side,any(.4f,.8f),one({Open,Flat}),near({-.13f,-.03f,-.09f},.03f),up,left,true);
                    for (float most=any(.4f,2);most>0;most-=.4f) key(side,.4f,one({Grab,Pinch,Open}),near({-.13f,-.03f,-.09f},.02f),up,left,true);
                    away(any(.4f,.8f)), t[side]+=any(.5f,3);
                    break;
                case Low: {
                    const auto at=near({-.17f,-.50f,-.26f},.07f);  // (the pointing hand)
                    key(side,any(.3f,.8f),one({Poke,Pinch,Open}),at,{.2f,-.1f,-1},{-.2f,1,0}), key(side,any(.2f,.6f),one({Poke,Pinch}),at,{.2f,-.1f,-1},{-.2f,1,0});
                    break; }
                case Clap:
                    if (side) { t[1]=all; break; }
                    away(any(.5f,2));
                    key(1,t[0]-t[1],Open,rest,ahead,above);
                    for (int k=0,n=int(any(3,9));k<n;++k) for (float x:{.10f,.025f}) {
                        const float dt=any(.12f,.2f);
                        const auto at=near({-x,-.36f,-.27f},.01f);
                        key(0,dt,Flat,at,{.1f,.6f,-.8f},{-1,.1f,0}), key(1,dt,Flat,at,{.1f,.6f,-.8f},{-1,.1f,0});
                    }
                    break;
                case Before: key(side,any(.4f,4),one({Open,Open,Flat,Grab}),near({-.17f,-.42f,-.26f},.10f),ahead,above), t[side]+=any(.2f,3); break;
                // (the hand half closed or a fist, as it hangs and as it goes up)
                case Watch: case Fist: {
                    if (side) { key(side,any(.6f,1),Open,near({-.25f,-.70f,-.02f},.03f),down,left), t[side]+=any(1,5); break; }
                    key(side,any(.4f,.9f),one({Open,Open,Grab}),near({-.24f,-.72f,-.04f},.04f),down,left), t[side]+=any(.3f,6);
                    key(side,.1f,one({Open,Grab}),p.hand[side].back().wrist,down,left);
                    if (story==Watch) key(side,any(.35f,.8f),one({Open,Flat,Grab}),near({-.03f,-.16f,-.31f},.04f),{.95f,.05f,.05f},{0,.64f,.77f});
                    else key(side,any(.35f,.8f),Grab,near({-.30f,-.04f,-.24f},.05f),up,{0,0,1});
                    t[side]+=any(.5f,3);
                    break; }
                // (the arm out ahead, or the hand up beside the shoulder; it comes down for a moment only)
                case Orders: {
                    if (side) { key(side,any(.6f,1),Open,near({-.25f,-.70f,-.02f},.03f),down,left), t[side]+=any(1,5); break; }
                    const bool high=chance()<.3f;
                    const int sign=high ? Flat : one({Poke,Poke,Flat});
                    key(side,any(.35f,.7f),one({Open,Open,Grab}),near({-.24f,-.70f,-.06f},.05f),down,left), t[side]+=any(0,1.2f);
                    key(side,.1f,one({Open,Grab}),p.hand[side].back().wrist,down,left);
                    if (high) key(side,any(.35f,.7f),sign,near({-.26f,-.12f,-.32f},.05f),up,{0,0,1});
                    else key(side,any(.35f,.7f),sign,near({-.12f,-.22f,-.55f},.08f),{.05f,.05f,-1},above);
                    t[side]+=any(.3f,1.2f);
                    break; }
                }
            }
            Look was{0,0};
            for (float at=0;at<all;) {
                Look to{0,any(-45,5)};
                if (move==1) to={0,any(-65,30),any(-80,80),{any(-.15f,.15f),any(-.12f,.02f),any(-.5f,.08f)}};
                if (move==2) to.turn=was.turn+any(-120,120);
                was.time=at, p.look.push_back(was);
                was=to, was.time=at+any(.35f,1)*(move==2 ? 1.5f : 1), p.look.push_back(was);
                at=was.time+any(.5f,4);
            }
            Game game;
            game.wears=true;
            fsw::scene::body::Body body;
            for (int n=0;n<all*rate;++n) p.picture(n,game.holds(),[&] {
                wear(body,p.s);
                game.tick(p.s,p.seated);
                if (game.mode==3) game.mode=1;
            });
            minutes+=all/60;
            things[0]+=game.taken, things[1]+=game.count(kR2), things[2]+=game.count(kL2), pauses+=game.count(kStart);
            for (auto [from,to]:scratches) {
                const int n=std::min(7,int((to-from)/.25f+.01f));
                ++scratched[n], called[n]+=game.count(kL2,from-.3f,to+.6f);
            }
            for (auto [at,button]:game.pressed) for (const auto& k:tiles) if (button==k.button && button!=kStart && button!=kSquare && button!=kCross && button!=kCircle && button!=kL3) { ++keys; break; }
        }
        if (print) {
            std::fprintf(stderr,"%s %s%s%s: in %.0f minutes binoculars %d, GPS %d, handset %d, pauses %d, keys at the wrist %d\n",what,names[story],moves[move],poor ? ", cameras that miss a lot" : "",minutes,
                         things[0],things[1],things[2],pauses,keys);
            for (int n=0;n<8;++n) if (scratched[n]) std::fprintf(stderr,"    of %d scratches of %.2f to %.2f s %d\n",scratched[n],n*.25,n*.25+.25,called[n]);
        }
        // (nobody can tell a hand that stays at the ear for longer from one that waits for the handset)
        if (story==Scratch) things[2]=called[0]+called[1]+called[2]+called[3];
        // (what a closed hand on its way up passes, and a fist that turns before the face, is another matter: here it is the GPS, and between two signs the
        // binoculars, which would come along with the arm)
        if (story==Orders) optics+=things[0];
        if (story==Watch || story==Fist || story==Orders) { gps+=things[1]; continue; }
        (move ? rare : bad)+=things[0]+things[1]+things[2]+pauses+keys;
    }
    worn={};
    fit={};
    // (of three hours with a head that only nods, and more than two in which it never rests)
    // (and of more than an hour in which the left arm goes up from the hip every few seconds: once 66)
    // (the arm that gives one sign after the other for 36 minutes brought the binoculars along 23 times while closing beside them was enough)
    if (!print) CHECK(bad<=1 && rare<=22 && gps<=12 && optics<=6);
    return 0;
}

// Every key at the wrist, by a short, a middling and a tall player, by hand and with controllers (their tip is the finger), both arms trembling
int peopleTests() {
    const char* what="people";
    for (float k:{.82f,1.f,1.15f}) for (bool controllers:{false,true}) for (int key=0;key<int(std::size(tiles));++key) {
        fit={{-.19f,-.15f,.19f},.24f,.26f};  // (the soldier's arm, as avatar.h measures it while he looks down: the same for all of them)
        charlie=key==7;
        currentTeam=key==5 ? 2 : 1;
        oneMan=false;
        panelHold={};
        const Vec3 wrist=Vec3{-.03f,-.16f,-.31f}*k, across{.95f,.05f,.05f}, up{0,.64f,.77f};
        Sample s;
        s.focused=true;
        s.watch=true;
        auto& left=s.hand[0];
        auto& right=s.hand[1];
        const auto arm=[&](Vec3 off) {
            if (!controllers) return Fingers().read(placed(poses[Flat],0,wrist+off,across,up),left);
            const Vec3 fingers=Normalize(across), back=Normalize(up-fingers*Dot(fingers,up));
            left.valid=true;
            left.grip=frame(back*-1,Cross(fingers,back),fingers*-1,wrist+off+fingers*.065f);
            return true;
        };
        CHECK(arm({}) && wristVisible(s));
        const auto calm=wristFrame(s);
        const float far=length(s.head.Translation()-calm.Translation());
        CHECK(far>.17f && far<.48f);
        const auto t=tile(key);
        const auto spot=TransformPoint({t.x,t.y,0},calm);
        CHECK(length(spot-Vec3{.2f,-.25f,.05f}*k)<.57f*k+.17f);  // (the hand is longer than the arm by a finger)
        Controls controls;
        uint16_t pressed=0;
        for (int n=0;n<240;++n) {
            const float at=n/90.f, way=std::clamp((at-1.f)/.35f,0.f,1.f)-std::clamp((at-1.8f)/.3f,0.f,1.f);
            const auto shake=[&](float rate) { return Vec3{std::sin(at*rate),std::sin(at*rate*1.3f+1),std::sin(at*rate*.8f+2)}*.0022f; };
            CHECK(arm(shake(47)) && wristVisible(s));
            right.valid=true;
            right.tip=TransformPoint({t.x,t.y,.09f*(1-way)},calm)+shake(53);
            right.grip=fsw::scene::PoseMatrix({},right.tip+Vec3{0,0,.09f});
            s.time=100+at;
            PadState pad;
            controls.update(s,pad,1,false,1/90.f);
            pressed|=pad.buttons;
        }
        CHECK(pressed==t.button);
    }
    fit={};
    charlie=oneMan=false;
    currentTeam=0;
    return 0;
}
// A hand that comes up from the player's side and pokes at once, while the cameras lose and misread this one too: how many of the pokes press nothing
// (`down`: and goes back down past the other keys, 1 straight away, 2 after a moment before the face)
int hasty(bool poor, unsigned seeds, int& rifles, int& twice, int& wrong, int down=0) {
    int missed=0;
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=seeds;++seed) for (int key:{0,2,3}) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*15485863+rate+key,poor);
        const Vec3 wrist=seed%2 ? Vec3{-.02f,-.20f,-.42f} : Vec3{0,-.30f,-.32f}, across{.95f,.05f,.05f}, face{0,seed%2 ? .45f : .7f,.88f}, points{-.80f,.15f,-.55f}, back{.3f,.9f,.1f};
        p.hand[0]={{0,Flat,wrist,across,face},{4.f,Flat,wrist,across,face}};
        Sample calm;
        calm.focused=true;
        Fingers().read(placed(poses[Flat],0,wrist,across,face),calm.hand[0]);
        const auto at=wristFrame(calm);
        const auto t=tile(key);
        const auto finger=[&](float z) { return TransformPoint({t.x,t.y,z},at)-placed(poses[Poke],1,{},points,back).p[10]; };
        p.hand[1]={{0,Open,{.24f,-.75f,0},{0,-1,0},{1,0,0}},{.9f,Open,{.24f,-.75f,0},{0,-1,0},{1,0,0}},{1.55f,Poke,finger(.09f),points,back},
                   {2.f,Poke,finger(-.006f),points,back},{2.35f,Poke,finger(-.006f),points,back},{2.75f,Poke,finger(.09f),points,back},{4.f,Poke,finger(.09f),points,back}};
        if (down) {
            // (off the key, and then to the side by the shortest way)
            const float off=.15f+.004f*(seed%30), lasts=.35f+.05f*(seed%7), rests=down>1 ? .1f+.03f*(seed%11) : 0;
            p.hand[1].resize(5);
            for (float t:{2.35f+off,2.35f+off+rests}) if (rests>0 || t==2.35f+off) p.hand[1].push_back({t,Poke,finger(down>1 ? .04f+.001f*(seed%20) : .02f+.002f*(seed%20)),points,back});
            const Vec3 side=down>1 ? Vec3{.10f+.05f*(seed%5),-.78f+.03f*(seed%4),-.12f+.05f*(seed%6)} : Vec3{.24f,-.75f,0};
            for (float t:{2.35f+off+rests+lasts,4.f}) p.hand[1].push_back({t,Open,side,{0,-1,0},{1,0,0}});
        }
        Game game;
        Rifle rifle;
        for (int n=0;n<p.pictures();++n) p.picture(n,0,[&] { game.tick(p.s,false); rifle.picture(p.s); rifle.update(p.s,true); rifles+=rifle.raised; });
        const int times=game.count(tiles[key].button);
        missed+=!times;
        twice+=times>1;
        for (auto [time,b]:game.pressed) for (const auto& k:tiles) wrong+=b==k.button && k.button!=tiles[key].button;
    }
    return missed;
}
// The handset, by people whose arms go as arms do (xr_performer.h): in an arc from where they hang or hover, past the headset's edge, where the cameras
// lose them. How many have it at the first try, and who misses it three times running.
int earTests() {
    const char* what="handset";
    const float tall=place.tall;
    constexpr int people=60;
    for (int way=0;way<3;++way) {  // the elbow raised; down, as with a telephone; either, and the head turned a little
        int first=0, stuck=0;
        for (int who=1;who<=people;++who) {
            performer::Actor actor{unsigned(who+1000*way)};
            performer::Chance chance(unsigned(who*131+way*7+1));
            PlayedCameras cameras(unsigned(who*7+1));
            Fingers fingers[2];
            HandMemory memory[2];
            Controls controls;
            gpsHand=0, radioHand=-1, handled={}, calling=0, oneMan=wristClear=false, panelHold={};
            place.tall=actor.manner.man.tall;
            const int rate=who%2 ? 90 : 72;
            enum { Waits, Goes, Rests, Returns } state=Waits;
            double tick=0, until=1, began=0;
            int tried=0, missed=0;
            for (int n=0;n<rate*30 && tried<4;++n) {
                const double t=n/double(rate);
                if (state==Waits && t>until) {
                    ++tried, began=t, state=Goes;
                    actor.toYaw=way==2 ? chance(-35,35) : 0, actor.toPitch=way==2 ? chance(-25,10) : chance(-12,4);
                    const bool low=way==1 || (way==2 && chance.in(.5f));
                    actor.go(0,low ? actor.place(0,{-.15f,-.14f,.04f},{-.15f,.97f,-.2f},{-1,.1f,.1f},chance(.6f,.95f)) :
                                     actor.place(0,{-.17f,.01f,.02f},{.18f,.8f,-.55f},{-1,.1f,.1f},chance(.6f,.95f)),chance(.5f,.8f));
                } else if (state==Goes && (t-began>3 || (radioHand==0 && t-began>.9))) {
                    const bool has=radioHand==0;
                    first+=has && tried==1, missed+=!has, state=Rests, until=t+chance(.8f,2);
                } else if (state==Rests && t>until) actor.home(0), state=Returns, until=t+chance(1,2);
                else if (state==Returns && t>until) state=Waits;
                actor.update(t);
                Sample s;
                const auto [yaw,pitch]=actor.look();
                s.head=Mul(fsw::scene::PoseMatrix({std::sin(pitch/2),0,0,std::cos(pitch/2)},{}),fsw::scene::PoseMatrix({0,std::sin(-yaw/2),0,std::cos(yaw/2)},actor.eyes));
                s.focused=true, s.time=t+100, s.frame=n, s.reference=fsw::scene::PoseMatrix({},{});
                Joints j[]{actor.joints[0],actor.joints[1]};
                const Vec3 palm[]{j[0].p[0],j[1].p[0]};
                for (int i:{0,1}) {
                    if (!cameras(j[i],i,s.head,&palm[1-i],t) || !fingers[i].read(j[i],s.hand[i])) {
                        s.hand[i]={}, fingers[i]={};
                        if (wide) cameras.guess(j[i],i), s.hand[i]=unseenHand(j[i]);
                    }
                    memory[i].update(s.hand[i],i,s.head,s.time,radioHand==i);
                }
                for (;tick<=t;tick+=1/60.) { PadState pad; controls.update(s,pad,1,false,1/60.f); }
            }
            stuck+=missed>2;
        }
        if (first<people*.8f || stuck>2) std::fprintf(stderr,"handset, way %d: %d of %d at the first try, %d missed it three times\n",way,first,people,stuck);
        CHECK(first>=people*.8f && stuck<=2);
    }
    place.tall=tall, radioHand=-1;
    return 0;
}
int wristTests() {
    const char* what="wrist";
    // However the hand is bent against the forearm, the display's edge towards the elbow keeps off the sleeve.
    fit={{-.2f,-.25f,.05f},.30f,.27f};
    int bent=0;
    float least=9;
    for (Vec3 wrist:{Vec3{0,-.22f,-.30f},Vec3{-.06f,-.18f,-.34f},Vec3{-.10f,-.22f,-.36f},Vec3{-.02f,-.20f,-.42f}}) for (int n=0;n<60;++n) {
        const float a=(n%12-4)*.15f, b=(n/12-1)*.3f;
        const Vec3 fingers{std::cos(a)*std::cos(b),std::sin(b),-std::sin(a)*std::cos(b)};
        Sample s;
        s.focused=true;
        CHECK(Fingers().read(placed(poses[Flat],0,wrist,fingers,{0,.45f,.88f}),s.hand[0]));
        const auto face=wristFrame(s);
        const auto axes=yawFrame(s.head);
        const auto& h=s.hand[0];
        const auto x=Normalize(h.joints[12]-h.joints[1]), y=Normalize(h.joints[22]-h.joints[7]);
        const auto arm=fsw::scene::ik::solve(TransformPoint(fit.shoulder,axes),h.joints[1],elbowHint(x,y,axes,-1),fit.upper,fit.lower);
        const auto along=Normalize(arm.wrist-arm.elbow), edge=TransformPoint({-kWristWide,0,0},face)-arm.wrist;
        if (Dot(face.Row(0),along)>.999f || length(face.Translation()-arm.wrist)<.0701f) continue;  // (straight; or it lies on the hand)
        least=std::min(least,length(edge-along*Dot(edge,along)));
        ++bent;
    }
    CHECK(bent>150 && least>.05f);  // (the sleeve's 45 mm)
    fit={};
    int past=0;
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=30;++seed) for (int key:{0,1,3}) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*32452843+rate);
        const Vec3 wrist{-.02f,-.20f,-.42f}, across{.95f,.05f,.05f}, face{0,.45f,.88f};
        const int shape=seed%3==0 ? Open : seed%3==1 ? Flat : Grab;
        p.hand[0]={{0,shape,wrist,across,face},{5.f,shape,wrist,across,face}};
        // Where the key is
        Sample calm;
        calm.focused=true;
        Fingers().read(placed(poses[shape],0,wrist,across,face),calm.hand[0]);
        CHECK(wristVisible(calm));
        const auto t=tile(key);
        const auto spot=TransformPoint({t.x,t.y,0},wristFrame(calm)), before=TransformPoint({t.x+.01f,t.y-.01f,.10f},wristFrame(calm));
        const auto finger=[&](Vec3 at) {
            const auto j=placed(poses[Poke],1,{},{-.45f,.25f,-.85f},{.3f,.9f,.1f});
            return at-j.p[10];
        };
        p.hand[1]={{0,Poke,finger(before),{-.45f,.25f,-.85f},{.3f,.9f,.1f}},{1.5f,Poke,finger(before),{-.45f,.25f,-.85f},{.3f,.9f,.1f}},
                   {1.8f,Poke,finger(spot),{-.45f,.25f,-.85f},{.3f,.9f,.1f}},{2.4f,Poke,finger(spot),{-.45f,.25f,-.85f},{.3f,.9f,.1f}},
                   {2.7f,Poke,finger(before),{-.45f,.25f,-.85f},{.3f,.9f,.1f}},{5.f,Poke,finger(before),{-.45f,.25f,-.85f},{.3f,.9f,.1f}}};
        p.gone[0]={{1.7f,2.6f}};
        p.trouble[1]=false;  // (nothing hides the pressing hand: it is the nearer one)
        Game game;
        float gap=0, last=0;
        for (int n=0;n<p.pictures();++n) p.picture(n,0,[&] {
            const float time=float(p.s.time-100);
            game.tick(p.s,false);
            if (wristVisible(p.s)) gap=std::max(gap,time-last), last=time;
        });
        // (a player aims at the panel that they see, here the finger goes to where it is without the trembling)
        past+=!game.count(tiles[key].button);
        if (game.count(tiles[key].button)>1 || gap>.2f || last<4.9f) {
            std::fprintf(stderr,"%s: rate %d seed %u key %d, %d times, away for %.2f, last seen %.2f\n",what,rate,seed,key,game.count(tiles[key].button),gap,last);
            return 1;
        }
    }
    CHECK(past<=5);
    int rifles=0;
    int late[2], again[2]{}, other[2]{};
    for (bool poor:{false,true}) late[poor]=hasty(poor,30,rifles,again[poor],other[poor]);
    // (of 270: lost or misread in the third of a second that it is there; poor ones lose both hands at once)
    if (std::getenv("WRONG")) std::fprintf(stderr,"hasty pokes: %d missed, %d twice, %d another key; with poor cameras %d, %d, %d\n",late[0],again[0],other[0],late[1],again[1],other[1]);
    CHECK(late[0]<=8 && !again[0] && !other[0] && late[1]<=85 && again[1]<=2 && other[1]<=3);
    // (one that the cameras lose on its way back presses nothing on its way)
    for (int down:{1,2}) {
        for (bool poor:{false,true}) again[poor]=other[poor]=0, late[poor]=hasty(poor,30,rifles,again[poor],other[poor],down);
        if (std::getenv("WRONG")) std::fprintf(stderr,"... and down again%s: %d missed, %d twice, %d another key; with poor cameras %d, %d, %d\n",down>1 ? " after a moment" : "",late[0],again[0],other[0],late[1],again[1],other[1]);
        CHECK(late[0]<=8 && !again[0] && other[0]<=2 && other[1]<=8);
    }
    // The middle cell held for the items: half a second in one go, also while the cameras lose or misread the finger
    int dropped=0, twice=0;
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=90;++seed) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*49979687+rate);
        const Vec3 wrist=seed%2 ? Vec3{-.02f,-.20f,-.42f} : Vec3{0,-.30f,-.32f}, across{.95f,.05f,.05f}, face{0,seed%2 ? .45f : .7f,.88f}, points{-.80f,.15f,-.55f}, back{.3f,.9f,.1f};
        p.hand[0]={{0,Flat,wrist,across,face},{4.f,Flat,wrist,across,face}};
        Sample calm;
        calm.focused=true;
        Fingers().read(placed(poses[Flat],0,wrist,across,face),calm.hand[0]);
        const auto at=wristFrame(calm);
        const auto t=tile(4);
        const auto finger=[&](float z) { return TransformPoint({t.x,t.y,z},at)-placed(poses[Poke],1,{},points,back).p[10]; };
        p.hand[1]={{0,Poke,finger(.09f),points,back},{1.5f,Poke,finger(.09f),points,back},{1.9f,Poke,finger(-.006f),points,back},
                   {2.9f,Poke,finger(-.006f),points,back},{3.2f,Poke,finger(.09f),points,back},{4.f,Poke,finger(.09f),points,back}};
        Game game;
        Rifle rifle;
        float held=0, longest=0;
        for (int n=0;n<p.pictures();++n) p.picture(n,0,[&] {
            held=game.tick(p.s,false)&kSquare ? held+1/60.f : 0;
            longest=std::max(longest,held);
            rifle.picture(p.s);
            rifle.update(p.s,true);
            rifles+=rifle.raised;
        });
        dropped+=longest<.6f;
        twice+=game.count(kSquare)>1;
    }
    CHECK(dropped<=4 && !twice);  // (of 270)
    CHECK(!rifles);  // (the hands lie as if they held one)
    int wrong=0;
    for (int rate:{72,90,120}) for (unsigned seed=1;seed<=30;++seed) for (int spot=0;spot<10;++spot) {
        Player p;
        p.rate=rate;
        p.cameras=PlayedCameras(seed*86028157+rate+spot);
        const Vec3 wrist{-.06f,-.28f,-.26f}, across{.97f,.05f,-.15f}, face{0,.6f,.8f}, down{-.20f,-.60f,-.20f};
        Sample calm;
        calm.focused=true;
        Fingers().read(placed(poses[Open],0,wrist,across,face),calm.hand[0]);
        CHECK(wristVisible(calm));
        const auto t=tile(spot%5==4 ? 9 : spot%5);
        const auto finger=[&](Vec3 at) { return at-placed(poses[Poke],1,{},{-.45f,.25f,-.85f},{.3f,.9f,.1f}).p[10]; };
        const auto before=finger(TransformPoint({t.x,t.y,.06f},wristFrame(calm)));
        if (spot<5) {
            p.hand[0]={{0,Open,wrist,across,face},{5.f,Open,wrist,across,face}};
            p.hand[1]={{0,Poke,before,{-.45f,.25f,-.85f},{.3f,.9f,.1f}},{2.f,Poke,before,{-.45f,.25f,-.85f},{.3f,.9f,.1f}},
                       {2.5f+.1f*(seed%4),Poke,{.13f,-.32f,-.36f},{0,.1f,-1},{0,1,0}},{5.f,Poke,{.13f,-.32f,-.36f},{0,.1f,-1},{0,1,0}}};
        } else {
            const auto rests=finger(TransformPoint({t.x,t.y,.004f*(int(seed)%7-3)},wristFrame(calm)));
            p.hand[0]={{0,Open,down,ahead,above},{1.f,Open,down,ahead,above},{1.6f,Open,wrist,across,face},{5.f,Open,wrist,across,face}};
            p.hand[1]={{0,Open,rests,{-.45f,.25f,-.85f},{.3f,.9f,.1f}},{5.f,Open,rests,{-.45f,.25f,-.85f},{.3f,.9f,.1f}}};
        }
        Game game;
        for (int n=0;n<p.pictures();++n) p.picture(n,0,[&] { game.tick(p.s,false); });
        for (auto [time,b]:game.pressed) for (const auto& k:tiles) if (b==k.button) {
            ++wrong;
            if (std::getenv("WRONG")) std::fprintf(stderr,"wrong %d %u %d %04x at %.2f\n",rate,seed,spot,b,time);
            if (spot>=5) break;
            std::fprintf(stderr,"%s: rate %d seed %u key %d, %04x at %.2f\n",what,rate,seed,spot,b,time);
            return 1;
        }
    }
    CHECK(wrong<=20);  // (in 37 minutes)
    return 0;
}

// A finger that has held the item key and goes down past OK, lost for a third of a second on its way: it presses nothing (as a run had it, and a grenade fell before
// the team's own feet). One that comes back at a key has poked it.
int pastTest() {
    const char* what="past the keys";
    constexpr float dt=1/60.f;
    for (int way:{0,1,2}) {
        struct Poke f;
        f.settles=.10f;
        int first=-1, other=-1;
        const auto tick=[&](Vec3 mm, float unseen=0) {
            const Vec3 tip{mm.x/1000,mm.y/1000,mm.z/1000};
            f.thing({0,0,0},dt);
            int hit=f.key(f(tip,tip,unseen,false,dt),tip,tileUnder);
            if (unseen>0) hit=f.unseenKey(unseen,dt,tileUnder);
            if (hit>=0) (first<0 || hit==first ? first : other)=hit;
        };
        for (int n=0;n<20;++n) tick({5,-5,60});
        for (float z:{48.f,40.f,24.f,12.f,2.f,-10.f,-14.f}) tick({1,-2,z});
        for (int n=0;n<50;++n) tick({1,-2,-15});
        CHECK(first==4);
        for (Vec3 p:{Vec3{2,0,-3},Vec3{9,-2,21},Vec3{10,-3,31},Vec3{14,-9,60}}) tick(p);
        if (way==1) {
            // (straight on to the next key: while nobody sees it, it gets there)
            for (int n=0;n<60;++n) tick({14,-9,60});
            for (int n=1;n<=16;++n) tick({14,-9,60},n*dt);
            for (int n=0;n<14;++n) tick({60,-38,-8});
            CHECK(other==tileUnder({.060f,-.038f,0},-1) && other>=0);
            continue;
        }
        for (int n=1;n<=17;++n) tick({14,-9,60},n*dt);
        for (Vec3 p:{Vec3{37,-17,59},Vec3{37,-21,50},Vec3{52,-23,22},Vec3{60,-34,-3},Vec3{71,-42,-26}}) tick(p);
        if (way==2) for (int n=1;n<=3;++n) tick({71,-42,-26},n*dt);
        for (Vec3 p:{Vec3{75,-51,-45},Vec3{80,-60,-70},Vec3{84,-75,-100}}) tick(p);
        CHECK(other<0);
    }
    return 0;
}

// What is seen of a hand that is lost and comes back: nothing for a sixth of a second, then an empty one sinks to the side, and it glides back.
int memoryTests() {
    const char* what="memory";
    for (int rate:{72,90,120}) for (int side:{0,1}) for (bool holds:{false,true}) {
        const float sign=side ? 1.f : -1.f, dt=1.f/rate;
        const auto pose=placed(poses[Flat],side,{sign*.2f,-.25f,-.35f},{0,.1f,-1},{0,1,0});
        Fingers fingers;
        HandMemory memory;
        Vec3 before[26];
        float most=0, steady=0;
        for (int n=0;n<5*rate;++n) {
            const float time=n*dt;
            Hand h;
            const bool seen=!(n>rate && n<rate+rate/9) && !(n>2*rate && n<7*rate/2);
            if (!seen || !fingers.read(pose,h)) h=Hand();
            memory.update(h,side,Sample().head,100+time,holds);
            CHECK(h.there());
            if (std::abs(n-2*rate-HandMemory::hole*rate)>.6f) CHECK(h.valid==(n-2*rate<HandMemory::hole*rate || n>=7*rate/2));
            CHECK((h.unseen>0)==!seen);
            float step=0, off=0;
            for (int k=0;k<26;++k) {
                CHECK(std::abs(length(h.joints[k]-h.joints[1])-length(pose.p[k]-pose.p[1]))<1e-3f || time>3.4f);
                if (n) step=std::max(step,length(h.joints[k]-before[k]));
                off=std::max(off,length(h.joints[k]-pose.p[k]));
                before[k]=h.joints[k];
            }
            // (as fast as an arm: 3 m/s; coming back a third of the way in a picture)
            if (time<3.45f) most=std::max(most,step*rate);
            if (time<2.5f || holds) steady=std::max(steady,off);
            if (!holds && time>3.3f && time<3.5f-dt) CHECK(h.joints[12].y<h.joints[1].y-.05f && h.joints[1].y<-.6f && h.joints[7].z<h.joints[22].z);
            if (time>3.5f && time<3.5f+1.5f*dt) CHECK(step<.45f*std::max(.05f,off+step));
            if (time>3.8f) CHECK(off<.002f);
        }
        CHECK(most<3 && steady<1e-4f);
    }
    // A controller's grip that is lost keeps what it holds, else it is forgotten.
    for (bool holds:{false,true}) {
        HandMemory memory;
        Hand h;
        for (int n=0;n<200;++n) {
            h=Hand();
            h.valid=n<50;
            memory.update(h,0,Sample().head,100+n/90.,holds);
        }
        CHECK(h.there()==holds && !h.valid);
    }
    return 0;
}
// A hand that no camera sees and that the runtime makes out (Hand::wide) goes where that says, evenly, with the fingers that were seen last and without
// doing anything. Under the other hand's finger it waits. One that the runtime loses as well stays, and an empty one sinks.
int guessTests() {
    const char* what="guessed hands";
    for (int rate:{72,90,120}) for (int side:{0,1}) for (int use:{0,1,2}) {
        const bool holds=use>0, touched=use>1;
        const float sign=side ? 1.f : -1.f, dt=1.f/rate;
        HandMemory memory;
        Vec3 before{};
        float fastest=0, still=0;
        for (int n=0;n<8*rate;++n) {
            const float time=n*dt;
            // Seen in front, from one second on not: down to the side, back up; from five seconds on nobody knows it.
            const float way=time<1 ? 0 : time<4 ? Player::smooth(time-1) : 1-Player::smooth(time-4);
            const Vec3 wrist{sign*(.2f+.1f*way),-.25f-.4f*way,-.35f+.35f*way}, beside{.05f,.04f,-.05f};
            const auto real=placed(poses[Grab],side,wrist,{0,.1f,-1},{0,1,0});
            Hand h;
            if (time<1) CHECK(Fingers().read(real,h));
            if (time>=1 && time<5) {
                // (its fingers are guessed as well: open ones)
                auto j=placed(poses[Flat],side,wrist+beside,{0,.1f,-1},{0,1,0});
                j.guessed=j.wide=true;
                h=unseenHand(j);
                CHECK(h.wide && !h.valid);
            }
            memory.update(h,side,Sample().head,100+time,holds,touched);
            const float lost=1+HandMemory::hole, guessed=touched ? 2.5f : lost;
            CHECK(h.there() && h.tracked && (std::abs(time-lost)<1.5f*dt || h.valid==(time<lost)));
            if (std::abs(time-guessed)>1.5f*dt && std::abs(time-5)>.5f*dt) CHECK(h.wide==(time>guessed && time<5));
            if (time>=1.2f) CHECK(!h.press && !h.squeeze && !h.pointing && h.shape==Shape::Fist);
            const auto off=h.joints[1]-wrist;
            if (h.wide && time>(touched ? 3.f : 2.1f)) CHECK(length(off-beside)<.05f);  // (it glides after)
            if (touched && time>1 && time<2.4f) still=std::max(still,length(h.joints[1]-Vec3{sign*.2f,-.25f,-.35f}));
            if (holds && time>5) still=std::max(still,length(h.joints[1]-before));
            if (!holds && time>7) CHECK(h.joints[1].y<-.6f);
            if (n) fastest=std::max(fastest,length(h.joints[1]-before)*rate);
            before=h.joints[1];
        }
        CHECK(still<1e-4f && fastest<(touched ? 6.f : 3.f));
    }
    // One that has never been seen is there as soon as the runtime knows it
    HandMemory memory;
    auto j=placed(poses[Grab],0,{-.3f,-.7f,0},{0,-1,0},{-1,0,0});
    j.guessed=j.wide=true;
    auto h=unseenHand(j);
    memory.update(h,0,Sample().head,100,false);
    CHECK(h.there() && h.wide && !h.valid && !h.squeeze && h.shape==Shape::Rest && length(h.joints[1]-j.p[1])<1e-4f);
    return 0;
}

}

int main(int argc, char** argv) {
    // (with an argument it prints the tables; 0, 1: with hands out of view off, on)
    if (argc>1) { for (bool w:{false,true}) if (*argv[1]!=(w ? '0' : '1')) wide=w, poorTests(100,true), idleTests(30,true); return 0; }
    for (bool w:{false,true}) {
        wide=w;
        if (binocularTests(false) || binocularTests(true) || stayTest() || downTest() || vestTests() || gpsTests() || mapTests() || radioTests() || earTests() || wristTests() || pastTest() || peopleTests() || memoryTests() || guessTests() ||
            poorTests(12,false) || idleTests(5,false)) {
            std::fprintf(stderr,"hands out of view %s\n",wide ? "on" : "off");
            return 1;
        }
    }
    return 0;
}
