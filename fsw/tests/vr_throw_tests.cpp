// A grenade that a hand in a headset throws: over low and high cover, at a corner, through a window and past a man, the line, the mark, the game's arc and the
// grenade itself end at one place. Or nothing is marked, and he is told why. The same by a controller's trigger. And the pad's arc is the original's, bit by bit.
#include "game/ai.h"
#include "game/camera.h"
#include "game/level_data.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/projectile.h"
#include "game/target_cursor.h"
#include "interface/crc.h"
#include "platform/xr_orders.h"
#include "platform/xr_pointer.h"
#include "runtime/vr_throw.h"
#include "scene/anim.h"
#include "scene/det_math.h"
#include <cstdio>
#include <cstring>
#include <tuple>
#include <vector>

using namespace fsw;
using namespace fsw::xr;
using scene::Vec3;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%s, %d: %s\n",where,__LINE__,#c); return 1; } } while (0)

namespace {
const char* where="";
float flat(Vec3 a, Vec3 b) { return std::hypot(a.x-b.x,a.z-b.z); }

// The ground and what stands on it
struct Level {
    game::LevelCollision mesh;
    void quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        const auto first=uint16_t(mesh.vertices.size());
        for (Vec3 v:{a,b,c,d}) mesh.vertices.push_back(v);
        for (auto t:{game::LevelCollision::Triangle{{first,uint16_t(first+1),uint16_t(first+2)},0},{{first,uint16_t(first+2),uint16_t(first+3)},0}}) mesh.triangles.push_back(t);
    }
    void box(Vec3 l, Vec3 h) {
        quad({l.x,l.y,l.z},{h.x,l.y,l.z},{h.x,h.y,l.z},{l.x,h.y,l.z});
        quad({l.x,l.y,h.z},{h.x,l.y,h.z},{h.x,h.y,h.z},{l.x,h.y,h.z});
        quad({l.x,l.y,l.z},{l.x,l.y,h.z},{l.x,h.y,h.z},{l.x,h.y,l.z});
        quad({h.x,l.y,l.z},{h.x,l.y,h.z},{h.x,h.y,h.z},{h.x,h.y,l.z});
        quad({l.x,h.y,l.z},{h.x,h.y,l.z},{h.x,h.y,h.z},{l.x,h.y,h.z});
    }
    void stand() { game::CHavokManager::Get()->Setup(mesh); }
    Level() { quad({-60,0,-60},{60,0,-60},{60,0,60},{-60,0,60}); }
};

// A man as far as a throw knows him: where he stands, his neck, from where his hand lets go in each of the four movements, and what a round hits
struct Man {
    game::CSoldier soldier;
    game::CAISoldier* ai=nullptr;
    int feet, neck, head;
    Man(game::ZeroWorld& world, const game::SoldierTables& tables, int side) {
        soldier.world=&world, soldier.tables=&tables;
        soldier.node=world.NewObject();
        const int wrist=world.NewObject(CalcStrCRC("sld1_ct_rt_wrist_eff"));
        world.Attach(wrist,soldier.node);
        soldier.bones={soldier.node,wrist};
        feet=world.NewObject(), neck=world.NewObject(), head=world.NewObject();
        soldier.effectors[0]=neck;
        soldier.collBones[0]={feet,head,.3f,0};
        soldier.collBones[1]={feet,head,.18f,0};
        ai=game::CAIManager::Get()->NewSoldier(1,&soldier,0,side);
        soldier.aiSoldier=ai;
        to({0,-50,0});
    }
    void to(Vec3 at) {
        soldier.curPos=at, soldier.lodPos=at+Vec3{0,1,0};
        const auto set=[&](int node, float up) { soldier.world->SetLocal(node,scene::PoseMatrix({0,0,0,1},at+Vec3{0,up,0})); };
        set(feet,.1f), set(neck,1.2f), set(head,1.7f);
    }
};
// (metres to his left, up and ahead: high, low, round the left and round the right corner)
constexpr Vec3 kHands[]={{-.22f,1.72f,.38f},{-.20f,.72f,.55f},{.55f,1.35f,.32f},{-.62f,1.32f,.35f}};
struct Moves {
    scene::Animation anims[4];
    game::SoldierTables tables{};
    Moves() {
        for (int i=0;i<4;++i) {
            auto& a=anims[i];
            a.duration=1;
            for (Vec3 p:{Vec3{},kHands[i]}) {
                scene::AnimTrack t;
                t.scale=4;
                for (int key=0;key<2;++key) {
                    t.rot.insert(t.rot.end(),{0,0,0,32767});
                    t.pos.insert(t.pos.end(),{int16_t(p.x/4*32767),int16_t(p.y/4*32767),int16_t(p.z/4*32767)});
                }
                a.tracks.push_back(t);
            }
            a.events.push_back({.5f,CalcStrCRC("Grenade_Toss"),0});
            tables.triggers[game::IDLE_KNL][4+i]={&a,0};
        }
    }
};

bool trace(Vec3 a, Vec3 b, Vec3* at) {
    Vec3 q;
    const bool any=game::CPhysicsManager::TraceLine(a,b,&q,nullptr,false,false);
    if (any) *at=q;
    return any;
}
// The grenade of this throw, to where it first meets something, or to where it goes off after its five seconds
Vec3 thrown(const game::CGrenadeCursor& arc, const game::CAISoldier& man, bool rolls=false) {
    const auto& level=*game::CHavokManager::Get();
    game::CProjectile round(arc.item,arc.points[1],arc.velocity);
    round.owner=&man;
    float time=0;
    for (;time<5 && round.body.motion.empty();time+=1.f/60) {
        const Vec3 speed=round.velocity;
        round.Update(1.f/60,level);
        // (a man: it goes on with nine tenths of its speed)
        if (!rolls && length(round.velocity)<length(speed)*.95f) return round.position;
    }
    if (!rolls || round.body.motion.empty()) return round.position;
    for (;time<5;time+=level.FixedStep()) round.body.Step(level,level.FixedStep());
    return round.body.motion.front().world.Translation();
}

struct Case {
    const char* name;
    const game::CAISoldier* man;
    int item=1;
    bool guided=false;         // at a man
    bool lob=true;
    int good=0, blocked=0, close=0, cut=0, none=0;
    std::vector<Vec3> marks;
};
// The hand shows `place`, or what its line meets on the way there: marked, thrown and looked where it comes down
int shows(Case& c, Vec3 place, bool controller) {
    const Vec3 feet=c.man->GetFeetPos(), eyes=feet+Vec3{0,1.65f,0};
    const Vec3 ahead=Normalize(Vec3{place.x-eyes.x,0,place.z-eyes.z}), from=eyes+ahead*.45f+Vec3{-ahead.z,0,ahead.x}*.2f-Vec3{0,.3f,0};
    const Vec3 way=Normalize(place-from);
    auto met=ground(from,way,feet.y,50,trace,&eyes,c.lob ? tooClose : 0);
    if (!met.found) { ++c.none; return 0; }
    if (c.guided) met.spot=place;  // (a man holds the line)
    game::CGrenadeCursor cursor;
    cursor.Open(*c.man,c.item);
    Pointing hand;
    Pointing::In in;
    Pointing::Out out;
    Flight f;
    int told=0, marked=0, given=0;
    Vec3 mark;
    // For .7 s at rest, then the pinch or the trigger, and open again
    for (int tick=0;tick<120;++tick) {
        in.time=tick/60., in.seen=in.finger=in.found=true, in.bare=!controller, in.marks=!controller;
        in.press=tick>=42 && tick<50;
        in.gap=in.press ? .1f : 1;
        in.wrist={.2f,-.3f,-.4f}, in.way=way, in.spot=met.spot;
        in.field.kind=given ? Field::Closed : Field::Throw, in.field.accepts=in.field.waits=in.field.keeps=!given;
        in.why=nullptr;
        if (!(in.feet=flat(met.spot,eyes)<tooClose)) {
            f=flight(cursor,*c.man,met.spot,c.guided,eyes);
            in.why=f.why;
            if (!f.why) in.spot=f.end;
        } else in.why=closeBy;
        out=hand.tick(in);
        if (out.place && !given) {
            // The game's own arc goes there each tick, the throw is what it shows
            cursor.PointAt(*c.man,out.at);
            cursor.Update(*c.man,1.f/60);
        }
        if (out.refused) {
            ++told;
            CHECK(out.why && out.why==in.why);
        }
        if (out.marked) ++marked, mark=out.there;
        if (out.ordered) ++given, mark=out.at;
    }
    if (in.why) {
        // Nothing is marked, and he is told why
        CHECK(told==1 && !marked && !given);
        CHECK(in.why==closeBy || in.why==blocked);
        ++(in.why==closeBy ? c.close : c.blocked);
        return 0;
    }
    CHECK(!told && marked==(controller ? 0 : 1) && given==(controller ? 1 : 0));
    ++c.good, c.cut+=f.cut;
    // The line ends at the mark ...
    CHECK(length(mark-f.end)<.001f && (f.cut || length(mark-met.spot)<=(c.guided ? blast : play(met.spot,false,eyes))));
    CHECK(!f.cut || length(Cross(Normalize(Vec3{mark.x-eyes.x,0,mark.z-eyes.z}),Normalize(Vec3{met.spot.x-eyes.x,0,met.spot.z-eyes.z})))<.05f);
    CHECK(flat(mark,eyes)>=tooClose);
    // ... so does the arc that is thrown to it, and the grenade
    game::CGrenadeCursor arc;
    arc.Open(*c.man,c.item);
    for (int i=0;i<3;++i) arc.PointAt(*c.man,mark), arc.Update(*c.man,1.f/60);
    CHECK(length(arc.points[arc.count-1]-mark)<.35f || c.guided);
    const Vec3 down=thrown(arc,*c.man);
    if (c.guided ? flat(down,mark)>.6f : length(down-mark)>.35f) std::fprintf(stderr,"mark %.2f %.2f %.2f, down at %.2f %.2f %.2f\n",mark.x,mark.y,mark.z,down.x,down.y,down.z);
    CHECK(c.guided ? flat(down,mark)<=.6f : length(down-mark)<=.35f);
    // Nobody hears "too far" of a man whom a frag gets all the same
    if (c.guided && !f.cut && c.item==1) CHECK(flat(thrown(arc,*c.man,true),met.spot)<blast);
    c.marks.push_back(mark);
    return 0;
}

int throws(bool print) {
    game::ZeroWorld world;
    Moves moves;
    Man man(world,moves.tables,0), other(world,moves.tables,0), enemy(world,moves.tables,1);
    man.to({});
    const auto fan=[&](Case& c, std::initializer_list<float> metres, std::initializer_list<float> degrees) {
        where=c.name;
        for (int item:{1,2}) for (bool controller:{false,true}) for (float m:metres) for (float d:degrees) {
            c.item=item;
            if (shows(c,{m*std::sin(d*.01745f),0,-m*std::cos(d*.01745f)},controller)) { std::fprintf(stderr,"(%s, %g m, %g degrees, %s)\n",item==1 ? "frag" : "smoke",m,d,controller ? "controller" : "hand"); return 1; }
        }
        if (print) std::printf("%-26s marked %3d (%d at the farthest), in the way %3d, too close %3d, no line %d\n",c.name,c.good,c.cut,c.blocked,c.close,c.none);
        return 0;
    };
    const std::initializer_list<float> metres{4.6f,6,8,10,12,14,16.5f}, turns{-25,-12,0,9,20};
    {
        Level l; l.stand();
        Case c{"open ground",man.ai};
        if (fan(c,metres,turns)) return 1;
        CHECK(c.good==140 && !c.blocked);
        // Before his feet, and farther than any arm throws: the farthest place on the way there
        Case near{"at his feet",man.ai}, far{"too far",man.ai};
        if (fan(near,{1,2.5f,3.8f},turns) || fan(far,{400},{-12,0,9})) return 1;
        CHECK(near.close==60 && far.good==12 && far.cut==12);
        for (Vec3 at:far.marks) CHECK(length(at)>17 && length(at)<30);
    }
    {
        // Kneeling height, right before him: the low throw would end at it, so the near places get a high one
        Level l; l.box({-5,0,-.9f},{5,1.1f,-.6f}); l.stand();
        Case c{"low cover",man.ai};
        if (fan(c,metres,turns)) return 1;
        CHECK(c.good==140 && !c.blocked);
    }
    {
        // Two metres off the hand's line stops at it, but no throw does
        Level l; l.box({-9,0,-2.4f},{9,1.3f,-2.1f}); l.stand();
        Case c{"low cover, two metres",man.ai}, bare{"... by the bare line",man.ai};
        if (fan(c,{6,8,10,12,14,16.5f},turns)) return 1;
        CHECK(c.good==120 && !c.blocked);
        bare.lob=false;
        if (fan(bare,{6,8},turns)) return 1;
        CHECK(!bare.good && bare.close==40);
    }
    {
        Level l; l.box({-5,0,-.9f},{5,2.7f,-.6f}); l.stand();
        Case c{"high cover",man.ai};
        if (fan(c,metres,turns)) return 1;
        CHECK(!c.good && c.blocked==140);
    }
    {
        // Three metres off there is room for the long throws to go over it
        Level l; l.box({-9,0,-3.4f},{9,2.5f,-3.1f}); l.stand();
        Case c{"high cover, three metres",man.ai};
        if (fan(c,metres,turns)) return 1;
        CHECK(c.good>40 && c.blocked>40 && c.good+c.blocked==140);
        for (Vec3 at:c.marks) CHECK(at.z<-3.4f);
    }
    for (int side:{-1,1}) {
        // The corner's wall covers one half of what is before him
        Level l; l.box({side<0 ? -6.f : .45f,0,-1.1f},{side<0 ? -.45f : 6.f,3,-.8f}); l.stand();
        Case open{side<0 ? "a corner, wall on his left" : "a corner, wall on his right",man.ai}, shut{"... towards the wall",man.ai};
        if (side<0 ? fan(open,metres,{2,9,20}) || fan(shut,metres,{-50,-35}) : fan(open,metres,{-2,-9,-20}) || fan(shut,metres,{50,35})) return 1;
        CHECK(open.good>75 && open.good+open.blocked==84);
        CHECK(!shut.good && shut.blocked==56);
    }
    {
        // The low throws go through a window, its upper edge stops the high ones. Through one that is open so far up go both (but not a grenade that would touch the sill).
        Level l; l.box({-5,0,-1.6f},{5,1,-1.4f}); l.box({-5,2.1f,-1.6f},{5,3,-1.4f}); l.box({-5,1,-1.6f},{-.8f,2.1f,-1.4f}); l.box({.8f,1,-1.6f},{5,2.1f,-1.4f}); l.stand();
        Case c{"a window",man.ai};
        if (fan(c,metres,{-8,0,8})) return 1;
        CHECK(c.good>10 && c.blocked>30 && c.good+c.blocked==84);
        Level high; high.box({-5,0,-1.6f},{5,1,-1.4f}); high.box({-5,1,-1.6f},{-.9f,3.4f,-1.4f}); high.box({.9f,1,-1.6f},{5,3.4f,-1.4f}); high.stand();
        Case o{"a high window",man.ai};
        if (fan(o,metres,{-8,0,8})) return 1;
        CHECK(o.good>=72 && o.good+o.blocked==84);
    }
    {
        // His own man, nine metres off: he stops what comes down on him, not what flies over him. So does nobody within the first eight.
        Level l; l.stand();
        other.to({0,0,-9});
        Case c{"his own man in the way",man.ai}, over{"... far behind that man",man.ai}, past{"a man near to him",man.ai};
        if (fan(c,{9.7f,10.2f},{0}) || fan(over,{14,16},{0})) return 1;
        CHECK(!c.good && c.blocked==8 && over.good==8);
        other.to({0,0,-5});
        if (fan(past,{5.6f,6.2f},{0})) return 1;
        CHECK(past.good==8);
        // An enemy there gets it at his feet
        other.to({0,-50,0}), enemy.to({0,0,-9});
        Case at{"an enemy",man.ai,1,true}, behind{"... behind the reach",man.ai,1,true}, off{"... far behind it",man.ai,1,true};
        if (fan(at,{9},{0})) return 1;
        CHECK(at.good==4);
        // MOUT 3's last target stands 20.5 m from his eyes: the farthest throw gets it, so that place is marked without a word. Of a man farther off he hears that it is too far.
        enemy.to({0,0,-20.5f});
        if (fan(behind,{20.5f},{-1,0,1})) return 1;
        CHECK(behind.good==12 && !behind.cut);
        enemy.to({0,0,-34});
        if (fan(off,{34},{-1,0,1})) return 1;
        CHECK(off.good==12 && off.cut==12);
        enemy.to({0,-50,0});
    }
    {
        // MOUT 3's range: three targets with a wall some metres behind them. Where the grenade comes down it bounces on for up to four metres. Whatever the hand shows
        // about them, their feet or the wall over their heads: when he reads that it is for one, it goes off near enough to fell that one.
        where="the range";
        Level l; l.box({-20,0,-18.6f},{20,4,-18}); l.stand();
        const std::vector<Vec3> targets{{-9.5f,0,-11.2f},{-1.4f,0,-15.2f},{7.2f,0,-11.6f}};
        const Vec3 eyes{0,1.65f,0};
        int felled=0, beside=0, passed=0;
        float farthest=0;
        for (float yaw=-52;yaw<=44;yaw+=1.5f) for (float down=16;down>=-6;down-=1) {
            const float t=down*.01745f;
            const Vec3 ahead{std::sin(yaw*.01745f),0,-std::cos(yaw*.01745f)}, from=eyes+ahead*.45f+Vec3{-ahead.z,0,ahead.x}*.2f-Vec3{0,.3f,0}, way=ahead*std::cos(t)-Vec3{0,std::sin(t),0};
            const auto met=ground(from,way,0,50,trace,&eyes,tooClose);
            game::CGrenadeCursor cursor;
            cursor.Open(*man.ai,1);
            auto at=aimsAt(targets,from,way,met.found ? std::optional(met.spot) : std::nullopt,std::nullopt);
            if (!at && met.found && flat(met.spot,eyes)>=tooClose)
                if (const auto f=flight(cursor,*man.ai,met.spot,false,eyes); !f.why) at=aimsAt(targets,from,way,f.end,std::nullopt);
            if (!at) { ++beside; continue; }
            const auto f=flight(cursor,*man.ai,*at,true,eyes);
            CHECK(!f.why && !f.cut);
            for (int i=0;i<3;++i) cursor.PointAt(*man.ai,f.end), cursor.Update(*man.ai,1.f/60);
            const float off=flat(thrown(cursor,*man.ai,true),*at);
            farthest=std::max(farthest,off), passed+=met.found && flat(met.spot,*at)>2.6f, ++felled;
            if (off>=blast) std::fprintf(stderr,"%g, %g degrees: goes off %.2f m from the target at %.1f %.1f\n",yaw,down,off,at->x,at->z);
            CHECK(off<blast);
        }
        CHECK(felled>250 && passed>60 && beside>250);
        if (print) std::printf("%-26s of %d directions %d are for a target (%d would have come down more than 2.6 m beside it), goes off at most %.2f m from it\n",where,felled+beside,felled,passed,farthest);
    }
    return 0;
}

// The launcher's round, by FIRE: straight to what the line shows, or he is told why not
int launches(bool print) {
    game::ZeroWorld world;
    Moves moves;
    Man man(world,moves.tables,0), other(world,moves.tables,0), enemy(world,moves.tables,1);
    man.to({});
    const Vec3 eyes{0,1.65f,0};
    int good=0, stopped=0, close=0;
    const auto fan=[&](const char* name, std::initializer_list<float> metres, std::initializer_list<float> degrees) {
        where=name, good=stopped=close=0;
        for (float m:metres) for (float d:degrees) {
            const Vec3 ahead{std::sin(d*.01745f),0,-std::cos(d*.01745f)}, from=eyes+ahead*.45f+Vec3{-ahead.z,0,ahead.x}*.2f-Vec3{0,.3f,0}, way=Normalize(ahead*m-from);
            Vec3 place=from+way*50;
            trace(from,place,&place);
            game::CTargetCursor cursor;
            cursor.eye=cursor.box.pos={0,1.9f,0};
            const auto f=flight(cursor,*man.ai,place,false,eyes);
            if (f.why) { CHECK(f.why==blocked || f.why==closeBy); ++(f.why==blocked ? stopped : close); continue; }
            ++good;
            const Vec3 muzzle{.1f,1.45f,-.7f};
            game::CProjectile round(4,muzzle,Normalize(f.end-muzzle)*30,nullptr,-1,f.end);
            round.owner=man.ai;
            for (int i=0;i<590 && round.Update(1.f/60,*game::CHavokManager::Get());++i) ;
            // (the order wants a point a tenth of a metre over the ground: past that it goes on to the ground itself)
            const float far=length(round.position-f.end), beyond=.35f+.075f*length(f.end-muzzle);
            if (far>beyond) std::fprintf(stderr,"%g m, %g degrees: mark %.2f %.2f %.2f, ends at %.2f %.2f %.2f\n",m,d,f.end.x,f.end.y,f.end.z,round.position.x,round.position.y,round.position.z);
            CHECK(far<=beyond);
        }
        if (print) std::printf("launcher: %-26s marked %3d, in the way %3d, too close %3d\n",name,good,stopped,close);
        return 0;
    };
    const std::initializer_list<float> metres{6,9,14,20,30}, turns{-20,-8,0,7,20};
    { Level l; l.stand(); if (fan("open ground",metres,turns)) return 1; CHECK(good==25); }
    { Level l; l.box({-5,0,-.9f},{5,1.1f,-.6f}); l.stand(); if (fan("low cover",metres,turns)) return 1; CHECK(good==25); }
    { Level l; l.box({-5,0,-.9f},{5,2.7f,-.6f}); l.stand(); if (fan("high cover",metres,turns)) return 1; CHECK(!good && stopped+close==25); }
    { Level l; l.box({-9,0,-6.4f},{9,2.7f,-6}); l.stand(); if (fan("a wall, six metres",{9,14,20},turns)) return 1; CHECK(good==15); }
    { Level l; l.box({-6,0,-1.1f},{-.45f,3,-.8f}); l.stand();
      if (fan("a corner",metres,{2,9,20})) return 1; CHECK(good==15);
      if (fan("... towards the wall",metres,{-50,-35})) return 1; CHECK(!good && stopped+close==10); }
    { Level l; l.box({-5,0,-1.6f},{5,1,-1.4f}); l.box({-5,2.1f,-1.6f},{5,3,-1.4f}); l.box({-5,1,-1.6f},{-.8f,2.1f,-1.4f}); l.box({.8f,1,-1.6f},{5,2.1f,-1.4f}); l.stand();
      if (fan("a window",metres,{-8,0,8})) return 1; CHECK(good==15); }
    // A lesson's target whose middle is hidden a few metres before it: over that, or under, and only where neither gets there he hears of it
    for (const auto [low,high,fine]:{std::tuple{0.f,1.2f,true},{1.f,3.f,true},{0.f,3.f,false}}) {
        where="a lesson's target";
        Level l; l.box({-5,low,-16.3f},{5,high,-16}); l.box({-.3f,0,-20.1f},{.3f,1.8f,-20}); l.stand();
        game::CTargetCursor cursor;
        cursor.eye=cursor.box.pos={0,1.9f,0};
        const Vec3 middle{0,.9f,-20};
        const auto bare=flight(cursor,*man.ai,middle,false,eyes), meant=flight(cursor,*man.ai,middle,true,eyes);
        CHECK(bare.why==blocked && (fine ? !meant.why : meant.why==blocked));
        if (fine) CHECK(length(meant.end-middle)<.8f);
    }
    { Level l; l.stand(); other.to({0,0,-9});
      if (fan("his own man in the way",{10.5f,12},{0})) return 1; CHECK(stopped==2);
      other.to({0,-50,0}), enemy.to({0,0,-9});
      if (fan("an enemy",{10.5f,12},{0})) return 1; CHECK(good==2);
      enemy.to({0,-50,0}); }
    return 0;
}

// Nothing of that is the pad's: its arc is made of the original's steps, also when a headset had the grenade before.
int pad() {
    where="the pad's arc";
    game::ZeroWorld world;
    Moves moves;
    Man man(world,moves.tables,0);
    man.to({1.5f,0,2});
    Level l; l.box({-5,0,-9},{5,2,-8.6f}); l.stand();
    for (int item:{1,2}) for (float power:{0.f,.2f,.45f,.7f,.9f,1.f}) for (float yaw:{-1.57f,-1.2f,.4f,2.9f}) for (bool after:{false,true}) {
        game::CGrenadeCursor c;
        c.Open(*man.ai,item);
        if (after) {
            c.PointAt(*man.ai,{2,0,-6}), c.Update(*man.ai,.02f);
            CHECK(c.meant);
            c.Open(*man.ai,item);
        }
        CHECK(!c.meant);
        c.power=power, c.yaw=yaw;
        c.Update(*man.ai,.02f);
        CHECK(c.count>3);
        const Vec3 dir{scene::det::Cos(yaw),0,scene::det::Sin(yaw)}, side{-dir.z,0,dir.x};
        const float angle=(item==2 ? 10+power*35 : 35+power*10)*0.01745329252f;
        Vec3 speed=scene::Normalize(Vec3{dir.x,scene::det::Sin(angle),dir.z})*(item==2 ? 2+power*7 : 3+power*4);
        Vec3 at=man.ai->GetFeetPos()+dir*c.offset.z+Vec3{0,c.offset.y,0}-side*c.offset.x;
        std::vector<Vec3> steps{at};
        for (bool stops=false;!stops && steps.size()<200;) {
            Vec3 next=at+speed*.2f, hit;
            stops=game::CPhysicsManager::TraceLine(at,next,&hit,nullptr,false,false);
            if (stops) next=hit;
            if (stops && std::hypot(hit.x-at.x,hit.y-at.y,hit.z-at.z)<.1f) steps.pop_back();  // (what is so near takes the last point's place)
            steps.push_back(next);
            at=next, speed.y-=9.82f*.3f*.2f;
        }
        CHECK(c.count==steps.size()+1 && !std::memcmp(&c.points[1],steps.data(),steps.size()*sizeof at));
    }
    return 0;
}
// A weak throw leaves low. Where that ends at the hand, behind a wall or within 10 cm of one, it is thrown high instead (CalcPath's
// path of less than three points); a wall farther on stops it as ever.
int padAtAWall() {
    where="the pad's low toss at a wall";
    game::ZeroWorld world;
    Moves moves;
    Man man(world,moves.tables,0);
    for (float height:{1.1f,4.f}) for (float ahead:{.45f,.5f,.6f,.63f,.7f,1.f}) {
        Level l; l.box({-5,0,-ahead-.2f},{5,height,-ahead}); l.stand();
        man.to({0,0,0});
        game::CGrenadeCursor c;
        c.Open(*man.ai,1);
        c.power=.1f, c.yaw=-1.5707963f;
        c.Update(*man.ai,.02f);
        const bool atTheHand=ahead<.65f;
        CHECK(c.highToss==atTheHand);
        if (!atTheHand) CHECK(c.count==3 && std::fabs(c.points[2].z+ahead)<.01f);
        else if (height>2) CHECK(c.points[c.count-1].z>-ahead-.01f);
        else CHECK(c.count>3 && c.points[c.count-1].z<-ahead-.2f);
    }
    return 0;
}
// The step to the hand reaches a metre and more behind the man. Neither the ground there nor a wall behind him stops a throw.
int padAndWhatIsBehind() {
    where="the pad's arc and what is behind him";
    game::ZeroWorld world;
    Moves moves;
    Man man(world,moves.tables,0);
    man.to({});
    for (float rise:{0.f,.3f,.6f,.9f,4.f}) {
        Level l; l.box({-5,-1,.35f},{5,rise,30}); l.stand();
        for (int item:{1,2}) for (float power=0;power<=1;power+=.05f) {
            game::CGrenadeCursor c;
            c.Open(*man.ai,item);
            c.power=power, c.yaw=-1.5707963f;
            c.Update(*man.ai,.02f);
            CHECK(c.count>4 && c.points[c.count-1].z<-2);
        }
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    const bool print=argc>1 && !std::strcmp(argv[1],"numbers");
    return throws(print) || launches(print) || pad() || padAtAWall() || padAndWhatIsBehind();
}
