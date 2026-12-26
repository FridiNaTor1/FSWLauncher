#include "game/vr_instructor.h"
#include "dev_switch.h"
#include "game/ai.h"
#include "game/avatar.h"
#include "game/camera.h"
#include "game/lesson_vr.h"
#include "game/vr_own_rifle.h"
#include "game/vr_equipment.h"
#include "game/vr_gun.h"
#include "game/vr_showing.h"
#include "game/vr_wrist.h"
#include "main/settings.h"
#include "render/thing.h"
#include "render/draw2d.h"

namespace fsw::game::instructor {
namespace {
using scene::Mat4;
using scene::Vec3;
namespace pose=scene::body;
using xr::lesson::Prompt;

inline float level(Vec3 v) { return std::hypot(v.x,v.z); }

// What he shows for the words at the player's hand
struct Shows {
    act::Movement arm;
    bool both=false;     // with both arms
    float turn=0;        // radians that he turns from the player towards what the player has to look at: most signs are seen best from the front
    bool that=false;     // it goes in the direction that is meant
    Deed deed=Deed::None;  // ... or what he does with a thing
    int key=-1;            // (of the display at the wrist)
    float held=0;          // seconds that it is held

    bool any() const { return !arm.keys.empty() || deed!=Deed::None; }
};
Shows doing(Deed deed, float turn, int key=-1, float held=0) { return {{},false,turn,false,deed,key,held}; }
Shows shows(Prompt prompt) {
    using xr::Sign;
    using namespace xr::lesson;
    switch (prompt) {
    case Count: return {};
    case Mark: case Target: return {act::mark(0,0),false,.85f,true};
    // (what the left hand does is seen from his left)
    case Zoom: case Optics: return doing(Deed::Optics,-.75f);
    case GPS: case Close: return doing(Deed::Map,-.75f);
    case Recon: return doing(Deed::Recon,-.75f);
    case Report: return doing(Deed::Talk,-.60f);
    case Shoulder: return doing(Deed::Raise,-.95f);
    case Aim: return {act::mark(0,0),false,.85f,true};
    case Shoot: return doing(Deed::Shoot,-.95f);
    case Magazine: return doing(Deed::Reload,-.70f);
    case Asset: return doing(Deed::Press,.10f,7);
    case Item: return doing(Deed::Press,.10f,4,.9f);
    default: if (const int tile=key(prompt);tile>=0) return doing(Deed::Press,.10f,tile);
    }
    switch (guides[prompt].sign) {
    case Sign::MoveOut: return {act::moveOut(),false,1.05f};
    case Sign::Bound: return {act::coverMyMove(),false,.25f};
    case Sign::Fire: return {act::fire(),false,.35f};
    case Sign::CeaseFire: return {act::ceaseFire(),false,.35f};
    case Sign::Halt: return {act::halt(),false,.15f};
    case Sign::Cover: return {act::takeCover(),false,.1f};
    case Sign::Face: return {act::face(),false,1.05f,true};
    case Sign::Cancel: return {act::crossed(),true};
    case Sign::Throw: return {act::throwing(),false,.45f};
    default: return {};
    }
}

// The rifle that he has is made for the player's eyes, as the player's own is: his man's, or else the M4.
uint32_t rifleOf(const CWeapon* gun) { return gun && guns::of(gun->typeCrc) ? gun->typeCrc : 0x44ee7983; }

struct Teacher : own::Own {
    CSoldier* model=nullptr;
    grip::Hand gloves[2];
    Holds has;
    float unfolds=0, pressed=0;  // the picture of the display beside him, and the key there under his finger
    int key=-1;
    Mat4 panel;
    Vec3 feet;
    float yaw=0, gaze=0, nod=0, lean=0, time=0;
    float rim[24]{};     // the ground round him, above his feet
    xr::Sample sample;
    uint32_t which=0;    // (he is another one at another place)
    bool inLevel=true;   // he stands on the level's ground

    scene::Scene& Scene() const { return world->Scene(); }
    bool is(CSoldier& s) {
        if (model==&s && man==s.node && world==s.world) return nodes[pose::Pelvis].node>=0;
        model=&s;
        holds=gloves;
        if (!Find(s)) return false;
        Dress(s);
        return true;
    }
    static constexpr float kLight=.52f;
    static bool ground(Vec3 p, float* y) { Vec3 normal; return Floor(nullptr,p,y,&normal) && normal.y>.8f; }
    void place(Vec3 at, float way) {
        feet=at, yaw=way;
        body.alive=false;
        gaze=nod=time=unfolds=0;
        which=render::newThing();
        for (int i=0;i<24;++i) {
            float y;
            rim[i]=ground(at+pose::heading(i*.2617994f)*kLight,&y) && std::fabs(y-at.y)<.3f ? y-at.y : 0;
        }
    }
    // His left wrist before him, and the right index finger that presses a key there `t` seconds after he began, twice or as long as `held`
    void press(const act::Man& who, float t, float stays, act::ArmPose (&arms)[2]) {
        const float up=std::min(act::evenly(t/.6f),1-act::evenly((t-length(Deed::Press)-stays+.55f)/.55f));
        act::ArmPose left;
        left.fingers={-.97f,.05f,-.15f}, left.palm={0,-.6f,.8f}, left.curl=.35f;
        left=act::reach(who,0,left,TransformPoint({-.06f,-.36f,-.31f},who.body));
        arms[0]=act::mix(arms[0],left,up);
        const auto face=xr::wristPlace(sample);
        const auto t4=xr::tile(key);
        pressed=std::max(0.f,stays>0 ? tap(t,.95f,stays) : std::max(tap(t,.95f,.10f),tap(t,1.75f,.10f)));
        finger(who,face,{t4.x,t4.y,0},up,arms[1]);
    }
    // (in, held, out)
    static float tap(float t, float from, float lasts) { return std::min(act::evenly((t-from)/.16f),1-act::evenly((t-from-.16f-lasts)/.18f)); }
    // The GPS is before him, and the right index finger presses the key there that asks for the flight
    void asks(const act::Man& who, float t, act::ArmPose& arm) {
        const auto* part=std::ranges::find(xr::Receiver::parts,uint16_t(input::kSquare),&xr::Receiver::Part::key);
        pressed=std::max(0.f,tap(t,2.35f,.30f));
        finger(who,readAt(who.body),{part->x,part->y,.012f},std::min(act::evenly((t-1.5f)/.6f),1-act::evenly((t-3.1f)/.5f)),arm);
    }
    // The right index finger over a key at `on` of `face`, and down on it as far as `pressed`; so far has the arm come there: `up`
    void finger(const act::Man& who, const Mat4& face, Vec3 on, float up, act::ArmPose& arm) const {
        const Vec3 n=face.Row(2);
        const auto own=[&](Vec3 v) { return Vec3{Dot(v,who.body.Row(0)),Dot(v,who.body.Row(1)),Dot(v,who.body.Row(2))}; };
        act::ArmPose right;
        right.fingers=own(Normalize(n*-.6f+who.body.Row(0)*-.7f+Vec3{0,.1f,0})), right.palm=own({0,-1,0});
        right.curl=.85f, right.index=.08f, right.thumb=.4f;
        right=act::reach(who,1,right,TransformPoint(on+Vec3{0,0,.004f+.07f*(1-pressed)},face),10);
        arm=act::mix(arm,right,std::max(0.f,up));
    }
    // `clock`: seconds since he began to show `what`
    void stand(act::ArmPose (&arms)[2], Vec3 looksAt, const Shows& what, float clock, float dt) {
        time+=dt;
        const Vec3 ahead=pose::heading(yaw), left{ahead.z,0,-ahead.x};
        // (he breathes, and his weight isn't still)
        const Vec3 eyes=feet+Vec3{0,pose::kStandingEyes+.004f*std::sin(time*1.6f),0}+ahead*(.164f+.006f*std::sin(time*.9f))+left*(.010f*std::sin(time*.6f));
        pose::Input in;
        in.head=xr::frame(left*-1,{0,1,0},ahead*-1,eyes);
        in.ground=feet.y;
        if (inLevel) in.level={Floor,nullptr};
        const float soon=body.alive ? 1-std::exp(-dt*5) : 1;
        if (body.alive) body.yaw=yaw;
        body.Update(in,dt);
        // His face goes to the player, as far as a neck does that
        const auto towards=[&](Vec3 at, float most) {
            const Vec3 to=at-body.bone[pose::Skull].Translation();
            return Vec3{std::clamp(pose::wrap(pose::yawOf(to)-yaw),-1.f,1.f),std::clamp(std::atan2(-to.y,level(to)),-.4f,most),0};
        };
        const Vec3 his=towards(looksAt,.4f), work=towards(has.looks,.75f), aim=his+(work-his)*has.works;
        gaze+=(aim.x-gaze)*soon;
        nod+=(aim.y-nod)*soon;
        lean+=(has.cheek-lean)*soon;
        const auto turn=[&](pose::Bone b, float share) {
            const auto was=body.bone[b];
            const float half=.5f*nod*share, side=.5f*.17f*lean*share;
            const auto tilted=Mul(Mul(pose::at(Mul(was,pose::upright(-yaw)),{}),scene::PoseMatrix({std::sin(half),0,0,std::cos(half)},{})),
                                  scene::PoseMatrix({0,0,std::sin(side),std::cos(side)},{}));
            body.bone[b]=pose::at(Mul(tilted,pose::upright(yaw+gaze*share)),was.Translation());
        };
        turn(pose::Neck,.45f), turn(pose::Skull,1);
        Pose();
        act::Man who;
        who.body=in.head;
        who.tall=pose::kStandingEyes;
        who.arm=.54f/(.355f*who.tall);
        sample.head=in.head;
        sample.focused=true;
        key=what.key;
        pressed=0;
        if (what.deed==Deed::Press) press(who,clock,what.held,arms);
        if (what.deed==Deed::Recon) asks(who,clock,arms[1]);
        auto belt=body.belt;  // (left, up, forward)
        for (int j=0;j<3;++j) belt.m[0][j]*=-1, belt.m[2][j]*=-1;
        // (the pouches as his vest is painted with them: higher and nearer than where the player finds his without looking)
        const auto vest=xr::frame(belt.Row(0),belt.Row(1),belt.Row(2),TransformPoint({0,.11f,.12f},belt));
        if (what.deed==Deed::Reload) arms[0]=Change::arm(who,Shoulder(0)-who.shoulder(0),vest,Change::gun(in.head,clock),clock);
        unfolds=std::clamp(unfolds+(what.deed==Deed::Press && clock>.35f ? dt/.25f : -dt/.2f),0.f,1.f);
        for (int side=0;side<2;++side) {
            auto& hand=sample.hand[side];
            const auto j=act::joints(who,arms[side],side);
            const auto off=Shoulder(side)-who.shoulder(side);
            for (int i=0;i<26;++i) hand.joints[i]=j.p[i]+off;
            hand.tip=hand.joints[10];
            hand.tracked=hand.valid=true;
        }
        Wears wears;
        wears.head=in.head;
        if (what.deed!=Deed::None && what.deed!=Deed::Press) {
            wears.vest=vest, wears.ground=feet.y;
            wears.chest=Binoculars(*model);
            const Vec3 right=belt.Row(2)*-1, up=belt.Row(1), out=belt.Row(0)*-1;
            wears.hip=xr::frame(right,up,out,TransformPoint({-.22f,-.07f,-.13f},belt)+right*.05f+up*.22f);
            wears.strap=Shoulder(0)+in.head.Row(0)*.08f+Vec3{0,.075f,0};
            wears.hook=wears.strap+in.head.Row(2)*.16f+Vec3{0,-.16f,0};
            for (int side=0;side<2;++side) wears.rest[side]=grip::glove(sample.hand[side],side);
            wears.rifle=grip::rifle(rifleOf(model->weapons[0]));
        }
        has=instructor::holds(what.deed,wears,clock);
        std::copy_n(has.hand,2,gloves);
    }
    // `there`: how much of him has come. His light falls on the ground, too.
    void draw(render::DisplayList& list, float there, uint32_t tint, int lighting, uint16_t camera=0) {
        auto& w=*world;
        auto& sc=w.Scene();
        const uint32_t colour=(uint32_t(255*std::clamp(there,0.f,1.f)+.5f)<<24)|(tint&0xffffffu);
        const auto render=[&](int node) {
            if (there<1) sc.RenderNow(node,list,nullptr,0,nullptr,colour,which,uint16_t(lighting));  // (what of him is in front, first)
            sc.RenderNow(node,list,nullptr,0xf,nullptr,colour,which,uint16_t(lighting));
        };
        static std::vector<Mat4> palette;
        bool dressed=false;
        for (int node:model->bodyLods) {
            const auto* rig=avatar::fingers(*model,node,true);
            const int detail=rig ? glove::prepare(sc,*rig,node,true) : -1;
            if (detail<0 || !avatar::skin(*model,node,sample,false,palette,rig,nullptr,nullptr,true,this)) continue;
            auto& n=sc.nodes[node];
            const auto flags=n.flags;
            const int mesh=std::exchange(n.mesh,detail);
            n.flags&=~0xbu;
            n.skinMatrices.swap(palette);
            render(node);
            n.skinMatrices.swap(palette);
            n.mesh=mesh, n.flags=flags;
            const prop::Wearer wearer{which,there,lighting,camera};
            glove::draw(list,std::span(palette).last<40>(),sc,node,&wearer);
            things(list,{sc,node,wearer},render);
            dressed=true;
            break;
        }
        const int head=model->head;
        if (!dressed || head<0) return;
        if (model->animHead) model->animHead->PrepareDrawing();
        Mat4 inv;
        if (const int parent=w.NodeAt(head).parent;parent<0 || !Inverse(w.World(parent),&inv)) return;
        // (near, whatever the man whose head it is looks like from where he is)
        std::vector<std::pair<int,uint32_t>> were;
        const auto show=[&](int node, bool on) {
            if (node<0) return;
            auto& flags=w.NodeAt(node).flags;
            were.push_back({node,flags});
            flags=on ? flags&~0xbu : flags|2;
        };
        show(head,true);
        for (int i=0;i<3;++i) show(model->headLods[i],i==0);
        show(model->helmet,true);
        const auto local=w.NodeAt(head).local;
        w.SetLocal(head,Mul(World(sc,head),inv));
        render(head);
        w.SetLocal(head,local);
        for (size_t i=were.size();i--;) w.NodeAt(were[i].first).flags=were[i].second;
    }
    template<class Render> void things(render::DisplayList& list, const equipment::Owner& by, const Render& render) {
        if (has.optics) prop::draw(list,prop::Binoculars,{&*has.optics,1},by.scene,by.node,by.wearer);
        if (has.map) equipment::receiver(list,*has.map,&by);
        if (has.handset) {
            const auto strap=Shoulder(0)+sample.head.Row(0)*.08f+Vec3{0,.075f,0};
            equipment::handset(list,*has.handset,equipment::cord(*has.handset,strap,strap+sample.head.Row(2)*.16f+Vec3{0,-.16f,0}),&by);
        }
        auto* gun=model->weapons[0];
        if (!has.gun) return;
        const auto type=rifleOf(gun);
        if (const auto* own=guns::of(type)) {
            const auto alone=[&](const std::optional<Mat4>& at, bool round, float there=1) {
                auto lit=by.wearer;
                lit.alpha*=there;
                if (at && there>0) prop::draw(list,own->kind,guns::alone(*at,round && !own->belt),by.scene,by.node,lit);
            };
            // (his lamps are for cloth and skin: black metal would be grey in them)
            auto& sets=Scene().lightingSets;
            const bool his=by.wearer.lighting>=0 && size_t(by.wearer.lighting)+1==sets.size();
            const auto was=his ? std::optional(sets.back()) : std::nullopt;
            if (was) for (int i=0;i<was->count;++i) sets.back().pointColour[i]=was->pointColour[i]*.35f;
            prop::draw(list,own->kind,guns::place(*own,{.trigger=has.pull,.bolt=has.bolt,.loaded=has.loaded,.round=has.round},*has.gun),by.scene,by.node,by.wearer);
            guns::dress(list,type,*own,*has.gun,by.scene,by.node,by.wearer);
            alone(has.pouch,true), alone(has.brings,true), alone(has.dropped,false,has.lies);
            if (was) sets.back()=*was;
            return;
        }
        if (!gun || gun->node<0) return;
        auto& w=*world;
        auto& n=w.NodeAt(gun->node);
        const auto& at=*has.gun;
        Mat4 inv;
        if (n.parent<0 || !Inverse(w.World(n.parent),&inv)) return;
        const auto local=n.local;
        const auto flags=n.flags;
        n.flags&=~0xbu;
        w.SetLocal(gun->node,Mul(xr::frame(at.Row(2)*-1,at.Row(1),at.Row(0),at.Translation()),inv));
        render(gun->node);
        w.SetLocal(gun->node,local);
        w.NodeAt(gun->node).flags=flags;
    }
    // In a light of his own, whatever the level's is: from the player's side, and two lamps behind him that draw his outline
    void lit(render::DisplayList& list, float there, Vec3 eyes, bool through=false, uint16_t camera=0) {
        auto& sc=Scene();
        const auto own=sc.lightingSets.size()-1;
        const auto set=sc.lightingSets[own];
        const auto ambient=sc.ambient;
        float atten[3];
        std::copy_n(sc.pointAtten,3,atten);
        sc.pointAtten[0]=1, sc.pointAtten[1]=sc.pointAtten[2]=0;
        const Vec3 way=eyes-feet, back=Normalize(Vec3{way.x,0,way.z}), left{back.z,0,-back.x};
        auto& mine=sc.lightingSets[own];
        mine.sun={};
        mine.count=3;
        const auto lamp=[&](int i, Vec3 at, Vec3 c) { mine.pointPos[i]=feet+at, mine.pointColour[i]=c; };
        lamp(0,Vec3{0,3.2f,0}+back*3+left*1.4f,{.46f,.44f,.41f});
        lamp(1,Vec3{0,2.6f,0}-back*1.6f+left*1.3f,{.55f,.75f,1.f});
        lamp(2,Vec3{0,2.6f,0}-back*1.6f-left*1.3f,{.55f,.75f,1.f});
        sc.ambient=through ? Vec3{.42f,.46f,.5f} : Vec3{.18f,.19f,.21f};
        draw(list,through ? .72f*there : there,through ? 0x9fd0ff : 0xffffff,int(own),camera);
        sc.ambient=ambient;
        std::copy_n(atten,3,sc.pointAtten);
        sc.lightingSets[own]=set;
    }
    // The display with the key that he presses, large beside him and turned to the player
    void display(render::DisplayList& list, Vec3 eyes, float side) const {
        if (unfolds<=0 || key<0) return;
        const Vec3 way=Normalize(Vec3{eyes.x-feet.x,0,eyes.z-feet.z}), right=Cross({0,1,0},way);
        const Vec3 middle=feet+Vec3{0,1.60f,0}+way*.25f+right*(side*.68f);
        const Vec3 n=Normalize(eyes-middle), x=Normalize(Cross({0,1,0},n)), y=Cross(n,x);
        constexpr float large=3.2f;
        const float opens=act::evenly(unfolds);
        wrist::draw(list,xr::frame(x*large,y*(large*std::max(.02f,opens)),n*large,middle),key,pressed);
    }
    void shine(render::DisplayList& list, float there) const {
        const auto point=[&](int i, float share) {
            const auto way=pose::heading(i*.2617994f)*(kLight*share);
            return feet+way+Vec3{0,.025f+rim[i%24]*share,0};
        };
        std::vector<render::Vertex> v;
        const auto put=[&](Vec3 p, float light) {
            v.push_back({p.x,p.y,p.z,255,244,224,uint8_t(128*std::clamp(light*there,0.f,1.f)+.5f)});
        };
        constexpr float at[]{0,.55f,.90f,.95f,.97f,1.02f}, light[]{.30f,.17f,.05f,.30f,.30f,0};
        for (int i=0;i<24;++i) for (int k=0;k<5;++k) {
            const Vec3 a=point(i,at[k]), b=point(i+1,at[k]), c=point(i,at[k+1]), d=point(i+1,at[k+1]);
            put(a,light[k]), put(b,light[k]), put(d,light[k+1]);
            put(a,light[k]), put(d,light[k+1]), put(c,light[k+1]);
        }
        render::DrawState state;
        state.depthTest=render::CompareOp::GreaterOrEqual;
        state.wide=true;
        state.blend=render::Material2D{}.blend;
        const render::MovingScope moving(list,which,feet);
        const auto camera=list.vertexCamera();
        list.setVertexCamera(stereo::worldCamera);
        list.add(state,render::PrimType::Triangles,v.data(),v.size());
        list.setVertexCamera(camera);
    }
};
Teacher teacher;

// The man whose head and uniform he has: always the same one
CSoldier* model() {
    for (int team:{2,1,3}) if (const auto* t=CAIManager::Get()->GetTeamFromUI(team))
        for (const auto* s:t->soldiers) if (s && s->human && s->human->head>=0 && s->human->world) return s->human;
    return nullptr;
}

// The last lesson is an exercise: there he shows what no other has shown before. (A wounded man and the support's target take a mark and a sign as
// everything does, but the first time it isn't plain that they do.)
bool shown(Prompt p) {
    using namespace xr::lesson;
    const auto* s=CSettings::Get();
    if (s->levelCRC!=CSettings::s_TrainingCRC || s->missionIndex!=4) return false;
    switch (p) {
    case Report: case Asset: case Item: case Support: case Recon: case Shoulder: case Magazine: return false;
    case Mark: case Action: return !xr::lesson::asks.first;
    default: return true;
    }
}

// Is that a place for him: the ground carries him, nothing hides him or stands about him, and he hides nobody
bool free(Vec3 eyes, float ground, Vec3& at) {
    at.y=ground;
    float y;
    if (!Teacher::ground(at,&y) || std::fabs(y-ground)>.45f) return false;
    at.y=y;
    Vec3 hit,normal;
    const auto blocked=[&](Vec3 a, Vec3 b) { return CPhysicsManager::TraceLineNoDyn(a,b,&hit,&normal,false); };
    for (float high:{.5f,1.2f,1.75f}) if (blocked(eyes,at+Vec3{0,high,0})) return false;
    const Vec3 chest=at+Vec3{0,1.1f,0};
    for (int i=0;i<4;++i) if (blocked(chest,chest+pose::heading(i*1.5707963f+.4f)*.65f)) return false;
    return !CAIManager::Get()->AnyHumanTarget([&](const CAISoldier* s) {
        if (!s || !s->human) return false;
        const Vec3 to=s->human->curPos-at;
        return std::fabs(to.y)<1.5f && level(to)<.75f;
    });
}

struct Showing {
    Prompt prompt=xr::lesson::Count, next=xr::lesson::Count;
    float there=0;        // 0 nobody, 1 he stands there
    float clock=0;        // in the movement
    float work=0;         // ... of what he does with a thing, which goes on while his thumb is up
    float waited=0;       // since something else has been asked for
    float unseen=0, resting=0;
    float aside=0;        // how far from the page he stands (page())
    float side=1;
    bool done=false, thanks=false, on=false;
    int rounds=0, arm=1;
    int learned[xr::lesson::Count]{};
    act::ArmPose arms[2], from[2];
    float mixed=1;        // from one movement into the next
    uint32_t scene=0;
};
Showing now;

// Which way he turns: from the player towards what the player has to look at, or the way that is meant
float turnOf(const Teacher& man, const Showing& n, const Shows& what, Vec3 eyes, const Vec3* meant) {
    const float back=pose::yawOf(eyes-man.feet);
    if (what.that && meant) {
        const float way=pose::yawOf(*meant-man.feet), off=pose::wrap(way-back);
        // (somewhere on the ground: his face still half to the player)
        return xr::lesson::guides[n.prompt].sign==xr::Sign::Face ? way : back+std::clamp(off,-1.45f,1.45f);
    }
    // (less than nothing: always his left side to the player)
    return back+(what.turn<0 ? what.turn : n.side*what.turn);
}

// The next moment of what he shows. `meant`: the place that it is about
void goesOn(Teacher& man, Showing& n, Vec3 eyes, const Vec3* meant, float dt) {
    n.clock+=dt;
    n.mixed=std::min(1.f,n.mixed+dt/.35f);
    act::ArmPose arms[2];
    // (what he holds he doesn't drop for the thumb)
    const auto shown=shows(n.prompt);
    const bool holds=shown.deed!=Deed::None && shown.deed!=Deed::Press, both=shown.deed==Deed::Raise || shown.deed==Deed::Shoot || shown.deed==Deed::Reload;
    auto what=n.done && !holds ? Shows{act::thumbUp(),false,.2f} : shown;
    if (n.done && holds && !both) what.arm=act::thumbUp();
    const float turn=pose::wrap(turnOf(man,n,what,eyes,meant)-man.yaw);
    man.yaw=pose::wrap(man.yaw+std::clamp(turn*(1-std::exp(-dt*6)),-dt*3.5f,dt*3.5f));
    if (!what.arm.keys.empty()) {
        // (with the arm that the player sees better)
        const Vec3 to=eyes-man.feet, ahead=pose::heading(man.yaw);
        if (n.clock<=0 || n.mixed<=dt/.35f) n.arm=what.turn>.6f && Dot(to,Vec3{ahead.z,0,-ahead.x})>0 ? 0 : 1;
        if (!n.done && n.prompt==xr::lesson::Mark && meant) {
            const Vec3 at=*meant-man.Shoulder(n.arm);
            const float out=(n.arm ? 1 : -1)*pose::wrap(man.yaw-pose::yawOf(at))/act::deg, up=std::atan2(at.y,level(at))/act::deg;
            if (man.body.alive) what.arm=act::mark(std::clamp(out,-35.f,60.f),std::clamp(up,-55.f,10.f));
        }
        if (n.done) n.arm=1;
        what.arm.then(.5f,{});
        arms[n.arm]=act::at(what.arm.keys,std::max(0.f,n.clock));
        if (what.both) arms[1-n.arm]=arms[n.arm];
    }
    // To and fro, a rest, and again; after three times he waits longer
    if (!n.done) {
        const float whole=what.deed!=Deed::None ? length(what.deed)+what.held : what.arm.length(), pause=n.rounds%3==2 ? 4 : 1.1f;
        n.work=n.clock;
        if (n.clock>whole+pause) n.clock=0, ++n.rounds;
    } else n.work+=dt;
    if (n.mixed<1) for (int i=0;i<2;++i) arms[i]=act::mix(n.from[i],arms[i],act::evenly(n.mixed));
    man.stand(arms,eyes,what,n.work,dt);
    std::copy_n(arms,2,n.arms);
}

bool find(Vec3 eyes, Vec3 look, float ground) {
    const auto& asks=xr::lesson::asks;
    const float gaze=pose::yawOf(look);
    float aim=gaze;
    if (asks.placed) if (const float to=pose::yawOf(asks.at-eyes);std::fabs(pose::wrap(to-gaze))<.9f) aim=to;
    float best=9;
    Vec3 found;
    // (to the left, a yaw grows)
    for (float far:{2.7f,2.3f,3.3f}) for (float out:{.50f,.42f,.60f}) for (float side:{1.f,-1.f}) {
        const float way=aim+side*out, off=std::fabs(pose::wrap(way-gaze));
        if (off>.72f) continue;
        const float cost=std::fabs(far-2.7f)+2*std::fabs(out-.5f)+(side<0 ? .15f : 0)+.4f*off;
        Vec3 at=eyes+pose::heading(way)*far;
        if (cost>=best || !free(eyes,ground,at)) continue;
        best=cost, found=at, now.side=side;
    }
    if (best>=9) return false;
    teacher.place(found,0);
    teacher.yaw=turnOf(teacher,now,shows(now.prompt),eyes,asks.placed ? &asks.at : nullptr);
    return true;
}
}

void dress(CSoldier& man) {
    if (&man!=model()) return;
    const auto type=rifleOf(man.weapons[0]);
    if (const auto* own=guns::of(type);own && !grip::learned(type)) grip::learn(type,guns::surface(type),own->fore,prop::corners(own->kind,guns::Magazine));
    for (int node:man.bodyLods) if (const auto* rig=avatar::fingers(man,node,glove::available)) {
        glove::prepare(man.world->Scene(),*rig,node,true);
        break;
    }
}

void forget() {
    teacher={};
    const auto learned=std::to_array(now.learned);
    now={};
    std::copy(learned.begin(),learned.end(),now.learned);
}

void update() {
    static uint32_t last=0;
    const uint32_t count=MMI::BOLTVBlankCount;
    const float dt=float(std::min(count-std::exchange(last,count),6u))/MMI::VBlankRate();
    now.on=false;
    auto& n=now;
    const auto& s=xr::displaySample;
    const auto& asks=xr::lesson::asks;
    if (n.scene!=stereo::anchor.scene) forget(), n.scene=stereo::anchor.scene;
    auto* man=s.focused && !stereo::chase ? model() : nullptr;
    if (!man || !teacher.is(*man)) return;
    n.on=true;
    const auto head=Mul(s.head,s.reference);
    const Vec3 eyes=head.Translation(), look=head.Row(2)*-1;
    // What the player is asked for. (Its words go away as soon as he makes it: then this one says that it was right.)
    const auto& own=xr::lesson::ownRifle;
    Prompt wants=xr::lesson::handsMode() && (asks.on || own.about() || fsw::DevSwitch("FSW_DEV_XR_LESSON")) ? xr::lesson::showing : xr::lesson::Count;
    // (who reads the map doesn't look at him, but for the key that is on it)
    if (xr::gpsOpen && wants!=xr::lesson::Recon) wants=xr::lesson::Count;
    if (!shows(wants).any() || shown(wants)) wants=xr::lesson::Count;
    const bool did=((asks.on && asks.did) || own.did) && n.there>0;
    if (did && !n.done && n.prompt!=xr::lesson::Count) {
        n.done=true, n.clock=0, n.mixed=0;
        ++n.learned[n.prompt];
        std::copy_n(n.arms,2,n.from);
    }
    if (wants!=n.next) n.next=wants, n.waited=0;
    n.waited+=dt;
    const float side=std::acos(std::clamp(Dot(Normalize(Vec3{look.x,0,look.z}),Normalize(Vec3{teacher.feet.x-eyes.x,0,teacher.feet.z-eyes.z})),-1.f,1.f));
    const float far=level(teacher.feet-eyes);
    n.unseen=n.there>0 && (side>.80f || far>5.5f || far<1.1f) ? n.unseen+dt : 0;

    bool stays=n.there>0 && n.prompt!=xr::lesson::Count && n.unseen<1.2f;
    if (n.done && n.clock>1.7f) stays=false;
    else if (!n.done && n.next!=n.prompt && n.waited>.4f) {
        // The next thing: from the same place, if the player sees him there. (What he has in his hands goes away with him.)
        const auto held=[](Prompt p) { const auto deed=shows(p).deed; return deed!=Deed::None && deed!=Deed::Press; };
        if (stays && n.next!=xr::lesson::Count && !held(n.prompt) && !held(n.next)) {
            n.prompt=n.next, n.clock=0, n.rounds=0, n.mixed=0;
            std::copy_n(n.arms,2,n.from);
        } else stays=false;
    }
    if (n.there<=0 && n.next!=xr::lesson::Count) {
        // Who has made it twice needs him only if he can't go on, or for where it is that is meant
        n.prompt=n.next;
        if (n.waited>(n.learned[n.prompt]>1 && !asks.wrong ? 8.f : .8f) && find(eyes,look,stereo::anchor.feet.y)) {
            stays=true;
            n.clock=-.3f, n.rounds=0, n.done=false, n.mixed=1;
        } else return;
    }
    n.there=std::clamp(n.there+(stays ? dt/.30f : -dt/.35f),0.f,1.f);
    if (n.there<=0) { n.done=false; return; }

    goesOn(teacher,n,eyes,asks.placed ? &asks.at : nullptr,dt);
}

bool there() { return glove::available && !CSettings::Get()->inShell && model(); }

bool page(render::DisplayList& list, int prompt, float x, float floor, float metre) {
    static Teacher man;
    static Showing n;
    static uint32_t last=0, scene=0;
    const uint32_t count=MMI::BOLTVBlankCount;
    const float dt=float(std::min(count-std::exchange(last,count),6u))/MMI::VBlankRate();
    auto* who=there() ? model() : nullptr;
    if (who && std::exchange(scene,who->world->Scene().Number())!=who->world->Scene().Number()) man.model=nullptr, n.there=0;  // (another level)
    if (!who || prompt<0 || prompt>=xr::lesson::Count || !shows(Prompt(prompt)).any() || !man.is(*who)) {
        n.there=0;
        return false;
    }
    // Far from the level's things: only its lights are used
    constexpr float far=6, high=1.25f;
    const Vec3 eyes{0,high,far};
    // (what he holds before him, the GPS or the rifle, would be behind the page)
    const auto deed=shows(Prompt(prompt)).deed;
    const bool map=deed==Deed::Map || deed==Deed::Recon, rifle=deed==Deed::Raise || deed==Deed::Shoot || deed==Deed::Reload;
    n.aside+=((map ? .07f : rifle ? .09f : 0)-n.aside)*(n.there<=0 ? 1 : 1-std::exp(-dt*6));
    x+=n.aside;
    if (n.there<=0 || !man.body.alive) {
        man.inLevel=false;
        man.place({},0);
        std::fill(std::begin(man.rim),std::end(man.rim),0.f);
        n.prompt=Prompt(prompt), n.there=1, n.clock=-.3f, n.rounds=0, n.mixed=1;
        man.yaw=turnOf(man,n,shows(n.prompt),eyes,nullptr);
    } else if (n.prompt!=prompt) {
        n.prompt=Prompt(prompt), n.clock=0, n.rounds=0, n.mixed=0;
        std::copy_n(n.arms,2,n.from);
    }
    goesOn(man,n,eyes,nullptr,dt);

    auto& sc=man.Scene();
    if (sc.lightingSets.empty()) return true;
    // A camera before him, whose picture is moved to the page's side: he isn't seen from the side himself
    ZeroCamera camera;
    const float half=320*1.07f/(480*metre*far);  // the tangent of half its width
    camera.local=xr::frame({0,0,-1},{0,1,0},{1,0,0},eyes);
    camera.fov=2*std::atan(half);
    camera.nearZ=far-1.2f;
    auto view=camera.View(far+3);
    view.halfW=319.99f, view.halfH=239.99f, view.farZ=far+3;
    view.zoomX=view.zoomY=1.07f;
    view.proj.m[0][0]=2*(x-.5f)*half;
    view.proj.m[0][1]=-1.5f*(floor-high*metre-.5f)*half;
    const auto was=sc.Camera();
    const auto fog=sc.fog;
    sc.fog={};
    sc.SetCamera(view);
    const auto number=sc.ListCamera(list);
    const auto first=list.draws().size();
    man.lit(list,1,eyes,false,number);
    man.display(list,eyes,-1);
    list.flatten(first,number);
    sc.fog=fog;
    sc.SetCamera(was);
    return true;
}

void draw(render::DisplayList& list) {
    if (!now.on || now.there<=0 || !teacher.body.alive) return;
    auto& sc=teacher.Scene();
    if (sc.lightingSets.empty()) return;
    static const int looks=[] { const char* s=fsw::DevSwitch("FSW_DEV_XR_INSTRUCTOR"); return s ? std::atoi(s) : 1; }();
    const float there=act::evenly(now.there);
    teacher.shine(list,there);
    // (towards the middle of the picture)
    teacher.display(list,TransformPoint(xr::displaySample.head.Translation(),xr::displaySample.reference),now.side);
    if (looks==0) return teacher.draw(list,there,0xffffff,int(sc.LightingOf(teacher.model->node)));
    teacher.lit(list,there,TransformPoint(xr::displaySample.head.Translation(),xr::displaySample.reference),looks!=1);
}
}
