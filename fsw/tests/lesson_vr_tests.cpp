// The lessons' words in the headset: which instruction stands for a picture, a spoken line or a goal of the script, and that the sign it names is the one
// that is taken; and the keys at the wrist that it names.
#include "game/lesson_vr.h"
#include "game/vr_own_rifle.h"
#include "platform/xr_memory.h"
#include "platform/xr_performer.h"
#include "platform/xr_signs.h"
#include <cstdio>
#include <string>

using namespace fsw::xr;
using namespace fsw::xr::lesson;
namespace pf=fsw::xr::performer;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)

// The sign that is taken from a movement of the right arm (or both)
static Sign takes(const pf::Movement& m, bool both, bool throws=false) {
    pf::Man man;
    Signs signs;
    Signs::In in;
    in.tall=man.tall;
    in.marked=true;
    in.throws=throws;
    Fingers fingers[2];
    HandMemory memory[2];
    Sign got=Sign::None;
    const float end=m.keys.back().at+2;
    double tick=0;
    for (int n=0;n<int(end*90);++n) {
        const float t=n/90.f;
        Sample s;
        s.focused=true;
        s.time=t+10;
        s.frame=n;
        for (int i:{0,1}) {
            const auto j=pf::joints(man,pf::at((i || both) ? m.keys : pf::rest().keys,t-.5f),i);
            if (!fingers[i].read(j,s.hand[i])) return Sign::None;
            memory[i].update(s.hand[i],i,s.head,s.time,false);
        }
        for (;tick<=t;tick+=1/60.)
            if (const auto now=signs.update(s,in).sign; now!=Sign::None && got==Sign::None) got=now;
    }
    return got;
}

int main() {
    // The original's pictures
    for (int n=0;n<PictureCount;++n) CHECK(lookup("p"+std::string(guides[n].icon)+"Icon.tga")==Prompt(n));
    CHECK(lookup("pHUD_SHIELDIcon.tga")==Count && lookup("")==Count);
    // What a picture of a button means now. Hands show the place first, then the sign for it.
    const Asks none, marked{true,Count,Sign::MoveOut,true}, faces{true,Count,Sign::Face,false};
    CHECK(context(Action,false,false,false,true,none)==Mark && context(Action,false,false,false,true,marked)==Action);
    CHECK(context(Move,false,false,false,true,none)==Mark && context(Move,false,false,false,true,marked)==Action);
    CHECK(context(Bound,false,false,false,true,none)==Mark && context(Bound,false,false,false,true,marked)==Bound);
    CHECK(context(Action,false,false,false,false,none)==Action && context(Move,false,false,false,false,none)==Move);
    CHECK(context(Action,false,false,false,true,faces)==Face);
    CHECK(context(Bound,true,false,false,true,none)==Suppress && context(Action,true,false,false,true,none)==Fire);
    CHECK(context(Move,true,false,false,true,none)==Aim && context(North,true,false,false,true,none)==Aim);
    CHECK(context(Action,false,true,false,true,none)==Page && context(Cancel,false,true,false,true,none)==Close &&
          context(Camera,false,true,false,true,none)==Pan && context(Zoom,false,true,false,true,none)==MapZoom &&
          context(Switch,false,true,false,true,none)==Help && context(Target,false,true,false,true,none)==Recon);
    CHECK(context(Up,false,false,true,true,none)==Support && context(Left,false,false,true,true,none)==Frag &&
          context(Right,false,false,true,true,none)==Smoke && context(Down,false,false,true,true,none)==Launcher);
    // Every instruction has words, and the sign that it names is the one that is taken from an arm that does it.
    for (const auto& g:guides) CHECK(g.hands && *g.hands && (g.touch || g.sign==Sign::Cancel) && g.tile<int(std::size(tiles)));
    const struct { Prompt prompt; pf::Movement movement; bool both=false; } does[]{
        {Action,pf::moveOut()},{Bound,pf::coverMyMove()},{Cancel,pf::halt()},{Cover,pf::takeCover()},{Face,pf::face()},{West,pf::face()},
        {Fire,pf::fire()},{Suppress,pf::fire(5)},{CeaseFire,pf::ceaseFire()},{Unmark,pf::crossed(),true},{Throw,pf::throwing()}};
    for (const auto& d:does) {
        const auto got=takes(d.movement,d.both,d.prompt==Throw);
        if (got!=guides[d.prompt].sign) std::fprintf(stderr,"\"%s\" is taken as %d\n",guides[d.prompt].hands,int(got));
        CHECK(got==guides[d.prompt].sign);
    }
    for (int n=0;n<Count;++n) {
        bool shown=guides[n].sign==Sign::None || (n>=North && n<=West);
        for (const auto& d:does) shown|=d.prompt==n;
        CHECK(shown);
    }
    // The spoken lines
    CHECK(spoken(u"Try the right analog stick.")==Camera && spoken(u"Press and hold the Triangle button.")==Asset);
    CHECK(wording(u"press the X button to give the order",true)==u"stretch your arm out that way, hand flat, to give the order");
    CHECK(wording(u"Press the X button to send your team to the corner.",true)==u"Raise your arm and swing it forward to send your team to the corner.");
    CHECK(wording(u"then press and hold the X button",true)==u"then tap your helmet twice");
    CHECK(wording(u"Aim the grenade cursor at the target, then press the X button to deploy it.",true)==
          u"Aim the grenade cursor at the target, pinch to hold it there, then draw your arm back and throw.");
    CHECK(wording(u"Press and hold the Triangle button",false)==u"Hold Y" && wording(u"Cover the road.",true)==u"Cover the road.");
    indexButtons=true;
    CHECK(wording(u"Press the Triangle button",false)==u"Tap left B" && std::string_view(controller(Soldier))=="Hold left A");
    indexButtons=false;
    // The keys at the wrist that an instruction names
    charlie=true;
    currentTeam=1;
    CHECK(key(Switch)==6 && tiles[key(Switch)].team==2);
    currentTeam=2;
    CHECK(tiles[key(Switch)].team==1 && tiles[key(Asset)].team==3);
    currentTeam=1;
    {
        // ONE stays on through what the hand does next, until it is poked again; OK fires for the one man.
        Sample s;
        s.focused=true;
        const pf::Man man;
        pf::ArmPose reads;
        for (float up=-60;up<20 && !wristVisible(s);up+=2) for (float roll=-180;roll<180 && !wristVisible(s);roll+=15) {
            reads=pf::straight(-35,up,.62f,roll);
            Fingers read;
            CHECK(read.read(pf::joints(man,reads,0),s.hand[0]));
        }
        CHECK(wristVisible(s));
        auto& h=s.hand[1];
        h.valid=true;
        Controls controls;
        uint16_t pressed=0;
        const auto poke=[&](const Tile& t) {
            pressed=0;
            for (int i=0;i<110;++i) {
                h.tip=TransformPoint({t.x,t.y,i<40 ? .09f : i<50 ? .009f*(50-i) : i<70 ? 0 : std::min(.09f,.004f*(i-70))},wristFrame(s));
                PadState pad;
                controls.update(s,pad,1,false);
                pressed|=pad.buttons;
                if (i==109) return pad.buttons;
            }
            return uint16_t(0);
        };
        CHECK(poke(tile(key(Soldier)))==kR1 && pressed==kR1);
        CHECK(poke(tile(key(WristOK)))==kR1 && pressed==(kR1|kCross));
        CHECK(!poke(tile(key(Soldier))));
        CHECK(!poke(tile(key(Up))) && pressed==kUp);
    }
    charlie=false;
    currentTeam=0;
    {
        // His own rifle, which no lesson of the original's is about
        using At=OwnRifle::At;
        OwnRifle own;
        bool raised=false, changed=false;
        OwnRifle::Now now;
        now.rounds={30,30,120,false,reload::Carbine};
        const auto runs=[&](float seconds) { for (int i=0;i<int(seconds*60);++i) own.update(now,raised,changed,1/60.f); };
        runs(5);
        CHECK(!own.about());  // nowhere to fire it
        now.may=true;
        runs(2);
        CHECK(!own.about());
        runs(1);
        CHECK(own.shows==Shoulder);
        runs(20);
        CHECK(!own.about() && !raised);  // he has seen it
        own.rest();
        runs(3);
        CHECK(own.shows==Shoulder);  // the next level offers it again
        now.up=true;
        runs(1);
        CHECK(raised && own.news && own.did && own.shows==Count);
        runs(2);
        CHECK(!own.about());
        // A magazine that the soldier changes by himself teaches nothing
        now.rounds.clip=4;
        now.rounds.loads=true, now.at=At::Comes;
        runs(1);
        now.at=At::Seats, runs(.3f);
        now.rounds.loads=false, now.rounds.clip=30, now.at=At::Gun;
        runs(1);
        CHECK(!changed && !own.about());
        // One that runs low while the rifle is up
        own.news=false;
        now.rounds.clip=6, runs(1);
        CHECK(!own.about());
        now.rounds.clip=5, runs(.1f);
        CHECK(own.shows==Prompt::Magazine);
        now.up=false, runs(2);
        CHECK(own.shows==Prompt::Magazine);  // (his hand is on its way to the belt)
        now.may=false, runs(.5f);
        CHECK(own.shows==Prompt::Magazine);
        now.may=now.up=true;
        now.at=At::Hand, now.rounds.loads=true, runs(1);
        CHECK(own.shows==Prompt::Magazine && !changed);
        now.at=At::Seats, runs(.2f);
        CHECK(changed && own.news && own.did);
        now.rounds.loads=false, now.rounds.clip=30, now.at=At::Gun, runs(2);
        CHECK(!own.about());
        now.rounds.clip=0, runs(5);
        CHECK(!own.about());  // he knows
        // In a lesson after the first rounds; not with nothing left to change it for, and not where the soldier does it
        changed=false;
        now.drill=true, now.rounds.clip=28, runs(1);
        CHECK(!own.about());
        now.rounds.clip=27, runs(.1f);
        CHECK(own.shows==Prompt::Magazine);
        now.rounds.spare=0, runs(.1f);
        CHECK(!own.about());
        now.rounds.spare=30, now.byHand=false, runs(1);
        CHECK(!own.about());
        now.byHand=true, runs(.1f);
        CHECK(own.shows==Prompt::Magazine);
        now.up=false, runs(4);
        CHECK(!own.about());  // he has put it down
    }
    return 0;
}
