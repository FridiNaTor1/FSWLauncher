// Orders by a pointing hand (platform/xr_pointer.h): played hands with tremor, tracking noise, losses and wrong shapes
// against a small model of what the game has open. "numbers" prints the measured values.
#include "platform/xr_orders.h"
#include "platform/xr_ray.h"
#include "platform/point_input.h"
#include "xr_poses.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)
using namespace fsw::xr;

namespace {
constexpr float floorY=-1.55f;  // under the eyes
// A level that is nothing but ground
bool plain(Vec3 a, Vec3 b, Vec3* at) {
    if (a.y<floorY || b.y>=floorY) return false;
    *at=a+(b-a)*((a.y-floorY)/(a.y-b.y));
    return true;
}
std::mt19937 rng(1);
// (not the library's distributions: each compiler's draw other numbers, and every one of thousands of noisy hands has to hold)
float any(float a, float b) { return a+(b-a)*float(rng()>>8)*0x1p-24f; }
float noise(float s) { float sum=-6; for (int i=0;i<12;++i) sum+=any(0,1); return s*sum; }

Mat4 turned(float yaw, float pitch, Vec3 at) {
    return Mul(fsw::scene::PoseMatrix({std::sin(pitch/2),0,0,std::cos(pitch/2)},{}),
               fsw::scene::PoseMatrix({0,std::sin(yaw/2),0,std::cos(yaw/2)},at));
}

// The player's hand: 0 pointing .. 1 pinching, or another recorded shape (xr_poses.h)
struct Player {
    float yaw=0, pitch=0, close=0;
    int shape=4;
    Vec3 wrist{.17f,-.32f,-.32f};
    bool seen=true;
    float rough=1;  // of the tremor and the tracking noise
    Vec3 slow[26]{};
    float driftX=0, driftY=0, phase=0;
    float t=0;
    Joints joints(float dt) {
        t+=dt;
        Joints j;
        const auto& p=poses[shape];
        // slow wander, tremor at 9 Hz (.12 degrees); a pinch turns the hand by up to three degrees
        driftX+=(noise(.012f)-driftX)*std::min(1.f,dt*3), driftY+=(noise(.012f)-driftY)*std::min(1.f,dt*3);
        const float shake=.0021f*std::sin(56.5f*t+phase);
        constexpr float held[]={-.5f,-1.4f,-1.4f,-.5f,-.75f,-1.4f};  // the recorded hands were held up: forward
        const Mat4 frame=turned(yaw+(driftX+shake)*rough+.02f*close,held[shape]+pitch+(driftY+shake)*rough-.05f*close,{});
        // the forearm goes with the hand, from the chest; its wander too, the tremor is the wrist's
        const Vec3 chest{.14f,-.35f,.05f};
        const Vec3 at=chest+TransformVector(wrist-chest,turned(yaw+driftX*rough,pitch+driftY*rough,{}));
        for (int k=0;k<26;++k) {
            Vec3 v=p[k]-p[1];
            if (shape==4 && close>0) {
                // index finger and thumb meet half way
                const Vec3 meet=p[7]-p[1]+Vec3{-.020f,-.022f,-.045f};
                const auto bend=[&](int root, int tip, float side) {
                    if (k<=root || k>tip) return;
                    const float along=float(k-root)/float(tip-root);
                    const Vec3 base=p[root]-p[1], to=base+(meet+Vec3{side,0,0}-base)*along+Vec3{0,.018f*std::sin(3.14159f*along)*(root==7),0};
                    v=v*(1-close)+to*close;
                };
                bend(7,10,.004f);
                bend(2,5,-.004f);
            }
            slow[k]=slow[k]*.9f+Vec3{noise(.00025f),noise(.00025f),noise(.00025f)}*rough;
            j.p[k]=at+TransformVector(v,frame)+slow[k]+Vec3{noise(.0004f),noise(.0004f),noise(.0004f)}*rough;
            j.tracked[k]=true;
        }
        return j;
    }
};

// What is open in the game, by its own rules (fsw/game/hud_cmd.cpp), and the orders that it got.
struct Game {
    Field::Kind kind=Field::Closed;
    Vec3 cursor;
    bool legal=true, far=true, orient=false, bound=false, down=false, support=false;
    uint16_t was=0;
    float held=0, back=0;
    int moves=0, bounds=0, fires=0, suppress=0, turns=0, wrong=0, halts=0, covers=0, faces=0, facings=0, strikes=0, throws=0;
    Vec3 ordered, facing;
    // A lesson: the buttons that it has locked, and where alone it takes the fire sector
    bool noCircle=false, noSquare=false;
    int locked=0;  // (pressed where it takes none)
    const Vec3* wants=nullptr;
    bool alone=false;  // the view of one man
    bool byHold=false; // the target button is locked, but not held: that goes to the grenades, and from there back
    float square=0;
    bool refuses() const { return kind==Field::Aim && wants && length(cursor-*wants)>1; }
    Field field(Vec3 at) const {
        Field f;
        f.kind=kind;
        f.opens=kind==Field::Closed;
        f.accepts=kind==Field::Aim || legal;
        f.rests=support && kind==Field::Ground;
        f.waits=kind==Field::Throw;
        f.bounds=kind==Field::Aim || (far && !support);
        f.turns=kind==Field::Ground && !support;
        f.turning=orient;
        f.aimed=kind==Field::Aim && length(at-cursor)<.5f;
        f.stays=noCircle, f.closes=!noCircle ? kCircle : !noSquare ? kSquare : 0;
        if (!f.closes && byHold && kind==Field::Throw) f.closes=kSquare, f.held=true;
        f.locked=refuses();
        f.leaves=alone && f.opens;
        return f;
    }
    void tick(uint16_t buttons, const Pointing::Out& out, float dt) {
        const float had=square;
        square=buttons&kSquare ? square+dt : 0;
        if (byHold && had<.5f && square>=.5f) {
            if (kind==Field::Throw) close();
            else kind=Field::Throw, orient=bound=support=false;
        }
        if (noCircle) buttons&=~kCircle;
        if (noSquare) buttons&=~kSquare;
        const auto pressed=uint16_t(buttons&~was), released=uint16_t(was&~buttons);
        if (out.place && !down) {
            if (orient) facing=out.at-cursor, ++facings;
            else cursor=out.at;
        }
        if (pressed&kCross && refuses()) ++locked, buttons&=~kCross;
        else if (pressed&kCross) down=true, held=0;
        if (buttons&kCross) {
            const float before=held;
            held+=dt;
            if (before<.5f && held>=.5f) {
                if (kind==Field::Ground && far) kind=Field::Aim, bound=true, orient=false;
                else if (kind==Field::Ground) ++moves, ordered=cursor, close();
                else if (kind==Field::Aim) ++suppress, ordered=cursor, close();
                else ++wrong;
            }
        }
        if (released&kCross) {
            if (held<.5f) {
                if (kind==Field::Ground && support) ++strikes, ordered=cursor, close();
                else if (kind==Field::Ground) { ++moves, ordered=cursor; if (facings) ++turns; close(); }
                else if (kind==Field::Aim) { bound ? ++bounds : ++fires; ordered=cursor; close(); }
                else if (kind==Field::Throw) ++throws, ordered=cursor, close();
                else ++wrong;  // the team turns
            }
            down=false;
        }
        if (released&kSquare && (support || kind==Field::Throw)) close();
        else if (released&kSquare) kind=kind==Field::Aim ? Field::Closed : Field::Aim, orient=false;
        if (released&kL3 && kind==Field::Ground) orient=!orient, facings=0;
        // (Circle held is another order than Circle)
        const float rested=back;
        back=buttons&kCircle ? back+dt : 0;
        if (rested<.5f && back>=.5f && kind==Field::Closed) ++covers;
        if (released&kCircle && rested<.5f) { if (kind==Field::Closed) ++halts; close(); }
        if (released&kR3 && kind==Field::Closed) ++faces;
        if (out.open && kind==Field::Closed) kind=Field::Ground, facings=0, alone=false;
        was=buttons;
    }
    void close() { kind=Field::Closed, orient=bound=support=false; }
    int all() const { return moves+bounds+fires+suppress+wrong+halts+covers+faces+strikes+throws; }
};

struct Run {
    Player player;
    Game game;
    Pointing hand;
    HandRay ray;
    Fingers fingers;
    Rest rest;
    Sample s;
    double time=1;
    float hz=72;
    Pointing::Out out;
    Vec3 spot, enemy;
    bool foes=false;
    float wrong=0;  // so many of the pictures have a wrong shape
    int refused=0, presses=0;
    bool controller=false, thumb=true, trigger=false;
    // Marks and signs: what the pinches have marked, and orders that an arm has given
    bool marks=false, raised=false;
    bool level=false;  // (a flat hand on a level arm: what it does then may be a sign as well, and isn't called pointing)
    double since=1e9;  // the arm has swept since then: the launcher's FIRE
    bool sweeps=false;
    const Vec3* man=nullptr;  // somebody stands there: the line goes to his feet
    const char* (*stops)(Vec3)=nullptr;  // why no grenade gets to a place (Flight, fsw/runtime/vr_throw.h)
    bool idle=false;             // (a hand at whose pointing at his feet nobody takes offence)
    bool ease=false;             // (its index finger is out hardly farther than the others)
    double finger=-10;           // it has pointed
    const char* reason=nullptr;  // that he has been told
    Marks mine;
    Orders orders;
    int marked=0, removed=0, failed=0, elsewhere=0;
    bool soldier=false, looks=false, locked=false;
    bool there=false;            // he looks where a lesson wants the fire sector
    const char* told=nullptr;    // why an order wasn't given
    void step() {
        const float dt=1/hz;
        time+=dt;
        s.focused=true;
        s.time=time;
        s.head=fsw::scene::PoseMatrix({},{});
        auto j=player.joints(dt);
        auto& h=s.hand[1];
        if (!player.seen || !fingers.read(j,h)) h={};
        Pointing::In in;
        in.time=time;
        in.seen=ray.update(s,1,dt) && h.valid;
        in.bare=!controller, in.marks=marks;
        if (in.seen) {
            in.press=h.press;
            presses+=h.press;
            in.fist=h.shape==Shape::Fist;
            in.finger=h.pointing && !raised && !(level && hand.engaged()) && h.joints[1].z<-.16f;
            in.gap=length(h.joints[5]-h.joints[10])/length(h.joints[7]-h.joints[22]);
            in.wrist=h.joints[1];
            in.sign=raised;
            const auto line=rest.update(ray.way,dt,ray.moving);
            in.way=line;
            in.clear=controller || (!ease && h.indexOut()>.5f);
            if (controller) in.fist=in.sign=false, in.finger=thumb, in.press=trigger;
            if (wrong>0 && any(0,1)<wrong) in.finger=!in.finger, in.fist=!in.press && any(0,1)<.5f;
            if (game.kind==Field::Closed && (in.wrist.y<-.55f || ray.way.y<-.88f)) in.finger=false;
            const auto met=ground(ray.from,line,floorY,55,plain);
            if ((in.found=met.found)) in.spot=spot=met.spot;
            if (man && in.found && length(Cross(Normalize(*man-ray.from),line))<.05f) in.spot=spot=*man, in.sure=true;
            in.feet=game.kind==Field::Throw && in.found && !in.sure && std::hypot(in.spot.x,in.spot.z)<4;
            if (in.finger) finger=time;
            if (stops && game.kind==Field::Throw && in.found) in.why=!in.feet ? stops(in.spot) : !idle && time-finger<.5 && in.wrist.y>-.62f ? "near" : nullptr;
            if (foes) {
                const auto to=enemy-ray.from;
                in.enemy=length(Cross(to,ray.way))/Dot(to,ray.way)<.04f;
                in.target=enemy, in.who=this;
            }
            in.own=marks && (game.kind==Field::Throw ? mine.lob.on && length(in.spot-mine.lob.at)<1+.04f*length(in.spot-ray.from) : in.enemy ? mine.target.on : mine.place.on && length(in.spot-mine.place.at)<.8f+.04f*length(in.spot-ray.from));
        }
        in.field=game.field(out.at);
        in.field.keeps=(in.field.kind==Field::Ground && !game.support) || (in.field.kind==Field::Aim && !game.bound) || in.field.waits;
        if (!in.field.waits) mine.lob={};
        if (orders.busy()) {
            // (the game goes by what an order wants, as fsw/runtime/vr_commands.h does)
            Orders::In o;
            o.time=time;
            o.field=in.field;
            o.soldier=soldier;
            o.locked=locked || game.refuses();
            o.turned=game.refuses();
            if ((o.leads=game.kind==Field::Aim && game.wants && there)) o.sector=*game.wants;
            o.looks=looks;
            o.stands=length(game.cursor-orders.marks.place.stand)<.35f;
            o.near=length(game.cursor-orders.marks.place.stand)<1.3f;
            const auto sign=orders.sign;
            const auto to=orders.tick(o);
            if (to.team) soldier=false;
            failed+=to.failed!=nullptr, elsewhere+=to.wrong;
            if (to.failed) told=to.failed;
            if (to.ordered && (sign==Sign::MoveOut || sign==Sign::Bound)) mine.place={};
            out={};
            out.buttons=to.buttons, out.open=to.open, out.place=to.place, out.at=to.at, out.ordered=to.ordered;
        } else {
            out=hand.tick(in);
            if (out.marked) {
                ++marked;
                if (in.field.waits) mine.lob={true,out.there};
                else if (out.enemy) mine.target={true,out.there,out.who,time};
                else mine.place.on=true, mine.place.turned=out.turned, mine.place.at=mine.place.stand=out.there, mine.place.facing=out.facing;
            }
            if (out.removed) ++removed, mine={};
            if (in.field.waits && !out.marked && (mine.lob.on || (!out.place && hand.aimed.on && !hand.aimed.feet))) out.place=true, out.at=mine.lob.on ? mine.lob.at : hand.aimed.at;
        }
        refused+=out.refused;
        if (out.refused) reason=out.why;
        game.tick(out.buttons|s.buttons,out,dt);
    }
    // An arm gives the sign
    const char* sign(Sign what, bool again=false) {
        auto to=mine;
        if (what==Sign::Throw && !to.lob.on) if (const auto p=hand.shown(since,sweeps); p.on) { if (p.why) return p.why; to.lob={true,p.at}; }
        const auto* missing=orders.begin(what,to,{0,0,-1},again,false,game.kind==Field::Aim && game.bound);
        if (!missing) hand.yield();
        return missing;
    }
    void go(float seconds) { for (float t=0;t<seconds;t+=1/hz) step(); }
    void close(float to, float seconds) {
        const float from=player.close;
        for (float t=0;t<seconds;t+=1/hz) player.close=from+(to-from)*std::min(1.f,(t+1/hz)/seconds), step();
        player.close=to;
    }
};

// The hand's angle that lays the mark `metres` away
float level(float metres, float height=-.32f) {
    Run r;
    r.player.wrist.y=height;
    r.player.rough=0;
    r.player.pitch=-.2f;
    r.go(.5f);
    for (int i=0;i<40;++i) {
        r.rest={};
        if (r.ray.way.y>-.02f) { r.player.pitch-=.1f; r.go(.4f); continue; }
        const float at=std::hypot(r.spot.x-r.ray.from.x,r.spot.z-r.ray.from.z);
        r.player.pitch+=std::clamp((metres-at)/metres,-.5f,.5f)*std::atan2(1.23f,metres)*.7f;
        r.go(.4f);
    }
    return r.player.pitch;
}

// One order: point, rest, pinch, open. Returns where the mark was before the fingers closed.
Vec3 order(Run& r, float shut, float hold, float open) {
    r.go(.7f);
    const auto at=r.out.at;
    r.close(1,shut);
    r.go(hold);
    r.close(0,open);
    r.go(.45f);
    return at;
}

struct Spread { float cm=0, worst=0; };
Spread still(float metres, bool before) {
    const float pitch=level(metres);
    rng.seed(7);
    Run r;
    r.player.pitch=pitch;
    r.go(1);
    std::vector<Vec3> all;
    Vec3 mean;
    constexpr int pictures=72*20;
    for (int i=0;i<pictures;++i) {
        r.step();
        Vec3 p=r.spot;
        if (before) {
            // the earlier ray: the last bone of the index finger, unfiltered, 24 pieces of a sinking line, laid to the same distance
            const auto& h=r.s.hand[1];
            const Vec3 bone=Normalize(h.joints[10]-h.joints[9]);
            static float level=0;
            if (!i) level=-std::atan2(bone.y,std::hypot(bone.x,bone.z))-std::atan2(1.23f-metres*metres/110,metres);
            const Vec3 from=h.joints[10], way=TransformVector(bone,fsw::scene::PoseMatrix({std::sin(level/2),0,0,std::cos(level/2)},{}));
            Vec3 a=from;
            for (int k=1;k<=24;++k) {
                const float d=55.f*k/24;
                const Vec3 b=from+way*d-Vec3{0,d*d/110,0};
                if (b.y<floorY) { p=a+(b-a)*((a.y-floorY)/(a.y-b.y)); break; }
                a=p=b;
            }
        }
        all.push_back(p);
        mean=mean+p*(1.f/pictures);
    }
    Spread out;
    for (auto p:all) {
        const float d=std::hypot(p.x-mean.x,p.z-mean.z);
        out.cm+=d*d;
        out.worst=std::max(out.worst,d*100);
    }
    out.cm=100*std::sqrt(out.cm/all.size());
    return out;
}

int words() {
    using namespace fsw::input::point;
    CHECK(!valid(1) && valid(0) && !valid(uint64_t(1)<<63|set));
    for (int i=0;i<20000;++i) {
        const Vec3 p{any(-16000,16000),any(-8000,8000),any(-16000,16000)};
        const auto word=pack(p);
        const auto q=place(word);
        CHECK(valid(word) && std::abs(p.x-q.x)<=.0091f && std::abs(p.y-q.y)<=.0091f && std::abs(p.z-q.z)<=.0091f);
        CHECK(pack(q)==word);
    }
    return 0;
}

int lines() {
    // near: the hand's own line; far: evenly, always farther with a flatter hand
    float last=0;
    for (float down=1.2f;down>-.3f;down-=.001f) {
        const float d=distance(1.3f,down);
        CHECK(d>last && d-last<1);
        if (d<13) CHECK(std::abs(d-1.3f/std::tan(down))<.01f);
        last=d;
    }
    return 0;
}

int scenes() {
    const float pitch=level(12);
    for (float hz:{50.f,60.f,72.f,90.f,120.f}) {
        const auto begin=[&](Run& r) { r.hz=hz; r.player.pitch=pitch; };
        // an order
        { Run r; begin(r);
          const auto at=order(r,.15f,.05f,.15f);
          CHECK(r.game.moves==1 && r.game.all()==1 && !r.game.turns);
          CHECK(length(r.game.ordered-at)<1.3f); }
        // a slow one, below the hold
        { Run r; begin(r); order(r,.35f,.20f,.3f);
          CHECK(r.game.moves==1 && r.game.all()==1); }
        // held where the way is far: the fire sector, then its own pinch: a bound. Where it is near: a move.
        { Run r; begin(r); order(r,.15f,1.5f,.15f);
          CHECK(r.game.all()==0 && r.game.kind==Field::Aim && r.game.bound);
          order(r,.15f,.05f,.15f);
          CHECK(r.game.bounds==1 && r.game.all()==1); }
        { Run r; begin(r); r.game.far=false; order(r,.15f,1.5f,.15f);
          CHECK(r.game.moves==1 && r.game.all()==1); }
        // where the game takes none: refused, the cursor stays, and the next one goes
        { Run r; begin(r); r.game.legal=false; order(r,.15f,.05f,.15f);
          CHECK(r.game.all()==0 && r.refused==1 && r.game.kind==Field::Ground);
          r.game.legal=true; order(r,.15f,.05f,.15f);
          CHECK(r.game.moves==1 && r.game.all()==1); }
        // an enemy: tap fires, a hold suppresses
        for (bool hold:{false,true}) {
          Run r; begin(r); r.go(.6f); r.foes=true; r.enemy=r.ray.from+r.ray.way*20.f;
          order(r,.15f,hold ? 1.7f : .05f,.15f);
          CHECK((hold ? r.game.suppress : r.game.fires)==1 && r.game.all()==1 && length(r.game.ordered-r.enemy)<.1f); }
        // drag: the formation turns; back again: not
        for (bool back:{false,true}) {
          Run r; begin(r); r.go(.7f);
          const auto at=r.out.at;
          r.close(1,.15f); r.go(.2f);
          for (float t=0;t<.4f;t+=1/hz) r.player.yaw-=.45f/hz/.4f, r.step();
          r.go(.2f);
          if (back) for (float t=0;t<.4f;t+=1/hz) r.player.yaw+=.45f/hz/.4f, r.step();
          r.go(.2f);
          r.close(0,.15f); r.go(.7f);
          CHECK(r.game.moves==1 && r.game.all()==1 && length(r.game.ordered-at)<1.3f);
          CHECK(back ? !r.game.turns : r.game.turns && r.game.facing.x>0); }
        // cancel: a fist, the hand goes down, out of sight
        { Run r; begin(r); r.go(.7f); r.player.shape=0; r.go(1);
          CHECK(r.game.kind==Field::Closed && r.game.all()==0); }
        { Run r; begin(r); r.go(.7f); r.player.shape=1;
          for (float t=0;t<.4f;t+=1/hz) r.player.wrist.y-=.35f/hz/.4f, r.step();
          r.go(1); CHECK(r.game.kind==Field::Closed && r.game.all()==0); }
        { Run r; begin(r); r.go(.7f); r.player.seen=false; r.go(3);
          CHECK(r.game.kind==Field::Closed && r.game.all()==0); }
        // a controller: the thumb on the stick and the trigger; the thumb may leave for a moment, then the cursor goes
        { Run r; begin(r); r.controller=true; r.go(.7f);
          CHECK(r.game.kind==Field::Ground);
          const auto at=r.out.at;
          r.thumb=false; r.go(.5f); CHECK(r.game.kind==Field::Ground);
          r.thumb=true; r.go(.3f);
          r.trigger=true; r.go(.1f); r.trigger=false; r.go(.3f);
          CHECK(r.game.moves==1 && r.game.all()==1 && length(r.game.ordered-at)<1.3f); }
        { Run r; begin(r); r.controller=true; r.go(.7f); r.thumb=false; r.go(1.3f);
          CHECK(r.game.kind==Field::Closed && r.game.all()==0); }
        // a pinch that becomes a fist takes it back
        { Run r; begin(r); r.go(.7f); r.close(1,.15f); r.go(.1f);
          r.player.shape=0; r.go(1);
          CHECK(r.game.kind==Field::Closed && r.game.all()==0); }
        // fingers that were closed when the hand came give no order
        { Run r; begin(r); r.player.close=1; r.go(1); r.close(0,.15f); r.go(.3f);
          CHECK(r.game.all()==0); }
        // the hand is lost for up to half a second in the middle of the pinch: the order goes when it is back open
        for (float gone:{.1f,.3f,.5f}) {
          Run r; begin(r); r.go(.7f);
          const auto at=r.out.at;
          r.close(1,.15f); r.go(.06f);
          r.player.seen=false; r.go(gone/2); r.player.close=0; r.go(gone/2); r.player.seen=true;
          r.go(.7f);
          CHECK(r.game.moves==1 && r.game.all()==1 && length(r.game.ordered-at)<1.3f); }
    }
    return 0;
}

// A pinch marks, and an arm's sign sends the team there: now, later, from wherever the cursors are meanwhile
int twoSteps() {
    const float pitch=level(12);
    for (float hz:{50.f,60.f,72.f,90.f,120.f}) {
        const auto begin=[&](Run& r) { r.hz=hz; r.player.pitch=pitch; r.marks=true; };
        const auto lower=[](Run& r) { r.player.shape=1; for (float t=0;t<.4f;t+=1/r.hz) r.player.wrist.y-=.35f/r.hz/.4f, r.step(); r.go(1); };
        // The mark stays when the hand goes, and the sign sends the team to it
        for (bool down:{false,true}) {
            Run r; begin(r);
            const auto at=order(r,.15f,.05f,.15f);
            CHECK(r.marked==1 && r.game.all()==0 && r.mine.place.on && length(r.mine.place.at-at)<1.3f);
            if (down) { lower(r); CHECK(r.game.kind==Field::Closed && r.mine.place.on); }
            CHECK(!r.sign(Sign::MoveOut)); r.go(1.5f);
            CHECK(r.game.moves==1 && r.game.all()==1 && length(r.game.ordered-at)<1.3f && !r.mine.place.on && !r.failed && !r.orders.busy());
        }
        // Marked again it goes there
        { Run r; begin(r); order(r,.15f,.05f,.15f);
          for (float t=0;t<.5f;t+=1/hz) r.player.yaw+=.3f/hz/.5f, r.step();
          const auto at=order(r,.2f,.05f,.15f);
          CHECK(r.marked==2 && !r.removed && !r.sign(Sign::MoveOut)); r.go(1.5f);
          CHECK(r.game.moves==1 && r.game.all()==1 && length(r.game.ordered-at)<1.3f); }
        // Nothing is marked: said, and nothing goes out
        { Run r; begin(r); r.go(.5f);
          CHECK(r.sign(Sign::MoveOut) && r.sign(Sign::Bound) && r.sign(Sign::Fire)); r.go(1);
          CHECK(r.game.all()==0); }
        // A pinch that stays on the mark takes it away, one elsewhere doesn't
        { Run r; begin(r); order(r,.15f,.05f,.15f); order(r,.15f,1.3f,.15f);
          CHECK(r.marked==1 && r.removed==1 && !r.mine.any() && r.game.all()==0); }
        { Run r; begin(r); order(r,.15f,1.5f,.15f);
          CHECK(r.marked==1 && !r.removed && r.mine.place.on && r.game.all()==0); }
        // The formation turned by a drag: marked so, and so it goes
        { Run r; begin(r); r.go(.7f);
          r.close(1,.15f); r.go(.2f);
          for (float t=0;t<.4f;t+=1/hz) r.player.yaw-=.45f/hz/.4f, r.step();
          r.go(.4f); r.close(0,.15f); r.go(.7f);
          CHECK(r.marked==1 && r.mine.place.turned && !r.game.orient && r.game.all()==0);
          CHECK(!r.sign(Sign::MoveOut)); r.go(1.5f);
          CHECK(r.game.moves==1 && r.game.all()==1 && r.game.turns && r.game.facing.x>0); }
        // A man: fire, given again: with all they have
        { Run r; begin(r); r.go(.6f); r.foes=true; r.enemy=r.ray.from+r.ray.way*20.f;
          order(r,.15f,.05f,.15f);
          CHECK(r.marked==1 && r.mine.target.on && !r.mine.place.on && r.game.all()==0);
          CHECK(!r.sign(Sign::Fire)); r.go(1.5f);
          CHECK(r.game.fires==1 && r.game.all()==1 && length(r.game.ordered-r.enemy)<.1f);
          CHECK(!r.sign(Sign::Fire,true)); r.go(2);
          CHECK(r.game.suppress==1 && r.game.all()==2 && length(r.game.ordered-r.enemy)<.1f); }
        // Bound: far off it opens the fire sector first, near it is a move
        for (bool far:{false,true}) {
            Run r; begin(r); r.game.far=far; order(r,.15f,.05f,.15f);
            CHECK(!r.sign(Sign::Bound)); r.go(2.5f);
            CHECK((far ? r.game.bounds : r.game.moves)==1 && r.game.all()==1 && !r.mine.place.on);
        }
        // What the team does where it is, also with a cursor open or one man's view on
        for (bool open:{false,true}) for (bool one:{false,true}) {
            Run r; begin(r); r.go(.7f);
            if (!open) lower(r);
            CHECK((r.game.kind==Field::Ground)==open);
            r.soldier=one;
            r.raised=true;  // (the arm that gives them doesn't point)
            CHECK(!r.sign(Sign::Halt)); r.go(1);
            CHECK(r.game.halts==1 && r.game.all()==1 && !r.soldier);
            CHECK(!r.sign(Sign::Cover)); r.go(1.3f);
            CHECK(r.game.covers==1 && r.game.all()==2);
            CHECK(!r.sign(Sign::Face)); r.go(.6f);
            CHECK(!r.game.faces); r.looks=true; r.go(.5f);
            CHECK(r.game.faces==1 && r.game.all()==3 && r.game.kind==Field::Closed);
        }
        // The support's cursor, opened at the wrist: it waits for the hand however long that is down, and a pinch calls it there. A sign is
        // about something else and takes it back first: nothing falls on the place that is marked for the team.
        { Run r; begin(r); r.game.kind=Field::Ground, r.game.support=true; r.go(.5f); lower(r); r.go(3);
          CHECK(r.game.support && r.game.all()==0);
          r.player.shape=4, r.player.wrist.y+=.35f;
          const auto at=order(r,.15f,.05f,.15f);
          CHECK(r.game.strikes==1 && r.game.all()==1 && !r.marked && length(r.game.ordered-at)<1.3f); }
        for (const auto what:{Sign::MoveOut,Sign::Bound,Sign::Fire,Sign::Halt}) {
            Run r; begin(r); order(r,.15f,.05f,.15f); lower(r);
            if (what==Sign::Fire) r.mine.target={true,{0,floorY,-20},nullptr,r.time};
            r.game.kind=Field::Ground, r.game.support=true; r.go(.5f);
            CHECK(r.game.support && !r.sign(what)); r.go(2.5f);
            CHECK(!r.game.strikes && !r.game.support && r.game.all()==1 && !r.failed && !r.game.wrong);
        }
        // No order where the game takes none; a lesson that is only a moment behind is waited for
        { Run r; begin(r); order(r,.15f,.05f,.15f); lower(r); r.game.legal=false;
          CHECK(!r.sign(Sign::MoveOut)); r.go(3);
          CHECK(r.failed==1 && r.elsewhere==1 && r.game.all()==0 && r.game.kind==Field::Closed && r.mine.place.on); }
        { Run r; begin(r); order(r,.15f,.05f,.15f); lower(r); r.locked=true;
          CHECK(!r.sign(Sign::MoveOut)); r.go(.5f); CHECK(r.game.all()==0); r.locked=false; r.go(.5f);
          CHECK(r.game.moves==1 && r.game.all()==1 && !r.failed); }
        // (and one that wants another place says so soon, for its card to ask for the mark again)
        { Run r; begin(r); order(r,.15f,.05f,.15f); lower(r); r.locked=true;
          CHECK(!r.sign(Sign::MoveOut)); r.go(1.2f);
          CHECK(r.failed==1 && r.elsewhere==1 && r.game.all()==0 && r.mine.place.on); }
        // One sign after another: the last one counts
        { Run r; begin(r); order(r,.15f,.05f,.15f); lower(r);
          CHECK(!r.sign(Sign::MoveOut)); r.go(.03f); CHECK(!r.sign(Sign::Halt)); r.go(1.5f);
          CHECK(r.game.halts==1 && r.game.all()==1 && r.mine.place.on); }
    }
    return 0;
}

// Whatever he has marked, signed and left open before, the sign that is wanted gets out at the next try. No order ends without a word, and none goes on for ever.
int waysOut() {
    constexpr Sign all[]{Sign::MoveOut,Sign::Bound,Sign::Fire,Sign::CeaseFire,Sign::Halt,Sign::Cover,Sign::Face,Sign::Throw};
    constexpr uint16_t closes[]{kCircle,kSquare,0};
    // A game that doesn't stir, in every state that there is, and a few that there aren't
    std::mt19937 dice(5);
    const auto coin=[&] { return dice()%2==0; };
    for (int i=0;i<100000;++i) {
        Orders orders;
        Marks marks;
        marks.place.on=coin(), marks.place.turned=coin(), marks.target.on=coin(), marks.lob.on=coin();
        Orders::In in;
        auto& f=in.field;
        f.kind=Field::Kind(dice()%4), f.closes=closes[dice()%3], f.stays=f.closes!=kCircle;
        for (auto* b:{&f.opens,&f.accepts,&f.bounds,&f.turning,&f.aimed,&f.keeps,&f.rests,&f.locked,&f.held,&in.soldier,&in.stands,&in.near,&in.far,&in.locked,&in.turned,&in.looks,&in.leads}) *b=coin();
        const auto sign=all[dice()%std::size(all)];
        if (orders.begin(sign,marks,{0,0,-1},coin(),coin(),f.kind==Field::Aim && coin())) continue;
        int told=0;
        for (int k=1;k<400 && orders.busy();++k) {
            in.time=1+k/30.;
            const auto out=orders.tick(in);
            told+=out.ordered || out.failed;
        }
        CHECK(!orders.busy() && told==1);
    }
    // A bound's fire sector is open. The lesson wants it at one place, and has locked the buttons that would close it: the sign that opened it is its end, and so is a
    // pinch there. Every other one is told off, and changes nothing.
    const Vec3 waypoint{4,floorY,-15}, sector{-20,floorY+1,-30}, man{30,floorY+1,-30};
    for (float hz:{50.f,90.f}) for (const auto before:all) for (int shown=0;shown<4;++shown) for (bool opens:{false,true}) {
        Run r; r.hz=hz, r.marks=true, r.player.shape=1, r.player.wrist.y=-.7f;
        const auto shows=[&] {
            if (shown&1) r.mine.place.on=true, r.mine.place.at=r.mine.place.stand=waypoint;
            if (shown&2) r.mine.target={true,man,nullptr,r.time};
        };
        shows();
        r.game.noCircle=r.game.noSquare=true, r.game.wants=&sector;
        if (opens) {  // (by the sign itself, from the cursor on the ground: he looks elsewhere)
            if (!(shown&1)) continue;
            r.game.kind=Field::Ground, r.go(.3f);
            CHECK(!r.sign(Sign::Bound)); r.go(4);
            CHECK(r.failed==1 && !std::strcmp(r.told,"Not that way") && r.mine.place.on);
        } else r.game.kind=Field::Aim, r.game.bound=true, r.game.cursor=man, r.go(.3f);
        CHECK(r.game.kind==Field::Aim && r.game.bound && !r.game.all());
        for (int again=0;again<2;++again) {
            const int had=r.failed;
            const auto* why=r.sign(before); r.go(4);
            CHECK((why || r.failed==had+1) && !r.orders.busy() && r.game.kind==Field::Aim && r.game.bound && !r.game.all());
            shows();
        }
        const bool signs=shown&2 || opens;
        if (signs) {
            r.there=true;
            CHECK(!r.sign(Sign::Bound)); r.go(1.5f);
        } else {
            // (the hand, once beside it and once there: from his hip up, so that it means it)
            r.player.shape=4, r.player.wrist.y=-.32f, r.player.pitch=-.05f, r.player.yaw=-.6f; r.go(1);
            const auto pinches=[&] { r.close(1,.15f); r.go(.1f); r.close(0,.15f); r.go(1); };
            const int refused=r.refused;
            pinches();
            CHECK(r.refused==refused+1 && !r.game.all() && r.game.kind==Field::Aim);
            const Vec3 to=r.out.at;
            r.game.wants=&to;
            pinches();
        }
        CHECK(r.game.bounds==1 && r.game.all()==1 && !r.game.bound && !r.game.locked && (r.game.kind==Field::Closed || !signs));  // (a hand that points on opens the next cursor)
    }
    // Another cursor is open than the order needs. One of the two buttons is locked: the other one closes it. Both: he is told, at once.
    for (int open=0;open<5;++open) for (const auto what:all) for (int locked=0;locked<4;++locked) {
        Run r; r.marks=true, r.player.shape=1, r.player.wrist.y=-.7f, r.looks=true;
        r.mine.place.on=true, r.mine.place.at=r.mine.place.stand=waypoint, r.mine.target={true,man,nullptr,r.time};
        r.game.far=false, r.game.noCircle=locked&1, r.game.noSquare=locked&2;
        r.game.kind=open==0 ? Field::Ground : open==1 ? Field::Ground : open==4 ? Field::Throw : Field::Aim, r.game.support=open==1, r.game.bound=open==3, r.game.cursor=man;
        r.go(.3f);
        // (what is open is what the sign wants; the circle button itself is locked)
        const bool fits=open==4 ? what==Sign::Throw : open==3 ? what==Sign::Bound || what==Sign::Fire : open==2 ? what==Sign::Fire : open==0 && (what==Sign::MoveOut || what==Sign::Bound);
        if ((locked&1 && (what==Sign::Halt || what==Sign::CeaseFire || what==Sign::Cover)) || (what==Sign::Throw && open!=4) || (what==Sign::Fire && locked&2)) continue;
        const auto was=r.game.kind;
        r.mine.lob={true,man};
        const auto* why=r.sign(what); r.go(locked==3 && !fits ? .1f : 3);
        if (locked==3 && !fits) CHECK(!why && r.failed==1 && !std::strcmp(r.told,"Not now") && r.game.kind==was && !r.game.all());
        else CHECK(!why && !r.failed && r.game.all()==1 && r.game.kind==Field::Closed && !r.game.wrong);
    }
    // A grenade that a lesson has no use for is put away: by the button that chose it, held, where it has locked the two others. By none: he is told
    for (float hz:{50.f,90.f}) for (int locked=0;locked<4;++locked) for (bool byHold:{false,true}) {
        Run r; r.hz=hz, r.marks=true, r.player.shape=1, r.player.wrist.y=-.7f;
        r.game.kind=Field::Throw, r.game.noCircle=locked&1, r.game.noSquare=locked&2, r.game.byHold=byHold;
        r.go(.3f);
        r.orders.close(true); r.go(1.5f);
        const bool kept=locked==3 && !byHold;
        CHECK(!r.orders.busy() && r.failed==kept && (r.game.kind==Field::Throw)==kept && !r.game.all());
        if (kept) CHECK(!std::strcmp(r.told,"Not now"));
    }
    // The view of one man ends for a finger that goes on pointing, not for one that passes
    for (float hz:{50.f,72.f,90.f}) for (bool stays:{false,true}) {
        Run r; r.hz=hz, r.player.shape=1, r.player.pitch=-.15f, r.game.alone=true;
        r.go(.5f);
        CHECK(r.game.alone && r.game.kind==Field::Closed);
        r.player.shape=4, r.go(stays ? .6f : .2f), r.player.shape=1, r.go(.05f);
        CHECK(r.game.alone!=stays && (r.game.kind==Field::Ground)==stays && !r.game.all());
    }
    return 0;
}

// A grenade goes to its mark, or without one to where the hand has shown it: nothing of the arm's way into the throw is in that place, nor of its way down
// (`stops`: what the arm passes on its way up is no place for one)
const char* far15(Vec3 p) { return std::hypot(p.x,p.z)>15 ? "far" : nullptr; }
int throws(bool print, const char* (*stops)(Vec3)=nullptr) {
    const float pitch=level(12);
    float sum[8]{}, worst[8]{};
    int all[8]{};
    for (int again=0;again<(print ? 20 : 1);++again)
    for (float hz:{50.f,60.f,72.f,90.f,120.f}) for (int way=0;way<8;++way) for (float rough:{.7f,1.3f}) for (bool level:{false,true}) {
        const float near=rough<1 ? 1.5f : 3.f;
        Run r; r.hz=hz; r.player.pitch=pitch; r.player.rough=rough; r.marks=true; r.level=level, r.stops=stops;
        r.game.kind=Field::Throw;
        if (way>5) {
            // The hand comes from the wrist's keys, where its finger was out already, up to where it shows the place
            const Vec3 up=r.player.wrist, low{.02f,-.52f,-.28f};
            r.level=false, r.player.wrist=low, r.player.pitch=pitch-.35f;
            r.go(.3f);
            r.level=level;
            for (float t=0;t<.4f;t+=1/hz) {
                const float part=std::min(1.f,(t+1/hz)/.4f);
                r.player.wrist=low+(up-low)*part, r.player.pitch=pitch-.35f*(1-part), r.step();
            }
        }
        r.go(.8f);
        auto at=r.out.at;
        // (an arm that sweeps on, and one that has come to rest somewhere else: there)
        if (way==1) { for (float t=0;t<.5f;t+=1/hz) r.player.yaw+=.4f/hz/.5f, r.step(); r.go(.5f); CHECK(length(r.out.at-at)>3); at=r.out.at; }
        const bool marked=way==2;
        if (marked) {
            r.game.legal=false;  // (the one before is in the air still)
            order(r,.15f,.05f,.15f);
            CHECK(r.marked==1 && !r.refused && r.mine.lob.on && (print || length(r.mine.lob.at-at)<near));
            r.game.legal=true, at=r.mine.lob.at;
        }
        float down=pitch;
        if (way>5) {
            // It sinks before the throw, to the belt or only a little: at rest again, and what it shows there is a step before his feet
            const Vec3 up=r.player.wrist, low=way==6 ? Vec3{.15f,-.55f,-.25f} : up+Vec3{0,-.10f,.03f};
            down=pitch-(way==6 ? .22f : .30f);
            for (float t=0;t<.3f;t+=1/hz) {
                const float part=std::min(1.f,(t+1/hz)/.3f);
                r.player.wrist=up+(low-up)*part, r.player.pitch=pitch+(down-pitch)*part, r.step();
            }
            r.go(way==6 ? 1.f : .3f);
        }
        const Vec3 from=r.player.wrist, to=way==3 ? Vec3{.12f,-.75f,-.10f} : Vec3{.24f,.12f,.05f};
        const float took=way==4 ? .8f : .45f;
        // The hand closes and goes back over the shoulder, or it is lowered first, its finger out all the way
        for (float t=0;t<took;t+=1/hz) {
            const float part=std::min(1.f,(t+1/hz)/took);
            if (way!=3 && way!=5 && part>.3f) r.player.shape=0;
            r.player.wrist=from+(to-from)*part;
            r.player.pitch=down+(way==3 ? -1.1f : 1.3f)*part;
            r.step();
        }
        if (way==5) r.player.shape=0;
        r.go(.3f);
        const float off=length(r.out.at-at);
        if (print && off>=near) std::printf("throw: %g Hz, way %d, roughness %.1f%s: %.2f m beside\n",hz,way,rough,level ? ", level" : "",off);
        sum[way]+=off, worst[way]=std::max(worst[way],off), ++all[way];
        if (print) continue;
        CHECK(off<near && length(r.game.cursor-at)<near);
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && r.game.all()==1 && !r.failed && length(r.game.ordered-at)<near);
    }
    if (print) for (int way=0;way<8;++way) std::printf("throws without a mark, 12 m, way %d: %.2f m beside, the worst %.2f m\n",way,sum[way]/all[way],worst[way]);
    // The launcher's FIRE by the hand that has shown the place: down before the waist, where it may rest a moment, and to and fro, slowly enough to seem at rest where it turns.
    for (float hz:{60.f,72.f,90.f,120.f}) for (bool rests:{false,true}) for (bool level:{false,true}) {
        Run r; r.hz=hz; r.player.pitch=pitch; r.marks=true; r.level=level, r.sweeps=true, r.stops=stops;
        r.game.kind=Field::Throw;
        r.go(.8f);
        const auto at=r.out.at;
        const Vec3 up=r.player.wrist, low{.17f,-.55f,-.42f};
        for (float t=0;t<.4f;t+=1/hz) {
            const float part=std::min(1.f,(t+1/hz)/.4f);
            r.player.wrist=up+(low-up)*part, r.player.pitch=pitch+.04f*part, r.step();
        }
        if (rests) r.go(.4f);
        r.since=r.time;
        for (float t=0;t<1.7f;t+=1/hz) r.player.yaw=.45f*std::sin(3.7f*t), r.step();
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && r.game.all()==1 && !r.failed && length(r.game.ordered-at)<1.5f);
    }
    // ... or down beside him until he has seen the arc there, and up again for the sweep: what its line passes on that way he doesn't mean
    for (float hz:{60.f,72.f,90.f,120.f}) for (float rests:{0.f,.3f,1.f}) for (float up:{.25f,.45f,.8f}) for (float begins:{0.f,.15f,.3f}) for (bool level:{false,true}) {
        Run r; r.hz=hz; r.player.pitch=pitch; r.marks=true; r.level=level, r.sweeps=true, r.stops=stops;
        r.game.kind=Field::Throw;
        r.go(.8f);
        const auto at=r.out.at;
        const Vec3 high=r.player.wrist, low{.12f,-.75f,-.10f}, sweeps{.17f,-.45f,-.42f};
        for (float t=0;t<.4f;t+=1/hz) {
            const float part=std::min(1.f,(t+1/hz)/.4f);
            r.player.wrist=high+(low-high)*part, r.player.pitch=pitch-1.1f*part, r.step();
        }
        r.go(rests);
        for (float t=0;t<up;t+=1/hz) {
            const float part=std::min(1.f,(t+1/hz)/up);
            r.player.wrist=low+(sweeps-low)*part, r.player.pitch=pitch-1.1f+1.14f*part, r.player.yaw=-.45f*part, r.step();
        }
        r.go(begins);
        r.since=r.time;
        for (float t=0;t<1.7f;t+=1/hz) r.player.yaw=-.45f*std::cos(3.7f*t), r.step();
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && !r.failed && length(r.game.ordered-at)<1.5f);
    }
    // The other arm gives it, and this one wanders off the man meanwhile
    for (float hz:{60.f,72.f,90.f,120.f}) {
        Run r; r.hz=hz; r.player.pitch=pitch; r.marks=true; r.game.kind=Field::Throw;
        r.go(.8f);
        const Vec3 feet=r.out.at;
        r.man=&feet; r.go(.5f);
        for (float t=0;t<1.2f;t+=1/hz) r.player.yaw=.08f*t, r.step();
        CHECK(length(r.out.at-feet)>.1f);
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && r.game.all()==1 && !r.failed && length(r.game.ordered-feet)<.1f);
    }
    // ... or it has come down before the belly, its fingers at ease: the ground that its line meets there, metres before his feet, is no place that he shows, and a pinch
    // marks the one before. Raised again it shows the next one.
    for (float hz:{60.f,72.f,90.f,120.f}) for (bool again:{false,true}) for (bool pinch:{false,true}) {
        Run r; r.hz=hz; r.player.pitch=pitch; r.marks=true; r.stops=stops; r.game.kind=Field::Throw;
        auto to=[&,from=r.player.wrist,way=pitch](Vec3 at, float pitch) mutable {
            for (float t=0;t<.4f;t+=1/hz) {
                const float part=std::min(1.f,(t+1/hz)/.4f);
                r.player.wrist=from+(at-from)*part, r.player.pitch=way+(pitch-way)*part, r.step();
            }
            from=at, way=pitch;
        };
        const Vec3 up=r.player.wrist;
        r.go(.8f);
        auto at=r.out.at;
        r.ease=true;
        to({.10f,-.50f,-.20f},-.05f);
        r.go(1.5f);
        CHECK(!r.game.halts && std::hypot(r.spot.x,r.spot.z)>4.5f && length(r.spot-at)>2.5f && length(r.out.at-at)<1.5f);
        if (again) {
            r.ease=false, r.player.yaw=.3f;
            to(up,pitch);
            r.go(.6f);
            CHECK(length(r.out.at-at)>2.5f && length(r.out.at-r.spot)<1);
            at=r.out.at;
        }
        if (pinch) {
            r.close(1,.15f), r.go(.05f), r.close(0,.15f), r.go(.45f);
            CHECK(r.marked==1 && length(r.mine.lob.at-at)<1.5f);
        }
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && r.game.all()==1 && !r.failed && length(r.game.ordered-at)<1.5f);
    }
    // ... or the cameras have lost it: the grenade waits for him, however long that is.
    for (bool hung:{false,true}) {
        Run r; r.player.pitch=pitch; r.marks=true; r.stops=stops; r.game.kind=Field::Throw;
        r.go(.8f);
        const auto at=r.out.at;
        if (hung) for (float t=0;t<.4f;t+=1/r.hz) r.player.wrist.y-=.4f/r.hz/.4f, r.player.pitch-=.5f/r.hz/.4f, r.step();
        r.go(.5f); r.player.seen=false; r.go(8);
        CHECK(r.game.kind==Field::Throw && !r.game.all());
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && r.game.all()==1 && length(r.game.ordered-at)<1.5f);
    }
    // Nothing shown: where the game's arc goes. And a team that can't throw yet is busy.
    { Run r; r.marks=true, r.player.seen=false, r.game.kind=Field::Throw, r.game.cursor={0,floorY,-9}; r.go(.3f);
      CHECK(!r.sign(Sign::Throw)); r.go(1);
      CHECK(r.game.throws==1 && length(r.game.ordered-Vec3{0,floorY,-9})<.1f); }
    { Run r; r.marks=true, r.player.seen=false, r.game.kind=Field::Throw, r.game.legal=false; r.go(.3f);
      CHECK(!r.sign(Sign::Throw)); r.go(1);
      CHECK(r.failed==1 && !r.game.all() && r.game.kind==Field::Throw); }
    return 0;
}

// A place that no grenade gets to is marked by no pinch and no trigger, and no throw goes there: he is told why each time. What a sweeping arm only passes counts for
// nothing, and the next place that one gets to is marked as ever.
int reasons() {
    const auto behind=[](Vec3 p) -> const char* { return p.z<-8 ? "blocked" : nullptr; };
    const float there=level(12), good=level(6), feet=level(2.2f);
    const auto to=[](Run& r, float pitch) { const float from=r.player.pitch; for (float t=0;t<.3f;t+=1/r.hz) r.player.pitch=from+(pitch-from)*std::min(1.f,(t+1/r.hz)/.3f), r.step(); };
    for (float hz:{60.f,72.f,90.f,120.f}) for (float rough:{.7f,1.3f}) for (bool marks:{true,false}) for (bool pads:{false,true}) {
        if (pads && marks) continue;
        const auto make=[&] { Run r; r.hz=hz; r.player.rough=rough; r.marks=marks; r.controller=pads; r.stops=behind; r.game.kind=Field::Throw; return r; };
        // The pinch, or the trigger
        const auto confirm=[&](Run& r) {
            if (!pads) { order(r,.15f,.05f,.15f); return; }
            r.go(.7f), r.trigger=true, r.go(.1f), r.trigger=false, r.go(.45f);
        };
        for (const float pitch:{there,feet}) {
            Run r=make();
            r.player.pitch=pitch;
            confirm(r);
            CHECK(r.refused==1 && r.reason && !std::strcmp(r.reason,pitch==there ? "blocked" : "near"));
            CHECK(!r.marked && !r.mine.lob.on && !r.game.all() && r.game.kind==Field::Throw);
            // (the game's own arc goes along to what stops it, and stays where it was if he points at his feet)
            CHECK(r.out.place==(pitch==there));
            to(r,good);
            confirm(r);
            CHECK(r.refused==1 && r.marked==(marks ? 1 : 0) && r.game.all()==(marks ? 0 : 1));
            const Vec3 at=marks ? r.mine.lob.at : r.game.ordered;
            CHECK(std::abs(std::hypot(at.x,at.z)-6)<1.6f);
            if (!marks) continue;
            // The mark stays while the hand looks for another place
            to(r,there), r.go(1);
            CHECK(!r.sign(Sign::Throw)); r.go(1);
            CHECK(r.game.throws==1 && !r.failed && length(r.game.ordered-at)<.1f);
        }
        if (!marks) continue;
        // Thrown without a mark: to where the hand has come to rest, if one gets there
        for (const float pitch:{there,feet}) {
            Run r=make();
            r.player.pitch=pitch;
            r.go(.8f);
            const char* why=r.sign(Sign::Throw);
            CHECK(why && !std::strcmp(why,pitch==there ? "blocked" : "near") && !r.orders.busy());
            to(r,good);
            r.go(.6f);
            CHECK(!r.sign(Sign::Throw)); r.go(1);
            CHECK(r.game.throws==1 && std::abs(std::hypot(r.game.ordered.x,r.game.ordered.z)-6)<1.6f);
        }
        // Whatever that hand means: at his own feet nothing is marked or thrown
        {
            Run r=make();
            r.idle=true;
            r.player.pitch=feet;
            confirm(r);
            CHECK(r.refused==1 && !r.reason && !r.marked && !r.mine.lob.on && !r.game.all());
        }
        // A hand that sinks a little before the throw still means the place before. One that stays there shows his feet.
        for (const float rests:{.25f,1.2f}) {
            Run r=make();
            r.player.pitch=good;
            r.go(.8f);
            const Vec3 at=r.out.at;
            to(r,feet), r.go(rests);
            CHECK(r.hand.stands()==(rests<1) && r.out.place==(rests<1));
            r.player.shape=0, r.go(.1f);
            const char* why=r.sign(Sign::Throw);
            CHECK(rests<1 ? !why : why && !std::strcmp(why,"near"));
            r.go(1);
            CHECK(r.game.throws==(rests<1) && (rests>1 || length(r.game.ordered-at)<1.5f));
        }
        // ... and not to what the line passes on its way
        Run r=make();
        r.player.pitch=good;
        r.go(.8f);
        const Vec3 at=r.out.at;
        to(r,there), to(r,good+.9f);
        r.player.shape=0;
        r.go(.3f);
        CHECK(!r.sign(Sign::Throw)); r.go(1);
        CHECK(r.game.throws==1 && length(r.game.ordered-at)<1.5f);
    }
    return 0;
}

// Many orders by a rough hand
int many(int n, bool print) {
    int good=0, none=0, more=0, other=0, held=0, unseen=0;
    std::vector<float> miss, took;
    // (every other hand is held high)
    constexpr float heights[]={-.32f,-.10f,-.25f,.04f};
    float levels[80];
    for (int i=0;i<80;++i) levels[i]=level(4+1.5f*(i/4),heights[i%4]);
    for (int i=0;i<n;++i) {
        Run r;
        r.hz=i%8>3 ? 72.f : 60.f;
        r.player.rough=any(.7f,2.f);
        r.player.phase=any(0,6);
        r.player.pitch=levels[i%80];
        r.player.yaw=any(-.5f,.5f);
        r.wrong=.05f;
        r.player.wrist.y=heights[i%4];
        const float shut=any(.08f,.35f), hold=any(.02f,.2f), open=any(.08f,.3f), loss=any(.1f,.5f);
        const bool gaps=i%3==0;
        const int when=int(any(0,1.6f)*r.hz);
        int k=0;
        const auto go=[&](float seconds, float to) {
            const float from=r.player.close;
            for (float t=0;t<seconds;t+=1/r.hz,++k) {
                r.player.seen=!gaps || k<when || k>when+int(loss*r.hz);
                r.player.close=from+(to-from)*std::min(1.f,(t+1/r.hz)/seconds);
                r.step();
            }
        };
        go(any(.5f,.9f),0);
        const auto at=r.out.at;
        const bool ready=r.game.kind==Field::Ground;
        const double start=r.time;
        r.presses=0;
        go(shut,1); go(hold,1); go(open,0);
        double done=0;
        // (nobody can know of a pinch that less than three pictures show)
        const bool blind=gaps && r.presses<3;
        for (int m=0;m<int(r.hz*1.2f);++m) { go(.5f/r.hz,0); if (!done && r.game.all()) done=r.time; }
        if (r.game.moves==1 && r.game.all()==1 && !r.game.turns) {
            ++good;
            if (ready && done) miss.push_back(length(r.game.ordered-at)/std::max(1.f,length(at-r.ray.from))), took.push_back(float(done-start));
        } else if (r.game.all()==0) r.game.kind==Field::Aim ? ++held : blind ? ++unseen : (++none, print && std::getenv("WHY") ? std::printf("none: height %.2f pitch %.2f gaps %d when %.2f loss %.2f begin %.2f shut %.2f hold %.2f open %.2f rough %.1f opened %d refused %d\n",r.player.wrist.y,r.player.pitch,gaps,when/r.hz,loss,start-1,shut,hold,open,r.player.rough,ready,r.refused) : 0);
        else if (r.game.all()>1) ++more;
        else ++other;
    }
    std::sort(miss.begin(),miss.end());
    std::sort(took.begin(),took.end());
    if (print) std::printf("%d orders by a rough hand (5%% wrong shapes, a third with a loss of 0.1 to 0.5 s): %d right, %d with a pinch that less than three pictures show, %d not given, "
                           "%d as a held one, %d twice, %d another\n"
                           "  beside the mark before the pinch: median %.0f, 95%% %.0f cm for each 10 m; from the first movement of the fingers to the order: median %.2f, 95%% %.2f s\n",
                           n,good,unseen,none,held,more,other,1000*miss[miss.size()/2],1000*miss[miss.size()*95/100],took[took.size()/2],took[took.size()*95/100]);
    CHECK(!more && !other && !held && none*200<=n);
    return 0;
}

// Cameras that miss the hand for .2 to 1 s just when its fingers meet: one order or none, and a second pinch gives it then.
int missing(int n, bool print) {
    int first=0, beside=0;
    for (int i=0;i<n;++i) {
        Run r;
        r.hz=i%2 ? 72.f : 90.f;
        r.player.rough=any(.7f,1.5f);
        r.player.phase=any(0,6);
        r.player.pitch=level(4+1.5f*(i/4%16));
        const float loss=any(.2f,1), late=any(0,.06f);
        double gone=-1;
        const auto go=[&](float seconds, float to, bool blind) {
            const float from=r.player.close;
            for (float t=0;t<seconds;t+=1/r.hz) {
                r.player.close=from+(to-from)*std::min(1.f,(t+1/r.hz)/seconds);
                if (blind && gone<0 && r.player.close>.75f) gone=r.time+late;
                r.player.seen=gone<0 || r.time<gone || r.time>gone+loss;
                r.step();
            }
        };
        go(any(.6f,.9f),0,false);
        const auto pinch=[&](bool blind) { go(any(.1f,.3f),1,blind), go(any(.05f,.3f),1,blind), go(any(.1f,.25f),0,blind), go(1.6f,0,blind); };
        auto at=r.out.at;
        pinch(true);
        first+=r.game.all();
        if (!r.game.all()) at=r.out.at, pinch(false);
        beside+=length(r.game.ordered-at)>.1f*length(at-r.ray.from);
        if (r.game.all()!=1 || r.game.moves!=1) {
            std::fprintf(stderr,"lost while pinching, %d: %d orders, %d moves\n",i,r.game.all(),r.game.moves);
            return 1;
        }
    }
    if (print) std::printf("%d orders while the cameras miss the pinch: %d given at once, the others with the second pinch; %d more than a tenth of the way beside the mark\n",n,first,beside);
    CHECK(first*5>n && beside*50<n);  // (nobody can know of a pinch that no picture shows)
    return 0;
}

// Hours with hands that mean nothing: they point about, rest in the lap, close to fists, relax, vanish. No pinch: no order.
int idle(float hours, bool print, bool raised, bool waving=false, bool marks=false) {
    Run r;
    r.wrong=.03f;
    r.player.rough=1.5f;
    r.marks=marks;
    long opened=0;
    auto had=r.game.kind;
    for (double end=r.time+hours*3600;r.time<end;) {
        const int shapes[]={4,4,1,2,0,5};
        r.player.shape=shapes[int(any(0,5.99f))];
        // a relaxed hand's fingers come near each other, but don't meet
        const float close=r.player.shape==4 ? any(0,.55f) : 0;
        const Vec3 wrist{any(0,.3f),raised ? any(-.1f,.3f) : any(-.65f,-.35f),any(-.5f,-.1f)}, from=r.player.wrist;
        const float yaw=any(-1,1), pitch=any(-1.2f,.4f), yaw0=r.player.yaw, pitch0=r.player.pitch, close0=r.player.close, move=any(.15f,1);
        r.player.seen=any(0,1)>.08f;
        for (float t=0,all=waving ? move : move+any(0,3);t<all;t+=1/r.hz) {
            const float f=std::min(1.f,t/move);
            r.player.wrist=from*(1-f)+wrist*f;
            r.player.yaw=yaw0+(yaw-yaw0)*f, r.player.pitch=pitch0+(pitch-pitch0)*f, r.player.close=close0+(close-close0)*f;
            r.step();
            if (had!=r.game.kind) opened+=had==Field::Closed, had=r.game.kind;
        }
    }
    if (print) std::printf("%.1f hours of idle hands%s%s: %d orders, %d halts, %d turned teams, %d marks; the cursor opened %ld times\n",hours,
                           waving ? " that wave in front of the face" : raised ? " held up in front of the face" : "",marks ? ", whose pinches mark" : "",
                           r.game.moves+r.game.bounds+r.game.fires+r.game.suppress,r.game.halts,r.game.wrong,r.marked,opened);
    CHECK(!r.game.all() && !r.marked);
    return 0;
}

// The mark behind a hand that turns evenly (degrees a second), in ms: against the same hand's ray at rest there
float delay(float speed) {
    Run r;
    r.hz=72;
    r.player.rough=0;
    r.go(1.5f);
    const auto way=[&] { return std::atan2(r.out.at.x-r.ray.from.x,-(r.out.at.z-r.ray.from.z)); };
    const float rate=speed*.0174533f;
    for (float t=0;t<.5f;t+=1/r.hz) r.player.yaw-=rate/r.hz, r.step();
    const float moving=way();
    r.go(1.5f);
    return 1000*(way()-moving)/rate;
}

// The hand swings the mark from 6 m to `jump` metres farther in `seconds`, as people do (evenly begun and ended). In ms from when the
// hand itself is there (what it points at stays within .3 m or 3 % of the distance of where it ends) until the mark is, and the farthest that the mark goes past it, in metres.
struct Jump { float ms=0, over=0; };
Jump swing(float jump, float seconds, bool sideways) {
    Jump out;
    const float near=level(6), far=sideways ? near : level(6+jump), yaw=sideways ? 2*std::asin(std::min(1.f,jump/12)) : 0;
    for (int n=0;n<13;++n) {
        Run r;
        r.hz=60;
        r.player.rough=n ? 1.f : 0;  // (the first, without tremor, for the time)
        r.player.phase=.26f*n;
        r.player.pitch=near;
        r.go(1.2f);
        std::vector<Vec3> marks, hands;
        const int moving=int(seconds*r.hz+.5f);
        for (int i=1;i<=moving+60;++i) {
            const float t=std::min(1.f,float(i)/moving), u=t*t*t*(10-15*t+6*t*t);
            r.player.pitch=near+(far-near)*u;
            r.player.yaw=yaw*u;
            r.step();
            marks.push_back(r.out.at);
            // (the hand without any filter)
            HandRay raw;
            raw.update(r.s,1,1/r.hz);
            hands.push_back(ground(raw.from,raw.way,floorY,55,plain).spot);
        }
        Vec3 goal;
        for (size_t i=marks.size()-20;i<marks.size();++i) goal=goal+marks[i]*(1/20.f);
        const auto there=[&](const std::vector<Vec3>& v) {
            size_t i=v.size();
            while (i && length(v[i-1]-v.back())<std::max(.3f,.03f*length(v.back()-r.ray.from))) --i;
            return float(i);
        };
        if (!n) out.ms=1000*(there(marks)-there(hands))/r.hz;
        const auto start=marks.front();
        const float all_=length(goal-start);
        for (auto m:marks) out.over=std::max(out.over,Dot(m-start,(goal-start)*(1/std::max(.1f,all_)))-all_);
    }
    return out;
}
// What stands beside him, lower than his eyes, doesn't stop the hand's line; a wall does, and so does a low one farther away.
int beside() {
    const Vec3 eye{0,0,0}, hand{.2f,-.45f,-.45f};
    // A wall across the way at z=-`far`, so high and so thick, and the ground
    const auto wall=[](float far, float high, float thick) {
        return [=](Vec3 a, Vec3 b, Vec3* at) {
            float first=2;
            const auto side=[&](float u, bool in) { if (in && u>=0 && u<first && u<=1) first=u; };
            const Vec3 d=b-a;
            for (float z:{-far,-far-thick}) if (d.z!=0) { const float u=(z-a.z)/d.z; side(u,a.y+d.y*u<floorY+high); }
            if (d.y!=0) { const float u=(floorY+high-a.y)/d.y, z=a.z+d.z*u; side(u,z<-far && z>-far-thick); }
            if (d.y!=0) side((floorY-a.y)/d.y,d.y<0);
            if (first<=1) *at=a+d*first;
            return first<=1;
        };
    };
    const auto at=[&](float metres) { return Normalize(Vec3{0,floorY,-metres}-hand); };
    for (const float metres:{6.f,9.f,14.f}) {
        const auto open=ground(hand,at(metres),floorY,55,plain);
        const auto low=ground(hand,at(metres),floorY,55,wall(.9f,1.15f,.3f),&eye);
        CHECK(low.found && low.passed && !low.cut && length(low.spot-open.spot)<.4f);
        CHECK(low.over.y>floorY+1.15f && low.over.z<-.9f && low.over.z>-1.6f);
        // (what he can't see behind it he can't mean, nor what is behind a wall)
        const auto high=ground(hand,at(metres),floorY,55,wall(.9f,2.5f,.3f),&eye);
        CHECK(high.found && !high.passed && high.spot.z>-.9f);
        const auto far=ground(hand,at(metres),floorY,55,wall(3,1.15f,.3f),&eye);
        CHECK(far.found && !far.passed && far.spot.z>-3.4f);
    }
    const auto behind=ground(hand,at(1.4f),floorY,55,wall(.9f,1.15f,.3f),&eye);
    CHECK(behind.found && !behind.passed && behind.spot.z>-1);
    // What he throws flies over it, however high: within four metres nothing holds the line, and it goes round the edge. The next wall does, and what is at his feet stays there.
    for (const float metres:{6.f,9.f,14.f}) for (const float far:{.9f,2.f,3.f}) for (const float high:{1.15f,2.5f}) {
        const auto open=ground(hand,at(metres),floorY,55,plain), lob=ground(hand,at(metres),floorY,55,wall(far,high,.3f),&eye,4);
        CHECK(lob.found && lob.passed && !lob.cut && length(lob.spot-open.spot)<.1f);
        CHECK(std::abs(lob.met.z+far)<.05f && lob.over.y>floorY+high && lob.over.y<floorY+high+.3f && lob.over.z<-far && lob.over.z>-far-.3f);
    }
    const auto next=ground(hand,at(9),floorY,55,wall(5,1.15f,.3f),&eye,4), feet=ground(hand,at(1.4f),floorY,55,wall(.9f,1.15f,.3f),&eye,4);
    CHECK(next.found && !next.passed && next.spot.z>-5 && next.spot.z<-4.3f);
    CHECK(feet.found && !feet.passed && feet.spot.z>-1);
    // The farthest place on a line that goes farther
    const auto cut=ground(hand,Normalize(Vec3{0,.15f,-1}),floorY,40,plain);
    CHECK(cut.found && cut.cut && std::abs(cut.spot.z+40)<.6f);
    CHECK(!ground(hand,at(20),floorY,40,plain).cut);
    return 0;
}

// The line's end goes along with a newer hand (stereo::Pointed) as if the ground had been met anew.
int newer() {
    const Vec3 from{.2f,-.3f,.4f};
    for (float down:{.25f,.14f,.09f,.06f,.03f}) for (float turn:{-.03f,0.f,.04f}) for (float sink:{-.01f,0.f,.01f}) {
        const auto way=[&](float t, float d) { return Vec3{std::sin(t)*std::cos(d),-std::sin(d),-std::cos(t)*std::cos(d)}; };
        const auto meets=[&](Vec3 to) { return ground(from,to,floorY,55,plain).spot; };
        const auto spot=meets(way(.3f,down));
        const auto pointed=follows(from,way(.3f,down),spot,true,1);
        fsw::stereo::pointing=way(.3f+turn,down+sink);
        const auto now=meets(fsw::stereo::pointing), shown=spot+pointed.shift();
        CHECK(length(now-shown)<.15f+.25f*length(now-spot));
        fsw::stereo::pointing={};
        CHECK(length(pointed.shift())==0);  // (no hand: it stays)
        fsw::stereo::pointing=way(.3f+turn,down+sink);
        CHECK(length(follows(from,way(.3f,down),spot,true,0).shift())==0);  // (at rest as well)
    }
    fsw::stereo::pointing={};
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    const bool print=argc>1 && !std::strcmp(argv[1],"numbers");
    if (words() || lines() || newer() || beside() || scenes() || twoSteps() || throws(print) || throws(false,far15) || reasons() || many(print ? 6000 : 400,print) || missing(print ? 3000 : 300,print) || idle(print ? 10 : .5f,print,false) ||
        idle(print ? 10 : .5f,print,true) || idle(print ? 10 : .5f,print,true,true) || idle(print ? 10 : .5f,print,false,false,true) || waysOut()) return 1;
    for (float m:{5.f,15.f,30.f}) {
        const auto a=still(m,true), b=still(m,false);
        if (print) std::printf("a still hand at %2.0f m: the mark spreads %.1f cm (worst %.0f), before %.1f cm (worst %.0f)\n",m,b.cm,b.worst,a.cm,a.worst);
        CHECK(b.cm<a.cm);
    }
    CHECK(delay(30)<12 && delay(90)<12);
    for (float seconds:{.7f,.35f,.12f}) CHECK(swing(20,seconds,false).ms<35);
    if (print) for (float v:{10.f,30.f,90.f}) std::printf("the mark behind a hand at %.0f degrees a second: %.0f ms\n",v,delay(v));
    if (print) for (float metres:{5.f,10.f,20.f,40.f}) for (float seconds:{.7f,.35f,.12f}) {
        const auto far=swing(metres,seconds,false), side=swing(std::min(metres,11.f),seconds,true);
        std::printf("a swing by %2.0f m in %.2f s: the mark is there %3.0f ms after the hand (at most %.1f m past it); sideways %3.0f ms (%.1f m)\n",metres,seconds,far.ms,far.over,side.ms,side.over);
    }
    return 0;
}
