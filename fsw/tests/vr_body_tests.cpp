// The body of a headset's player: whatever his head does, a body that could be his, on a floor that carries it.
#include "game/vr_stand.h"
#include "game/vr_vest.h"
#include "platform/xr_equipment.h"
#include "platform/xr_place.h"
#include "scene/body_pose.h"
#include <cstdio>
#include <random>
#include <string>

using namespace fsw;
using scene::Mat4;
using scene::Vec3;
namespace body=scene::body;

static int failures=0;
static std::string now;
static float when=0;
static void check(bool ok,const char* what,double value=0) {
    if (ok) return;
    if (++failures<60) std::fprintf(stderr,"FAIL %s at %.2f s: %s (%g)\n",now.c_str(),when,what,value);
}
static float far(Vec3 a,Vec3 b) { return scene::ik::distance(a-b); }

// A head: where, which way (0: along +z), how far down it looks, how far it leans to the side
static Mat4 head(Vec3 at,float yaw,float down=0,float roll=0) {
    const Vec3 flat{std::sin(yaw),0,std::cos(yaw)}, forward=flat*std::cos(down)-Vec3{0,1,0}*std::sin(down);
    const Vec3 side=Normalize(Cross(forward,{0,1,0})), up=Cross(side,forward);
    const Vec3 right=side*std::cos(roll)-up*std::sin(roll);
    return body::axes(right,Cross(forward*-1,right),forward*-1,at);
}

struct Course {
    body::Body b;
    body::Input in;
    body::Body old;
    float dt=1.f/60;
    bool first=true;
    float jerk=0,quickest=8;  // the longest way of a bone in a step, the fastest it may be (m/s)
    bool jumps=false;       // this step's head is somewhere else all at once

    Vec3 at(const body::Body& of,int i) const { return of.bone[i].Translation(); }
    void step(Mat4 h) {
        in.head=h;
        old=b;
        when=first ? 0 : when+dt;
        b.Update(in,dt);
        look();
        first=false;
    }
    void look() {
        const auto& r=b.rig;
        const float k=b.scale;
        for (const auto& m:b.bone) for (int i=0;i<4;++i) for (int j=0;j<3;++j)
            check(std::isfinite(m.m[i][j]),"a number that is none");
        for (const auto& m:b.bone) {
            for (int i=0;i<3;++i) check(std::fabs(scene::ik::distance(m.Row(i))-k)<.002f,"an axis has another length",scene::ik::distance(m.Row(i))/k);
            check(std::fabs(Dot(m.Row(0),m.Row(1)))<.004f && std::fabs(Dot(m.Row(1),m.Row(2)))<.004f,"axes lean on each other");
            check(Dot(Cross(m.Row(0),m.Row(1)),m.Row(2))>0,"a bone is its mirror image");
        }
        for (int i=0;i<2;++i) {
            const int leg=i ? body::ThighR : body::ThighL;
            check(std::fabs(far(at(b,leg),at(b,leg+1))-scene::ik::distance(r.knee)*k)<.004f,"a thigh is stretched",far(at(b,leg),at(b,leg+1))/k);
            check(std::fabs(far(at(b,leg+1),at(b,leg+2))-scene::ik::distance(r.ankle)*k)<.004f,"a shin is stretched",far(at(b,leg+1),at(b,leg+2))/k);
            const Vec3 hip=at(b,leg), knee=at(b,leg+1), ankle=at(b,leg+2);
            // forwards of the line from the hip to the ankle, never backwards
            const Vec3 line=Normalize(ankle-hip), out=(knee-hip)-line*Dot(knee-hip,line);
            const float ahead=Dot(out,body::heading(b.yaw)), under=-out.y;
            check(ahead>-.03f*k || under>.05f*k,"a knee bends backwards",ahead);
            check(knee.y>in.ground-.02f || !in.level.trace,"a knee is under the ground",knee.y-in.ground);
            if (first || jumps || !old.alive) continue;
            const auto& f=b.foot[i];
            const auto& g=old.foot[i];
            // A foot that stands stands still
            if (f.phase>=1 && g.phase>=1 && b.walk<=0 && old.walk<=0 && in.turn==0) {
                const float way=far({f.at.x,0,f.at.z},{g.at.x,0,g.at.z});
                check(way<1e-4f,"a foot slides",way);
            }
        }
        check(far(at(b,body::Pelvis),at(b,body::Neck))<(r.neck.y-r.hip.y+.1f)*k,"the spine is stretched",far(at(b,body::Pelvis),at(b,body::Neck))/k);
        check(at(b,body::Pelvis).y>in.ground+.05f,"the hips are in the ground",at(b,body::Pelvis).y-in.ground);
        if (!first && !jumps && old.alive) for (int i=0;i<body::kBones;++i) {
            const float way=far(at(b,i),at(old,i));
            check(way/dt<quickest,("bone "+std::to_string(i)+" goes too fast (m/s)").c_str(),way/dt);
            jerk=std::max(jerk,way);
        }
    }
};

struct Pose { float t; Vec3 at; float yaw,down; };
static Mat4 along(const std::vector<Pose>& way,float t,float tall,std::mt19937* noise=nullptr) {
    size_t i=1;
    while (i+1<way.size() && way[i].t<t) ++i;
    const float s=body::smooth((t-way[i-1].t)/(way[i].t-way[i-1].t));
    Vec3 p=way[i-1].at+(way[i].at-way[i-1].at)*s;
    float yaw=way[i-1].yaw+(way[i].yaw-way[i-1].yaw)*s, down=way[i-1].down+(way[i].down-way[i-1].down)*s;
    p.y=p.y*tall;
    if (noise) {
        std::normal_distribution<float> n(0,1);
        p=p+Vec3{n(*noise),n(*noise),n(*noise)}*.0015f;
        yaw+=n(*noise)*.003f, down+=n(*noise)*.003f;
    }
    return head(p,yaw,down);
}

// Heights as shares of the player's own: upright 1, crouched .65, on one knee .55
static const std::vector<Pose> postures{
    {0,{0,1,0},0,0},{1,{0,1,0},0,0},{2,{0,1,0},0,1.2f},{3,{0,.80f,.40f},0,1.3f},{4,{0,1,0},0,.9f},{5,{0,.66f,.05f},0,.9f},
    {6,{0,.55f,.05f},0,.8f},{7.5f,{0,.55f,.05f},.5f,.8f},{8.5f,{0,1,0},0,.5f},{9.5f,{.30f,.95f,0},0,.9f},{10.5f,{-.30f,.95f,0},0,.9f},
    {11.5f,{0,1,0},0,.9f},{12.5f,{0,1,0},1.57f,.9f},{14,{0,1,0},1.57f,1.f},{15,{0,1,0},-1.57f,1.f},{16.5f,{.9f,1,.3f},-1.57f,.9f},
    {18,{.9f,1,-1.2f},-3.1f,.9f},{19,{.9f,.7f,-1.2f},-3.1f,.9f},{21,{.2f,1,.2f},-6.2f,0},{23,{0,1,0},-6.2832f,0}};

static bool Flat(const void*,Vec3,float* y,Vec3* n) { *y=0; *n={0,1,0}; return true; }
static bool Flat3(const void*,Vec3,float* y,Vec3* n) { *y=3; *n={0,1,0}; return true; }
static bool Stairs(const void*,Vec3 p,float* y,Vec3* n) { *y=.17f*std::floor(p.z/.3f); *n={0,1,0}; return true; }
static bool Slope(const void*,Vec3 p,float* y,Vec3* n) { *y=.3f*p.z; *n=Normalize(Vec3{0,1,-.3f}); return true; }

int main() {
    std::mt19937 noise(7);
    for (float man:{1.5f,1.6f,1.72f,1.85f,2.0f}) for (float rate:{50.f,60.f,72.f,90.f,120.f}) for (bool shaky:{false,true}) {
        now="postures, "+std::to_string(man)+" m, "+std::to_string(int(rate))+" Hz"+(shaky ? ", shaky" : "");
        const float eyes=man-.115f;
        Course c;
        c.dt=1/rate;
        c.quickest=8*std::max(1.f,man/1.72f);
        c.in.tall=eyes;
        c.in.level={Flat,nullptr};
        for (int i=0;i<int(23*rate);++i) c.step(along(postures,i/rate,eyes,shaky ? &noise : nullptr));
        // Still: nothing moves but what the head does
        for (int i=0;i<int(2*rate);++i) c.step(head({0,eyes,0},-6.2832f));
        const auto before=c.b;
        for (int i=0;i<int(3*rate);++i) c.step(head({0,eyes,0},-6.2832f));
        for (int i=0;i<body::kBones;++i) check(far(c.at(before,i),c.at(c.b,i))<.12f,"he doesn't come to rest",far(c.at(before,i),c.at(c.b,i)));
        // At the end he stands upright over his feet and looks ahead
        check(std::fabs(body::wrap(c.b.yaw))<.25f,"the hips haven't followed",c.b.yaw);
        check(c.b.kneel<=0,"he still kneels",c.b.kneel);
        for (auto& f:c.b.foot) check(far(f.at,{0,0,0})<.35f*man && f.phase>=1,"a foot is left behind",far(f.at,{0,0,0}));
    }
    {
        now="upright";
        Course c;
        c.in.tall=1.70f;
        for (int i=0;i<200;++i) c.step(head({0,1.70f,0},0));
        const float knee=c.at(c.b,body::ShinL).z-c.at(c.b,body::ThighL).z;
        check(std::fabs(c.at(c.b,body::Pelvis).y/c.b.scale-1.09f)<.06f,"the hips aren't at a standing man's height",c.at(c.b,body::Pelvis).y);
        check(knee<.17f,"his knees are bent",knee);
        check(c.b.kneel==0,"he kneels");
        for (int i=0;i<200;++i) { const float t=body::smooth(i/40.f); c.step(head({0,1.70f*(1-.45f*t),.05f*t},0,.8f*t)); }
        check(c.b.kneel==1,"he doesn't kneel",c.b.kneel);
        check(c.at(c.b,body::Pelvis).y<.75f,"the hips stay up",c.at(c.b,body::Pelvis).y);
        now="a glance";
        Course g;
        for (int i=0;i<120;++i) g.step(head({0,1.7f,0},0));
        for (int i=0;i<25;++i) {
            // (a head turns on its neck, the eyes go round it)
            const float yaw=std::sin(i*.1257f);
            g.step(head(Vec3{0,1.7f,-.1f}+body::heading(yaw)*.1f,yaw));
        }
        check(std::fabs(g.b.yaw)<.2f,"a glance turns the hips",g.b.yaw);
        for (int i=0;i<240;++i) g.step(head({0,1.7f,0},1.4f*body::smooth(i/30.f)));
        check(std::fabs(g.b.yaw-1.4f)<.25f,"the hips don't follow a turn",g.b.yaw);
    }
    {
        now="lost tracking";
        Course c;
        c.in.level={Flat,nullptr};
        for (int i=0;i<120;++i) c.step(head({0,1.7f,0},0));
        for (Vec3 to:{Vec3{2,1.6f,1},Vec3{2.2f,.3f,1},Vec3{0,1.7f,0},Vec3{0,-1.5f,0},Vec3{0,4,0},Vec3{0,1.7f,0}}) {
            c.jumps=true;
            c.step(head(to,.4f));
            c.jumps=false;
            for (int i=0;i<60;++i) if (to.y>.6f && to.y<2) c.step(head(to,.4f)); else c.b.Update(c.in,c.dt);
        }
        for (auto& f:c.b.foot) check(far(f.at,{0,0,0})<.5f,"a foot is left behind",far(f.at,{0,0,0}));
        now="straight down and up";
        for (int i=0;i<=400;++i) c.step(head({0,1.62f,0},.4f,3.f*std::sin(i*.0157f)*.52f));
        check(std::fabs(body::wrap(c.b.yaw-.4f))<.3f,"he turns round when he looks at his boots",c.b.yaw);
    }
    for (auto ground:{Stairs,Slope}) {
        now=ground==Stairs ? "stairs" : "slope";
        Course c;
        for (int i=0;i<600;++i) {
            const float z=std::max(0,i-100)*.004f;
            float y; Vec3 n;
            ground(nullptr,{0,0,z},&y,&n);
            c.in.ground+=(y-c.in.ground)*.2f;
            c.in.level={ground,nullptr};
            c.jumps=ground==Stairs;
            c.step(head({0,c.in.ground+1.68f,z},0,.8f));
        }
        for (auto& f:c.b.foot) {
            float y; Vec3 n;
            ground(nullptr,f.at,&y,&n);
            check(std::fabs(f.at.y-y)<.03f || f.phase<1,"a foot isn't on the ground",f.at.y-y);
        }
    }
    {
        now="snap turn";
        Course c;
        for (int i=0;i<200;++i) c.step(head({.3f,1.7f,0},0));
        const auto before=c.b;
        c.jumps=true;
        c.in.turn=.5236f; c.in.pivot={.3f,1.7f,0};
        c.step(head({.3f,1.7f,0},.5236f));
        c.in.turn=0;
        c.jumps=false;
        check(std::fabs(body::wrap(c.b.yaw-before.yaw-.5236f))<.02f,"the body stays behind",c.b.yaw-before.yaw);
        for (int i=0;i<30;++i) { c.step(head({.3f,1.7f,0},.5236f)); check(c.b.foot[0].phase>=1 && c.b.foot[1].phase>=1,"he steps after a snap turn"); }
    }
    {
        now="travel";
        Course c;
        c.quickest=12;  // (a runner's foot is twice as fast as he is)
        Vec3 p{0,1.7f,0};
        for (int i=0;i<600;++i) {
            const bool go=i>100 && i<400;
            if (go) p.z+=3.f/60;
            const float a=i*.18f;
            c.in.gait.moving=go;
            c.in.gait.yaw=0;
            c.in.gait.centre={p.x,0,p.z-.1f};
            for (int s=0;s<2;++s) {
                const float w=a+s*3.14159f;
                c.in.gait.ankle[s]=body::at(body::upright(0),c.in.gait.centre+Vec3{s ? -.1f : .1f,.12f+.12f*std::max(0.f,std::cos(w)),.35f*std::sin(w)});
            }
            c.step(head(p,0,.9f));
        }
        check(c.b.walk==0,"he still walks",c.b.walk);
        for (auto& f:c.b.foot) check(far(f.at,{p.x,0,p.z})<.45f,"a foot is left behind",far(f.at,{p.x,0,p.z}));
    }

    // --- the height of the eyes, and his way about the room
    {
        now="place";
        xr::Place p;
        p.measure({0,.1f,0},-1.55f);
        check(p.floorKnown && std::fabs(p.eyes()-1.65f)<1e-4f && std::fabs(p.tall-1.65f)<1e-4f,"his own height",p.eyes());
        p.measure({0,.1f,0},{});
        check(!p.floorKnown && std::fabs(p.eyes()-1.66f)<1e-4f,"no floor",p.eyes());
        p.measure({0,.1f,0},5.f);
        check(!p.floorKnown && std::fabs(p.eyes()-1.66f)<1e-4f,"a floor over his head",p.eyes());
        p.measure({0,-.4f,0},-1.5f);
        check(p.floorKnown && std::fabs(p.eyes()-1.1f)<1e-4f && p.tall>=1.65f,"who kneels at the start is not small",p.tall);
        p=xr::Place{};
        p.measure({0,0,0},-1.6f);
        for (int i=0;i<90;++i) p.look({0,.15f,0},1.f/90);
        check(std::fabs(p.tall-1.75f)<1e-3f,"he got up",p.tall);
        // 1.5 m beside the middle
        const Vec3 aside{1.5f,0,0};
        for (int i=0;i<1000;++i) p.travel(aside,0);
        check(p.centre.x==0,"pulled back while the soldier stands",p.centre.x);
        float most=0;
        for (int i=0;i<900;++i) { const float old=p.centre.x; p.travel(aside,.03f); most=std::max(most,p.centre.x-old); }
        check(most<=.0061f,"pulled back faster than a fifth of the way",most);
        check(std::fabs(p.centre.x-1.38f)<.01f,"the way beside the middle stays",p.centre.x);
        check(p.centre.y==0,"his height changes");
    }
    {
        now="stand";
        game::stand::Stand s;
        const float dt=1.f/60;
        s.Update(1,{0,0,0},{0,1.66f,.05f},false,dt);
        check(s.jumped && s.seat==game::stand::kStanding,"the start");
        // He breathes and looks about: the player's place doesn't move
        for (int i=0;i<300;++i) {
            s.Update(1,{0,0,0},{.02f*std::sin(i*.1f),1.62f+.03f*std::sin(i*.2f),.05f},false,dt);
            check(!s.jumped && far(s.feet,s.before)<1e-5f && s.seat==game::stand::kStanding,"the soldier's breath moves the player",far(s.feet,s.before));
        }
        // He kneels
        float most=0;
        for (int i=0;i<120;++i) { s.Update(1,{0,0,0},{0,1.13f,.05f},false,dt); most=std::max(most,std::fabs(s.seat-s.seatBefore)); }
        check(std::fabs(s.seat-game::stand::kKneeling)<.01f,"a seated player goes down with him",s.seat);
        check(most<.03f,"he goes down too fast",most);
        // He runs over kerbs
        Vec3 old=s.feet;
        most=0;
        for (int i=0;i<200;++i) {
            s.Update(1,{0,i>100 ? .18f : 0,i*.06f},{0,1.5f,i*.06f+.05f},false,dt);
            check(far(s.before,old)<1e-6f,"a tick's end isn't the next one's start");
            most=std::max(most,std::fabs(s.feet.y-old.y));
            old=s.feet;
        }
        check(std::fabs(s.feet.y-.18f)<.002f && most<.03f,"a kerb is a jolt",most);
        s.Update(2,{20,0,0},{20,1.13f,0},false,dt);
        check(s.jumped && s.feet.x==s.before.x && s.seat==game::stand::kKneeling,"another soldier");
        s.Update(2,{25,0,0},{25,1.13f,0},false,dt);
        check(s.jumped,"a teleport");
    }
    {
        now="belt";
        namespace b=scene::body;
        // The room lies turned in the level. Upright, looking down, looking aside, crouched
        const Mat4 room=stereo::basis(Normalize(Vec3{.6f,0,.8f}),{40,3,-25});
        const struct { const char* what; float y,yaw,down; } people[]={{"upright",1.63f,0,0},{"looks down",1.60f,0,.95f},{"looks aside",1.60f,.6f,.7f},{"crouched",1.0f,0,.5f}};
        for (int i=0;i<4;++i) {
            const auto& who=people[i];
            b::Body body;
            xr::Sample s;
            s.reference=room;
            for (int n=0;n<240;++n) {
                const float k=std::min(1.f,n/90.f);
                s.head=head({0,1.63f+(who.y-1.63f)*k,0},who.yaw*k,who.down*k);
                b::Input in;
                in.head=Mul(s.head,s.reference);
                in.ground=3;
                in.tall=1.63f;
                in.pivot=in.head.Translation();
                in.level={Flat3,nullptr};
                body.Update(in,1.f/60);
            }
            auto belt=body.belt;
            for (int j=0;j<3;++j) belt.m[0][j]*=-1, belt.m[2][j]*=-1;
            xr::worn.put(belt,s);
            const auto back=Mul(xr::beltFrame(s),s.reference);
            check(far(back.Translation(),belt.Translation())<1e-4f && far(back.Row(0),belt.Row(0))<1e-4f && far(back.Row(2),belt.Row(2))<1e-4f,"it isn't at the body");
            xr::worn={};
        }
    }
    {
        now="vest";
        // A coat of 2 cm squares round his front, on the chest bone above, on the waist and the hips below, with a pouch at the left of the belt and a sleeve before it
        auto skin=std::make_shared<scene::MeshGeometry>();
        const body::Rig rig;
        const int spine[]={body::Thorax,body::Lumbar,body::Pelvis};
        auto vertex=[&](Vec3 p,int bone) {
            render::MeshVertex v{};
            v.pos[0]=p.x, v.pos[1]=p.y, v.pos[2]=p.z;
            const float low=std::clamp((rig.thorax.y-.02f-p.y)/.16f,0.f,1.f);
            v.flags=bone<0 ? 2u<<8 : 1u<<8;
            v.bones[0]=uint8_t(bone<0 ? 0 : bone), v.bones[1]=1, v.weights[0]=1-low;
            skin->vertices.push_back(v);
        };
        auto sheet=[&](float x0,float x1,float y0,float y1,int bone,auto depth) {
            const int w=int((x1-x0)/.02f+.5f)+1,h=int((y1-y0)/.02f+.5f)+1,first=int(skin->vertices.size());
            for (int j=0;j<h;++j) for (int i=0;i<w;++i) { const float x=x0+i*.02f,y=y0+j*.02f; vertex(Vec3{x,y,depth(x,y)}+rig.thorax,bone); }
            for (int j=0;j+1<h;++j) for (int i=0;i+1<w;++i) { const uint32_t n=uint32_t(first+j*w+i); for (uint32_t k:{n,n+1,n+w,n+1,n+w+1,n+w}) skin->indices.push_back(k); }
        };
        sheet(-.16f,.16f,-.22f,.22f,-1,[](float x,float) { return .165f-1.2f*x*x; });
        sheet(.06f,.16f,-.16f,-.06f,-1,[](float,float) { return .20f; });
        sheet(-.1f,.1f,-.1f,.1f,3,[](float,float) { return .30f; });
        game::own::Vest vest;
        const Mat4 rest=scene::PoseMatrix({},rig.thorax*-1);
        vest.find({skin},rest,[](int b) { return b<3; });
        check(vest.found() && vest.at.z<.21f && vest.at.x>0,"it lies on the sleeve",vest.at.z);
        for (float man:{1.5f,1.72f,2.f}) {
            const float eyes=man-.115f;
            Course c;
            c.in.tall=eyes;
            c.in.level={Flat,nullptr};
            float thigh=9,face=9,air=0,inside=0,quick=0,tilt=0;
            Mat4 was;
            const Vec3 at[]={rig.thorax,rig.lumbar,rig.pelvis};
            for (int i=0;i<23*60;++i) {
                c.step(along(postures,i/60.f,eyes));
                const auto& chest=c.b.bone[body::Thorax];
                auto bone=[&](int b) { return Mul(scene::PoseMatrix({},at[b]*-1),c.b.bone[spine[b]]); };
                const auto place=vest.place(chest,c.b.scale,bone,[&](Vec3 low) { return c.b.FromThighs(low)-.105f*c.b.scale; });
                const Vec3 out=place.Row(1),middle=place.Translation();
                // The drawn coat behind it, looked at anew
                float top=-9,round=-9;
                for (const auto& v:skin->vertices) {
                    if (v.bones[0]==3) continue;
                    const Vec3 p{v.pos[0],v.pos[1],v.pos[2]};
                    const Vec3 q=TransformPoint(p,bone(0))*v.weights[0]+TransformPoint(p,bone(1))*(1-v.weights[0])-middle;
                    const float beside=std::max(std::fabs(Dot(q,place.Row(0)))-vest.kWide,std::fabs(Dot(q,place.Row(2)))-vest.kHigh);
                    if (beside<-.006f) top=std::max(top,Dot(q,out));
                    if (beside<.012f) round=std::max(round,Dot(q,out));
                }
                air=std::max(air,-vest.kThick-round), inside=std::max(inside,top+vest.kThick);
                thigh=std::min(thigh,c.b.FromThighs(middle-place.Row(2)*vest.kHigh)/c.b.scale);
                face=std::min(face,far(middle,c.in.head.Translation()));
                tilt=std::max(tilt,std::acos(std::clamp(Dot(Normalize(chest.Row(1)),place.Row(2)),-1.f,1.f)));
                if (i) quick=std::max(quick,far(was.Translation(),middle)*60);
                was=place;
            }
            std::printf("  %.2f m: in the air by %.3f, in the coat by %.3f, from a thigh's bone %.3f, from the eyes %.3f, at most %.1f m/s\n",man,air,inside,thigh,face,quick);
            check(air<.012f && inside<.02f,"it doesn't lie on the vest",std::max(air,inside));
            check(thigh>.10f,"it is in a thigh",thigh);
            check(face>.18f,"it is in the face",face);
            check(quick<8,"it jumps",quick);
        }
        game::own::Vest none;
        none.find({},rest,[](int) { return true; });
        check(!none.found() && far(none.at,game::own::Vest::kUsual)<1e-6f,"a skin that isn't there");
    }
    {
        now="rim";
        xr::Rim r;
        float last=0,most=0;
        for (int i=0;i<200;++i) { const float v=r.update(5.f,1.f/90); most=std::max(most,std::fabs(v-last)); last=v; }
        check(last>.69f && most<.12f,"the rim flickers",most);
        for (int i=0;i<200;++i) r.update(0,1.f/90);
        check(r.value<.01f,"the rim stays",r.value);
    }
    std::printf("vr body: %d failures\n",failures);
    return failures!=0;
}
