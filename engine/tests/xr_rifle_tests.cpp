// The player's own rifle (xr_rifle.h) in hands that hold nothing: tall and short men, closed and loose hands, cameras that lose the one behind the other. How
// often it comes up and how soon, whether it stays, how still its line is and how close behind the hands, whether each pull of the finger is one shot, how a new
// magazine gets in, and whether a hand that lets go of it for a sign (xr_signs.h) is understood.
#include "platform/xr_actor.h"
#include "platform/xr_memory.h"
#include "platform/xr_played.h"
#include "platform/xr_rifle.h"
#include "xr_idle.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>

using namespace fsw::xr;
namespace pf=fsw::xr::performer;
namespace {
int failed=0;
constexpr float kSunk=1;  // (seconds)
#define CHECK(c) do { if (!(c)) std::fprintf(stderr,"%d: %s\n",__LINE__,#c), ++failed; } while (0)

struct Player {
    pf::Manner manner;
    pf::Chance chance;
    int rate=90, trigger=1;
    bool trouble=true, blind=false;  // (blind: the cameras see neither hand)
    PlayedCameras cameras;
    Fingers fingers[2];
    HandMemory memory[2];
    Rifle rifle;
    Sample s;
    double time=10, tick=10;
    float yaw=0, pitch=0;        // the head's, degrees
    float apart, close, inexact[4];
    int shots=0, loads=0;
    // The game's side: its answer comes `lag` seconds after the order, and the soldier needs `takes` for a new magazine
    Rounds rounds;
    float lag=.05f, takes=2;
    double asked=-1, done=-1;
    float lost=0;                // seconds without one of the hands
    // A machine gun, as the game hears it: when it began, when it stopped, and how often
    double fires=-1, ended=-1, heard=-1;
    int bursts=0;

    Player(unsigned seed, int mode) : chance(seed), trouble(mode>0), cameras(seed,mode==2) {
        manner=pf::manner(chance,1);
        rate=seed%3==0 ? 72 : seed%3==1 ? 90 : 120;
        apart=chance(.20f,.42f)*manner.man.length()/.59f, close=chance(0,1);
        for (auto& v:inexact) v=chance.about(2.5f);
    }
    // One picture. `pose`: of an arm
    void picture(const std::function<pf::ArmPose(const pf::Man&,int)>& pose) {
        const float dt=1.f/rate, t=float(time+=dt), w=t+manner.man.tall*10;
        const float half=-yaw*pf::deg/2, up=pitch*pf::deg/2;
        const auto before=s.time;
        s=Sample();
        s.head=Mul(Mul(fsw::scene::PoseMatrix({std::sin(up),0,0,std::cos(up)},{0,.10f,-.085f}),fsw::scene::PoseMatrix({0,std::sin(half),0,std::cos(half)},{})),
                   fsw::scene::PoseMatrix({},{.01f*std::sin(.9f*w),-.10f,.085f}));
        s.reference=fsw::scene::PoseMatrix({},{});
        s.focused=true;
        s.time=time;
        place.tall=manner.man.tall;
        auto man=manner.man;
        man.body=fsw::scene::PoseMatrix({},{.01f*std::sin(.9f*w),0,0});
        Joints j[2];
        for (int i:{0,1}) {
            j[i]=pf::joints(man,pose(man,i),i);
            const float f=w*6.2831853f, k=.0010f*manner.tremor;
            const Vec3 shakes{k*std::sin(8.7f*f+i)+2*k*std::sin(1.1f*f),k*std::sin(9.6f*f+2*i)+2.5f*k*std::sin(.7f*f+i),k*std::sin(7.9f*f)+2*k*std::sin(.9f*f)};
            for (auto& p:j[i].p) p=p+shakes;
        }
        const Vec3 palm[]{j[0].p[0],j[1].p[0]};
        bool gone=false;
        for (int i:{0,1}) {
            const bool seen=(!trouble || cameras(j[i],i,s.head,&palm[1-i],time)) && !blind;
            gone|=!seen;
            if (!seen || !fingers[i].read(j[i],s.hand[i])) s.hand[i]={}, fingers[i]={};
            memory[i].update(s.hand[i],i,s.head,s.time,rifle.raised);
        }
        if (gone) lost+=dt;
        rifle.picture(s);
        for (;tick<=time;tick+=1/60.) {
            if (asked>=0 && time>asked+lag) {
                asked=-1;
                if (rounds.may() && rounds.known()) rounds.clip=std::min(rounds.size,rounds.spare), rounds.spare-=rounds.clip, done=time+takes;
            }
            rounds.loads=time<done;
            const auto word=rifle.update(s,true,true,true,rounds);
            shots+=(word&fsw::input::rifle::fire)!=0;
            if (word&fsw::input::rifle::reload) ++loads, asked=time;
            if (word&fsw::input::rifle::fire) {
                if (fires<0) fires=time, ++bursts;
                heard=time;
            } else if (fires>=0 && ((word&fsw::input::rifle::raise) || time-heard>.7)) fires=-1, ended=time;
        }
        (void)before;
    }
    pf::ArmPose holds(const pf::Man& man, int i, float right, float up, float pull=0) const {
        return pf::rifle(man,i,trigger,right+inexact[0]+(i ? inexact[1] : 0),up+inexact[2]+(i ? inexact[3] : 0),apart,pull,close);
    }
    float turned() const { return std::atan2(rifle.line.x,-rifle.line.z)/pf::deg; }
    float raised() const { return std::asin(rifle.line.y)/pf::deg; }
};
}

int main(int argc, char** argv) {
    const int tries=argc>1 ? std::atoi(argv[1]) : 120, rows=argc>2 ? std::atoi(argv[2]) : tries>=100 ? 4 : 1;
    for (const int mode:{0,1,2}) {
        int up=0, late=0, fell=0, pulls=0, shots=0, wild=0, stuck=0, aside=0;
        float soonest=9, slowest=0, wander=0, behind=0, off=0, lost=0;
        for (int n=0;n<tries;++n) {
            Player p(unsigned(n*31+7+mode*1000),mode);
            const pf::ArmPose hangs;
            // The arms come up and hold it for six seconds
            const float go=.45f*p.manner.tempo, began=float(p.time);
            const auto since=[&] { return float(p.time)-began; };
            float at=-1;
            while (since()<go+1.6f) {
                p.picture([&](const pf::Man& man, int i) { return pf::mix(hangs,p.holds(man,i,0,0),pf::evenly(since()/go)); });
                if (at<0 && p.rifle.raised) at=since()-go;
            }
            if (at<0) { ++late; continue; }
            ++up;
            soonest=std::min(soonest,at), slowest=std::max(slowest,at);
            // Held still: how far the line wanders in five seconds, and nothing is fired
            const auto stays=[&](float seconds, const std::function<pf::ArmPose(const pf::Man&,int)>& pose) {
                const double end=p.time+seconds;
                bool ok=true;
                while (p.time<end) p.picture(pose), ok&=p.rifle.raised;
                return ok;
            };
            p.shots=0, p.lost=0;
            float low[2]{99,99}, high[2]{-99,-99}, sum=0;
            int count=0;
            const double end=p.time+5;
            bool ok=true;
            while (p.time<end) {
                p.picture([&](const pf::Man& man, int i) { return p.holds(man,i,0,0); });
                ok&=p.rifle.raised;
                const float v[]{p.turned(),p.raised()};
                for (int k:{0,1}) low[k]=std::min(low[k],v[k]), high[k]=std::max(high[k],v[k]);
                sum+=std::hypot(v[0]-p.inexact[0],v[1]-p.inexact[2]), ++count;
            }
            if (!ok) { ++fell; continue; }
            wild+=p.shots;
            wander+=std::max(high[0]-low[0],high[1]-low[1]);
            off+=sum/float(count);
            lost+=p.lost;
            // Ten degrees aside in a quarter of a second: how long until the line is there
            const double moved=p.time;
            std::vector<std::pair<float,float>> way;
            while (p.time<moved+1.6) {
                const float t=float(p.time-moved);
                p.picture([&](const pf::Man& man, int i) { return p.holds(man,i,12*pf::evenly(t/.25f),0); });
                way.push_back({t-.25f,p.turned()});
            }
            float there=0;
            for (const auto& [t,is]:way) if (std::abs(is-way.back().second)>1.5f) there=t;
            behind+=std::max(0.f,there);
            // Eight pulls, quick and slow
            p.shots=0;
            for (int k=0;k<8;++k) {
                const float in=p.chance(.08f,.35f), keeps=p.chance(.05f,.5f), rest=p.chance(.35f,1.f);
                const double t0=p.time;
                ok&=stays(in+keeps+.15f+rest,[&](const pf::Man& man, int i) {
                    const float t=float(p.time-t0), pull=t<in ? t/in : t<in+keeps ? 1 : std::max(0.f,1-(t-in-keeps)/.15f);
                    return p.holds(man,i,12,0,pull);
                });
            }
            pulls+=8, shots+=p.shots;
            if (!ok) ++fell;
            // Up, down and to the sides, where he looks as well: it stays with him
            float right=12, high_=0;
            for (const auto [to,up_]:{std::pair{12.f,28.f},{12.f,-34.f},{-40.f,-8.f},{45.f,6.f}}) {
                const float from=right, under=high_, go=p.chance(.4f,.9f)*(1+std::abs(to-right)/60);
                const double t0=p.time;
                ok&=stays(go+2.4f,[&](const pf::Man& man, int i) {
                    const float k=pf::evenly(float(p.time-t0)/go);
                    right=from+(to-from)*k, high_=under+(up_-under)*k;
                    p.yaw=right*.7f, p.pitch=high_*.8f;
                    return p.holds(man,i,right,high_);
                });
                if (!ok && std::getenv("SHOW")) std::printf("   falls at %.0f %.0f: %d, tall %.2f\n",to,up_,n,p.manner.man.tall);
                if (!ok) break;
            }
            aside+=!ok;
            p.yaw=p.pitch=0;
            // And down
            const double down=p.time;
            while (p.time<down+2) p.picture([&](const pf::Man& man, int i) { return pf::mix(p.holds(man,i,12,0),hangs,pf::evenly(float(p.time-down)/.5f)); });
            if (p.rifle.raised && std::getenv("SHOW")) std::printf("   stays up: %d, tall %.2f\n",n,p.manner.man.tall);
            stuck+=p.rifle.raised;
        }
        std::printf("%-13s up %5.1f %%, %.2f to %.2f s after the hands were there; fell %d; line %.1f degrees beside, wanders %.1f in 5 s, %.2f s behind a turn; a hand lost %.0f %%\n",
                    mode==0 ? "seen" : mode==1 ? "cameras" : "poor cameras",100.f*up/tries,soonest,slowest,fell,off/std::max(1,up),wander/std::max(1,up),behind/std::max(1,up),20*lost/std::max(1,up));
        std::printf("              %d pulls, %d shots, %d without a pull, %d fell as he aimed elsewhere, %d stayed up\n",pulls,shots,wild,aside,stuck);
        CHECK(up*100>=tries*(mode==2 ? 92 : 97));
        CHECK(slowest<(mode==2 ? 1.6f : 1.f) && fell*100<=tries*(mode==2 ? 6 : 2));
        CHECK(shots*100>=pulls*(mode==2 ? 80 : 90) && shots*100<=pulls*106);
        CHECK(stuck*50<=tries);
    }
    // Both hands sink out of the cameras' sight: the rifle is soon down, so that the next sign or throw is one. Hidden for a moment before the shoulder they keep it.
    for (const int mode:{0,1,2}) {
        int up=0, down=0, keeps=0;
        float sum=0, most=0;
        for (int n=0;n<tries;++n) {
            Player p(unsigned(n*23+3+mode*7000),mode);
            const double began=p.time;
            while (p.time<began+2.5) p.picture([&](const pf::Man& man, int i) { return pf::mix(pf::ArmPose{},p.holds(man,i,0,0),pf::evenly(float(p.time-began)/.5f)); });
            if (!p.rifle.raised) continue;
            ++up;
            const float hides=p.chance(.15f,.45f);
            const double t0=p.time;
            bool ok=true;
            while (p.time<t0+1.5) p.blind=p.time<t0+hides, p.picture([&](const pf::Man& man, int i) { return p.holds(man,i,0,0); }), ok&=p.rifle.raised;
            keeps+=ok;
            if (!ok) continue;
            const float go=p.chance(.6f,1.6f), from=p.chance(.15f,.5f);
            const double t1=p.time;
            double lost=-1, at=-1;
            while (p.time<t1+go+3 && at<0) {
                const float k=pf::evenly(float(p.time-t1)/go);
                if (k>from && lost<0) lost=p.time;
                p.blind=k>from;
                p.picture([&](const pf::Man& man, int i) { return pf::mix(p.holds(man,i,0,0),pf::ArmPose{},k); });
                if (!p.rifle.raised) at=p.time;
            }
            down+=at>=0;
            if (at>=0) sum+=float(std::max(0.,at-lost)), most=std::max(most,float(at-lost));
        }
        std::printf("both hands sink out of sight, %-13s down %d of %d, after %.2f s (at most %.2f); hidden for .15 to .45 s it stays up %d\n",
                    mode==0 ? "seen:" : mode==1 ? "cameras:" : "poor cameras:",down,up,sum/float(std::max(1,down)),most,keeps);
        CHECK(down==keeps && most<kSunk && keeps*100>=up*(mode==2 ? 92 : 98));
    }
    // A machine gun fires as long as the finger is bent, not longer; not once more by itself; and not when the gun is down or its box empty
    for (const int mode:{0,1,2}) {
        int held_=0, whole=0, on=0, down=0, up=0, empty=0;
        float late=0, over=0, most=0;
        for (int n=0;n<tries;++n) {
            Player p(unsigned(n*19+11+mode*3000),mode);
            p.rounds={200,200,600,false,reload::SupportGun,true};
            const double began=p.time;
            while (p.time<began+2) p.picture([&](const pf::Man& man, int i) { return pf::mix(pf::ArmPose{},p.holds(man,i,0,0),pf::evenly(float(p.time-began)/.5f)); });
            if (!p.rifle.raised) continue;
            ++up;
            const auto pulls=[&](float in, float keeps, float rest, bool falls) {
                const double t0=p.time;
                p.bursts=0, p.ended=-1;
                double first=-1;
                while (p.time<t0+in+keeps+.12f+rest) {
                    p.picture([&](const pf::Man& man, int i) {
                        const float t=float(p.time-t0), pull=t<in ? t/in : t<in+keeps ? 1 : falls ? 1 : std::max(0.f,1-(t-in-keeps)/.12f);
                        return pf::mix(p.holds(man,i,0,0,pull),pf::ArmPose{},falls ? pf::evenly((t-in-keeps)/.4f) : 0);
                    });
                    if (first<0 && p.fires>=0) first=p.time-t0-in;
                }
                return first;
            };
            for (int k=0;k<4;++k) {
                const float in=p.chance(.08f,.25f), keeps=p.chance(.4f,3.5f);
                const double t0=p.time, first=pulls(in,keeps,.9f,false);
                ++held_;
                if (first>-1 && p.bursts==1 && p.fires<0) {
                    const float more=float(p.ended-t0)-in-keeps;
                    if (more>-.05f) ++whole, late+=float(first), over+=more, most=std::max(most,more);
                }
                on+=p.fires>=0;
            }
            p.rounds.clip=0;
            const int clicks=p.rifle.magazine.clicked;
            pulls(.12f,.6f,.6f,false);
            empty+=p.bursts==0 && p.rifle.magazine.clicked==clicks+1;
            p.rounds.clip=200;
            pulls(.12f,.8f,2,true);
            down+=p.fires<0;
        }
        std::printf("machine gun, %-13s %d of %d times as long as the finger was bent: from %.2f s after it, until %.2f s after it (at most %.2f); went on by itself %d; silent when down %d of %d, one click when empty %d\n",
                    mode==0 ? "seen:" : mode==1 ? "cameras:" : "poor cameras:",whole,held_,late/float(std::max(1,whole)),over/float(std::max(1,whole)),most,on,down,up,empty);
        CHECK(on==0 && down==up && whole*100>=held_*(mode==2 ? 80 : 92) && empty*100>=up*(mode==2 ? 80 : 92));
    }
    // At the left shoulder, and new magazines by the other hand: down from the fore-end and back to it
    for (const bool left:{false,true}) {
        preferences.leftRifle=left;
        int up=0, loads=0, shots=0, stays=0;
        const int men=tries/2;
        for (int n=0;n<men;++n) {
            Player p(unsigned(n*17+3),n%2);
            p.trigger=left ? 0 : 1;
            p.rounds={12,30,120,false,reload::Carbine};
            const double began=p.time;
            while (p.time<began+2) p.picture([&](const pf::Man& man, int i) { return pf::mix(pf::ArmPose{},p.holds(man,i,0,0),pf::evenly(float(p.time-began)/.5f)); });
            up+=p.rifle.raised;
            p.shots=p.loads=0;
            const float go=p.chance(.25f,.45f), stay=p.chance(.1f,.7f);
            const double t0=p.time;
            while (p.time<t0+2*go+stay+1) p.picture([&](const pf::Man& man, int i) {
                const float t=float(p.time-t0), k=pf::evenly(t/go)-pf::evenly((t-go-stay)/go);
                return i==p.trigger ? p.holds(man,i,0,0) : pf::mix(p.holds(man,i,0,0),pf::ArmPose{-10,-58,.62f,{-.2f,-.3f,-1},{-1,0,0},.6f},k);
            });
            loads+=p.loads, shots+=p.shots, stays+=p.rifle.raised;
        }
        std::printf("%s: up %d of %d, %d magazines, %d shots, still up %d\n",left ? "left-handed" : "right-handed",up,men,loads,shots,stays);
        CHECK(up>=men-1 && stays>=men-2 && loads>=men-3 && loads<=men && shots==0);
    }
    preferences.leftRifle=false;
    // The way of a new magazine: to the pouch, below the gun, home; nobody quite the same way, some straight back to the fore-end
    for (const int mode:{0,1,2}) {
        int up=0, done=0, stays=0, shots=0, twice=0;
        float sum=0, most=0, moves=0;
        const int men=tries>=100 ? 300 : 40;
        for (int n=0;n<men;++n) {
            Player p(unsigned(n*13+5+mode*5000),mode);
            preferences.leftRifle=n%7==6;
            p.trigger=Rifle::side();
            const int other=1-p.trigger;
            const bool empty=n%2, low=n%5==4;  // (the last rounds are gone; the rifle points down)
            p.rounds={empty ? 0 : 3+n%20,30,120,false,reload::Carbine};
            p.lag=p.chance(.02f,.25f);
            const float aims=low ? -14.f : 0.f;
            const auto holds=[&](const pf::Man& man, int i) { return p.holds(man,i,0,aims); };
            const double began=p.time;
            while (p.time<began+2) p.picture([&](const pf::Man& man, int i) { return pf::mix(pf::ArmPose{},holds(man,i),pf::evenly(float(p.time-began)/.5f)); });
            if (!p.rifle.raised) continue;
            ++up;
            p.shots=p.loads=0;
            const Vec3 miss{p.chance.about(.05f),p.chance.about(.05f),p.chance.about(.05f)}, off{p.chance.about(.03f),p.chance.about(.04f),p.chance.about(.03f)};
            const auto place=[&](const pf::Man& man, bool belt, Vec3 at, const Vec3 along, const Vec3 back, float curl) {
                // (the steps are those of a left hand)
                const float x=other ? -1.f : 1.f;
                const Vec3 right=Normalize(Cross({0,1,0},p.rifle.line*-1)), up=Cross(p.rifle.line*-1,right);
                const auto root=man.shoulder(p.trigger)+p.rifle.line*.27f+Vec3{0,-.04f,0};
                const auto axes=belt ? beltFrame(p.s) : frame(right,up,p.rifle.line*-1,root);
                const auto to=TransformPoint({x*at.x,at.y,at.z},axes);
                pf::ArmPose pose;
                const auto way=[&](Vec3 v) { const auto w=TransformVector({x*v.x,v.y,v.z},axes); return Vec3{other ? w.x : -w.x,w.y,w.z}; };
                pose.fingers=way(along), pose.palm=way(back)*-1, pose.curl=curl;
                return pf::reach(man,other,pose,to,0);
            };
            const auto& step=reload::steps;
            const float slow=p.chance(.75f,1.6f), rest=p.chance(0,.5f);
            const bool straight=n%4==3;
            const double t0=p.time;
            double in=-1;
            float ends=1.8f*slow+rest;
            while (p.time<t0+ends+2.8f) {
                const float t=float(p.time-t0);
                p.picture([&](const pf::Man& man, int i) {
                    if (i==p.trigger) return holds(man,i);
                    const auto pouch=place(man,true,step[2].palm+miss,step[2].along,step[2].back,.7f);
                    const auto gun=straight ? holds(man,i) : place(man,false,step[4].palm+off,step[4].along,step[4].back,.7f);
                    if (t<.62f*slow) return pf::mix(holds(man,i),pouch,pf::evenly(t/(.5f*slow)));
                    if (t<1.42f*slow+rest) return pf::mix(pouch,gun,pf::evenly((t-.66f*slow-rest)/(.5f*slow)));
                    return pf::mix(gun,holds(man,i),pf::evenly((t-1.42f*slow-rest)/(.38f*slow)));
                });
                if (in<0 && p.rifle.magazine.seated) in=p.time-t0;
            }
            const bool ok=p.rifle.magazine.seated && !p.rifle.magazine.busy() && !p.rifle.magazine.open && p.rounds.clip==30;
            if (!ok && std::getenv("SHOW")) std::printf("   no magazine: %d, tall %.2f, fell %d seated %d busy %d clip %d raised %d lost %.1f\n",n,p.manner.man.tall,
                                                        p.rifle.magazine.fell,p.rifle.magazine.seated,p.rifle.magazine.busy(),p.rounds.clip,p.rifle.raised,p.lost);
            done+=ok, stays+=p.rifle.raised, shots+=p.shots, twice+=p.rifle.magazine.fell>1;
            if (ok) sum+=float(in), most=std::max(most,float(in)), moves+=(straight ? 1.16f : 1.24f)*slow+rest;
        }
        std::printf("reload, %-12s %d of %d (rifle up for %d), the magazine in after %.2f s (at most %.2f; the hands need %.2f), twice %d, shots %d, still up %d\n",
                    mode==0 ? "seen:" : mode==1 ? "cameras:" : "poor cameras:",done,men,up,sum/float(std::max(1,done)),most,moves/float(std::max(1,done)),twice,shots,stays);
        CHECK(up*100>=men*(mode==2 ? 92 : 97) && done*100>=up*(mode==2 ? 95 : 98) && shots==0 && twice*50<=men);
    }
    preferences.leftRifle=false;
    // A nearly full one: he looks down at his belt and takes the rifle from his eye while the other hand is on its way already. And who is shown how does so after a
    // few rounds
    for (const int mode:{0,1,2}) {
        int up=0, done[2]{}, shots=0, stays=0;
        const int men=tries>=100 ? 200 : 40;
        for (const bool shown:{false,true}) for (int n=0;n<men;++n) {
            Player p(unsigned(n*17+3+mode*7000),mode);
            p.rounds={25+n%3,30,120,false,reload::Carbine};
            p.lag=p.chance(.02f,.25f), p.close=1;
            const auto holds=[&](const pf::Man& man, int i) { return p.holds(man,i,0,0); };
            const double began=p.time;
            while (p.time<began+2.5) p.picture([&](const pf::Man& man, int i) { return pf::mix(pf::ArmPose{},holds(man,i),pf::evenly(float(p.time-began)/.5f)); });
            if (!p.rifle.raised) continue;
            ++up;
            p.rifle.magazine.shown=shown;
            const Vec3 miss{p.chance.about(.05f),p.chance.about(.05f),p.chance.about(.05f)};
            const float slow=p.chance(.75f,1.6f), sinks=p.chance(.25f,.5f), low=p.chance(0,.6f), early=p.chance(-.2f,.2f), closes=p.chance(.5f,.95f);
            const double t0=p.time;
            while (p.time<t0+1.8f*slow+2.8f) {
                const float t=float(p.time-t0);
                p.close=1-(1-low)*pf::evenly((t-early)/sinks), p.pitch=-40*(pf::evenly((t-early)/.3f)-pf::evenly((t-1.1f*slow)/.4f));
                p.picture([&](const pf::Man& man, int i) {
                    if (i==p.trigger) return holds(man,i);
                    pf::ArmPose pouch;
                    const auto axes=beltFrame(p.s);
                    const auto& step=reload::steps[2];
                    pouch.fingers=TransformVector(step.along,axes), pouch.fingers.x=-pouch.fingers.x;
                    pouch.palm=TransformVector(step.back,axes)*-1, pouch.palm.x=-pouch.palm.x, pouch.curl=closes;
                    pouch=pf::reach(man,i,pouch,TransformPoint(step.palm+miss,axes),0);
                    return t<.75f*slow ? pf::mix(holds(man,i),pouch,pf::evenly(t/(.55f*slow))) : pf::mix(pouch,holds(man,i),pf::evenly((t-.75f*slow)/(.6f*slow)));
                });
            }
            done[shown]+=p.rifle.magazine.seated==1 && p.rounds.clip==30, stays+=p.rifle.raised;
            shots+=p.shots;
        }
        std::printf("reload, %-12s the rifle taken from his eye meanwhile: %d, while he is shown how %d of %d (rifle up for %d), %d shots, still up %d\n",
                    mode==0 ? "seen:" : mode==1 ? "cameras:" : "poor cameras:",done[0],done[1],men,up,shots,stays);
        CHECK(up*100>=2*men*(mode==2 ? 92 : 97) && done[0]*100>=men*(mode==2 ? 90 : 95) && done[1]*100>=men*(mode==2 ? 92 : 97) && shots==0);
    }
    // An order by a man who has held it until then: a sign by the hand that was at the grip, or by the other one. That which makes none goes down meanwhile, or
    // stays where it is.
    {
        using Hangs=const pf::ArmPose&;
        struct Made { const char* name; Sign sign; pf::Movement (*make)(pf::Chance&,Hangs); int least[2]; };  // (percent, of the grip's hand and of the other one)
        const Made made[]{
            {"move out",Sign::MoveOut,[](pf::Chance& c,Hangs h) { return pf::moveOut(h,c(62,112)); },{92,80}},
            {"halt",Sign::Halt,[](pf::Chance&,Hangs h) { return pf::halt(false,h); },{80,90}},
            {"freeze",Sign::Halt,[](pf::Chance&,Hangs h) { return pf::halt(true,h); },{80,90}},
            {"take cover",Sign::Cover,[](pf::Chance&,Hangs h) { return pf::takeCover(h); },{92,90}},
            {"get down",Sign::Cover,[](pf::Chance&,Hangs h) { return pf::getDown(2,h); },{92,62}},
            {"face",Sign::Face,[](pf::Chance& c,Hangs h) { return pf::face(c(-25,50),h); },{78,80}},
            {"fire",Sign::Fire,[](pf::Chance& c,Hangs h) { return pf::fire(c.in(.7f) ? 2 : 3,h); },{88,90}},
            {"cease fire",Sign::CeaseFire,[](pf::Chance& c,Hangs h) { return pf::ceaseFire(c.in(.5f) ? 2 : 3,h); },{78,70}},
            {"cover my move",Sign::Bound,[](pf::Chance& c,Hangs h) { return pf::coverMyMove(c.in(.7f) ? 2 : 3,h); },{88,84}},
        };
        const int men=tries>=100 ? 200 : 40;
        for (const auto& kind:made) {
            int right[2]{}, other[2]{};
            float down=0;
            for (const int by:{0,1}) for (int n=0;n<men;++n) {
                Player p(unsigned(n*37+11+by*900+int(kind.sign)*77),1);
                p.rounds={20,30,120,false,reload::Carbine};
                const int side=by ? 0 : 1;
                Signs signs;
                Signs::In in;
                in.marked=true, in.place=n%2, in.tall=p.manner.man.tall;
                const float begins=3+p.chance(0,.5f), sinks=p.chance(.4f,.9f);
                std::vector<pf::Key> arm[2];
                const auto hold=[&](int i) { return p.holds(p.manner.man,i,0,0); };
                for (int i:{0,1}) arm[i]={{0,{}},{.5f,hold(i)},{begins,hold(i)}};
                const auto m=kind.make(p.chance,hold(side));
                for (const auto& k:m.keys) if (k.at>0) arm[side].push_back({begins+k.at*p.manner.tempo,k.pose});
                const float ends=arm[side].back().at;
                arm[side].push_back({ends+.7f,{}});
                if (n%3) arm[1-side].push_back({begins+sinks,{}});
                else arm[1-side].push_back({ends,hold(1-side)}), arm[1-side].push_back({ends+.7f,{}});
                const double t0=p.time;
                bool meant=false, another=false;
                float fell=0;
                while (p.time<t0+ends+1.8f) {
                    const float t=float(p.time-t0);
                    p.picture([&](const pf::Man&, int i) {
                        const auto pose=pf::at(arm[i],t);
                        return t<begins ? pose : pf::mix(pose,pf::as(pose,p.manner),std::min(1.f,(t-begins)/.3f));
                    });
                    if (!p.rifle.raised && fell<=0 && t>begins) fell=t-begins;
                    in.free[0]=in.free[1]=p.rifle.ready<=.4f, in.from[0]=p.rifle.gave[0], in.from[1]=p.rifle.gave[1];
                    if (const auto got=signs.update(p.s,in);got.sign==kind.sign) meant=true;
                    else if (got.sign!=Sign::None && !meant) another=true;
                }
                right[by]+=meant && !another, other[by]+=another, down+=fell;
            }
            std::printf("rifle, then %-14s by the hand at the grip %5.1f %% (something else %.1f), by the other one %5.1f %% (%.1f); it is down after %.2f s\n",kind.name,
                        100.f*right[0]/men,100.f*other[0]/men,100.f*right[1]/men,100.f*other[1]/men,down/men/2);
            for (int by:{0,1}) CHECK(right[by]*100>=men*(kind.least[by]-(men<100 ? 8 : 0)) && other[by]*100<=men*5);
        }
    }
    // Ten minutes of hands that mean something else, by several rows of chances
    int all=0;
    for (int row=0;row<rows;++row) {
    std::map<std::string,int> during, fired;
    std::map<std::string,float> long_;
    int ups=0, shots=0;
    float held=0;
    int magazines=0;
    const int runs=tries>=100 ? 30 : 6;  // (five hours)
    for (int run=0;run<runs;++run) {
        Player p(unsigned(900+run+1000*row),run%3);
        p.rounds={11,30,1<<20,false,reload::Carbine};
        pf::Chance chance(unsigned(70+run+1000*row));
        std::vector<pf::Key> arm[2];
        const auto names=idleHands(chance,600,arm);
        bool was=false;
        for (size_t at=0;p.time<610;) {
            const float t=float(p.time-10);
            while (at+1<names.size() && names[at+1].first<=t) ++at;
            const bool rifle=!std::strcmp(names[at].second,"rifle") || (at && names[at-1].second==std::string("rifle") && t-names[at].first<1.6f);
            p.picture([&](const pf::Man&, int i) { return pf::as(pf::at(arm[i],t),p.manner); });
            p.rounds.clip=11;
            if (!rifle && p.loads) {
                ++magazines;
                if (std::getenv("SHOW")) std::printf("   a new magazine in run %d at %.1f (%s): %s, %.2f s after it began, %s before\n",run,t,p.rifle.magazine.comes>0 ? "back" : "pouch",names[at].second,t-names[at].first,at ? names[at-1].second : "");
            }
            p.loads=0;
            if (rifle) p.shots=0;
            else {
                if (p.rifle.raised && !was) ++ups, ++during[names[at].second];
                held+=p.rifle.raised ? 1.f/p.rate : 0;
                if (p.rifle.raised) long_[names[at].second]+=1.f/p.rate;
                if (p.shots) fired[names[at].second]+=p.shots;
                if (p.shots && std::getenv("SHOW")) std::printf("   a shot in row %d run %d at %.1f (%s), %.2f s after it began, %s before\n",row,run,t,names[at].second,t-names[at].first,at ? names[at-1].second : "");
                shots+=std::exchange(p.shots,0);
            }
            was=p.rifle.raised;
        }
    }
    std::string what;
    for (const auto& [name,n]:during) what+=", "+name+" "+std::to_string(n);
    for (const auto& [name,n]:long_) std::printf("   %s: up %.1f s, %d shots\n",name.c_str(),n,fired[name]);
    std::printf("idle hands, %d times 10 minutes: up %d times for %.0f s, %d shots, %d magazines%s\n",runs,ups,held,shots,magazines,what.c_str());
    all+=magazines;
    // No shot at all. A magazine now and then: a hand that leaves a rifle in the shoulder, goes to the hip where the pouch is, closes there and comes back is
    // what a reload is, whatever it was for. 31 in eighty hours of these hands (sixteen rows), who never rest; 3 where the rifle had to stay at the eye meanwhile,
    // but then every second reload of a man who looks down at his belt failed. What it costs is the rest of a magazine, never a shot.
    CHECK(ups<=runs && shots==0 && magazines<=8);
    }
    CHECK(all<=3*rows);
    return failed;
}
