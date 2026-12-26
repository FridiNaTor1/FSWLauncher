#pragma once
#include "platform/xr_input.h"
#include "platform/xr_fingers.h"
#include <array>

namespace fsw::xr {
// What the headset shows of a pointing hand.
struct Pointer {
    enum class Mark { None, Wait, Good, Refused, Enemy };
    scene::Vec3 target, actual;
    bool show = false, accepted = false;
    Mark mark = Mark::None;
    float ring = 0;             // the pinch is held: this much of the way to the held order
    bool held = false;          // the spot stands still: the fingers close
    const char* label = nullptr;
    bool lies = false;          // the place is on the ground
    bool ground = false;        // ... and the movement cursor's
    int hint = 0;               // for the first orders, at the hand: 1 point, 2 pinch, 3 the sign that sends the team
    Vec3 path[26]{};
    unsigned count=0;
    stereo::Pointed newer;      // what the picture's own hand makes of the line's end
    void begin(Vec3 origin) { count=1; path[0]=origin; }
    void segment(Vec3 p) { if (count<std::size(path)) path[count++]=p; }
    // On to `p` by way of a place over something, round the bend there
    void bend(Vec3 over, Vec3 p) {
        const Vec3 last=path[count-1], a=over+(last-over)*.55f, b=over+(p-over)*std::min(.5f,1.2f/std::max(.1f,length(p-over)));
        for (int i=0;i<=8;++i) {
            const float t=i/8.f;
            segment(a*((1-t)*(1-t))+over*(2*t*(1-t))+b*(t*t));
        }
        segment(p);
    }
};
inline Pointer pointer;
// The answer to an order stays a moment where it was given.
struct Answer { Vec3 at; bool yes=false; double time=-10; };
inline Answer answer;
// And what is said to it stands at the hand that gave it: a sign's name as soon as it is taken, or what was missing.
struct Said {
    enum Kind { Done, Missing, No } kind=Done;
    const char* text=nullptr;
    int side=1;
    double time=-10;
    float stays() const { return kind==Done ? 1.6f : 2.6f; }
};
inline Said said;
// A sign that is being held, until it counts: how far it has got
struct Holding { const char* text=nullptr; int side=1; float part=0; };
inline Holding holding;

// Where the line of the hand meets the ground. Near, that is where the hand points. From about 14 m on, the last few degrees
// below the horizon would be hundreds of metres: there the distance grows evenly with the angle (`even` metres a radian),
// which is at most two degrees beside the true line.
constexpr float even=170;
inline float distance(float height, float down) {
    const float far=std::sqrt(std::max(0.f,even*height-height*height)), knee=std::atan2(height,far);
    return down>=knee ? height/std::tan(down) : far+even*(knee-down);
}
// How far the spot goes with the hand (`lies`: on the ground, else on what stands there)
inline stereo::Pointed follows(Vec3 from, Vec3 way, Vec3 spot, bool lies, float share) {
    const Vec3 to=spot-from;
    const float flat=std::hypot(to.x,to.z), slope=std::atan2(-way.y,std::hypot(way.x,way.z)), height=std::clamp(-to.y,.4f,2.4f);
    if (flat<.1f) return {};
    const float further=(distance(height,slope+.01f)-distance(height,slope-.01f))/.02f;
    return {way,{-to.z,0,to.x},lies ? Vec3{to.x,0,to.z}*(further/flat) : Vec3{0,-length(to),0},share};
}
// `feet`: the height of the ground at the player. `trace(a,b,&hit)`.
struct Ground {
    bool found=false;
    Vec3 spot, end;            // the place on the ground, and where the line itself ends
    bool cut=false;            // the hand points farther than `reach`: the place is the farthest one on its line
    bool passed=false;         // the line goes over something
    Vec3 over;                 // ... here
    Vec3 met;                  // ... that it meets there
};
// `eye`: what stands right beside the player and lower than his eyes is in the way of his hand, but not of what he means. Then the line passes over it, to where
// his eyes see its end. `lob`: nothing stops it that near to him, however high, for a grenade flies in an arc (whether it gets there: runtime/vr_throw.h).
template<class Trace> Ground ground(Vec3 from, Vec3 way, float feet, float reach, Trace trace, const Vec3* eye=nullptr, float lob=0) {
    Ground out;
    const float flat=std::hypot(way.x,way.z);
    if (flat<.05f) return out;
    const float height=std::clamp(from.y-feet,.4f,2.4f), low=from.y-height+.3f, wants=distance(height,std::atan2(-way.y,flat));
    out.end=from+way*(std::min(wants,reach)/flat);
    Vec3 met;
    bool stopped=trace(from,out.end,&met);
    const auto level=[&](Vec3 at) { return std::hypot(at.x-eye->x,at.z-eye->z); };
    if (stopped && eye && level(met)<lob && level(out.end)>lob) {
        out.passed=true, out.met=met;
        // Round its upper edge, if that isn't far up
        const Vec3 in=met+Vec3{way.x,0,way.z}*(.12f/flat);
        Vec3 top;
        out.over=trace(in+Vec3{0,2.4f,0},in,&top) ? top+Vec3{0,.12f,0} : met;
        from=from+way*(lob/flat);
        stopped=trace(from,out.end,&met);
    } else if (stopped && eye && level(met)<1.6f) {
        const Vec3 to=out.end-*eye;
        Vec3 seen;
        const bool more=trace(*eye,out.end,&seen);
        if (!more || level(seen)>level(met)+.6f) {
            out.passed=true, out.met=met;
            out.over=*eye+to*std::min(1.f,(level(met)+.15f)/std::max(.1f,level(out.end)))-Vec3{0,.05f,0};
            from=*eye, way=Normalize(to), stopped=more, met=seen;
        }
    }
    Vec3 above;
    // Of a wall the foot is the place, half a metre before it. The ground itself, which the line meets a hair before its end or not
    // at all, is where it is.
    if (stopped) out.end=met, above=met-way*std::min(met.y>low ? .5f : .03f,.5f*length(met-from))+Vec3{0,.1f,0};
    else above=out.end+Vec3{0,.3f,0}, out.cut=wants>reach;
    out.found=trace(above,above-Vec3{0,12,0},&out.spot);
    return out;
}

// A hand at rest still wanders by a third of a degree, which is a metre of ground 15 m away. The line stays until the hand
// has left a small cone around it, a wider one when it has rested a little, and is pulled along by the cone's edge then.
struct Rest {
    Vec3 way;
    float calm=0;
    // `moving` (HandRay): a hand that goes somewhere pulls nothing behind it.
    Vec3 update(Vec3 to, float dt, float moving) {
        const float off=length(Cross(way,to)), pull=.0045f*(1-moving), play=calm>.25f && moving<=0 ? .0085f : pull;
        if (Dot(way,to)<.9f) return calm=0, way=to;
        if (off<play) return calm+=dt, way;
        calm=std::max(0.f,calm-4*dt);
        return way=off>0 ? Normalize(to+(way-to)*(pull/off)) : to;
    }
};

// What the game has open, and what it would say to an order now.
struct Field {
    enum Kind { Closed, Ground, Aim, Throw } kind=Closed;
    bool opens=false;     // the stick would open the movement cursor
    bool leaves=false;    // ... once the view of one man has been left, which a finger does that goes on pointing
    bool square=false;    // ... or the target button the fire sector, where a lesson has only that
    bool accepts=false;   // the cursor stands where the game takes an order
    bool locked=false;    // ... but a lesson doesn't take it there, or not yet
    bool bounds=false;    // a held order opens a fire sector (a far move) or suppresses
    bool turns=false;     // the formation can be turned here
    bool turning=false;   // the formation's direction is open
    bool aimed=false;     // the fire sector points at the place it was given
    bool keeps=false;     // what is pointed at here can be marked and wait for a sign
    bool stays=false;     // it doesn't close now: a lesson has locked the button for that
    uint16_t closes=kCircle;  // the button that closes it for another order: the target button does as well, where a lesson has locked only the other one. 0: none
    bool held=false;          // ... and does so only held
    bool waits=false;     // a grenade or the launcher, which a movement throws: it waits for that when the hand no longer points
    bool rests=false;     // the cursor for the support's target: open until it has been used or taken back
};

// The pointing hand. In: once an input tick what the hand does and what is open. Out: the pad's ordinary buttons and the place for the cursors
// (point_input.h). A pinch (or trigger) that began open, ended open and rested on its place in between marks it for the team, and a sign sends
// them there (Orders, xr_orders.h). With a controller, or where nothing can be marked, and with "Quick orders" the pinch is the order.
struct Pointing {
    struct In {
        double time=0;
        bool seen=false;     // this hand is there now
        bool finger=false;   // its index finger points (a controller: the thumb rests on the stick)
        bool clear=true;     // ... and no other one: a hand at ease that has pointed keeps it out a little farther than the rest
        bool press=false, fist=false, bare=true;
        bool sign=false;     // its arm makes a sign (Signs::busy): no pointing
        bool away=false;     // it is at the wrist display, the radio, the belt...
        float gap=1;         // between the tips of thumb and index finger, in widths of the palm
        Vec3 wrist;          // in the head's frame (its heading only)
        Vec3 way;            // the hand's line, in the room
        bool found=false;    // ... meets the level
        Vec3 spot;           // there
        bool feet=false;     // ... at his own feet: no place for a grenade, a hand that hangs shows it
        const char* why=nullptr;  // ... or at a place that no grenade gets to: what he is told
        bool sure=false;     // ... at a man or at what a lesson wants
        bool enemy=false;    // ... or a known enemy:
        Vec3 target;         // his body
        const void* who=nullptr;
        bool marks=false;    // a pinch marks
        bool own=false;      // ... and the team's mark is there already
        Field field;
    };
    struct Out {
        uint16_t buttons=0;
        bool open=false;     // the stick, for the cursor to open
        bool place=false;
        Vec3 at;
        bool refused=false, ordered=false;
        // The place or the man is marked, there; the formation is turned to `facing`. Or the mark is taken away
        bool marked=false, enemy=false, turned=false, removed=false;
        Vec3 there, facing;
        const void* who=nullptr;
        const char* why=nullptr;  // refused for that
        bool feet=false;     // ... or because it is at his own
    };
    enum class State { Idle, Point, Pinch, Script };
    enum class Step { None, Target, Tap, Hold, Back, Clear };
    static constexpr float kStretch=.12f;  // so long the finger points before a cursor opens
    static constexpr float kHold=.60f;     // a held order: longer than any slow pinch
    static constexpr float kAway=1.2f;      // a pinch on the mark that takes it away
    static constexpr float kShow=.20f;     // ... its ring begins
    static constexpr float kLost=.60f;     // so long an order waits for a hand that is not seen
    static constexpr float kDrag=.13f, kStill=.06f;  // radians: a clear drag, and less than a hand trembles in a pinch
    State state=State::Idle;
    Step step=Step::None;
    bool turning=false, shut=false, enemy=false;
    float ring=0;
    Vec3 pinned, body;
    const void* who=nullptr;
    const char* why=nullptr;  // no grenade gets to `pinned`
    // Where a grenade goes that nobody marked a place for: where the hand last pointed at rest. The arm that goes into the throw takes the line along,
    // and so does one that is lowered.
    struct Shown {
        bool on=false;
        Vec3 at;
        double time=0;       // In::time
        Vec3 way;
        float high=0, deep=0;  // of the wrist (In::wrist)
        bool sure=false;
        const char* why=nullptr;  // it was no place for one
        bool feet=false;     // ... so near to him
        bool idle=false;     // by a hand that may only have rested before his belly
    } aimed;
    // ... for an arm that has swept to and fro since `since` (`same`: this one), which took its line along. If it came down for that, what it showed there isn't meant either.
    // And a line that has wandered off a man a moment ago still means him.
    Shown shown(double since, bool same) const {
        const auto find=[&](double from, double to, auto is) {
            const Shown* best=nullptr;
            for (unsigned i=0;i<std::min<unsigned>(placed,places.size()) && !best;++i)
                if (const auto& p=places[(placed-1-i)%places.size()]; p.time<=to && p.time>=from && is(p)) best=&p;
            return best;
        };
        const auto any=[](const Shown&) { return true; };
        const auto* p=find(-1e9,since-.1,any);
        if (!p) return aimed;
        // (He raises it, points, and sweeps from there: the way up counts for the sweep's first arc then. What only a hand at ease had shown before gives way to where
        // the raised one came to rest, for longer than where a sweep turns.)
        if (same && p->idle) {
            const Shown* first=nullptr;
            for (auto i=std::min<unsigned>(placed,places.size());i--;) {
                const auto& q=places[(placed-1-i)%places.size()];
                if (q.time<=p->time || q.idle) { first=nullptr; continue; }
                if (first && q.time-first->time<.2 && length(q.at-first->at)<1.2f) return *first;
                first=&q;
            }
        }
        // (A sweep often begins with a swing to the side. Where that turns the arm is at rest for a moment as well: he has shown the place before it, for longer.)
        if (same && !p->sure && since-p->time<.4) {
            const unsigned all=std::min<unsigned>(placed,places.size());
            const auto at=[&](unsigned i) -> const Shown& { return places[(placed-1-i)%places.size()]; };
            const auto begins=[&](unsigned i) { for (const auto& last=at(i);i+1<all && at(i).time-at(i+1).time<.35 && apart(at(i+1).way,last.way)<.06f;) ++i; return i; };
            unsigned i=0;
            while (&at(i)!=p) ++i;
            for (unsigned from=begins(i);at(i).time-at(from).time<.25 && from+1<all;) {
                const unsigned before=from+1;
                from=begins(before);
                if (at(before).time-at(from).time>=.25) { p=&at(before); break; }
            }
        }
        // (It hung since then, and came up only to sweep: on its way it has shown nothing, however it rested before it began.)
        if (same && !p->sure && p->time>=hung && since-hung<1.3)
            if (const auto* before=find(-1e9,fell,any)) p=before;
        if (same && !p->sure)
            if (const auto* higher=find(p->time-.8,p->time,[&](const Shown& q) { return q.high>p->high+.15f; })) p=higher;
        if (!p->sure)
            if (const auto* man=find(p->time-1.5,p->time,[&](const Shown& q) { return q.sure && apart(q.way,p->way)<.07f; })) p=man;
        return *p;
    }

    // What the hand has shown stands, though it points at his feet for a moment.
    bool stands() const { return feet && aimed.on && !aimed.why; }
    // The arm that showed a place has come down since, bent, and the hand lies or hovers before his belly. Where its line happens to go now is no place for a grenade:
    // the one before stands, also for a pinch, until the hand is raised or stretched out again. (Or its index finger alone is out. There are people who point from the hip.)
    bool lies=false;
    bool engaged() const { return state!=State::Idle; }
    // A pinch, or what follows one, until the hand has been open and at rest again.
    bool pinching() const { return state==State::Pinch || state==State::Script || shut; }

    Out tick(const In& in) {
        Out out;
        const float dt=last>0 && in.time>last && in.time-last<.25 ? float(in.time-last) : in.time>last ? .016f : 0;
        last=in.time;
        const auto kind=in.field.kind;
        if (in.seen) clock+=dt;  // (what a lost hand did counts for nothing)
        clear=in.seen && in.clear ? clear+dt : 0;
        if (!in.field.waits) aimed.on=false, placed=0;
        if (in.seen) {
            rests=in.bare && clear<.3f && in.wrist.y<-.40f && in.wrist.z>-.40f;
            lies=rests && aimed.on && !aimed.idle && (lies || std::max(0.f,aimed.high-in.wrist.y)+std::max(0.f,in.wrist.z-aimed.deep)>.17f);
        }
        remember(in);
        if (in.seen) {
            // (one that the cameras lost on its way down hung as well)
            const bool down=in.wrist.y<-.62f || (in.found && in.feet && !in.why), fallen=lost>.3f && reach<-.40f;
            if ((down || fallen) && !hangs) fell=in.time-(fallen ? lost : 0);
            if (down || fallen) hung=in.time;
            hangs=down, reach=in.wrist.y;
        }
        lost=in.seen ? 0 : lost+dt;
        if (lost>.5f) ready=false;
        // The finger points: long enough to be meant, short breaks don't count.
        if (in.seen) {
            if (in.finger && !in.away) stretched=std::min(stretched+dt,.35f), idle=0;
            else stretched=std::max(0.f,stretched-2*dt), idle+=dt;
        }
        // Fingers that were closed when the hand came have to open first. One picture of the other kind is no news.
        if (in.seen) {
            pressed=in.press ? pressed+dt : 0;
            opened=in.press ? 0 : opened+dt;
            fist=in.fist && !in.press ? fist+dt : 0;
            if (opened>.08f) ready=true;
            if (in.press && in.away) ready=false;  // (that pinch is another's)
        }
        if (shut && in.seen && opened>.30f) shut=false;
        switch (state) {
        case State::Idle:
            if (kind==Field::Closed) {
                if (!in.field.opens || !in.seen || in.away || shut || stretched<(after>0 || in.field.leaves ? .3f : kStretch) || !in.found) break;
                out.open=true;
                return out;
            }
            if (in.seen && !in.away && stretched>=kStretch) begin(in,kind);
            break;
        case State::Point: point(in,dt,out); break;
        case State::Pinch: pinch(in,dt,out); break;
        case State::Script: script(in,dt,out); break;
        }
        after=std::max(0.f,after-dt);
        if (state==State::Point) {
            if (in.found && in.seen && !in.away) {
                // (a hand on its way up to a sign has not pointed for a quarter of a second)
                const auto* w=closing(in) ? start() : ago(0);
                if (in.sign) take(kept);
                else if (w && w->found) take(*w);
                if (!in.sign)
                    for (unsigned i=0;const auto* k=ago(i);++i) if (k->time<=clock-.25) { if (k->found) kept=*k; break; }
            }
            if (in.field.waits && in.seen && !in.away) aim(in);
            else if (in.field.waits && aimed.on) keep();  // (it is at the rifle, or lost: the ring stands where a throw goes)
            hasPlace|=in.found;
        }
        // (an enemy is a place for the fire sector, not for the cursor on the ground)
        // (nor is the ground at his feet one for a grenade)
        if (state!=State::Idle && hasPlace && (!enemy || kind!=Field::Ground || state==State::Script) && !(feet && in.field.waits)) {
            out.place=true;
            // (until the game has the formation's direction open, the place is still the cursor's)
            out.at=enemy ? body : !turning || !in.field.turning ? pinned : state==State::Script || !in.seen ? turned : in.spot;
            if (state!=State::Script) turned=out.at;
        }
        return out;
    }
    bool still() const { return frozen; }
    // Somebody else has the cursor now (Orders); the hand begins anew when it has been open.
    void yield() { if (engaged()) stop(true); }

private:
    struct Was { double time; float gap; Vec3 way, spot, body; bool found, feet, enemy; const void* who; bool own; double when=0; bool sure=false; float high=0, deep=0; const char* why=nullptr;
                 bool idle=false, lies=false; };
    void take(const Was& w) { pinned=w.spot, body=w.body, enemy=w.enemy, who=w.who, own=w.own, why=w.why, feet=w.feet; }
    void keep() { pinned=aimed.at, why=aimed.why, feet=aimed.feet; }
    Was kept{};
    std::array<Was,96> was{};
    unsigned count=0;
    std::array<Shown,48> places{};  // (one a tenth of a second)
    unsigned placed=0;
    double last=0, clock=0;
    float lost=0, stretched=0, idle=0, pressed=0, opened=0, fist=0, low=0, held=0, waited=0, dragged=0, after=0, closed=0, clear=0;
    float height=0, reach=0;
    double fell=-1e9, hung=-1e9;    // the arm went down there, and hung until then
    bool hangs=false, rests=false;  // (at ease: down, or before his belly)
    bool ready=false, hasPlace=false, frozen=false, sent=false, own=false, feet=false;
    Field::Kind opened_=Field::Closed;
    Step then=Step::None;
    Vec3 grip, turned;

    static float apart(Vec3 a, Vec3 b) { return length(Cross(a,b)); }
    const Was* ago(unsigned i) const { return i<std::min<unsigned>(count,was.size()) ? &was[(count-1-i)%was.size()] : nullptr; }
    Was moment(const In& in) const { return {clock,in.gap,in.way,in.spot,in.target,in.found,in.feet,in.enemy,in.who,in.own,in.time,in.sure,in.wrist.y,in.wrist.z,in.why,rests,lies}; }
    void remember(const In& in) {
        if (!in.seen || in.away) return;
        was[count++%was.size()]=moment(in);
    }
    // Where it pointed before the fingers began to close: a little before the gap had lost an eighth of its way.
    const Was* start() const {
        const auto* now=ago(0);
        if (!now) return nullptr;
        float open=now->gap;
        for (unsigned i=1;const auto* w=ago(i);++i) {
            if (now->time-w->time>.60) break;
            open=std::max(open,w->gap);
        }
        const Was* best=now;
        double began=-1;
        for (unsigned i=0;const auto* w=ago(i);++i) {
            if (now->time-w->time>.60) break;
            best=w;
            if (began<0 && w->gap>=open-.12f*(open-now->gap)) began=w->time;
            if (began>=0 && began-w->time>=.04 && now->time-w->time>=.06) break;
        }
        return best;
    }
    // The place that a throw goes to: the last one that the hand has shown at rest, for a moment and until a tenth of a second ago, for nothing of the arm's
    // next movement is to be in it. By a hand that never rests: the middle of what it showed. Not by a fist, an arm that goes up or down, or a hand that hangs
    // or lies in his lap. Where a finger points that no grenade gets to counts as well, once he has seen why. (Not so soon the ground before his feet, after a place
    // that one gets to: a hand sinks a little before the throw.)
    void aim(const In& in) {
        if (!in.found || (in.feet && !in.why) || in.fist || in.sign || low>0 || lies || (in.bare && in.wrist.y<-.62f)) {
            if (aimed.on) keep();
            return;
        }
        const Was* at=nullptr;
        for (unsigned i=0;const auto* w=ago(i);++i) {
            if (clock-w->time<.10) continue;
            if (!at) at=w;
            // (a line that wanders about on one man has shown him)
            const bool him=w->sure && at->sure && length(w->spot-at->spot)<.5f;
            if (!w->found || w->lies || (w->feet && !w->why) || !w->why!=!at->why || (!him && (apart(w->way,at->way)>.02f || (in.field.kind==Field::Throw && length(w->spot-at->spot)>1.2f)))) break;
            if (in.field.kind==Field::Throw && in.bare && std::abs(w->high-at->high)>.025f) break;  // (one that sinks slowly holds its line, and takes it along)
            if (at->time-w->time<(!at->why ? .12 : at->feet && aimed.on && !aimed.why ? .6 : .3)) continue;
            show(*at);
            return;
        }
        if (aimed.on && (in.time-aimed.time<.6 || in.wrist.y<height-.08f)) return;
        constexpr double newest=.17, oldest=.47;
        Vec3 middle;
        double first=clock;
        for (unsigned i=0;const auto* w=ago(i);++i) {
            const double old=clock-w->time;
            if (old<newest) continue;
            if (old>oldest) break;
            if (!w->found || w->lies || w->feet || w->why) return;
            middle=middle+w->way, first=w->time;
        }
        if (clock-first<newest+.20) return;
        middle=Normalize(middle);
        at=nullptr;
        float nearest=1, farthest=0;
        for (unsigned i=0;const auto* w=ago(i);++i) {
            const double old=clock-w->time;
            if (old<newest) continue;
            if (old>oldest) break;
            const float off=apart(w->way,middle);
            farthest=std::max(farthest,off);
            if (off<nearest) nearest=off, at=w;
        }
        if (at && (farthest<.045f || !aimed.on)) show(*at);
    }
    void show(const Was& w) {
        // (fingers that relax while the line stays where they had shown a place take nothing back)
        const bool same=w.idle && aimed.on && !aimed.idle && apart(aimed.way,w.way)<.06f;
        aimed={true,w.spot,w.when,w.way,same ? aimed.high : w.high,same ? aimed.deep : w.deep,w.sure,w.why,w.feet,w.idle && !same};
        if (placed>1 && aimed.time-places[(placed-2)%places.size()].time<.1) --placed;
        places[placed++%places.size()]=aimed;
    }
    // The fingers are on their way to each other: the spot stands still already.
    bool closing(const In& in) {
        const auto* w=start();
        const bool now=w && in.bare && in.gap<.95f && w->gap-in.gap>.22f && clock-w->time<.60;
        closed=now ? closed+1 : 0;
        return frozen=now && closed<30;
    }
    void begin(const In& in, Field::Kind kind) {
        state=State::Point;
        step=Step::None;
        turning=false;
        opened_=kind;
        take(kept=moment(in));
        ready=!in.press && opened>.08f;
        low=held=ring=0;
        height=in.wrist.y;
        hasPlace=in.found;
    }
    void stop(bool wait) {
        state=State::Idle;
        step=Step::None;
        turning=frozen=false;
        ring=0;
        stretched=0;
        hasPlace=false;
        shut|=wait;
        after=.5f;
    }
    void play(Step first, Step next=Step::None) {
        state=State::Script;
        step=first;
        then=next;
        waited=0;
        sent=false;
        ring=0;
    }
    // Not a hand that points any more: a fist, or it has gone down.
    bool given(const In& in, float dt) {
        if (in.seen) {
            // (a grenade's place may be shown by a flat hand on a level arm, which isn't called pointing)
            if (in.field.waits) height=std::max(in.wrist.y,height);
            if (in.finger) height=std::max(in.wrist.y,height-.3f*dt), low=0;
            else if (in.wrist.y<height-.18f || in.wrist.z>-.08f) low+=dt;
            else low=0;
        }
        return in.bare ? fist>=.18f || low>=.25f || lost>1.5f || idle>8 : lost>1.5f || idle>1;  // (the thumb also goes to A and B)
    }
    void point(const In& in, float dt, Out& out) {
        if (in.field.kind==Field::Closed) { stop(in.press); return; }
        if (in.field.kind!=opened_) {
            opened_=in.field.kind;
            ready=false;
        }
        if (given(in,dt)) {
            if ((in.marks && in.field.waits) || in.field.rests) { stop(false); return; }
            play(Step::Back);
            script(in,0,out);
            return;
        }
        // Not while it sweeps past: the hand comes to rest where it means.
        if (!in.seen || in.away || !ready || pressed<=0 || !hasPlace) return;
        const auto* a=ago(0);
        const auto* b=start();
        if (pressed<(in.bare ? .025f : .001f) || !a || !b) return;
        ready=false;
        const Was* c=b;
        for (unsigned i=0;const auto* w=ago(i);++i) if (w->time<=b->time-.08) { c=w; break; }
        if (b->time-c->time>.02 && apart(b->way,c->way)/float(b->time-c->time)>1.2f) return;
        if (lies) keep(), own=false;
        else if (b->found) take(*b);
        state=State::Pinch;
        held=dragged=0;
        grip=in.way;
        turning=false;
        frozen=true;
    }
    void refuse(const In& in, Out& out, const char* what=nullptr) {
        out.refused=true, out.why=what, out.feet=feet && in.field.waits;
        state=State::Point;
        frozen=turning=false;
        ring=0;
    }
    void pinch(const In& in, float dt, Out& out) {
        if (in.field.kind!=opened_) { stop(true); return; }  // (the game closed it, or a button did)
        if (!in.seen) {
            if (lost>kLost) state=State::Point, frozen=false, ring=0, ready=false, turning=false;
            grip={};
            return;
        }
        held+=dt;
        // The hand that closes turns a little: a drag counts from where it has come to rest, also after it was lost.
        if (held<.15f || Dot(grip,grip)<.5f) grip=in.way;
        const float way=apart(in.way,grip);
        if (!in.press) {
            if (fist>0) {  // the pinch was the way into a fist
                if (fist>=.10f && ((in.marks && in.field.waits) || in.field.rests)) { stop(false); return; }
                if (fist>=.10f) {
                    play(Step::Back);
                    script(in,0,out);
                }
                return;
            }
            if (opened<(in.bare ? .045f : .001f)) return;
            // Let go: the order
            if ((why || feet) && in.field.waits) { refuse(in,out,why); return; }
            // (a place for a grenade may be shown before the last one has left the hand)
            if (!in.field.accepts && !(enemy && opened_==Field::Ground) && !(in.marks && in.field.waits)) {
                refuse(in,out);
                return;
            }
            const bool back=turning && way<kStill;
            if (in.marks && in.field.keeps) {
                for (unsigned i=0;const auto* w=ago(i);++i) if (w->time<=clock-.10) { if (turning && w->found && in.field.turning) turned=w->spot; break; }
                out.marked=true;
                out.enemy=enemy, out.who=who;
                out.there=enemy ? body : pinned;
                out.turned=turning && !back, out.facing=turned;
                frozen=false;
                ring=0;
                if (turning) play(Step::Clear);
                else state=State::Point;
                return;
            }
            // (opening fingers move the hand as well)
            for (unsigned i=0;const auto* w=ago(i);++i) if (w->time<=clock-.10) { if (turning && w->found && in.field.turning) turned=w->spot; break; }
            play(turning ? back ? Step::Clear : Step::Tap : enemy && opened_==Field::Ground ? Step::Target : Step::Tap,Step::Tap);
            if (back) turning=false;
            script(in,0,out);
            return;
        }
        if (turning) { ring=0; return; }
        if (opened_==Field::Ground && in.field.turns && !enemy && way>kDrag) {
            if ((dragged+=dt)>=.12f) {
                turning=true;
                out.buttons|=kL3;
                return;
            }
        } else dragged=0;
        if (in.marks && in.field.keeps) {
            ring=own && way<kStill ? std::clamp((held-kShow)/(kAway-kShow),0.f,1.f) : 0;
            if (ring<1) return;
            out.removed=true, out.enemy=enemy;
            state=State::Point;
            frozen=ready=false;
            ring=0;
            return;
        }
        const bool holds=enemy || in.field.bounds;
        if (!holds || (!in.field.accepts && !(enemy && opened_==Field::Ground)) || way>kStill) {
            if (way>kStill) held=std::min(held,std::max(kShow,held-2*dt));
            ring=0;
            return;
        }
        ring=std::clamp((held-kShow)/(kHold-kShow),0.f,1.f);
        if (held<kHold) return;
        play(enemy && opened_==Field::Ground ? Step::Target : Step::Hold,Step::Hold);
        script(in,0,out);
    }
    // What has been decided is played as a pad would, each button when the game has taken the one before. The hand has no say.
    void script(const In& in, float dt, Out& out) {
        waited+=dt;
        const auto kind=in.field.kind;
        switch (step) {
        case Step::Target:
            if (kind==Field::Closed || waited>1.5f) { stop(true); return; }
            if (kind==Field::Aim) {
                if (in.field.aimed || waited>1) {
                    step=then, sent=false, waited=0, opened_=Field::Aim;
                    script(in,0,out);
                }
                return;
            }
            if (!sent) out.buttons|=kSquare, sent=true;
            return;
        case Step::Clear:
            if (in.field.turning && waited<1) {
                if (!sent) out.buttons|=kL3, sent=true;
                return;
            }
            if (then==Step::None) {  // (only marked: the hand goes on pointing)
                state=State::Point, step=Step::None;
                turning=frozen=false;
                return;
            }
            step=then, sent=false, waited=0;
            script(in,0,out);
            return;
        case Step::Tap:
            if (!sent) {
                if (turning && waited<.08f) return;  // (the game has the last direction by then)
                // (a lesson that is only a moment behind is waited for)
                if (in.field.locked) { if (waited>.6f) refuse(in,out); return; }
                out.buttons|=kCross;
                out.ordered=sent=true;
                return;
            }
            if (kind!=opened_ || waited>.4f) stop(true);
            return;
        case Step::Hold:
            if (kind!=opened_ || waited>2) { stop(true); return; }
            out.buttons|=kCross;
            out.ordered=!sent;
            sent=true;
            return;
        case Step::Back:
            if (in.field.stays) { stop(true); return; }
            if (!sent) {
                out.buttons|=kCircle;
                sent=true;
                return;
            }
            if (kind==Field::Closed || waited>.4f) stop(true);
            return;
        default: stop(true); return;
        }
    }
};
inline Pointing pointing;
}
