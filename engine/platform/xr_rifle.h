#pragma once
// The player's own rifle. It is up while he holds his hands as one holds a rifle: the trigger hand before its shoulder and half closed, the other one
// farther out under the fore-end, any way, on a line to about where he looks. More isn't asked of hands that hold nothing but air. One of them hides the
// other from the cameras most of the time, so the line goes on with what is left: the shoulder, the hand that is seen, and how the other one was to them.
#include "platform/rifle_input.h"
#include "platform/xr_fingers.h"
#include "platform/xr_magazine.h"
#include "platform/xr_place.h"
#include "platform/xr_preferences.h"
#include "platform/xr_signs.h"
#include <algorithm>
#include <cstdio>

namespace fsw::xr {
// The index finger pulls: it curls, against where it was at rest. Nobody holds air with a straight finger, nor curls it into a fist.
struct TriggerFinger {
    float rest=1, is=1, slow=1, since=0;
    bool pulled=false;
    // 1 straight .. .35 closed
    static float straight(const Hand& h) {
        const auto* p=h.joints;
        const float arc=length(p[8]-p[7])+length(p[9]-p[8])+length(p[10]-p[9]);
        return arc>.02f ? length(p[10]-p[7])/arc : 1;
    }
    void begin(const Hand& h) { rest=is=slow=straight(h), pulled=false, since=0; }
    // Once for each picture that shows the hand. True once for each pull. (Cameras now and then see a finger straight for a moment that isn't: its rest
    // goes up slowly.)
    bool operator()(const Hand& h, float dt, bool stays=false) {
        is+=(straight(h)-is)*(1-std::exp(-dt/.022f));
        const float rate=(is-slow)/.06f;  // (a second)
        slow+=(is-slow)*(1-std::exp(-dt/.06f));
        rest+=(is-rest)*(1-std::exp(-dt/(is>rest ? .35f : pulled ? stays ? 30.f : 4.f : 1.2f)));
        since+=dt;
        if (pulled) {
            if (is>rest-.07f || rate>1.1f) pulled=false, since=0;
            return false;
        }
        return pulled=is<rest-.14f && rate<-.25f && since>.08f;
    }
};

struct Rifle {
    static constexpr float kKept=.25f;      // and still for so long, once, before the other one can fetch a magazine
    static constexpr float kSunk=.4f;       // so long both hands may be out of sight; then it goes down (.35 s later, if none is seen by then)
    static constexpr float kHeld=.45f;      // before a finger can fire it
    static constexpr float kReady=.22f;     // so long the hands hold it before it is up
    bool raised=false, refused=false;       // it is up; he has pulled the trigger where the game lets nobody fire (for one tick)
    float ready=0;                          // 0..1: on its way up
    uint16_t consumed=0;
    Vec3 line{0,0,-1};                      // LOCAL
    Vec3 direction{};                       // the same in the level
    Torso torso;
    Magazine magazine;
    Rounds rounds;                          // (as the game had them in the last tick)
    struct Try { char text[160]{}; } tried;  // what came of the last time that hands were about to take it up, for the log: until that is told
    double gave[2]{-1,-1};                  // since when each hand had let go of it when it went down the last time
    float through=0, nearest=1;             // while it is up: seconds with the sights before the eye, and how near that came to their line, metres (avatar.h)

    static int side() { return preferences.leftRifle ? 0 : 1; }  // of the trigger hand
    double came() const { return began; }  // when it came up
    // How far the index finger has pulled (for the picture)
    float squeezes() const { return !raised ? 0 : keyed ? (keys&(side() ? kCross : kL1) ? 1.f : 0.f) : std::clamp((finger.rest-finger.is)/.14f,0.f,1.f); }
    // Once for each picture
    void picture(const Sample& s) {
        const float dt=last>0 && s.time>last && s.time-last<.3 ? float(s.time-last) : 0.f;
        last=s.time;
        if (!may || !s.focused) { lower(); return; }
        grace=std::max(0.f,grace-dt);
        torso.update(s,place.tall,dt);
        const int i=side();
        const auto &hand=s.hand[i], &other=s.hand[1-i];
        if (!hand.tracked) return controller(s,hand,dt);
        const bool sees=hand.valid && hand.unseen<=0, seen=other.tracked && other.valid && other.unseen<=0;
        gone=sees ? 0 : gone+dt, away=seen ? 0 : away+dt;
        const Hand h=hand.settled(), o=other.settled();
        const auto look=s.head.Row(2)*-1;
        const Vec3 butt=torso.shoulder(i)+torso.axes.Row(0)*(i ? -.035f : .035f)+torso.front*.03f;
        const auto from=h.joints[0]-butt, lever=length(from)>.03f ? Normalize(from) : line;
        const float size=torso.arm/.59f, more=raised ? .10f : 0;
        // The trigger hand is before its shoulder (metres of a man with arms of .59),
        const auto d=(h.joints[1]-torso.shoulder(i))*(1/size);
        const float out=(i ? 1 : -1)*Dot(d,torso.axes.Row(0)), ahead=Dot(d,torso.front);
        const auto before=[&](float more) { return out>-.32f-more && out<.19f+more && d.y>-.36f-more && d.y<.17f+more && ahead>-.02f-more && ahead<.46f+.5f*more; };
        const bool near=before(more);
        // the other one farther out, about where he looks,
        const auto to=o.joints[0]-h.joints[0], whole=o.joints[0]-butt;
        const float reach=length(to)/size, across=Dot(way(h,o,butt),look), beside=length(Cross(from,Normalize(whole)))/size;
        // (A hand that leaves the rifle turns the line alone; who aims elsewhere moves both.)
        const bool rested=length(d-rests)<.05f;
        const bool leaves=raised && ((rested && length(way(h,o,butt)-lever-usual)>.45f) || (seen && Magazine::toPouch(s,o.joints[0],i==1)<reload::kReach));
        const bool under=!leaves && reach>.125f-.4f*more && reach<.64f+more && across>(raised ? .48f : .82f) && Dot(whole,whole)>Dot(from,from) && beside<(raised ? .24f : .135f);
        // and neither is it held flat, nor the other one across the chest, as one reads the display at the wrist.
        const auto along=Normalize(o.joints[12]-o.joints[1]);
        const bool reads=i && s.watch && Dot(along,torso.axes.Row(0))>.70f;
        const bool closed=h.reach<(raised ? 1.86f : 1.74f);
        // How the trigger hand lies on the grip, in the rifle's axes: its fingers and its palm. One that is raised, or makes a sign before the chest, has turned
        // by more than fifty degrees from there.
        const auto axis=[&](Vec3 v) {
            const auto right=Normalize(Cross({0,1,0},line*-1)), up=Cross(line*-1,right);
            return Vec3{Dot(v,right),Dot(v,up),-Dot(v,line)};
        };
        const auto fingers=Normalize(h.joints[12]-h.joints[1]);
        const Vec3 lie[]{axis(fingers),axis(Normalize(Cross(h.joints[7]-h.joints[22],fingers)))};
        const bool turned=raised && sees && std::min(Dot(lie[0],Normalize(lies[0])),Dot(lie[1],Normalize(lies[1])))<.6f;
        const auto calm=[](const Hand& x) { return Dot(x.speed,x.speed)<.75f*.75f; };
        if (!raised) {
            const bool good=hand.there() && other.there() && gone<.4f && away<.4f && near && under && closed && !reads && calm(hand) && calm(other);
            if (good && ready<=0) line=way(h,o,butt), turns=0;
            ready=std::clamp(ready+(good ? dt/kReady : -dt/.2f),0.f,1.f);
            if (good) turn(way(h,o,butt),dt);
            // (hands that are nearly right: he means it)
            const bool means=near && reach>.08f && reach<.75f && across>.55f && hand.there() && other.there();
            attempt(means,ready>=1,dt,!(gone<.4f) ? "his trigger hand isn't seen" : !(away<.4f) ? "his other hand isn't seen" : !closed ? "the trigger hand is too open" :
                    reads ? "he reads his wrist" : !calm(hand) || !calm(other) ? "a hand moves too fast" : reach<=.125f || reach>=.64f ? "the hands are too close or too far apart" :
                    across<=.82f ? "he looks elsewhere" : beside>=.135f ? "hands and shoulder are not on a line" : nullptr);
            if (ready<1) return;
            raised=true;
            begin();
            bad=off=outside=back=slack=0;
            low=false;
            steady=kept=held_=rests_=0, aimed=aims=9;
            grasped=carried=s.time;
            lay=o.joints[0], stood=rests=d;
            pulls=loads=0;
            grips=0, pulled=-1;
            finger.begin(h);
            lies[0]=lie[0], lies[1]=lie[1];
            bias=usual=line-lever;
        } else {
            // A hand that the cameras lost on its way down is down, unless the other one shows that it is only the rifle that points lower.
            const auto fell=[](const Hand& x, float since) { return since>.12f && x.speed.y<-.35f; };
            // Neither is one that is gone together with the other: hands that hold a rifle are rarely both hidden, and never for long.
            const bool sunk=std::min(gone,away)>kSunk && !magazine.busy();
            const bool left=!hand.there() || gone>1.1f || sunk || (fell(hand,gone) && !(seen && under)) || (sees && (!near || !closed || turned)), beyond=seen && !under;
            const bool brings=magazine.at==Magazine::At::Hand;
            const bool lost=!other.there() || away>(brings ? 6.f : 2.5f) || (fell(other,away) && !preferences.manualReload);
            if (seen) low=Dot(to-line*Dot(to,line),torso.axes.Row(1))<-.10f;
            off=beyond ? off+dt : 0;
            // (that one may go down for a new magazine,
            // and up at the bolt before it holds the rifle again)
            const bool fetches=(preferences.manualReload && low && off<3 && (!sees || length(d-stood)<.16f)) || ((magazine.busy() || (magazine.seated && magazine.since<.8f)) && off<6);
            // (what isn't seen doesn't speak for it. A hand that is seen again somewhere else let go of it when the cameras lost it.)
            if (sees && near && closed && !turned) grasped=s.time;
            if (seen && under) carried=s.time;
            if (bad<=0) gives=left ? grasped : beyond || lost ? carried : s.time;
            if (left || lost || (beyond && !fetches)) bad+=left && sees && length(d-rests)>.28f ? 3*dt : turned ? 2*dt : dt;
            else if (sees) bad=std::max(0.f,bad-2*dt);
            if (sees && seen && near && closed && !turned) for (int k:{0,1}) lies[k]=lies[k]+(lie[k]-lies[k])*(1-std::exp(-dt/.6f));
            // (hands that are only near it now and then are about something else)
            if (sees && seen && !fetches) slack=under && before(.02f) && beside<.16f ? 0 : slack+dt;
            if (bad>.35f || slack>1.1f) { lower(); return; }
            bool returns=false;
            if (under && seen) {
                if (outside>.12f && (back+=dt)>.07f) returns=true, outside=0;
                else if (outside<=.12f) outside=back=0;
            } else if (low && (beyond || away>.25f)) outside+=dt, back=0;
            // (who lowers the rifle takes both hands down, who talks with his hands moves both)
            const auto still=[](const Hand& x) { return Dot(x.speed,x.speed)<.35f*.35f; };
            const bool stays=gone<.5f && (!sees || (before(.03f) && h.reach<1.76f)) && still(h);
            steady=stays && rested ? steady+dt : 0;
            if (sees && Dot(h.speed,h.speed)>.5f*.5f) kept=held_=0;
            else if (sees && seen) {
                const bool both=under && still(h) && still(o);
                if (kept<kKept) kept=both ? kept+dt : 0;
                held_=both ? held_+dt : 0;
            }
            // (he fetches one that goes there from the fore-end, while the rifle stays where it is)
            aimed=held_>=.5f ? 0 : aimed+dt;
            if (left_=under && seen ? 0 : left_+dt;left_<=0) stood=d, lay=lay+(o.joints[0]-lay)*(1-std::exp(-dt/.4f)), aims=aimed;
            // (or he takes it from his eye meanwhile: it has just been held by both, comes to rest somewhat lower, and the other hand closes at the pouch)
            rests_=stays ? rests_+dt : 0;
            const bool sinks=aims<.4f && rests_>.12f && length(d-stood)<.16f && o.reach<1.3f;
            // With an empty one there is nothing to lose: he may take it from his eye and reach for the belt in one movement. So he may while he is shown how.
            const bool means=magazine.open || magazine.shown;
            magazine.steady=left_<1.3f && length(o.joints[0]-lay)>.13f &&
                            (means ? gone<.5f && (!sees || before(.03f)) : sinks || (steady>std::max(.2f,left_-.2f) && kept>=kKept && length(d-stood)<.065f));
            magazine.update(s,o,o.joints[0],i==1,seen,under,returns && (kept>=kKept || magazine.shown),axes(h.joints[1]+((h.joints[7]+h.joints[22])*.5f-h.joints[1])*.9f),rounds,preferences.manualReload,dt);
        }
        // The line of both hands and the shoulder, or of what is seen of them. (From the one to the other it may leap: nobody has moved.)
        if (const int now=sees+2*(seen && under); now!=from_) from_=now, turns=0, moves=0;
        if (sees && seen && under) {
            const auto now=way(h,o,butt);
            bias=bias+((now-lever)-bias)*(1-std::exp(-dt/.25f));
            usual=usual+((now-lever)-usual)*(1-std::exp(-dt/(rested ? 1.5f : .12f)));
            turn(now,dt);
        } else if (sees) {
            if (leaves) bias=usual;
            turn(Normalize(lever+bias),dt);
        }
        else if (seen && under && gone>.05f) turn(Normalize(whole),dt);
        if (!leaves) rests=rests+(d-rests)*(1-std::exp(-dt/.4f));
        // A shot that he didn't mean is worse than one that doesn't come: he has held it as one who shoots does, and holds it so now. (What was pulled a moment
        // before that counts as soon as he has.)
        const bool holds=near && closed && calm(hand) && length(d-rests)<.10f && (under || !seen) && from_!=0;
        grips=!holds ? std::max(0.f,grips-4*dt) : seen || grips>0 ? std::min(grips+dt,1.f) : 0;
        if (sees && finger(h,dt,rounds.automatic)) pulled=s.time;
        if (grips>=kHeld && s.time-pulled<.35) ++pulls, pulled=-1;
        curls=finger.pulled && (holds || gone>0) && gone<.25f;
    }
    // Once a tick. `embodied`: he is a soldier in the level; `holds`: one with a rifle, and his hands are about nothing else; `fires`: he may shoot now
    uint32_t update(const Sample& s, bool embodied, bool holds=true, bool fires=true, const Rounds& has={}) {
        using namespace input::rifle;
        consumed&=s.buttons;
        refused=false;
        rounds=has;
        const bool active=embodied && s.focused && preferences.ownFire;
        may=active && holds;
        if (!may) lower();
        // (while it isn't in his hands the soldier changes the magazine himself, when he needs to)
        const uint32_t base=active ? held|(preferences.manualReload && (raised || grace>0) ? manual : 0) : 0;
        if (!raised) return std::exchange(ends,false) && base ? base|raise|aim(told) : base;
        ends=false;
        direction=Normalize(TransformVector(line,s.reference));
        if (!(Dot(direction,direction)>.99f)) return base;
        if (keyed) {
            const uint16_t shoots=side() ? kCross : kL1, changes=side() ? kSquare : kTriangle;
            const uint16_t now=s.buttons&(shoots|changes), fresh=uint16_t(now&~keys);
            consumed|=now;
            if (!settled) settled=!now;
            else pulls+=(fresh&shoots)!=0, loads+=(fresh&changes)!=0;
            keys=now;
        }
        bool shoot=std::exchange(pulls,0)>0;
        if (std::exchange(loads,0)>0 && preferences.manualReload) magazine.whole(rounds);
        if (!fires) { refused=shoot, runs=false; return base; }
        if (std::exchange(magazine.wants,false)) return base|input::rifle::reload;
        // One pull while the new magazine goes in still counts when it is, if he hasn't waited long.
        if (magazine.busy() || rounds.loads) {
            if (shoot) early=s.time;
            runs=false;
            return base;
        }
        shoot|=s.time-std::exchange(early,-1)<.6;
        // (a machine gun: until the finger opens again, or is lost)
        const bool fires_=rounds.automatic && (shoot || (runs && (keyed ? (keys&(side() ? kCross : kL1))!=0 : curls)));
        if ((shoot || fires_) && rounds.known() && rounds.clip<=0) { magazine.clicked+=shoot || runs, runs=false; return base; }
        if (rounds.automatic && (fires_ || runs)) {
            const bool begins=fires_ && !runs, stops=!fires_;
            runs=fires_;
            if (!begins && !stops && s.time-since<.2) return base;
            told=direction, since=s.time, shots+=begins;
            return base|(stops ? raise : fire)|aim(direction);
        }
        // Between the shots the soldier is told where it points, so that he stands behind it when one comes.
        const bool turned=Dot(direction,told)<.94f && s.time-since>.25;
        if (!shoot && !turned && s.time-since<1.5) return base;
        told=direction, since=s.time, shots+=shoot;
        return base|(shoot ? fire : raise)|aim(direction);
    }
    void lower() {
        if (raised) {
            grace=1, gave[side()]=std::min(gives,grasped), gave[1-side()]=std::min(gives,carried);
            std::snprintf(tried.text,sizeof tried.text,"down after %.1f s: %d pulls, %d magazines, %.1f s through the sights, the eye %.0f cm from them at its nearest",last-began,shots,magazine.seated-seats,through,
                          100*nearest);
        }
        magazine.lower();
        early=since=-1;
        ends|=runs;
        raised=keyed=settled=curls=runs=false;
        ready=bad=0;
        pulls=loads=0;
        keys=0;
    }

private:
    double last=-1, began=0;
    int shots=0, seats=0;
    void begin() { began=last, shots=0, seats=magazine.seated, through=0, nearest=1; }
    float gone=0, away=0, bad=0, off=0, outside=0, back=0, slack=0;
    int pulls=0, loads=0;
    float grace=0, steady=0, kept=0, left_=0;  // since it went down; the trigger hand stays where it is, both have held it
    float held_=0, aimed=9, aims=9, rests_=0;  // both hold it still; since they last did so for half a second: now, and as the other one left; the trigger hand is at rest
    float grips=0;
    double pulled=-1;   // the finger did, and it isn't a shot yet
    double early=-1, since=-1;  // a pull that came too soon; the game was told where it points
    Vec3 told;
    bool may=false, keyed=false, settled=false, low=false;
    bool curls=false, runs=false, ends=false;  // the finger is still bent; a machine gun fires; and did when it went down, which the game has to hear
    uint16_t keys=0;
    Vec3 lies[2];     // the trigger hand's fingers and palm in the rifle's axes, while it holds it
    double gives=-1;  // since when it doesn't, or the other one
    double grasped=-1, carried=-1;  // when the one and the other were last seen where they belong
    Vec3 rests;       // of the trigger hand before the shoulder, over the last half second
    Vec3 stood, lay;  // where the trigger hand was, and the other one, as that left the fore-end
    Vec3 bias{}, usual{};  // the line beside the way from the shoulder to the trigger hand: now, and over the last seconds
    struct Was { Vec3 way; double at=0; } past[32];  // (a quarter of a second at 120 Hz)
    unsigned turns=0;
    double clock=0;
    int from_=0;    // which hands the line is made of
    float moves=0;
    TriggerFinger finger;

    // One time that he brings his hands up: how long it took, or what kept it from coming up
    float means_=0, idle_=0;
    std::pair<const char*,float> lacks[8]{};
    void attempt(bool means, bool up, float dt, const char* lack) {
        if (means) {
            means_+=dt, idle_=0;
            if (lack) for (auto& l:lacks) if (!l.first || l.first==lack) { l.first=lack, l.second+=dt; break; }
        } else if (means_>0) idle_+=dt;
        if (!up && idle_<.5f) return;
        const auto* most=std::max_element(std::begin(lacks),std::end(lacks),[](const auto& a, const auto& b) { return a.second<b.second; });
        if (up) std::snprintf(tried.text,sizeof tried.text,"up after %.2f s%s%s",means_,most->second>.1f ? ", held up: " : "",most->second>.1f ? most->first : "");
        else if (means_>.35f) std::snprintf(tried.text,sizeof tried.text,"not up in %.1f s: %s",means_,most->first ? most->first : "not held long enough");
        means_=idle_=0;
        std::fill(std::begin(lacks),std::end(lacks),std::pair<const char*,float>{});
    }
    // The rifle's axes in the hand at its grip
    Mat4 axes(Vec3 palm) const {
        const auto back=line*-1, right=Normalize(Cross({0,1,0},back)), up=Cross(back,right);
        return frame(right,up,back,palm-right*(side() ? .018f : -.018f)-up*.010f-back*.010f);
    }

    static Vec3 way(const Hand& h, const Hand& o, Vec3 butt) { return Normalize(Normalize(o.joints[0]-h.joints[0])*.45f+Normalize(o.joints[0]-butt)*.55f); }
    // Still while the hands only tremble, close behind them when they go somewhere: a tremor is back where it was within a ninth of a second, or two (HandRay)
    void turn(Vec3 to, float dt) {
        clock+=dt;
        const unsigned kept=std::min<unsigned>(turns,std::size(past));
        const auto raw=[&](unsigned ago) { return ago && kept ? past[(turns-std::min(ago,kept))%std::size(past)].way : to; };
        const auto here=raw(0)+raw(1)+raw(2);
        float gone=0;
        unsigned k=1;
        for (double ago:{.11,.22}) {
            while (k<kept && clock-past[(turns-k)%std::size(past)].at<ago-1e-4) ++k;
            gone=std::max(gone,length(here-raw(k)-raw(k+1)-raw(k+2))/3);
        }
        const bool known=kept && clock-past[(turns-kept)%std::size(past)].at>.12;
        // (and until they have come to rest)
        moves=std::max(known ? std::clamp((gone-.024f)/.012f,0.f,1.f) : 0,moves-dt/.16f);
        line=Normalize(line+(to-line)*(1-std::exp(-dt*(2.5f+45*length(to-line)+70*moves))));
        past[turns++%std::size(past)]={to,clock};
    }
    // A controller's grip is squeezed before the shoulder: its own line is the rifle's.
    void controller(const Sample& s, const Hand& h, float dt) {
        const int i=side();
        const auto d=h.grip.Translation()-torso.shoulder(i), to=h.aim.Row(2)*-1;
        const float out=(i ? 1 : -1)*Dot(d,torso.axes.Row(0)), ahead=Dot(d,torso.front), more=raised ? .10f : 0;
        const bool good=h.valid && h.squeeze && out>-.34f-more && out<.24f+more && d.y>-.30f-more && d.y<.32f+more && ahead>-.05f-more && ahead<.50f+more &&
                        Dot(to,s.head.Row(2)*-1)>(raised ? .35f : .55f);
        if (good) {
            if (!raised) line=to, settled=false, pulls=loads=0, begin();
            raised=keyed=true;
            ready=1, bad=0;
            line=Normalize(line+(to-line)*(1-std::exp(-dt*(30+400*length(to-line)))));
            const auto& o=s.hand[1-i];
            const auto grip=o.grip.Translation(), gun=h.grip.Translation();
            const auto off=grip-gun-line*Dot(grip-gun,line);
            const bool under=o.valid && Dot(grip-gun,line)>.12f && Dot(off,off)<.15f*.15f;
            magazine.update(s,o,grip,i==1,o.valid,under,false,axes(gun),rounds,preferences.manualReload,dt);
        } else if (!(raised && h.valid && h.squeeze && (bad+=dt)<.15f)) lower();
    }
};
inline Rifle rifleControl;
}
