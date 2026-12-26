#pragma once
// Orders in two steps, as a team leader gives them: he shows the place or the man, which is marked, and a sign of his arm sends the team there, now or
// later. A sign becomes what the player of a pad would do for it, button by button, each when the game has taken the one before: no order that a pad
// couldn't give, and nothing here knows of the game's soldiers.
#include "platform/xr_pointer.h"
#include "platform/xr_signs.h"
#include <utility>

namespace fsw::xr {
// What a team has been shown and waits for
struct Marks {
    struct Place {
        bool on=false, turned=false;
        Vec3 at, stand;        // what was pointed at, and where the game's cursor stood for it
        Vec3 facing;           // the place that the formation looks at, if it was turned
        Vec3 men[5];           // where its men will stand, as the cursor showed it
        int count=0;
        double time=0;
        bool wrong=false;      // the order to there wasn't taken for the place's sake: it is to be marked anew
    } place;
    struct Target {
        bool on=false;
        Vec3 at;               // the man's body, or where the arm pointed
        const void* who=nullptr;
        double time=0;
    } target;
    // Where a grenade goes (or the launcher's), while its cursor is open
    struct Lob { bool on=false; Vec3 at; } lob;
    bool any() const { return place.on || target.on; }
};
inline Marks marks[4];  // by the teams' numbers

struct Orders {
    enum class Step { None, Team, Clear, Open, Stand, Turn, Press, Hold, Target, Aim, Halt, Cover, Look, Face, Toss };
    struct In {
        double time=0;
        Field field;
        bool soldier=false;    // the view of one man (ONE), where an order is his alone
        bool stands=false;     // the cursor stands at the mark, or near=true, a step from it: it goes no closer
        bool near=false;
        bool far=false;        // the mark is farther from the team than an order goes
        bool locked=false;     // a lesson doesn't take the order there yet
        bool turned=false;     // ... for the fire sector's sake: it wants that elsewhere
        bool looks=false;      // the game's camera has turned to `way`
        bool leads=false;      // the fire sector belongs there, whatever has been marked (a lesson's own place)
        Vec3 sector;
    };
    struct Out {
        uint16_t buttons=0;
        bool open=false;       // the stick, for the movement cursor to open
        bool place=false;
        Vec3 at;
        bool team=false;       // out of the view of one man
        bool look=false;       // the camera to `way`
        bool ordered=false;
        const char* failed=nullptr;
        bool wrong=false;            // ... for the marked place's sake
    };
    Sign sign=Sign::None;
    Vec3 way;                  // FACE: level, in the level
    Marks marks;               // as they were when the sign came; `follow` keeps the man up to date
    bool again=false;          // FIRE goes on: with all they have

    bool busy() const { return step!=Step::None; }
    // What is missing for it, or null: it begins. `alone`: one man fires where he looks. `sector`: a bound's fire sector is open already, and the sign for that
    // is its end (a lesson keeps it open, and locks the way back to the cursor on the ground).
    const char* begin(Sign s, const Marks& m, Vec3 to={}, bool more=false, bool alone=false, bool sector=false) {
        static constexpr Step scripts[][8]{
            {},
            {Step::Team,Step::Open,Step::Stand,Step::Turn,Step::Press},                            // MOVE OUT
            {Step::Team,Step::Open,Step::Stand,Step::Turn,Step::Hold,Step::Aim,Step::Press},       // COVER MY MOVE
            {Step::Target,Step::Aim,Step::Press},                                                  // FIRE
            {Step::Team,Step::Clear,Step::Halt},                                                   // CEASE FIRE
            {Step::Team,Step::Clear,Step::Halt},                                                   // HALT
            {Step::Team,Step::Clear,Step::Cover},                                                  // TAKE COVER
            {Step::Team,Step::Clear,Step::Look,Step::Face},                                        // FACE THAT WAY
            {},
            {Step::Toss}};                                                                         // THROW
        static constexpr Step shoots[8]{Step::Press}, ends[8]{Step::Aim,Step::Press};
        if (s==Sign::None || size_t(s)>=std::size(scripts)) return nullptr;
        sector&=s==Sign::Bound;
        if ((s==Sign::MoveOut || s==Sign::Bound) && !m.place.on && !sector) return "Mark a place first";
        alone&=s==Sign::Fire && !m.target.on;
        if (s==Sign::Fire && !m.target.on && !alone) return "Mark a target first";
        sign=s, marks=m, way=to, again=more;
        script=alone ? shoots : sector ? ends : scripts[int(s)];
        next=0;
        go();
        return nullptr;
    }
    void follow(Vec3 body) { marks.target.at=body; }
    void stop() { step=Step::None; sign=Sign::None; }
    // What is open is closed: the hands are about something else now. (`wanted`: he puts it away, by whatever button a lesson has left for that.)
    void close(bool wanted=false) {
        static constexpr Step closes[8]{Step::Clear};
        sign=Sign::None, script=closes, next=0, any=wanted;
        go();
    }

    Out tick(const In& in) {
        Out out;
        const float dt=last>0 && in.time>last && in.time-last<.25 ? float(in.time-last) : in.time>last ? .016f : 0;
        last=in.time;
        // (steps that have nothing to do take no time)
        for (int i=0;i<8 && busy();++i) if (!act(in,i ? 0 : dt,out)) break;
        return out;
    }

private:
    Step step=Step::None;
    const Step* script=nullptr;
    int next=0;
    float waited=0, since=0;
    int pressed=0;
    bool any=false;
    Field::Kind had=Field::Closed;
    double last=0;

    void go() {
        step=script && next<8 ? script[next++] : Step::None;
        waited=since=0;
        pressed=0;
        if (step==Step::None) stop();
    }
    bool done() { go(); return busy(); }
    // One press, and again if nothing has come of it after a while
    void pulse(Out& out, uint16_t button, float dt) {
        since+=dt;
        if (pressed && since<.35f) return;
        out.buttons|=button;
        since=0;
        ++pressed;
    }
    void shut(Out& out, const Field& field, float dt) {
        if (field.held) out.buttons|=field.closes;
        else pulse(out,field.closes,dt);
    }
    bool fail(Out& out, const char* why, bool place=false) {
        out.failed=why, out.wrong=place;
        close();  // (the cursor)
        return true;
    }
    bool act(const In& in, float dt, Out& out) {
        waited+=dt;
        const auto kind=in.field.kind;
        switch (step) {
        case Step::Team:
            if (!in.soldier) return done();
            out.team=true;
            return waited>1 ? fail(out,"BUSY") : false;
        case Step::Clear:
            // (only an order closes it by another button than its own)
            if (kind==Field::Closed || (sign==Sign::None && !any && in.field.closes!=kCircle) || waited>1.2f) return done();
            if (!in.field.closes) return fail(out,"Not now");
            shut(out,in.field,dt);
            return false;
        case Step::Open:
            if (kind==Field::Ground && !in.field.rests) return done();
            // (what a lesson keeps open is what it is about)
            if (kind!=Field::Closed && !in.field.closes) return fail(out,"Not now");
            if (waited>1.2f) return fail(out,"BUSY");
            if (kind!=Field::Closed) shut(out,in.field,dt);
            else if (in.field.opens) out.open=true;
            return false;
        case Step::Stand:
            if (kind!=Field::Ground) return fail(out,"BUSY");
            if (in.far) return fail(out,"Too far, mark nearer",true);
            out.place=true, out.at=marks.place.stand;
            // (a tick for the cursor to go there, and in a lesson for its eyes to see it)
            if (in.field.accepts && !in.locked && waited>.05f && (in.stands || (in.near && waited>.45f))) return done();
            if (in.locked && in.stands && waited>.7f) return fail(out,"Mark the waypoint",true);
            return waited>1.5f ? fail(out,"Not here",true) : false;
        case Step::Turn:
            if (!marks.place.turned) return done();
            if (kind!=Field::Ground) return fail(out,"BUSY");
            out.place=true, out.at=in.field.turning ? marks.place.facing : marks.place.stand;
            if (!in.field.turning) { pulse(out,kL3,dt); return waited>1 ? done() : false; }
            return (since+=dt)>.10f ? done() : false;
        case Step::Press:
            stay(in,out);
            // (a lesson takes it when the sector has lain on its place for a moment; the one of a bound stays open if it doesn't, for the next sign or the hand)
            if (!pressed && in.locked && kind==Field::Aim) {
                if (waited<1.2f) return false;
                const char* why=in.turned ? "Not that way" : "Not now";
                if (sign==Sign::Bound) { out.failed=why; stop(); return true; }
                return fail(out,why);
            }
            if (sign==Sign::Fire && again) return hold(in,out);
            if (!pressed) {
                out.buttons|=kCross;
                out.ordered=true;
                pressed=1, had=kind;
                return false;
            }
            return kind!=had || waited>.5f ? done() : false;
        case Step::Hold:
            // A far move opens the fire sector, a short one goes out at once.
            stay(in,out);
            if (kind==Field::Aim) return done();
            if (kind==Field::Closed) { out.ordered=true; stop(); return false; }
            out.buttons|=kCross;
            return waited>2 ? fail(out,"BUSY") : false;
        case Step::Target:
            if (kind==Field::Aim) return done();
            if (const bool other=kind==Field::Throw || in.field.rests; other && !in.field.closes) return fail(out,"Not now");
            else if (waited>1.2f) return fail(out,"BUSY");
            else if (other) shut(out,in.field,dt);
            else if (kind==Field::Ground || in.field.opens || in.soldier) pulse(out,kSquare,dt);
            return false;
        case Step::Aim:
            if (kind!=Field::Aim) return fail(out,"BUSY");
            if (rests(in)) return done();
            out.place=true, out.at=sector(in);
            return (in.field.aimed && waited>.03f) || waited>1 ? done() : false;
        case Step::Halt:
            if (!pressed) { out.buttons|=kCircle; out.ordered=true; pressed=1; return false; }
            return waited>.15f ? done() : false;
        case Step::Cover:
            out.ordered=!std::exchange(pressed,1);
            out.buttons|=kCircle;
            return waited>.62f ? done() : false;
        case Step::Look:
            out.look=true;
            if (in.looks && !in.locked) return done();
            return waited>2.5f ? in.locked ? fail(out,"Not that way") : done() : false;
        case Step::Face:
            out.look=true;
            if (!pressed) { out.buttons|=kR3; out.ordered=true; pressed=1; return false; }
            return waited>.2f ? done() : false;
        case Step::Toss:
            // What has been chosen is open and stays so if it can't be thrown there.
            if (kind!=Field::Throw && kind!=Field::Aim) return pressed ? done() : (out.failed="BUSY",stop(),true);
            if (marks.lob.on) out.place=true, out.at=marks.lob.at;
            if (pressed) return waited>.5f ? done() : false;
            if (waited<.06f || ((in.locked || !in.field.accepts) && waited<.5f)) return false;
            if (in.locked || !in.field.accepts) { out.failed=in.locked ? "Not now" : "BUSY"; stop(); return true; }
            out.buttons|=kCross;
            out.ordered=true;
            pressed=1;
            return false;
        default: stop(); return false;
        }
    }
    // The cursor stays where the order goes while its button is pressed.
    void stay(const In& in, Out& out) const {
        if (in.field.kind==Field::Closed || (in.field.kind==Field::Aim && rests(in))) return;
        out.place=true;
        out.at=in.field.kind==Field::Aim ? sector(in) : in.field.turning ? marks.place.facing : marks.place.stand;
    }
    // (nothing has been shown for the sector: it stays where it is)
    bool rests(const In& in) const { return !in.leads && !marks.target.on && !marks.place.on; }
    Vec3 sector(const In& in) const { return in.leads ? in.sector : marks.target.on ? marks.target.at : marks.place.stand+Vec3{0,1,0}; }
    bool hold(const In& in, Out& out) {
        if (!pressed) had=in.field.kind, pressed=1, waited=0, out.ordered=true;
        else if (in.field.kind!=had || waited>2) return done();
        out.buttons|=kCross;
        return false;
    }
};
inline Orders orders;
}
