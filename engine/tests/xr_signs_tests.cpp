// The soldier's signs (xr_signs.h) as real arms make them: small and slow or in a hurry, with half-closed and trembling hands, by tall and short players who
// look somewhere else, before cameras that lose them (PlayedCameras), standing or in a chair. Each is made some hundred times: how often it is taken, and what
// else is. Then those that end in one pose after each other, and ten minutes of hands that mean nothing by what they do.
#include "platform/xr_memory.h"
#include "platform/xr_actor.h"
#include "platform/xr_played.h"
#include "platform/xr_signs.h"
#include "xr_idle.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

using namespace fsw::xr;
namespace pf=fsw::xr::performer;
namespace {
int trace=-1, count=0;  // (development: the try that is told in full)
using pf::Chance;
using pf::Manner;
using pf::manner;
using pf::as;
// A headset's player: his arms' movements through the cameras to the signs
struct Player {
    std::vector<pf::Key> arm[2];
    Manner manner;
    int rate=90;
    bool trouble=true, ground=false;
    PlayedCameras cameras;
    std::vector<std::pair<float,float>> gone[2];
    Fingers fingers[2];
    HandMemory memory[2];
    Signs signs;
    Signs::In in;
    Sample s;
    std::vector<std::pair<float,Signs::Taken>> taken;
    std::vector<std::pair<float,std::string>> told;

    void play(float from, float to) {
        double tick=from;
        for (int n=int(from*rate);n<int(to*rate);++n) {
            const float t=n/float(rate);
            s=Sample();
            const auto& m=manner;
            const float sway=.010f*std::sin(float(t+m.at)*.9f), nod=.020f*std::sin(float(t+m.at)*1.3f), aside=.03f*std::sin(float(t+m.at)*.7f);
            const float half=-(m.yaw*pf::deg+aside)/2, up=(m.pitch*pf::deg+nod)/2;
            s.head=Mul(Mul(fsw::scene::PoseMatrix({std::sin(up),0,0,std::cos(up)},{0,.10f,-.085f}),
                           fsw::scene::PoseMatrix({0,std::sin(half),0,std::cos(half)},{})),fsw::scene::PoseMatrix({},{sway,-.10f,.085f}));
            s.focused=true;
            s.time=t+100;
            s.frame=n;
            auto man=m.man;
            man.body=fsw::scene::PoseMatrix({},{sway,0,0});
            Joints j[2];
            for (int i:{0,1}) {
                j[i]=pf::joints(man,as(pf::at(arm[i],t),m),i);
                const float w=float(t+m.at)*6.2831853f, k=.0011f*m.tremor;
                const Vec3 shakes{k*std::sin(8.7f*w+i)+3*k*std::sin(1.1f*w),k*std::sin(9.6f*w+2*i)+4*k*std::sin(.7f*w+i),k*std::sin(7.9f*w)+3*k*std::sin(.9f*w)};
                for (auto& p:j[i].p) p=p+shakes;
            }
            const Vec3 palm[]{j[0].p[0],j[1].p[0]};
            for (int i:{0,1}) {
                bool seen=!trouble || cameras(j[i],i,s.head,&palm[1-i],t);
                for (auto [a,b]:gone[i]) if (t>=a && t<b) seen=false;
                if (!seen || !fingers[i].read(j[i],s.hand[i])) s.hand[i]={}, fingers[i]={};
                memory[i].update(s.hand[i],i,s.head,s.time,false);
            }
            if (trace==count && n%6==0) {
                std::printf("   %.2f",t);
                for (int i:{0,1}) {
                    const auto h=s.hand[i].settled();
                    const auto at=(h.joints[1]-signs.torso.shoulder(i))*(1/signs.torso.arm);
                    const auto n=Normalize(Cross(h.joints[7]-h.joints[22],h.joints[12]-h.joints[1]))*(i ? 1.f : -1.f), f=Normalize(h.joints[12]-h.joints[1]);
                    if (!s.hand[i].valid || s.hand[i].unseen>0) std::printf("  | lost");
                    else std::printf("  | %.2f %.2f %.2f (up %.0f, far %.2f, open %.2f) f %.1f %.1f %.1f n %.1f %.1f %.1f",i ? at.x : -at.x,at.y,at.z,
                                     std::asin(at.y/length(at))*57.3f,length(at),h.reach,f.x,f.y,f.z,n.x,n.y,n.z);
                }
                std::printf("\n");
            }
            for (;tick<=t;tick+=1/60.) {
                // (a pointing arm shows a place on the ground then: FACE THAT WAY waits longer, vr_commands.h)
                if (const auto* arm=signs.arm(1); ground) in.face[1]=arm && arm->far>.5f && arm->up<-2 && arm->up>-50 ? 1.7f : 1;
                const auto got=signs.update(s,in);
                if (got.sign!=Sign::None) taken.push_back({t,got});
                if (signs.show.miss && signs.show.time==s.time) told.push_back({t,signs.show.miss});
                if ((trace==count) && signs.report.on)
                    std::printf("   %.2f %s missed: %s %.0f%% %s (%.2f of %.2f)\n",t,signs.report.side ? "right" : "left",signNames[int(signs.report.sign)],
                                signs.report.part*100,signs.report.why ? signs.report.why : "",signs.report.is,signs.report.wants);
            }
        }
    }
};
struct Kind { const char* name; Sign sign; std::vector<pf::Key> keys[2]; };

// The movement, slower or faster, after a moment of rest, and the arm down again
std::vector<pf::Key> timed(const pf::Movement& m, float start, float tempo) {
    std::vector<pf::Key> keys{{0,m.keys[0].pose}};
    for (const auto& k:m.keys) keys.push_back({start+k.at*tempo,k.pose});
    const float end=keys.back().at;
    keys.push_back({end+.6f*tempo,m.keys[0].pose});
    keys.push_back({end+.6f*tempo+.8f,m.keys[0].pose});
    return keys;
}
// One movement and, a while later, another
pf::Movement after(pf::Movement a, const pf::Movement& b, float pause) {
    a.then(.6f,b.keys[0].pose).hold(pause);
    for (size_t i=1;i<b.keys.size();++i) a.then(b.keys[i].at-b.keys[i-1].at,b.keys[i].pose);
    return a;
}
}

int main(int argc, char** argv) {
    const int tries=argc>1 ? std::atoi(argv[1]) : 240;
    const char* only=argc>2 && *argv[2] ? argv[2] : nullptr;
    if (const char* t=std::getenv("TRACE")) trace=std::strchr(t,',') ? std::atoi(std::strchr(t,',')+1) : -1;  // MODE[,TRY]
    int failed=0;
    // `least`: percent that have to be taken, with cameras that see all of it, that lose hands as they do, that often do for long, and from a chair
    using Hangs=const pf::ArmPose&;
    // `throws`: while a grenade waits
    // `asked`: a lesson waits for it
    struct Made { const char* name; Sign sign; pf::Movement (*make)(Chance&,Hangs); int least[4]; bool both=false, throws=false, asked=false; };
    const Made made[]{
        {"move out",Sign::MoveOut,[](Chance& c,Hangs h) { return pf::moveOut(h,c(62,112)); },{97,96,85,94}},
        {"halt",Sign::Halt,[](Chance&,Hangs h) { return pf::halt(false,h); },{97,94,75,90}},
        {"freeze",Sign::Halt,[](Chance&,Hangs h) { return pf::halt(true,h); },{97,90,72,85}},
        {"take cover",Sign::Cover,[](Chance&,Hangs h) { return pf::takeCover(h); },{90,86,78,80}},
        {"get down",Sign::Cover,[](Chance&,Hangs h) { return pf::getDown(2,h); },{94,92,55,80}},
        {"face",Sign::Face,[](Chance& c,Hangs h) { return pf::face(c(-25,50),h); },{86,86,75,80}},
        {"fire",Sign::Fire,[](Chance& c,Hangs h) { return pf::fire(c.in(.7f) ? 2 : 3,h); },{97,96,86,92}},
        {"cease fire",Sign::CeaseFire,[](Chance& c,Hangs h) { return pf::ceaseFire(c.in(.5f) ? 2 : 3,h); },{96,82,50,80}},
        {"cover my move",Sign::Bound,[](Chance& c,Hangs h) { return pf::coverMyMove(c.in(.7f) ? 2 : 3,h); },{92,82,46,78}},
        {"crossed wrists",Sign::Cancel,[](Chance& c,Hangs h) { return pf::crossed(c.in(.5f),h); },{90,68,60,60},true},
        {"mark",Sign::None,[](Chance& c,Hangs h) { return pf::mark(c(-30,40),c(-42,-6),c.in(.5f),h); },{100,100,100,100}},
        // (mostly by the arm that has shown where to)
        {"throw",Sign::Throw,[](Chance& c,Hangs h) { return pf::throwing(c.in(.7f) ? pf::mark(c(-30,40),c(-42,2),c.in(.5f),h) : pf::rest(h)); },{97,80,60,85},false,true},
        {"mark for a throw",Sign::None,[](Chance& c,Hangs h) { return pf::mark(c(-30,40),c(-42,2),c.in(.5f),h); },{100,100,100,100},false,true},
        {"launcher's fire",Sign::Fire,[](Chance& c,Hangs h) { return pf::fire(c.in(.7f) ? 2 : 3,c.in(.7f) ? pf::mark(c(-30,40),c(-20,12),c.in(.5f),h) : pf::rest(h)); },{97,96,86,92},false,true},
        {"halt with a grenade",Sign::Halt,[](Chance&,Hangs h) { return pf::halt(false,h).hold(.6f); },{95,90,65,85},false,true},
        {"cease fire, asked for",Sign::CeaseFire,[](Chance& c,Hangs h) { return pf::ceaseFire(c.in(.5f) ? 2 : 3,h); },{96,90,78,91},false,false,true},
        {"cover my move, asked for",Sign::Bound,[](Chance& c,Hangs h) { return pf::coverMyMove(c.in(.7f) ? 2 : 3,h); },{92,88,74,84},false,false,true},
    };
    const pf::ArmPose lap{-8,-50,.62f,{-.3f,-.3f,-1},{0,-1,.1f},.25f};
    const auto player=[&](Chance& chance, int n, int mode) {
        Player p;
        p.rate=n%4==0 ? 72 : n%4==1 ? 90 : n%4==2 ? 120 : 60;
        p.manner=manner(chance,1);
        // (nobody who sits is measured: he counts as a man of the usual height)
        p.in.tall=mode==3 ? 1.66f : p.manner.man.tall;
        p.in.marked=true;
        p.trouble=mode>0;
        p.cameras=PlayedCameras(unsigned(n+1),mode==2);
        return p;
    };
    for (const int mode:{0,1,2,3}) {
        std::printf("%s\n",mode==0 ? "seen" : mode==1 ? "cameras" : mode==2 ? "poor cameras" : "in a chair");
        for (const auto& kind:made) {
            if (only && std::strcmp(only,kind.name)) continue;
            int right=0, wrong=0, since=0, late=0, early=0;
            std::map<std::string,int> others;
            for (int n=0;n<tries;++n) {
                count=std::getenv("TRACE") && mode==std::atoi(std::getenv("TRACE")) ? n : -2;
                Chance chance(unsigned(n*77+1000*mode+int(&kind-made)*131+5));
                auto p=player(chance,n,mode);
                const int side=kind.both ? 1 : n%5!=0;
                const auto hangs=mode==3 ? lap : pf::ArmPose{};
                p.in.throws=kind.throws;
                if (kind.asked) p.in.asked=kind.sign;
                const auto m=kind.make(chance,hangs);
                p.arm[side]=timed(m,.8f,p.manner.tempo);
                p.arm[1-side]=kind.both ? p.arm[side] : pf::rest(hangs).keys;
                if (kind.both) for (auto& k:p.arm[0]) k.at+=chance(0,.12f);
                if ((trace==count)) std::printf("%s %d (%s, tempo %.2f, yaw %.0f, pitch %.0f, far %.2f, up %.0f, out %.0f, curl %.2f, tall %.2f)\n",kind.name,n,
                                                      side ? "right" : "left",p.manner.tempo,p.manner.yaw,p.manner.pitch,p.manner.far,p.manner.up,p.manner.out,p.manner.curl,p.manner.man.tall);
                p.play(0,p.arm[side].back().at+.4f);
                bool good=kind.sign==Sign::None, bad=false;
                for (const auto& [t,got]:p.taken) {
                    if ((trace==count)) std::printf("   %.2f %s%s\n",t,signNames[int(got.sign)],got.again ? " again" : "");
                    if (got.sign==kind.sign) good=true;
                    else bad=true, ++others[signNames[int(got.sign)]];
                }
                right+=good, wrong+=bad;
                // The launcher: a hand pointed where it goes, and then its arm swept. When that began
                if (kind.throws && good && kind.sign==Sign::Fire && p.taken[0].second.sign==kind.sign) {
                    size_t k=1;
                    while (k+1<m.keys.size() && m.keys[k].pose.up!=-14) ++k;
                    const double start=.8f+p.manner.tempo*m.keys[k-1].at, turns=.8f+p.manner.tempo*m.keys[k].at, is=p.taken[0].second.since-100;
                    ++since, late+=is>turns+.2, early+=is<start-.1;
                }
            }
            std::string what;
            for (const auto& [name,count]:others) what+=" "+name+" "+std::to_string(count);
            if (since) what+=", its beginning "+std::to_string(100*late/since)+" % too late, "+std::to_string(100*early/since)+" % too early";
            const bool good=right*100>=tries*kind.least[mode] && wrong*100<=tries*3 && (late+early)*100<=since*(mode==2 ? 25 : 15);
            std::printf("  %-24s taken %5.1f %%, something else %4.1f %%%s%s\n",kind.name,100.f*right/tries,100.f*wrong/tries,what.c_str(),good ? "" : "   <-- FAILED");
            failed+=!good;
        }
    }
    // MOVE OUT ends as FACE THAT WAY is held, and FIRE begins there: what an arm has made it doesn't make again, nor another, before it has come down or gone
    // clearly elsewhere.
    struct Row { const char* name; pf::Movement (*make)(Chance&); std::vector<Sign> wants; bool again=false; };
    const Row rows[]{
        {"move out, and the arm stays",[](Chance& c) { return pf::moveOut().then(.8f,pf::straight(c(5,16),c(0,8),.95f)).hold(.6f).then(.8f,pf::straight(c(-12,0),c(-8,3),.95f)).hold(1.5f); },{Sign::MoveOut}},
        {"move out, and it sweeps",[](Chance&) {
             auto m=pf::moveOut();
             for (int i=0;i<3;++i) m.then(.4f,pf::straight(38,-10,.88f)).then(.4f,pf::straight(-34,-10,.86f));
             return m;
         },{Sign::MoveOut}},
        {"face, for long",[](Chance& c) { return pf::face(c(-20,45)).hold(3); },{Sign::Face}},
        {"fire, and it stays level",[](Chance&) { return pf::fire(2).then(.3f,pf::straight(6,0,.95f)).hold(.8f); },{Sign::Fire}},
        {"fire, and it goes on",[](Chance&) { return pf::fire(4); },{Sign::Fire},true},
        {"fire, and once more",[](Chance& c) {
             auto m=pf::fire(2);
             m.then(.3f,pf::straight(6,-6,.95f)).hold(c(1.2f,2)).then(.4f,pf::straight(38,-14,.85f));
             for (int i=0;i<2;++i) m.then(.38f,pf::straight(-34,-14,.82f)).then(.38f,pf::straight(38,-14,.85f));
             return m;
         },{Sign::Fire},true},
        {"move out, face, fire",[](Chance& c) { return after(after(pf::moveOut(),pf::face(c(-20,40)),c(.2f,1)),pf::fire(2),c(.2f,1)); },{Sign::MoveOut,Sign::Face,Sign::Fire}},
        {"face, move out",[](Chance& c) { return after(pf::face(c(-20,40)),pf::moveOut(),c(.2f,1)); },{Sign::Face,Sign::MoveOut}},
        {"fire, move out, fire",[](Chance& c) { return after(after(pf::fire(2),pf::moveOut(),c(.2f,1)),pf::fire(2),c(.2f,1)); },{Sign::Fire,Sign::MoveOut,Sign::Fire}},
    };
    if (!only || !std::strcmp(only,"rows")) for (const int mode:{0,1}) {
        std::printf("one after the other, %s\n",mode ? "cameras" : "seen");
        for (const auto& row:rows) {
            int right=0, wrong=0;
            std::map<std::string,int> others, missed;
            for (int n=0;n<tries;++n) {
                Chance chance(unsigned(n*59+2000*mode+int(&row-rows)*173+11));
                auto p=player(chance,n,mode);
                const int side=n%5!=0;
                p.arm[side]=timed(row.make(chance),.8f,p.manner.tempo);
                p.arm[1-side]=pf::rest().keys;
                p.play(0,p.arm[side].back().at+.4f);
                // (one that was missed is no harm; one that nobody made is)
                size_t at=0;
                bool bad=false, again=false;
                for (const auto& [t,got]:p.taken) {
                    if (got.again) { again=true; continue; }
                    size_t k=at;
                    while (k<row.wants.size() && row.wants[k]!=got.sign) ++k;
                    if (k==row.wants.size()) bad=true, ++others[signNames[int(got.sign)]];
                    else at=k+1;
                }
                wrong+=bad;
                size_t k=0;
                for (const auto& [t,got]:p.taken) if (!got.again && k<row.wants.size() && row.wants[k]==got.sign) ++k;
                if (k<row.wants.size()) ++missed[signNames[int(row.wants[k])]];
                right+=k==row.wants.size() && !bad && again==row.again;
            }
            std::string what;
            for (const auto& [name,count]:others) what+=" "+name+" "+std::to_string(count);
            for (const auto& [name,count]:missed) what+=", missed "+name+" "+std::to_string(count);
            const bool good=right*100>=tries*(row.wants.size()>1 ? 80 : 85) && wrong*100<=tries*2;
            std::printf("  %-28s as meant %5.1f %%, one that wasn't meant %4.1f %%%s%s\n",row.name,100.f*right/tries,100.f*wrong/tries,what.c_str(),good ? "" : "   <-- FAILED");
            failed+=!good;
        }
    }
    // An open hand held up before him, but too low: he is told what is missing. With a place marked he will have meant to send them there; while a grenade waits or a
    // lesson wants something else it is nothing.
    if (!only || !std::strcmp(only,"hints")) for (const int when:{0,1,2,3}) {
        constexpr const char* names[]{"held too low","held too low, a place marked","held too low, with a grenade","held too low, FIRE asked for"};
        int told=0, right=0, taken=0;
        for (int n=0;n<tries;++n) {
            Chance chance(unsigned(n*83+when*191+7));
            auto p=player(chance,n,1);
            p.in.marked=p.in.place=when==1;
            p.in.throws=when==2;
            if (when==3) p.in.asked=Sign::Fire;
            pf::ArmPose low{20,-17,.55f,{.08f,1,-.12f},{0,.12f,-1},.05f};
            low.thumb=.1f;
            const int side=n%5!=0;
            p.arm[side]=timed(pf::rest().then(.5f,low).hold(1.4f),.8f,p.manner.tempo);
            p.arm[1-side]=pf::rest().keys;
            p.play(0,p.arm[side].back().at+.4f);
            taken+=!p.taken.empty();
            told+=!p.told.empty();
            right+=!p.told.empty() && p.told[0].second==(when==1 ? "Arm higher" : "Hand higher");
        }
        const bool good=taken*100<=tries*3 && (when<2 ? right*100>=tries*60 && told==right : !told);
        std::printf("  %-32s told %5.1f %%, taken for a sign %4.1f %%%s\n",names[when],100.f*right/tries,100.f*taken/tries,good ? "" : "   <-- FAILED");
        failed+=!good;
    }
    // Hands that mean nothing; and while a grenade waits, which it does for some seconds only
    for (const bool throws:{false,true}) if (!only || !std::strcmp(only,"idle")) {
        std::map<std::string,int> got;
        int all=0;
        const int runs=argc>3 ? std::atoi(argv[3]) : 6;
        for (int run=0;run<runs;++run) {
            Chance chance(unsigned(900+run));
            count=std::getenv("TRACE") && !std::strncmp(std::getenv("TRACE"),"idle",4) ? run : -2;
            Player p;
            p.manner=manner(chance,1);
            p.manner.tempo=1;
            p.in.tall=p.manner.man.tall;
            p.in.marked=p.ground=true;
            p.in.throws=throws;
            p.cameras=PlayedCameras(unsigned(run+1),run%2);
            const auto names=idleHands(chance,600,p.arm);
            // (many a player's hand is flat whenever it rests, its fingers together)
            if (run%3==2)
                for (auto& key:p.arm[run/3%2]) key.pose.curl=std::min(key.pose.curl,.04f), key.pose.index=-1, key.pose.thumb=.1f;
            p.play(0,600);
            for (const auto& [t,g]:p.taken) {
                ++got[signNames[int(g.sign)]], ++all;
                const char* during="";
                for (const auto& [from,name]:names) if (from<=t) during=name;
                if ((trace==count) || argc>4) {
                    std::printf("   run %d, %.2f s, %s: %s (%s)\n",run,t,during,signNames[int(g.sign)],g.side ? "right" : "left");
                    for (float back=3;back>=0 && argc>5;back-=.1f) {
                        std::printf("      %.1f:",-back);
                        for (int i:{g.side,1-g.side}) {
                            const auto w=as(pf::at(p.arm[i],t-back),p.manner);
                            std::printf(" | out %.0f up %.0f far %.2f palm %.1f %.1f %.1f curl %.2f",w.out,w.up,w.far,w.palm.x,w.palm.y,w.palm.z,w.curl);
                        }
                        std::printf("\n");
                    }
                }
            }
        }
        std::string what;
        for (const auto& [name,count]:got) what+=" "+name+" "+std::to_string(count);
        // (hardly one that sends or fires: 5 in 60 runs, so that 6 runs may have one or none, as the processor rounds;
        //  the others stop or turn a team, seldom)
        const int harm=got[signNames[int(Sign::MoveOut)]]+got[signNames[int(Sign::Bound)]]+got[signNames[int(Sign::Fire)]]+got[signNames[int(Sign::Throw)]];
        const bool good=throws ? harm<=2*runs : harm*7<=std::max(runs,7) && all<=2*runs;
        std::printf("idle hands%s, %d times 10 minutes: %d signs%s%s\n",throws ? " with a grenade" : "",runs,all,what.c_str(),good ? "" : "   <-- FAILED");
        failed+=!good;
    }
    return failed;
}
