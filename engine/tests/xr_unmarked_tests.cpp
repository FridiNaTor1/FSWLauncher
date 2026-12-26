// A grenade that nobody has marked a place for goes where the hand has shown one (xr_pointer.h), by whatever way the arm gets from there into the throw: at once,
// from a rest, the raised rifle or the belt, right after a sign, by the same arm or the other, with hands that shake. And so does the launcher's round, by FIRE.
// The players and their cameras are those of xr_signs_tests.cpp; the hand's line, the rifle and the signs go together as in fsw/runtime/vr_commands.h.
#include "platform/xr_actor.h"
#include "platform/xr_memory.h"
#include "platform/xr_orders.h"
#include "platform/xr_played.h"
#include "platform/xr_ray.h"
#include "platform/xr_rifle.h"
#include "platform/xr_signs.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>

using namespace fsw::xr;
namespace pf=fsw::xr::performer;
namespace {
constexpr float farthest=18.3f, nearest=4;  // metres that a frag flies (fsw/runtime/vr_throw.h)
enum Into { Straight, Rests, OtherStays, OtherRests, FromRifle, FromBelt, AfterSign, Ways };
constexpr const char* names[]{"at once","from a rest","the other arm, it stays out","the other arm, it rests","from the raised rifle","from the belt","right after a sign"};

struct Player {
    pf::Actor actor;
    pf::Chance chance;
    int rate;
    bool trouble;
    PlayedCameras cameras;
    Fingers fingers[2];
    HandMemory memory[2];
    Rifle rifle;
    Signs signs;
    HandRay ray;
    Rest rest;
    Pointing hand;
    Sample s;
    double time=10, tick=10;
    // The game: a grenade waits, its arc ends there
    bool waits=false, busy=false, tells=false, away=false;
    Vec3 ring{0,-1.6f,-9};
    Signs::Taken taken;       // the sign that threw it
    Vec3 went;                // ... there
    const char* refused=nullptr;
    double finger=-10;
    // What else hangs on him: the keys at his wrist, the GPS and the handset
    bool wears=false, grabs=false;
    Controls controls;
    int keys=0, gps=0, handset=0, pressed=-1;
    std::string others, after;  // what else was taken for a sign, and that once it was thrown

    Player(unsigned seed, int mode) : actor(seed), chance(seed*31+5), rate(seed%4==0 ? 72 : seed%4==1 ? 90 : seed%4==2 ? 120 : 60), trouble(mode>0), cameras(seed+1,mode==2) {
        place.tall=actor.manner.man.tall;
    }
    void step() {
        const float dt=1.f/rate;
        time+=dt;
        actor.update(time);
        const auto [a,e]=actor.look();
        s=Sample();
        s.head=fsw::scene::Mul(fsw::scene::PoseMatrix({std::sin(e/2),0,0,std::cos(e/2)},{}),fsw::scene::PoseMatrix({0,-std::sin(a/2),0,std::cos(a/2)},actor.eyes));
        s.reference=fsw::scene::PoseMatrix({},{});
        s.focused=true;
        s.time=time;
        Joints j[]{actor.joints[0],actor.joints[1]};
        const Vec3 palm[]{j[0].p[0],j[1].p[0]};
        for (int i:{0,1}) {
            const bool seen=!trouble || cameras(j[i],i,s.head,&palm[1-i],time);
            if (!seen || !fingers[i].read(j[i],s.hand[i])) s.hand[i]={}, fingers[i]={};
            memory[i].update(s.hand[i],i,s.head,s.time,rifle.raised);
        }
        rifle.picture(s);
        for (;tick<=time;tick+=1/60.) poll(1/60.f);
    }
    // One of the game's ticks: commands() of vr_commands.h
    void poll(float dt) {
        if (wears) {
            loaded=waits && !grabs;
            fsw::input::PadState pad;
            controls.update(s,pad,1,false,dt);
            keys+=wristKey>=0 && wristKey!=pressed, pressed=wristKey;
            gps+=controls.gps!=nullptr, handset+=controls.radio && !std::strncmp(controls.radio,"taken",5);
        }
        rifle.update(s,true,!busy,true,{20,30,120,false,reload::Carbine});
        const auto& h=s.hand[1];
        Pointing::In in;
        in.time=s.time;
        in.bare=in.marks=h.tracked;
        const bool there=ray.update(s,1,dt), up=rifle.ready>.4f;
        in.seen=h.valid && there;
        const Vec3 line=ray.seen ? rest.update(ray.way,there ? dt : 0,there ? ray.moving : 0) : ray.way;
        in.away=busy || up;
        in.field.kind=waits ? Field::Throw : Field::Ground, in.field.waits=in.field.accepts=in.field.keeps=waits;
        Signs::In arms;
        arms.tall=place.tall;
        arms.marked=!waits, arms.throws=waits;
        arms.free[0]=!up && !busy && !(wears && radioHand==0), arms.free[1]=!up && !in.away && !h.press && !hand.pinching() && !(wears && radioHand==1);
        for (int i:{0,1}) arms.from[i]=rifle.gave[i];
        if (waits) arms.face[0]=arms.face[1]=0;
        const auto got=signs.update(s,arms);
        if (got.sign!=Sign::None && !waits && taken.sign!=Sign::None) after+=std::string(" ")+signNames[int(got.sign)]+(got.side ? "" : " (left)");
        if (got.sign!=Sign::None && waits) {
            if (got.sign==Sign::Throw || got.sign==Sign::Fire) {
                const bool same=got.side && got.sign==Sign::Fire;
                const auto shown=hand.shown(same ? got.since : s.time,same);
                taken=got, went=shown.on ? shown.at : ring, refused=shown.why, waits=false;
            } else others+=std::string(" ")+signNames[int(got.sign)];
        }
        if (!waits) { hand=Pointing(); return; }
        if (in.seen) {
            const Vec3 wrist=h.joints[1]-s.head.Translation();
            in.wrist={0,wrist.y,-std::hypot(wrist.x,wrist.z)};
            in.way=line;
            in.press=h.press;
            in.fist=h.shape==Shape::Fist;
            in.sign=signs.busy(1);
            in.finger=points(h,signs.arm(1)) && !in.sign && in.wrist.z<-.16f;
            in.clear=h.indexOut()>.5f;
            if (in.finger) finger=s.time;
            in.gap=length(h.joints[5]-h.joints[10])/std::max(.03f,length(h.joints[7]-h.joints[22]));
            const float floor=-place.tall;
            const auto plain=[floor](Vec3 a, Vec3 b, Vec3* at) { if (a.y<floor || b.y>=floor) return false; *at=a+(b-a)*((a.y-floor)/(a.y-b.y)); return true; };
            const auto met=ground(ray.from,line,floor,50,plain);
            if ((in.found=met.found)) {
                in.spot=met.spot;
                const float away=std::hypot(in.spot.x-actor.eyes.x,in.spot.z-actor.eyes.z);
                in.feet=away<nearest;
                if (in.feet) in.why=s.time-finger<.5 && in.wrist.y>-.62f ? "near" : nullptr;
                if (away>farthest) in.spot={actor.eyes.x+(in.spot.x-actor.eyes.x)*farthest/away,floor,actor.eyes.z+(in.spot.z-actor.eyes.z)*farthest/away};
            }
        }
        const auto out=hand.tick(in);
        if (out.marked) others+=" a mark";
        if (out.buttons&kCircle) others+=" put away", away=true, waits=false;
        if (out.place) ring=out.at;
        else if (hand.aimed.on && !hand.aimed.feet) ring=hand.aimed.at;
        if (tells) std::printf("   %.2f seen %d away %d finger %d clear %d sign %d state %d lies %d wrist %.2f %.2f way %.2f %.2f %.2f spot %.1f %.1f why %s ring %.1f %.1f aimed %d rifle %.1f gave %.2f there %d\n",s.time,in.seen,
                               in.away,in.finger,in.clear,in.sign,int(hand.state),hand.lies,in.wrist.y,in.wrist.z,in.way.x,in.way.y,in.way.z,in.spot.x,in.spot.z,in.why ? in.why : "-",ring.x,ring.z,hand.aimed.on,rifle.ready,
                               rifle.gave[1],h.valid && h.unseen<=0);
    }
    void go(float seconds, const std::function<void()>& each=[] {}) { for (const double end=time+seconds; time<end;) each(), step(); }
};
struct Result { bool ready=false, thrown=false, right=false, seen=false; float off=0; const char* why=nullptr; std::string others, after; };

// Chosen at the wrist, a place shown, and then that way into the throw. `shakes`: times the usual tremor
enum Does { Throws, Launches, Points };
constexpr const char* does_[]{"throw","launcher","point"};
Result round(unsigned seed, int mode, Into way, Does does, float shakes, bool tells) {
    Player p(seed,mode);
    auto& a=p.actor;
    a.manner.tremor*=shakes;
    auto& chance=p.chance;
    p.go(chance(.3f,.8f));
    if (way==AfterSign) {
        const pf::Movement made[]{pf::moveOut(),pf::coverMyMove(),pf::takeCover(),pf::getDown(),pf::face(),pf::fire(),pf::halt()};
        a.make(1,made[int(chance(0,6.99f))]);
        // (his arm goes on to the wrist from there)
        p.go(.01f);
        while (a.busy(1) && chance(0,1)>.004f) p.step();
    }
    // The left arm holds the display before him, the right index finger pokes at it
    const auto reads=a.place(0,{-.05f+chance.about(.03f),-.34f+chance.about(.03f),-.33f+chance.about(.035f)},{.97f,.05f,-.15f},{0,.6f,.8f},.4f);
    a.go(0,reads,.4f), a.toPitch=chance(-34,-18), p.busy=true;
    pf::ArmPose poke{0,0,.6f,{-.7f,.1f,-.6f},{0,-1,0},.85f};
    poke.index=.08f;
    p.go(chance(.8f,1.4f),[&] { a.follow(1,a.reach(1,poke,a.joints[0].p[1]+Vec3{.03f,.05f,.05f},10)); });
    p.waits=true;
    if (chance.in(.7f)) a.home(0);
    // He looks there and points: with his index finger, or with a flat hand on a level arm
    const float turn=chance(-30,40), away=chance(5.5f,17);
    const Vec3 there=a.eyes+Vec3{std::sin(turn*pf::deg)*away,-place.tall,-std::cos(turn*pf::deg)*away};
    const bool whole=chance.in(.4f);
    const float curl=chance(.7f,1), loose=chance(.1f,.4f);
    float out=chance.about(3), up=chance.about(3);
    a.toYaw=turn*chance(.4f,1), a.toPitch=chance(-12,0);
    const auto points=[&] {
        const Vec3 to=a.body(1,Normalize(there-a.who().shoulder(1)-Vec3{0,whole ? 0.f : .05f,0}));
        auto pose=pf::straight(std::atan2(to.x,-to.z)/pf::deg+out,std::asin(to.y)/pf::deg+up,whole ? .92f : .68f,30,whole ? loose : curl);
        if (!whole) pose.index=.06f, pose.thumb=.5f;
        a.follow(1,pose);
    };
    p.go(chance(.25f,.4f),points);
    p.busy=false;
    p.go(.35f,points);
    Result r;
    for (float good=0, all=0; good<.25f && all<6; all+=1.f/p.rate) {
        const auto bearing=[&](Vec3 v) { return std::atan2(v.x-a.eyes.x,-(v.z-a.eyes.z))/pf::deg; };
        const auto down=[&](Vec3 v) { return std::atan2(v.y-a.eyes.y,std::hypot(v.x-a.eyes.x,v.z-a.eyes.z))/pf::deg; };
        if (p.hand.aimed.on) {
            out+=std::clamp(bearing(there)-bearing(p.ring),-6.f,6.f)*3.f/p.rate, up+=std::clamp(down(there)-down(p.ring),-6.f,6.f)*3.f/p.rate;
            good=std::hypot(p.ring.x-there.x,p.ring.z-there.z)<std::max(1.f,.09f*away) ? good+1.f/p.rate : 0;
        }
        points(), p.step();
        r.ready=good>=.25f;
    }
    p.go(chance(.1f,1),points);
    p.tells=tells;
    const Vec3 meant=p.ring;
    if (tells) std::printf("  %s, %d Hz, cameras %d, tremor %.1f: meant %.1f %.1f (%.1f m), shown %.1f %.1f, %s\n",names[way],p.rate,mode,a.manner.tremor,there.x,there.z,away,meant.x,meant.z,whole ? "flat hand" : "finger");
    int arm=1;
    switch (way) {
    case Rests: a.home(1,chance(.3f,.7f)), p.go(chance(.5f,2)); break;
    case OtherStays: arm=0; break;
    case OtherRests: arm=0, a.home(1,chance(.3f,.7f)), p.go(chance(.2f,1.5f)); break;
    case FromRifle: {
        const float right=chance(-8,8), above=chance(-10,4), apart=chance(.24f,.38f)*a.who().length()/.59f, close=chance(.2f,1);
        p.go(chance(1.2f,2.5f),[&] { for (int i:{0,1}) a.follow(i,pf::rifle(a.who(),i,1,right,above,apart,0,close)); });
        if (chance.in(.6f)) a.home(0);
        break;
    }
    case FromBelt: {
        // (as if one hung there)
        pf::ArmPose belt{chance(6,24),chance(-80,-66),chance(.70f,.88f),{-.1f,-1,-.25f},{-1,0,0},chance(.4f,.9f)};
        a.go(1,belt,chance(.3f,.6f));
        p.go(chance(.6f,1.3f));
        break;
    }
    default: break;
    }
    // (or he only points again: down there, at a window, to and fro)
    pf::Movement again=pf::rest();
    for (int i=0;does==Points && i<3;++i) again.then(chance(.25f,.7f),pf::mark(chance(-30,40),chance(-35,16),chance.in(.5f)).keys[1].pose).hold(chance(.1f,.8f));
    a.make(arm,does==Points ? again : does==Launches ? pf::fire(chance.in(.7f) ? 2 : 3) : pf::throwing());
    Vec3 sees=p.ring;  // (what stands before him as he begins, or while his other hand still points)
    const bool stays=way==OtherStays;
    p.go(.05f);
    for (const double end=p.time+4.5; p.time<end && p.waits && (a.busy(arm) || p.time<end-4);) { if (stays) points(), sees=p.ring; p.step(); }
    r.others=p.others;
    // (the other one goes on pointing, and he watches where it flies)
    if (stays && !p.waits && does!=Points) p.go(3.5f,points), r.after=p.after;
    if (!p.waits && !p.away) {
        r.thrown=true, r.why=p.refused, r.off=std::hypot(p.went.x-meant.x,p.went.z-meant.z);
        if (stays) r.off=std::hypot(p.went.x-sees.x,p.went.z-sees.z);
        r.right=!p.refused && r.off<std::max(1.2f,.12f*away);
        r.seen=!p.refused && std::hypot(p.went.x-sees.x,p.went.z-sees.z)<std::max(1.2f,.12f*away);
    }
    if (tells) std::printf("  %s: went %.1f %.1f, %.1f m beside, %s%s\n",r.thrown ? signNames[int(p.taken.sign)] : "nothing",p.went.x,p.went.z,r.off,p.refused ? p.refused : "",r.others.c_str());
    return r;
}
// The arms' ways past the wrist, the hip and the ear with a grenade chosen: only what no throw touches may put it away (commands() of vr_commands.h)
constexpr const char* tosses[]{"overarm","underarm","to the side","from before the other shoulder","from the other hip"};
pf::Movement tossed(int kind, const pf::ArmPose& from, pf::Chance& chance) {
    const auto gone=pf::straight(chance(-6,14),chance(-4,18),.94f,0,.10f);
    pf::ArmPose back;
    switch (kind) {
    case 0: return pf::throwing(pf::rest(from));
    case 1: back=pf::straight(chance(4,20),chance(-128,-105),.90f,60,.9f); break;
    case 2: back=pf::straight(chance(75,110),chance(-25,10),.85f,60,.9f); break;
    case 3: back={chance(-62,-44),chance(-14,12),chance(.48f,.62f),{-.75f,.45f,-.3f},{0,-.3f,1},.9f}; break;
    default: back={chance(-48,-32),chance(-66,-52),chance(.66f,.80f),{-.55f,-.8f,-.2f},{0,-.2f,1},.9f}; break;
    }
    back.thumb=.6f;
    return pf::rest(from).then(chance(.35f,.6f),back).hold(chance(.08f,.35f)).then(chance(.2f,.32f),gone).hold(.45f);
}
int passes(int tries) {
    int failed=0;
    std::printf("with a grenade chosen, of %d throws each: thrown; keys pressed at the wrist, times that the GPS or the handset came along (and if a hand could take these two then)\n",tries*3);
    for (const int arm:{1,0}) for (const bool belt:{false,true}) {
        std::printf("  %s arm%s\n",arm ? "right" : "left",belt ? ", from the belt" : "");
        for (int kind=0;kind<int(std::size(tosses));++kind) {
            int thrown[2]{}, keys[2]{}, things[2]{};
            for (const bool grabs:{false,true}) for (const int mode:{0,1,2}) for (int n=0;n<tries;++n) {
                wristKey=wristNear=-1, radioHand=-1, gpsHand=0, calling=0, oneMan=wristClear=marked=loaded=false, currentTeam=1;
                Player p(unsigned(n*13+mode*7+kind*1013+arm*401+belt*77),mode);
                auto& a=p.actor;
                auto& chance=p.chance;
                p.wears=true, p.grabs=grabs;
                p.go(chance(.6f,1.2f));
                // (three in ten still hold the display before them, as they have when they choose it)
                if (arm && chance.in(.3f)) a.go(0,a.place(0,{-.05f+chance.about(.03f),-.34f+chance.about(.03f),-.33f+chance.about(.035f)},{.97f,.05f,-.15f},{0,.6f,.8f},.4f),.4f);
                a.toYaw=chance(-25,25), a.toPitch=chance(-25,5);
                p.go(chance(.6f,1.4f));
                p.waits=true, p.keys=p.gps=p.handset=0, p.pressed=wristKey, radioHand=-1;
                if (belt) {
                    // (the hand opens on its way there and closes on what hangs there)
                    pf::ArmPose at{chance(4,24),chance(-82,-66),chance(.70f,.88f),{-.1f,-1,-.25f},{-1,0,0},.15f};
                    a.go(arm,at,chance(.35f,.6f)), p.go(chance(.6f,.8f));
                    at.curl=.95f;
                    a.go(arm,at,.15f), p.go(chance(.25f,.5f));
                }
                const auto goes=tossed(kind,a.pose(arm),chance);
                a.make(arm,goes);
                p.go(.05f);
                while (a.busy(arm)) p.step();
                thrown[grabs]+=p.taken.sign==Sign::Throw, keys[grabs]+=p.keys, things[grabs]+=p.gps+p.handset;
            }
            const bool good=!keys[0] && !things[0] && (kind || thrown[0]*100>=tries*3*80);
            std::printf("    %-30s thrown %5.1f %%, keys %d, things %d   (%5.1f %%, %d, %d)%s\n",tosses[kind],100.f*thrown[0]/(tries*3),keys[0],things[0],100.f*thrown[1]/(tries*3),keys[1],things[1],good ? "" : "   <-- FAILED");
            failed+=!good;
        }
    }
    radioHand=-1, loaded=false;
    return failed;
}
}

// [TRIES] [launcher|throw|passes] [WAY SEED MODE SHAKES: that one, told in full]
int main(int argc, char** argv) {
    const int tries=argc>1 ? std::atoi(argv[1]) : 40;
    const char* only=argc>2 && *argv[2] ? argv[2] : nullptr;
    if (argc>6) {
        for (const auto does:{Throws,Launches,Points})
            if (!std::strcmp(only,does_[does])) round(unsigned(std::atoi(argv[4])),std::atoi(argv[5]),Into(std::atoi(argv[3])),does,float(std::atof(argv[6])),true);
        return 0;
    }
    // Percent that have to be thrown, by all ways together and by each, and of these that have to go there; with cameras that see all of it, that lose hands as they do,
    // the same with hands that shake, and that often lose them for long
    constexpr int least[2][4][4]{{{97,93,97,92},{94,86,95,85},{92,84,92,82},{72,48,94,88}},{{97,92,96,92},{95,89,96,90},{93,83,86,68},{92,82,93,86}}};
    int failed=!only || !std::strcmp(only,"passes") ? passes(tries) : 0;
    for (const auto does:{Throws,Launches,Points}) {
        if (only && std::strcmp(only,does_[does])) continue;
        for (const int mode:{0,1,2}) for (const float shakes:{1.f,3.f}) {
            if (mode!=1 && shakes>1) continue;
            const int* wants=does==Points ? nullptr : least[does][mode==2 ? 3 : mode+(shakes>1)];
            int every=0, went=0, there=0, other=0;
            std::printf("%s, %s%s\n",does==Points ? "he points again" : does==Launches ? "the launcher by FIRE" : "a throw",mode==0 ? "seen" : mode==1 ? "cameras" : "poor cameras",shakes>1 ? ", hands that shake" : "");
            for (int way=0;way<Ways;++way) {
                int ready=0, thrown=0, right=0, seen=0;
                float worst=0;
                std::map<std::string,int> wrong;
                std::string which;
                for (int n=0;n<tries;++n) {
                    const unsigned seed=unsigned(n*7+way*1009+mode*13+(shakes>1)*77+does*5003);
                    const auto r=round(seed,mode,Into(way),does,shakes,false);
                    if (!r.ready) continue;
                    ++ready, thrown+=r.thrown, right+=r.right, seen+=r.seen;
                    if (r.thrown) worst=std::max(worst,r.off);
                    if (r.thrown && !r.right) ++wrong[r.why ? r.why : "elsewhere"], which+=" "+std::to_string(seed);
                    if (!r.thrown && does!=Points) which+=" -"+std::to_string(seed);
                    if (r.right && !r.seen) which+=" ~"+std::to_string(seed);
                    if (!r.others.empty()) ++wrong[r.others], ++other;
                    if (!r.after.empty()) ++wrong["then"+r.after];
                    // (the arm that only stays out gives no order)
                    if (r.after.find(signNames[int(Sign::Face)])!=std::string::npos) ++other;
                }
                every+=ready, went+=thrown, there+=right;
                const bool good=!wants || (thrown*100>=ready*wants[1] && right*100>=thrown*wants[3]);
                failed+=!good;
                std::string what;
                for (const auto& [name,count]:wrong) what+=", "+name+" "+std::to_string(count);
                std::printf("  %-28s shown %3d, thrown %5.1f %%, of these there %5.1f %% (as he saw it %5.1f %%), the worst %.1f m beside%s%s%s%s\n",names[way],ready,100.f*thrown/std::max(1,ready),
                            100.f*right/std::max(1,thrown),100.f*seen/std::max(1,thrown),worst,what.c_str(),argc>3 ? ":" : "",argc>3 ? which.c_str() : "",good ? "" : "   <-- FAILED");
            }
            const bool good=every*10>=tries*Ways*8 && other*50<=every && (wants ? went*100>=every*wants[0] && there*100>=went*wants[2] : went*50<=every);
            std::printf("  %-28s shown %3d, thrown %5.1f %%, of these there %5.1f %%, taken for something else %d%s\n","all",every,100.f*went/std::max(1,every),100.f*there/std::max(1,went),other,
                        good ? "" : "   <-- FAILED");
            failed+=!good;
        }
    }
    return failed!=0;
}
