#include "game/vr_glove.h"
#include "game/vr_grip.h"
#include "game/vr_gun.h"
#include "game/vr_prop.h"
#include <cstdio>
#include <chrono>
#include <thread>
#include "../../engine/tests/xr_poses.h"
#include "platform/xr_actor.h"
#include "platform/xr_fingers.h"
using namespace fsw;
using scene::Vec3;
using scene::Mat4;
using scene::ik::distance;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1;} } while (0)

namespace {
constexpr double tick=1./90;
Mat4 from(const Mat4& m) { Mat4 to; Inverse(m,&to); return to; }

// The left hand with its wrist there, palm to the right, in one of the measured poses
void put(xr::Sample& s,Vec3 wrist,int pose,float roll=0) {
    auto& h=s.hand[0];
    h.tracked=h.valid=true;
    h.unseen=0;
    const auto turn=scene::PoseMatrix({0,0,std::sin(roll/2),std::cos(roll/2)},wrist);
    for (int j=0;j<26;++j) {
        auto v=poses[pose][j]-poses[pose][1];
        h.joints[j]=TransformPoint({-v.x,v.y,v.z},turn);
    }
    h.grip=scene::PoseMatrix({},(h.joints[0]+h.joints[12])*.5f);
    h.squeeze=pose==0;
    h.shape=pose==0 ? xr::Shape::Fist : xr::Shape::Spread;
    h.open=pose==0 ? 0 : 1;
}
bool same(const Mat4& a,const Mat4& b,float most) {
    for (int i=0;i<4;++i) if (distance(a.Row(i)-b.Row(i))>most) return false;
    return true;
}

// No finger through a thing and none that floats: the glove's own segments against the thing's triangles
int onto(const char* what,const std::vector<Vec3>& mesh,const game::grip::Hold& hold,int free=-1,float off=.001f) {
    using namespace game;
    const grip::Surface thing(mesh,from(hold.palm));
    for (int d=0;d<5;++d) for (bool shut:{false,true}) {
        const auto& ways=shut ? hold.shut : hold.open;
        const auto& pivots=glove::pivots()[d];
        auto at=pivots[0];
        float least=1;
        for (int k=0;k<3;++k) {
            const float length=distance(pivots[k+1]-pivots[k]);
            for (float t=.25f;t<=1;t+=.25f)
                least=std::min(least,thing.distance(at+ways[3*d+k]*(k==2 ? length*t-.007f : length*t),.1f)-grip::girth[d][k]);
            at=at+ways[3*d+k]*length;
        }
        // (it presses into rubber and glove by a millimetre or two)
        if (least<-.003f || (shut && d!=free && least>off)) {
            std::fprintf(stderr,"%s digit %d %s: %.1f mm\n",what,d,shut ? "shut" : "open",least*1000);
            return 1;
        }
    }
    return 0;
}
int surfaces() {
    using namespace game;
    for (int i=0;i<grip::things;++i) for (int side:{0,1}) {
        if (side && i==grip::Binoculars) continue;
        const auto& hold=grip::hold(grip::Thing(i),side);
        const auto mesh=prop::corners(prop::Kind(i),0);
        CHECK(mesh.size()>300);
        const char* names[]{"binoculars","GPS","handset"};
        if (onto(names[i],mesh,hold)) return 1;
    }
    return 0;
}

// Many men who hold the first of them: how often the line of sight jumps to the eye when he has brought it up before that, and when he hasn't. (Where the
// rifle lies in hands that hold nothing is a guess of a few centimetres each way: no headset has told yet.)
int people() {
    using namespace game;
    namespace pf=xr::performer;
    constexpr uint32_t kind=0x44ee7983;
    const auto* model=guns::of(kind);
    struct Way { const char* name; float aims, pitch, turn, up; int low, high; };  // from `low` to `high` in a hundred are to aim
    for (const Way& way:{Way{"before the eye",1,0,0,0,90,100},{"before the eye, up a slope",1,18,0,18,85,100},{"at the shoulder",0,0,0,0,0,5},{"at the shoulder, low",0,-15,0,-15,0,10},
                         {"before the eye, looks aside",1,0,45,0,0,1},{"before the eye, looks at the pouch",1,-50,0,0,0,1}}) {
        int aims=0, seen=0;
        float nearest=1, farthest=0, sum=0;
        for (int n=0;n<300;++n) {
            pf::Chance chance(unsigned(n*13+5));
            const auto man=pf::manner(chance,1).man;
            const float half=-(way.turn+chance.about(4))*pf::deg/2, up=(way.pitch+chance.about(4))*pf::deg/2;
            xr::Sample s;
            s.focused=true;
            s.reference=scene::PoseMatrix({},{});
            s.head=Mul(scene::PoseMatrix({std::sin(up),0,0,std::cos(up)},{}),scene::PoseMatrix({0,std::sin(half),0,std::cos(half)},{}));
            const float right=chance.about(2), rises=way.up+chance.about(2), apart=chance(.22f,.40f), close=chance(0,1);
            const Vec3 off{chance.about(.025f),chance.about(.025f),chance.about(.03f)};
            for (int i:{0,1}) {
                auto j=pf::joints(man,pf::rifle(man,i,1,right,rises,apart,0,close,way.aims),i);
                for (auto& p:j.p) p=p+off;
                xr::Fingers fingers;
                CHECK(fingers.read(j,s.hand[i]));
            }
            grip::gun={};
            grip::gun.on=grip::gun.sights=true;
            grip::gun.kind=kind;
            grip::gun.sight=model->sight;
            grip::gun.line=Normalize(Normalize(s.hand[0].joints[0]-s.hand[1].joints[0])+Vec3{chance.about(.04f),chance.about(.04f),0});
            for (int i=0;i<90;++i) s.time=100+n*10+i*tick, grip::update(s);
            ++seen;
            aims+=grip::gun.aimed>.9f;
            nearest=std::min(nearest,grip::gun.eye), farthest=std::max(farthest,grip::gun.eye), sum+=grip::gun.eye;
        }
        std::printf("%-36s aims %3d of %d; the eye %.1f cm from the line (%.1f to %.1f)\n",way.name,aims,seen,100*sum/seen,100*nearest,100*farthest);
        CHECK(aims*100>=way.low*seen && aims*100<=way.high*seen);
    }
    grip::gun={};
    return 0;
}

// His own rifles: how hands hold them, and that the line of sight goes through the eye that comes close to it
int rifles() {
    using namespace game;
    constexpr uint32_t kinds[]{0x44ee7983,0x2b2b4a49,0x3d5c0e39,0xc6cf8dc3,0xe4e3865e,0x8dea7aba,0xab99537c};
    for (auto kind:kinds) {
        const auto* model=guns::of(kind);
        CHECK(model);
        const auto mesh=guns::surface(kind);
        CHECK(mesh.size()>3000 && prop::corners(model->kind,guns::parts-1).size()>30 && prop::corners(model->kind,guns::parts).empty());
        // A free way from the rear sight to the front one: only that one's post comes near it
        auto all=mesh;
        if (guns::wears(kind).trains) {
            const auto at=guns::trainer(*model,{});
            for (int part:{0,1}) for (auto& c:prop::corners(prop::Trainer,part)) all.push_back(TransformPoint(c,at[part]));
        }
        if (model->belt) for (auto& c:prop::corners(model->kind,guns::Handle)) all.push_back(c);
        const grip::Surface thing(all,{});
        for (float z=model->sight.z+.10f;z>model->muzzle.z;z-=.002f) {
            const float free=thing.distance({model->sight.x+.0008f,model->sight.y+.0008f,z},.1f);
            if (free<.0004f) return std::fprintf(stderr,"%08x: its sights are shut at %.3f\n",kind,z);
        }
        grip::learn(kind,mesh,model->fore);
        for (int i=0;i<3000 && !grip::rifle(kind);++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        const auto* rifle=grip::rifle(kind);
        CHECK(rifle);
        for (int side:{0,1}) {
            if (onto("trigger hand",mesh,rifle->trigger[side],1) || onto("fore-end",mesh,rifle->fore[side],-1,.002f)) return 1;
            // the tip of the index finger is at the trigger
            const auto& j=glove::pivots()[1];
            auto tip=j[0];
            for (int k=0;k<3;++k) tip=tip+rifle->pull[side][k]*(distance(j[k+1]-j[k])-(k==2 ? .006f : 0));
            const grip::Surface trigger(prop::corners(model->kind,guns::Trigger),from(rifle->trigger[side].palm));
            CHECK(trigger.distance(tip,.1f)<.014f);
        }
        xr::Sample s;
        s.focused=true;
        s.head=scene::PoseMatrix({},{0,1.6f,0});
        put(s,{-.1f,1.35f,-.5f},0);
        s.hand[1].valid=s.hand[1].squeeze=true;
        grip::gun={};
        grip::gun.on=grip::gun.sights=true;
        grip::gun.kind=kind;
        grip::gun.sight=model->sight;
        const Vec3 line=Normalize(Vec3{.02f,-.03f,-1});
        grip::gun.line=line;
        double time=1;
        const auto run=[&](Vec3 hand,int pictures) {
            s.hand[1].grip=scene::PoseMatrix({},hand);
            for (int i=0;i<pictures;++i) s.time=time+=tick, grip::update(s);
        };
        const Vec3 eye{.032f,1.6f,0};
        const auto beside=[&] { const auto d=eye-TransformPoint(model->sight,grip::gun.at); return distance(d-grip::gun.at.Row(2)*Dot(d,grip::gun.at.Row(2))); };
        run({.16f,1.30f,-.25f},60);
        CHECK(grip::gun.aimed<.01f && beside()>.08f);
        // Before the eye within some centimetres it is the line of sight itself, and it points where it did.
        for (Vec3 off:{Vec3{0,0,0},Vec3{.04f,-.03f,0},Vec3{-.03f,.04f,-.05f}}) {
            run(Vec3{.032f,1.43f,-.13f}+off,60);
            if (beside()>1e-3f) return std::fprintf(stderr,"%08x: the line of sight goes %.1f mm by the eye\n",kind,beside()*1000);
            CHECK(Dot(grip::gun.at.Row(2)*-1,line)>.99999f && same(Mul(rifle->trigger[1].palm,grip::gun.at),grip::hands[1].palm,1e-3f));
        }
        // Near his eye while he looks elsewhere it stays in his hand.
        s.head=scene::PoseMatrix({std::sin(-.3f),0,0,std::cos(.3f)},{0,1.6f,0});
        run({.032f,1.43f,-.13f},60);
        CHECK(grip::gun.aimed<.01f);
        grip::gun={};
        run({.16f,1.30f,-.25f},60);
    }
    return people();
}

// Taken, carried, put back: how the binoculars go, picture by picture
int binoculars() {
    using namespace game;
    xr::Sample s;
    s.focused=true;
    s.head=scene::PoseMatrix({},{0,1.6f,0});
    const Mat4 hung=xr::frame({1,0,0},{0,.05f,-.999f},{0,.999f,.05f},{-.04f,-.35f,-.13f});
    xr::worn={};
    xr::worn.on=xr::worn.hung=true;
    xr::worn.place=xr::frame({1,0,0},{0,1,0},{0,0,1},{0,-.61f,.07f});
    xr::worn.optics=hung;
    xr::binoculars={};
    const auto rest=xr::Worn::at(hung,s);
    const auto& hold=grip::hold(grip::Binoculars);
    const Vec3 there{-.16f,1.25f,-.05f};
    double time=1;
    auto step=[&] { s.time=time+=tick; grip::update(s); };
    put(s,{-.3f,1.1f,-.4f},1);
    for (int i=0;i<60;++i) step();
    CHECK(same(grip::binoculars,rest,1e-5f) && grip::hands[0].weight==0);
    // The hand comes: its fingers open before it is there.
    put(s,there,1);
    for (int i=0;i<20;++i) step();
    CHECK(grip::hands[0].weight>.2f && grip::hands[0].weight<1 && same(grip::binoculars,rest,1e-5f));
    // It closes, and they come into it without a jump.
    put(s,there,0);
    xr::binoculars.held=true;
    auto before=grip::binoculars.Translation();
    float most=0;
    int pictures=0;
    const auto held=[&] { return Mul(grip::binoculars,Mul(from(grip::glove(s.hand[0],0)),hold.palm)); };
    for (;pictures<90;++pictures) {
        step();
        most=std::max(most,distance(grip::binoculars.Translation()-before));
        before=grip::binoculars.Translation();
        if (pictures>2 && same(held(),{},2e-3f)) break;
    }
    if (!(pictures*tick<.17 && most<.035f)) return std::fprintf(stderr,"into the hand: %d pictures, %.3f m in one\n",pictures,most);
    for (int i=0;i<10;++i) step();
    // From now on they don't slip, whatever the hand does and also when the cameras lose it.
    for (int i=0;i<200;++i) {
        put(s,there+Vec3{.1f*std::sin(i*.1f),.1f*std::sin(i*.07f)-.12f,-.25f-.1f*std::cos(i*.05f)},0,.5f*std::sin(i*.09f));
        if (i>100 && i<150) s.hand[0].valid=false, s.hand[0].unseen=.4f, s.hand[0].joints[8]={};
        step();
        CHECK(same(held(),{},1e-3f) && grip::hands[0].weight>.999f);
        if (i>100 && i<150) continue;
        for (int k=3;k<15;++k) CHECK(Dot(grip::hands[0].ways[k],hold.shut[k])>.999f);
    }
    // A finger that is stretched is seen to be, and the others stay.
    put(s,{-.16f,1.2f,-.35f},0);
    for (int k=0;k<4;++k) s.hand[0].joints[7+k]=s.hand[0].joints[7]+(s.hand[0].joints[7]-s.hand[0].joints[6])*(.45f*k);
    for (int i=0;i<30;++i) step();
    CHECK(Dot(grip::hands[0].ways[5],hold.shut[5])<.8f && Dot(grip::hands[0].ways[11],hold.shut[11])>.99f);
    // Before the eyes they are square to them, and the hand is on them there too.
    put(s,xr::Binoculars::eyes(s)+Vec3{-.03f,-.05f,.01f},0);
    for (int i=0;i<10;++i) step();
    CHECK(grip::hands[0].bound && same(Mul(grip::binoculars,Mul(from(grip::hands[0].palm),hold.palm)),{},1e-3f));
    CHECK(Dot(grip::binoculars.Row(0),s.head.Row(0))>.999f && Dot(grip::binoculars.Row(2),s.head.Row(2))>.999f);
    // Back, from where they are to where they hang
    put(s,{-.16f,1.2f,-.35f},0);
    for (int i=0;i<30;++i) step();
    CHECK(!grip::hands[0].bound);
    xr::binoculars={};
    put(s,{-.16f,1.2f,-.35f},1);
    before=grip::binoculars.Translation();
    most=0;
    for (pictures=0;pictures<90 && !same(grip::binoculars,rest,1e-4f);++pictures) {
        step();
        most=std::max(most,distance(grip::binoculars.Translation()-before));
        before=grip::binoculars.Translation();
    }
    CHECK(pictures*tick>.12 && pictures*tick<.4 && most<.045f);
    CHECK(grip::hands[0].weight==0);
    // A pause of the pictures leaves nothing in the air.
    xr::binoculars.held=true;
    put(s,there,0);
    time+=5;
    step();
    CHECK(same(held(),{},1e-3f) && grip::hands[0].weight==1);
    // A controller closes the same way.
    auto& h=s.hand[0];
    h={};
    h.valid=h.squeeze=true;
    h.grip=scene::PoseMatrix({.2f,.1f,0,.9747f},{-.2f,1.3f,-.3f});
    step();
    CHECK(same(held(),{},1e-3f));
    for (int k=0;k<15;++k) CHECK(Dot(grip::hands[0].ways[k],hold.shut[k])>.999f);
    xr::binoculars={};
    xr::worn={};
    return 0;
}

// The handset taken at the ear and let go there: the hand that goes to it and back makes no jump, and has it exactly in between.
int handset() {
    using namespace game;
    xr::Sample s;
    s.focused=true;
    s.head=scene::PoseMatrix({},{0,1.6f,0});
    grip::radio={true,{-.10f,1.2f,.25f},{-.12f,1.45f,.05f}};
    const auto& hold=grip::hold(grip::Handset,0);
    double time=100;
    Vec3 before;
    float most=0;
    auto step=[&] {
        s.time=time+=tick;
        grip::update(s);
        const auto& h=grip::hands[0];
        const auto palm=(h.bound ? h.palm : grip::glove(s.hand[0],0)).Translation();
        most=std::max(most,distance(palm-before));
        before=palm;
    };
    put(s,{-.19f,1.56f,.03f},1);
    for (int i=0;i<30;++i) step();
    CHECK(!grip::handsetShown && !grip::hands[0].bound);
    most=0;
    put(s,{-.19f,1.56f,.03f},0);
    xr::radioHand=0;
    for (int i=0;i<30;++i) step();
    CHECK(grip::handsetShown && grip::hands[0].bound && grip::hands[0].weight==1);
    CHECK(same(Mul(grip::handset,Mul(from(grip::hands[0].palm),hold.palm)),{},1e-3f));
    if (most>.025f) return std::fprintf(stderr,"to the ear: %.3f m in one picture\n",most);
    most=0;
    put(s,{-.19f,1.56f,.03f},1);
    xr::radioHand=-1;
    step();
    CHECK(grip::handsetShown);
    for (int i=0;i<40;++i) step();
    CHECK(!grip::handsetShown && !grip::hands[0].bound);
    if (most>.025f) return std::fprintf(stderr,"from the ear: %.3f m in one picture\n",most);
    grip::radio={};
    return 0;
}
}

int main() {
    if (!game::glove::available) return 0;
    return surfaces() || rifles() || binoculars() || handset();
}
