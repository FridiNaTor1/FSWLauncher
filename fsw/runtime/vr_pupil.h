#pragma once
// Development (FSW_DEV_XR_PUPIL=SEED[,lost][,late]): somebody who goes through the lessons with his bare hands. What the script waits for (script/player_goals.h) he
// does as the headset tells him to, with the head and the arms of xr_actor.h: he pokes the keys at his wrist, points and pinches, makes the signs, lifts the
// binoculars. He sees what the picture shows, and nothing here presses a button or gives a place. "lost": the cameras lose his left hand every second or two.
#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/cinematic.h"
#include "game/dev_player.h"
#include "game/dev_protection.h"
#include "game/dev_pupil.h"
#include "game/hud_designators.h"
#include "game/hud_dpad.h"
#include "game/objective_manager.h"
#include "game/vr_grip.h"
#include "platform/vk_display.h"
#include "platform/xr_actor.h"
#include "runtime/vr_commands.h"
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fsw::xr {
class Pupil {
public:
    explicit Pupil(const char* how) : actor(unsigned(std::atoi(how)),std::strstr(how,"lost")), shots(std::strstr(how,"shots")), shows(std::strstr(how,"show,") || std::strstr(how,"show")==how+std::strlen(how)-4), late(std::strstr(how,"late")) {
        if (std::strstr(how,"rifle")) shows = true, shown = 9;
        if (std::strstr(how,",empty")) empties = true;
        if (std::strstr(how,",hunts")) shows = hunts = true, shown = 9;
        if (std::strstr(how,",fast")) every = .3f;
        if (std::strstr(how,",drills")) shows = hunts = drills = true, shown = 9;
        if (std::strstr(how,",arm")) arm = true;
        if (std::strstr(how,",side")) side = true;
        if (const auto* gun = std::strstr(how,",gun=")) carries = uint32_t(std::strtoul(gun+5,nullptr,16));
        if (const auto* turn = std::strstr(how,",turn=")) actor.yaw = actor.toYaw = turned = float(std::atof(turn+6));  // (so far to the right he stands)
        if (std::strstr(how,",loose")) loose = true;
        if (std::strstr(how,",between")) between = true;
        if (std::strstr(how,",aims")) aims = true;
        if (std::strstr(how,",belt")) belt = true;
        if (std::strstr(how,",signs")) hails = true;
        if (std::strstr(how,",shakes")) actor.manner.tremor *= 3;
        if (std::strstr(how,",mends")) mends = true;
        if (std::strstr(how,",card")) card = true;
        if (std::strstr(how,",strays")) strays = true;
        if (std::strstr(how,",errs")) errs = true, seed = unsigned(std::atoi(how));
        if (std::strstr(how,",fiddles")) fiddles = true, seed = unsigned(std::atoi(how));
        if (std::strstr(how,",mortal")) mortal = true;
        // (the pad's own player had them up to here: FSW_DEV_SKIP)
        if (const char* file = fsw::DevSwitch("FSW_DEV_PLAYER")) {
            std::ifstream in(std::string(file,std::strcspn(file,"|")));
            for (std::string row; std::getline(in,row);) {
                std::istringstream words(row.substr(0,row.find('#')));
                Written w;
                if (!(words >> w.verb)) continue;
                for (std::string word; words >> word;) w.args.push_back(word);
                written.push_back(std::move(w));
            }
        }
    }
    ~Pupil() { if (performer::actor == &actor) performer::actor = nullptr; }

    // Once a tick, before the hands are read. `hud`: null while no mission is there
    void tick(const game::CHUDCmd* hud) {
        if (!hud || !displaySample.focused || !stereo::anchor.scene) return;
        if (!performer::actor) {
            actor.manner.man.tall = place.tall;
            performer::actor = &actor;
            game::DevPupil::Leave();
            row = game::DevPlayer::Done();
            if (mortal && std::exchange(game::soldiersCantDie,false)) say("his men can die from here on");
            const auto& m = actor.manner.man;
            log::print("pupil: his eyes %.2f m up, arms of %.2f m, hands %.0f %% of the usual%s",m.tall,m.length(),100*m.hand,actor.loses ? ", the left one is often lost" : "");
        }
        now = actor.now();
        if (now <= 0) return;
        if (carries) goesTo(*hud);
        obeys = hud->CurrTeamCanOrder();
        if (shots) watch(hud->GetCurrTeam()&3);
        // (he is still pointing for something that has been done meanwhile)
        if (points && now-looked > .3) {
            looked = now;
            if (wishes() == goal) stale = -1;
            else if (stale < 0) stale = now;
            else if (now-stale > .8) points = false, steps.clear(), at = 0, began = stale = -1, ended = now, actor.home(1);
            // (and somebody shoots at them meanwhile)
            if (points && !atMan && !written.empty() && wantsFight(hud->GetCurrTeam())) {
                if (alarm < 0) alarm = now;
                else if (now-alarm > .7) points = false, steps.clear(), at = 0, began = alarm = -1, ended = now-3, actor.home(1);
            } else alarm = -1;
        }
        // (what the step after "zoom in on him" goes by)
        if (binoculars.viewing && now-saw > .05) {
            for (const auto& p : script::LessonLooks())
                if (Dot(Normalize(p-TransformPoint(displaySample.head.Translation(),displaySample.reference)),Normalize(TransformVector(displaySample.head.Row(2)*-1,displaySample.reference))) > .978f) had += float(std::min(.1,now-saw));
            saw = now;
        }
        if (at < steps.size()) {
            if (began < 0) began = now;
            const float t = float(now-began);
            if (steps[at](t)) ++at, began = -1;
            else if (t > 12) say("gave up a step"), at = steps.size(), began = -1;
            if (at >= steps.size()) steps.clear(), at = 0, ended = now, pause = actor.chance(.3f,.9f), points = false;
            return;
        }
        if (now-ended < pause || game::CCinematicManager::Get()->Cineractive()) return;
        if (shows) return display(*hud);
        const auto step = errs || fiddles ? wanted(*hud) : std::string();
        if (errs && !step.empty() && errsAt(step,hud->GetCurrTeam())) return;
        if (fiddles && step.empty() && !glassesUp && wishes().empty() && now-ended > 2.5) return triesAny(hud->GetCurrTeam());
        decide(*hud);
        // (what is right once, then the wrong sign)
        if (!step.empty() && !steps.empty() && erred[step]%2 == 1) ++erred[step];
    }

private:
    using Goal = script::PlayerGoal;
    using Shape = performer::ArmPose;
    performer::Actor actor;
    std::deque<std::function<bool(float)>> steps;  // (one that runs may add others)
    size_t at = 0;
    double now = 0, began = -1, ended = 0, since = 0;
    float pause = .5f;
    std::string goal, told;
    int tries = 0;
    double sentAt = -100;   // the last order to go somewhere
    double firedAt = -100;  // ... to fire or to throw something
    bool glassesUp = false;
    float offOut = 0, offUp = 0;  // by how much he has corrected his pointing arm
    double inPlace = -1;
    float forward = 0;            // where he looked before he looked down
    bool points = false, atMan = false;  // his steps are about pointing somewhere; ... at a man
    bool flat = false;            // with the whole hand
    double looked = 0, stale = -1, alarm = -1;
    double saw = 0;
    float had = 0;                // for so long he had what he is to look at in the binoculars' picture
    Vec3 leg, legFrom;            // the place on the way that he sends them to, and where they stood for it
    bool onWay = false;
    bool obeys = true;            // the team can be given an order now (not in the first moments of the last one)
    int volleys = 0;              // so often he has fired at them from here
    // What no lesson says (FSW_DEV_PLAYER: `lesson`, `await`, `pad`, `walk` and `place` of game/dev_player.h)
    struct Written {
        std::string verb;
        std::vector<std::string> args;
        float number(size_t i) const { return i < args.size() ? std::strtof(args[i].c_str(),nullptr) : 0; }
    };
    std::vector<Written> written;
    int from = 0;                 // the team that he had before he poked another's key
    size_t row = 0;
    bool begun = false;           // the row

    // Pictures (",shots"; FSW_DEV_XR_FRAMES has to be there too): when a place or a man has been marked, on the way of a sign and when it is taken
    bool shots = false, shows = false, late = false, arm = false, side = false, empties = false;
    bool loose = false;           // (he marks no place for a grenade, he only points there)
    bool between = false;         // (and has his rifle up for a moment before he throws it)
    bool aims = false, belt = false, hails = false;  // (... throws it straight from there, from his belt; or chooses it right after a sign)
    bool mends = false;           // (his first mark is a few metres short, and he sets it again)
    bool card = false;            // (he knows nothing of the lesson but what the card before him says)
    bool mortal = false;          // (soldiers_cant_die was only for the pad's player, up to here)
    bool strays = false;          // (before a fire sector he marks somebody else, whom the lesson isn't about; with `card` the waypoint some metres too near at first)
    std::string strayed, aside;  // what he has done beside it already
    bool errs = false;            // (before what a step wants marked or ordered he does something else)
    unsigned seed = 0;
    std::map<std::string,int> erred;  // the steps, and how far he is with that
    std::map<std::string,int> hopeless;  // so often he has tried the same again
    float longer = 0;             // so long he keeps the next pinch
    bool fiddles = false;         // (while the lesson wants nothing of him he tries this and that)
    unsigned fiddled = 0;
    lesson::Prompt read = lesson::Count;
    bool hunts = false, drills = false;
    uint32_t carries = 0;  // ",gun=2b2b4a49": he is the man of the team, else of another, who has one of these
    float every = 1, turned = 0;
    std::vector<std::pair<double,std::string>> due;
    int taken = 0, shown = 0;
    double signAt = -10, noAt = -10;
    bool marked_ = false, up_ = false;
    void shot(float after, const std::string& name) { if (shots) due.push_back({now+after,name}); }
    void goesTo(const game::CHUDCmd& hud) {
        const auto* is = hud.viewed;
        if (!is || !is->team || !is->human || game::CCinematicManager::Get()->Cineractive()) return;
        for (const bool own : {true,false}) for (auto* a : own ? is->team->soldiers : game::CAIManager::Get()->USSoldiers())
            if (a && a != is && a->human && !a->IsDeadOrKnockedOut() && a->human->weapons[0] && a->human->weapons[0]->typeCrc == carries && !(is->human->weapons[0] && is->human->weapons[0]->typeCrc == carries)) {
                auto* h = game::CHUDCmd::Get();
                h->SetViewedAISoldier(a,false,false), h->SetSelectedAISoldier(a);
                log::print("pupil: is %08x with %08x",a->name,carries);
                return;
            }
    }
    void watch(int team) {
        if (const auto& w = signs.show; w.taken && w.time != signAt) signAt = w.time, shot(.12f,std::string("taken-")+signNames[int(w.sign)]);
        if (const bool is = marks[team].any(); is != marked_) if ((marked_ = is)) shot(.25f,"marked"), shot(1.4f,"mark-stays");
        if (rifleControl.raised != up_) if ((up_ = rifleControl.raised)) shot(.8f,"rifle");
        if (said.kind == Said::No && said.time != noAt) noAt = said.time, shot(.3f,std::string("refused-")+said.text), shot(1.8f,"after-that");
        for (size_t i=0;i<due.size();++i)
            if (now >= due[i].first) {
                auto name = "shot-"+std::to_string(++taken)+"-"+due[i].second;
                for (auto& c : name) if (c == ' ') c = '_';
                log::print("pupil: picture %s",name.c_str());
                vk::saveEyes(name.c_str());
                due.erase(due.begin()+long(i));
                break;  // (one a picture)
            }
    }
    // Everything once, in a mission (",show"; ",rifle": that alone)
    void display(const game::CHUDCmd& hud) {
        const auto before = [&](float far, float right) {
            const auto from = TransformPoint(actor.eyes,displaySample.reference);
            const auto way = TransformVector(turnedBy(lookAlong(displaySample.head),right*performer::deg),displaySample.reference);
            return from+way*far-Vec3{0,place.tall,0};
        };
        if (hunts) return hunt(hud.GetCurrTeam()&3);
        if (moves(hud.GetCurrTeam()&3)) return;
        switch (shown++) {
        case 0: return point(before(7,14),true);
        case 1: return sign("MOVE OUT",performer::moveOut());
        case 2: return sign("FACE THAT WAY",performer::face(28));
        case 3: return point(before(12,-16),true);
        case 4: return sign("MOVE OUT",performer::moveOut());
        case 5: return sign("HALT",performer::halt(false));
        case 6: return sign("TAKE COVER",performer::takeCover());
        case 7: return point(before(14,8),true);
        case 8: return sign("COVER MY MOVE",performer::coverMyMove());
        case 9:
            then([=,this](float t) {
                // before the shoulder; he looks down at it; and through the sights
                const auto hold = [&](int side) { return performer::rifle(actor.who(),side,1,2,-3,.32f,0,.5f,std::clamp((t-5)*2,0.f,1.f)); };
                if (t == 0) say("holds the rifle"), shot(1.8f,"hip"), shot(4.4f,"near"), shot(8,"aims");
                actor.planted = t > 2 && t < 5;
                actor.toPitch = t < 2 || t > 4.6f ? 0 : -48;
                actor.follow(1,hold(1)), actor.follow(0,hold(0));
                return t > 9;
            });
            // (",side": then across before him, where he sees its left side)
            if (side) then([this](float t) {
                if (t == 0) say("looks at its side"), shot(2.12f,"side");
                actor.toYaw = turned+(t > 2 && t < 2.8f ? 26.f : 0.f), actor.toPitch = t < 2.8f ? -26.f : 0.f;
                const float across = std::clamp(t < 2.8f ? t : 3.8f-t,0.f,1.f);
                for (int i:{0,1}) actor.follow(i,performer::rifle(actor.who(),i,1,2+40*across,-3,.32f,0,.5f,0));
                return t > 4;
            });
            // Pulls a few times (",empty": until nothing comes any more), and brings a new magazine as xr_reload.h has the way of the hand
            then([this](float t) {
                static float next = 0;
                static int pulls = 0;
                if (t == 0) say("fires"), next = 0, pulls = 0;
                const auto& has = rifleControl.rounds;
                const float in = t-next;
                const bool enough = empties ? rifleControl.magazine.clicked > 0 : pulls >= 4;
                const float keeps = has.automatic ? empties ? 5 : 1.1f : .15f;
                if (in > (empties ? keeps+.19f : keeps+1.45f) && !enough) {
                    next = t, ++pulls;
                    if (pulls == 1 || pulls == 3) shot(.09f,"fires"), shot(.13f,"fires-on");
                }
                for (int i:{0,1}) actor.follow(i,performer::rifle(actor.who(),i,1,2,-3,.32f,in < keeps && !enough ? 1.f : 0.f,.5f,pulls < 3 ? 1.f : .35f));
                static bool told = false;
                if (t == 0) told = false;
                if (enough && empties && in > .3f && !std::exchange(told,true)) shot(.3f,"empty"), actor.toPitch = -30;
                if (enough && in > (empties ? 1.2f : .8f)) return log::print("pupil: %d pulls, %d of %d rounds",pulls,has.clip,has.size), true;
                return t > (has.automatic ? 24 : 14);
            });
            newMagazine();
            then([this](float) { actor.planted = false, actor.home(0), actor.home(1); return true; });
            return;
        case 10:
            then([this](float t) { if (t == 0) say("looks to the side"), actor.toYaw = actor.yaw+75; return t > 60; });
            return;
        default: (void)hud; return;
        }
    }
    // ",hunts": an enemy that the HUD shows, through the sights, a round every second (",fast": as quick as a finger is), until he is down; then the next one;
    // ",drills": and straight ahead as long as there is none
    void hunt(int team) {
        then([this,team](float t) {
            using namespace game;
            static float next = 0, off[2]{};
            static uint32_t who = 0;
            if (t == 0) next = .8f, off[0] = off[1] = 0, who = 0;
            const CAISoldier* nearest = nullptr;
            float best = 1e9f;
            const Vec3 eye = actor.eyes+displaySample.head.Row(0)*.032f;
            for (const auto& e : CHUDDesignatorManager::Get()->Enemies()) {
                const auto* a = e.actor;
                if (!a || !a->human || !e.team[team].visible || a->IsDeadOrKnockedOut()) continue;
                const float far = length(local(a->GetWorldPos())-eye)*(a->name == who ? .5f : 1);
                if (far < best) best = far, nearest = a;
            }
            if (nearest && nearest->name != who) who = nearest->name, next = std::max(next,t+.8f), off[0] = off[1] = 0, log::print("pupil: aims at %08x, %.1f m",who,length(local(nearest->GetWorldPos())-eye));
            float yaw = actor.yaw, pitch = 0;
            if (nearest) {
                const Vec3 to = Normalize(local(nearest->GetWorldPos()+Vec3{0,.1f,0})-eye), is = rifleControl.line;
                yaw = std::atan2(to.x,-to.z)/performer::deg, pitch = std::asin(to.y)/performer::deg;
                face(yaw,pitch);
                const float beside = std::remainder(std::atan2(is.x,-is.z)/performer::deg-yaw,360.f), above = std::asin(is.y)/performer::deg-pitch;
                if (rifleControl.raised) off[0] = std::clamp(off[0]-beside*.03f,-15.f,15.f), off[1] = std::clamp(off[1]-above*.03f,-15.f,15.f);
                if (t > next && std::hypot(beside,above) < 1.2f) next = t+every;
            } else if (drills && t > next && rifleControl.raised) next = t+every;
            const auto b = actor.who().body;
            const float chest = std::atan2(b.Row(0).z,b.Row(0).x)/performer::deg, in = t-(next-every);
            for (int i:{0,1}) actor.follow(i,performer::rifle(actor.who(),i,1,std::clamp(std::remainder(yaw-chest,360.f),-60.f,60.f)+off[0],pitch+off[1],.32f,in < (rifleControl.rounds.automatic ? .7f*every : .15f) ? 1.f : 0.f,.5f,1));
            return (rifleControl.rounds.known() && !rifleControl.rounds.clip) || t > 11;
        });
        then([this](float) { if (rifleControl.rounds.known() && !rifleControl.rounds.clip) newMagazine(); return true; });
    }
    // (",card") It comes up, he fires a few rounds, and does what the card says then
    void triesRifle() {
        then([this](float t) {
            if (t == 0) say("holds the rifle"), shot(1.2f,"rifle");
            const bool pulls = rifleControl.raised && t > 2 && t < 5.2f && std::fmod(t,.7f) < .25f;
            for (int i:{0,1}) actor.follow(i,performer::rifle(actor.who(),i,1,2,-3,.32f,pulls ? 1.f : 0.f,.5f,1));
            if (t < 6.5f && !(t > 2 && lesson::showing == lesson::Magazine)) return false;
            const auto& has = rifleControl.rounds;
            log::print("pupil: %d of %d rounds, the card says %s",has.clip,has.size,lesson::showing == lesson::Count ? "nothing" : lesson::guides[lesson::showing].hands);
            shot(.1f,"magazine");
            return true;
        });
        then([this](float) {
            if (lesson::showing == lesson::Magazine) newMagazine();
            then([this](float) { actor.planted = false, actor.home(0), actor.home(1); return true; });
            return true;
        });
    }
    // By xr_reload.h's steps
    void newMagazine() {
        then([this](float t) {
            if (t == 0) say("a new magazine"), actor.toYaw = actor.yaw;
            if (t == 0 && !hunts) shot(.62f,"reload-1-pouch"), shot(1.06f,"reload-2-below"), shot(1.40f,"reload-3-in"), shot(2.6f,"reload-4-ready");
            actor.toPitch = t < .1f || t > 1.9f ? 0 : t < .8f ? -62 : -38, actor.toYaw = actor.yaw;
            actor.planted = true;
            actor.follow(1,performer::rifle(actor.who(),1,1,2,-3,.32f,0,.5f,.3f));
            const auto hold = performer::rifle(actor.who(),0,1,2,-3,.32f,0,.5f,.3f);
            const auto pose = [&](const reload::Step& s) {
                if (&s == std::begin(reload::steps) || &s == std::end(reload::steps)-1) return hold;
                const auto& at = s.belt ? beltFrame(displaySample) : game::grip::gun.at;
                Shape p;
                p.fingers = actor.body(0,TransformVector(s.along,at)), p.palm = actor.body(0,TransformVector(s.back,at)*-1), p.curl = s.curl;
                return actor.reach(0,p,TransformPoint(s.palm,at),0);
            };
            size_t i = 0;
            while (i+2 < std::size(reload::steps) && reload::steps[i+1].at <= t) ++i;
            const auto &a = reload::steps[i], &b = reload::steps[i+1];
            actor.follow(0,performer::mix(pose(a),pose(b),performer::evenly((t-a.at)/(b.at-a.at))));
            if (t > (hunts ? 2.2f : 4)) return actor.planted = false, true;
            return false;
        });
    }

    void say(const std::string& what) { if (what != told) log::print("pupil: %s",what.c_str()); told = what; }
    void then(std::function<bool(float)> step) { steps.push_back(std::move(step)); }
    float some(float low, float high) { return actor.chance(low,high); }
    static Vec3 local(Vec3 world) {
        Mat4 inv;
        return Inverse(displaySample.reference,&inv) ? TransformPoint(world,inv) : Vec3{0,0,-1};
    }
    // The head towards a place of the level, with an error of so many degrees
    void gaze(Vec3 world, float miss, float down=1) {
        const Vec3 to = local(world)-actor.eyes;
        face(std::atan2(to.x,-to.z)/performer::deg+actor.chance.about(miss),std::asin(std::clamp(to.y/std::max(.01f,length(to)),-1.f,1.f))/performer::deg*down+actor.chance.about(miss*.6f));
    }
    void face(float yaw, float pitch) { actor.toYaw = actor.yaw+std::remainder(yaw-actor.yaw,360.f), actor.toPitch = std::clamp(pitch,-65.f,60.f); }
    bool faces() const { return std::abs(actor.toYaw-actor.yaw) < 1.5f; }
    void ahead() { actor.toPitch = some(-8,2); }

    // The display at the left wrist, turned to the eyes
    Shape watch() {
        const auto off = [&](float v) { return actor.chance.about(v); };
        return actor.place(0,{-.05f+off(.03f),-.34f+off(.03f),-.33f+off(.035f)},{.97f,.05f+off(.12f),-.15f+off(.12f)},{off(.12f),.6f+off(.12f),.8f},some(.2f,.8f));
    }
    // The right index finger's tip before a place of the display or of the GPS (`face`: its axes)
    Shape finger(const Mat4& face, Vec3 on) {
        const Vec3 n = face.Row(2);
        Shape p;
        p.fingers = actor.body(1,Normalize(n*-.6f+actor.who().body.Row(0)*-.7f+Vec3{0,.1f,0}));
        p.palm = actor.body(1,Vec3{0,-1,0});
        p.curl = .85f, p.index = .08f, p.thumb = .4f;
        return actor.reach(1,p,TransformPoint(on,face),10);
    }
    // A key: `face` where it is now, `on` its middle
    void poke(std::function<Mat4()> face, Vec3 on, const char* name, float stays=0) {
        const Vec3 miss{actor.chance.about(.0035f),actor.chance.about(.0035f),0};
        const float quick = some(.12f,.24f), deep = some(.006f,.022f);
        then([=,this](float t) {
            if (t == 0) say(std::string("pokes ")+name);
            actor.follow(1,finger(face(),on+miss+Vec3{.01f,-.01f,.09f}));
            return t > .65f;
        });
        then([=,this](float t) {
            if (t == 0) actor.go(1,finger(face(),on+miss-Vec3{0,0,deep}),quick);
            // (held: the finger stays on the key, wherever that goes)
            if (stays > 0 && t > quick) actor.follow(1,finger(face(),on+miss-Vec3{0,0,deep}));
            return t > quick+stays+some(.03f,.09f);
        });
        then([=,this](float t) {
            if (t == 0) actor.go(1,finger(face(),on+miss+Vec3{.01f,-.02f,.11f}),.24f);
            return t > .26f;
        });
    }
    void wrist(int key, bool holds=false) {
        then([=,this](float t) {
            if (t == 0) actor.go(0,watch(),some(.4f,.7f)), actor.toPitch = some(-34,-18), actor.toYaw = actor.yaw+some(-14,4);
            if (!wristVisible(displaySample)) inPlace = -1;
            else if (inPlace < 0) inPlace = now;
            // (it doesn't show: he turns his wrist a little)
            if (t > 1.2f && inPlace < 0 && std::fmod(t,.8f) < .017f) actor.go(0,watch(),.3f);
            return inPlace >= 0 && now-inPlace > .2 && t > .5f;
        });
        const auto t = tile(key);
        poke([] { return wristFrame(displaySample); },{t.x,t.y,0},t.label,holds ? some(.7f,1.1f) : 0);
        then([=,this](float) { actor.home(1); return true; });
        then([=,this](float t) {
            // (he goes on looking at it for the next one)
            if (t < .7f) return false;
            actor.home(0);
            ahead();
            return true;
        });
    }

    // The right arm points at a place and corrects by what he sees; `pinch`: and marks it. `near`: so close will do, in metres from the line's end; negative:
    // in degrees from the line (for something far away in that direction)
    void point(Vec3 world, bool pinch, bool man=false, float near=.6f) {
        points = !shows, atMan = man;
        flat = actor.chance.in(.4f);
        const float curl = some(.7f,1), loose = some(.1f,.4f), usual = some(.08f,.22f), held = std::exchange(longer,0.f), hold = held > 0 ? held : usual;
        const auto arm = [=,this](float close) {
            const bool whole = flat;
            const auto who = actor.who();
            const Vec3 to = actor.body(1,Normalize(local(world)-who.shoulder(1)-Vec3{0,whole ? 0.f : .05f,0}));
            auto p = performer::straight(std::atan2(to.x,-to.z)/performer::deg+offOut,std::asin(to.y)/performer::deg+offUp,whole ? .92f : .68f,30,whole ? loose : curl);
            if (!whole) p.index = .06f, p.thumb = .5f;
            p.pinch = close;
            return p;
        };
        then([=,this](float t) {
            if (t == 0) {
                const Vec3 to = local(world)-actor.eyes;
                log::print("pupil: points at a %s, %.1f m away, %.0f degrees to the right, %.1f m below his eyes",man ? "man" : "place",std::hypot(to.x,to.z),
                           std::remainder(std::atan2(to.x,-to.z)/performer::deg-actor.yaw,360.f),-to.y);
                gaze(world+Vec3{0,.5f,0},3,.7f), offOut = actor.chance.about(3), offUp = actor.chance.about(3), inPlace = -1;
            }
            actor.follow(1,arm(0));
            // (a flat hand may be taken for a sign: with the finger then)
            if (t < .55f || !pointer.show) { inPlace = -1; if (t > 2.2f && std::exchange(flat,false)) say("takes the finger to point"); return false; }
            // (to a man by the line itself: where it ends on the ground says nothing about how high it passes him)
            // (nor where a wall right before him has it)
            const bool line = (near < 0 || (man && pointer.mark != Pointer::Mark::Enemy) || length(local(pointer.target)-joint(7)) < .3f*length(local(world)-joint(7))) && pointer.count > 1;
            const Vec3 from = line ? local(pointer.path[0]) : joint(7), is = local(line ? pointer.path[1] : pointer.target)-from, wants = local(world)-from;
            const auto turn = [](Vec3 v) { return std::atan2(v.x,-v.z)/performer::deg; };
            const auto up = [](Vec3 v) { return std::asin(std::clamp(v.y/std::max(.01f,length(v)),-1.f,1.f))/performer::deg; };
            const float aside = std::remainder(turn(wants)-turn(is),360.f), above = up(wants)-up(is);
            offOut += std::clamp(aside,-6.f,6.f)*.035f, offUp += std::clamp(above,-6.f,6.f)*.035f;
            offOut = std::clamp(offOut,-40.f,40.f), offUp = std::clamp(offUp,-30.f,30.f);
            const Vec3 off = pointer.target-world;
            // (or he reads that it is the target)
            const bool good = (pointer.label && !std::strcmp(pointer.label,"TARGET")) ||
                              (man ? pointer.mark == Pointer::Mark::Enemy : near < 0 ? std::hypot(aside,above) < -near : std::hypot(off.x,off.z) < std::max(near,.05f*length(wants)));
            if (!good) inPlace = -1;
            else if (inPlace < 0) inPlace = now;
            if (t > 8) {
                const Vec3 eye = TransformPoint(displaySample.head.Translation(),displaySample.reference), hand = TransformPoint(from,displaySample.reference);
                log::print("pupil: can't get the line there: to %.2f %.2f %.2f, it ends at %.2f %.2f %.2f, eyes %.2f %.2f %.2f, hand %.2f %.2f %.2f",world.x,world.y,world.z,
                           pointer.target.x,pointer.target.y,pointer.target.z,eye.x,eye.y,eye.z,hand.x,hand.y,hand.z);
            }
            return (inPlace >= 0 && now-inPlace > .25) || t > 8;
        });
        if (!pinch) {
            // (now and then the arm stays out)
            if (actor.chance.in(.7f)) then([this](float t) { if (t == 0) actor.home(1); return t > .5f; });
            return;
        }
        then([=,this](float t) {
            const float close = t < .16f ? t/.16f : t < .16f+hold ? 1 : 1-(t-.16f-hold)/.16f;
            actor.follow(1,arm(std::clamp(close,0.f,1.f)));
            return t > .32f+hold+.15f;
        });
        then([this](float t) { if (t == 0) actor.home(1); return t > .5f; });
    }
    // What the lesson waits for now, in a word
    static std::string wishes() {
        for (const auto& task : script::LessonTasks())
            for (const auto& g : task.goals)
                if (!(g.kind == Goal::Press && g.number == script::kActL1) && g.kind != Goal::Wait && g.kind != Goal::None)
                    return task.action+" "+std::to_string(int(g.kind))+" "+std::to_string(g.number);
        return {};
    }
    // A place that he can see on their way there: nobody shows a place behind a house, nor one that is hardly more than a dot
    static Vec3 towards(int team, Vec3 to) {
        const auto* t = game::CAIManager::Get()->GetTeamFromUI(team);
        const Vec3 eye = TransformPoint(displaySample.head.Translation(),displaySample.reference);
        const auto far = [&](Vec3 p) { return std::hypot(p.x-eye.x,p.z-eye.z); };
        const auto sees = [&](Vec3 p) {
            Vec3 hit;
            return !game::CPhysicsManager::TraceLine(eye,p+Vec3{0,.35f,0},&hit,nullptr,false,false) || length(hit-p) < 1;
        };
        std::vector<Vec3> way;
        if (!t || !t->leader) return to;
        if ((far(to) < 20 && sees(to)) || !game::DevPlayer::FindWay(*t->leader,&to) || !game::Pathfind(t->leader->GetFeetPos(),to,t->leader,true,&way,true)) return to;
        // (a step that is hardly one doesn't move them. At a corner he shows as far round it as he sees)
        Vec3 best = to, next = to, last = t->leader->GetFeetPos();
        bool any = false, round = false;
        float gone = 0;
        for (const auto& p : way) {
            const float l = length(p-last);
            for (float d=1; d<l+1; ++d) {
                const Vec3 q = last+(p-last)*std::min(1.f,d/std::max(l,.01f));
                if (far(q) > 16) return any ? best : q;
                const float walks = gone+std::min(d,l);
                if (walks > 4 && far(q) > 3.5f && sees(q)) best = q, any = true;
                if (walks > 7 && far(q) > 3.5f && !round) next = q, round = true;
            }
            last = p, gone += l;
        }
        return any ? best : next;
    }
    // Where a joint of the right hand is, by what the headset has
    static Vec3 joint(int n) { return displaySample.hand[1].tracked && displaySample.hand[1].there() ? displaySample.hand[1].joints[n] : displaySample.hand[1].grip.Translation(); }

    void sign(const char* name, const performer::Movement& m, bool right=false) {
        const int side = actor.chance.in(.75f) || right;
        then([=,this](float t) {
            if (t == 0) {
                points = false;
                say(std::string("signs ")+name+(side ? "" : " with the left arm")), actor.make(side,m);
                // (",arm": he watches his own arm)
                if (arm) actor.planted = true, forward = actor.yaw, face(forward+(side ? 50.f : -50.f),m.keys[m.keys.size()/2].pose.up > 60 ? 42.f : 4.f);
                shot(m.keys.back().at*actor.manner.tempo*.45f,std::string("on-the-way-")+name);
            }
            return t > .1f && !actor.busy(side);
        });
        then([this](float) { if (arm) face(forward,0), actor.planted = false; ahead(); return true; });
    }

    // The left hand takes the binoculars from the chest and lifts them to the eyes; or takes them back
    void glasses(bool up) {
        const auto chest = [this](float curl, Vec3 off = {}) {
            const auto& s = displaySample;
            const Vec3 wrist = Binoculars::belt(s,seated())-(opticsIn(s.hand[0],s.head)-s.hand[0].grip.Translation())+off;
            Shape p;
            p.fingers = {-.18f,.8f,-.55f}, p.palm = {-1,-.1f,-.1f}, p.curl = curl;
            return actor.reach(0,p,wrist,1);
        };
        const auto eyes = [this](float curl) {
            Shape p;
            p.fingers = {-.18f,.8f,-.55f}, p.palm = {-1,-.1f,-.1f}, p.curl = curl;
            return actor.reach(0,p,Binoculars::eyes(displaySample),0);
        };
        if (up) {
            then([=,this](float t) {
                // (he has to see them to take them)
                if (t == 0) say("takes the binoculars"), forward = actor.yaw, face(forward-8,-46);
                if (t > .25f) actor.follow(0,chest(.1f));
                return t > 1.1f;
            });
            then([=,this](float t) { actor.follow(0,chest(std::min(1.f,t/.2f))); return t > .35f; });
            // (most look up at the man on the roof with bare eyes first, and lift them then)
            const auto places = script::LessonLooks();
            const bool first = !places.empty() && actor.chance.in(.6f);
            if (first) then([=,this,stays = some(.6f,2.5f)](float t) {
                // (in his hand already, before the chest)
                actor.follow(0,chest(1,lookAlong(displaySample.head)*.16f+Vec3{0,.10f,0}));
                if (t > .4f && told != "looks there with bare eyes") say("looks there with bare eyes"), gaze(places[0],9);
                return t > .4f+stays;
            });
            // (before cameras that don't see his hand while he looks up he lifts them looking ahead)
            then([=,this](float t) { if (t > (first ? 1.2f : .15f)) face(forward,0); actor.follow(0,eyes(.95f)); return binoculars.viewing || t > 2.2f; });
        } else {
            then([=,this](float t) {
                if (t == 0) say("hangs the binoculars back"), forward = actor.yaw, face(forward-8,-40);
                actor.follow(0,chest(.95f));
                return t > .9f;
            });
            then([=,this](float t) { actor.follow(0,chest(std::max(0.f,1-t/.2f))); return t > .35f; });
            then([this](float t) { if (t == 0) actor.home(0), face(forward,some(-6,2)); return t > .6f; });
        }
        then([=,this](float) { glassesUp = up && binoculars.viewing; return true; });
    }
    // As one looks for a man through binoculars: they are up already, he looks here and there, takes them down and lifts them again, and when he has found him he
    // isn't in the middle of the picture, nor for long.
    void search(Vec3 place) {
        const auto at = [this](Vec3 off) {
            Shape p;
            p.fingers = {-.18f,.8f,-.55f}, p.palm = {-1,-.1f,-.1f}, p.curl = .95f;
            return actor.reach(0,p,Binoculars::eyes(displaySample)+off,0);
        };
        const auto look = [=,this](std::function<void()> way, float stays, bool up) {
            then([=,this,since = 0.f](float t) mutable {
                if (t == 0) way(), since = 0;
                actor.follow(0,at(up ? Vec3{} : Vec3{.02f,-.30f,-.08f}));
                if (!faces()) since = t;
                return t-since > stays;
            });
        };
        const float middle = actor.yaw;
        for (int i=int(some(1,4.99f));i>0;--i) {
            const float yaw = middle+some(-80,80), pitch = some(-20,45);
            const bool down = actor.chance.in(.35f);
            look([=,this] { say("looks for him through the binoculars"), face(yaw,pitch); },some(.2f,1.2f),!down);
            if (down) look([] {},some(.1f,.4f),true);
        }
        const Vec3 off{actor.chance.about(5),actor.chance.about(4),0};
        look([=,this] { say("has him in the binoculars"), gaze(place+Vec3{0,.9f,0},0), actor.toYaw += off.x, actor.toPitch += off.y; },some(.6f,1),true);
    }
    // The GPS from the left hip and back
    void gps(bool open) {
        const auto hip = [this](float curl) {
            Shape p;
            p.fingers = {0,-.95f,-.3f}, p.palm = {-1,-.1f,-.1f}, p.curl = curl;
            return actor.reach(0,p,pocket(displaySample,seated()),1);
        };
        const auto read = [this] { return actor.place(0,{-.12f,-.34f,-.40f},{0,.3f,-.95f},{-1,.1f,.1f},.75f); };
        then([=,this](float t) {
            if (t == 0) say(open ? "takes the GPS" : "hangs the GPS back"), forward = actor.yaw, face(forward-32,-52);
            if (t > .25f) actor.follow(0,hip(open ? .1f : .75f));
            return t > 1.15f;
        });
        then([=,this](float t) { actor.follow(0,hip(open ? std::min(1.f,t/.2f) : std::max(0.f,1-t/.2f))); return t > .35f; });
        then([=,this](float t) {
            if (t == 0) { if (open) actor.go(0,read(),.6f), face(forward,-25); else actor.home(0), face(forward,some(-6,2)); }
            return t > 1.2f;
        });
    }
    void page(uint16_t key, const char* name) {
        for (const auto& part : Receiver::parts)
            if (part.key == key) poke([] { return receiverFrame(displaySample); },{part.x,part.y,0},name);
        then([this](float) { actor.home(1); return true; });
    }

    // The handset from the left shoulder to the ear, a few words, and back
    void radio() {
        then([=,this](float t) {
            if (t == 0) say("takes the radio"), actor.go(0,actor.place(0,{-.17f,.01f,.02f},{.18f,.8f,-.55f},{-1,.1f,.1f},some(.6f,.95f)),some(.5f,.8f));
            return (t > .9f && radioHand == 0) || t > 3;
        });
        then([talks = some(.8f,2.f)](float t) { return t > talks; });
        then([this](float t) { if (t == 0) actor.home(0); return t > .7f; });
    }
    // An enemy that the headset shows him: the one nearest to `about`, or to where he looks
    static std::optional<Vec3> foe(int team, const std::optional<Vec3>& about, bool vehicles=true) {
        std::optional<Vec3> found;
        const Vec3 eye = TransformPoint(displaySample.head.Translation(),displaySample.reference);
        const Vec3 look = Normalize(TransformVector(displaySample.head.Row(2)*-1,displaySample.reference));
        float best = 1e9f;
        for (const auto& e : game::CHUDDesignatorManager::Get()->Enemies()) {
            const auto& c = e.team[team&3];
            if (!c.visible || e.deathRemaining > 0 || (e.vehicle && !vehicles)) continue;
            const Vec3 body = c.position+Vec3{0,e.vehicle ? 1.f : .1f,0};
            const float off = about ? length(body-*about) : 1-Dot(Normalize(body-eye),look);
            if (off < best) best = off, found = body;
        }
        return found;
    }
    // (",errs") The step that wants a mark or an order now, by what it asks for and where; empty: none does
    std::string wanted(const game::CHUDCmd& hud) {
        if (hud.state == &game::CHUDGPSState::s_Instance || glassesUp) return {};
        const auto near = [](const Vec3& p) { return " "+std::to_string(int(std::lround(p.x)))+" "+std::to_string(int(std::lround(p.z))); };
        if (row < written.size() && written[row].verb != "lesson")
            return written[row].verb == "walk" || written[row].verb == "place" ? "step "+std::to_string(row+1) : std::string();
        for (const auto& task : script::LessonTasks())
            for (const auto& g : task.goals)
                switch (g.kind) {
                case Goal::Stand: case Goal::Cursor: case Goal::Aim: return task.action+" "+std::to_string(int(g.kind))+near(g.pos);
                case Goal::TargetCursor: case Goal::Bound: case Goal::GrenadeCursor: case Goal::SupportCursor: case Goal::Down: return task.action+" "+std::to_string(int(g.kind));
                case Goal::Team: case Goal::Gps: return task.action+" reaches "+std::to_string(int(g.kind));
                case Goal::Press:
                    for (int a : {script::kActSwitchTeam,script::kActSwitchTeamRepeat,script::kActR2,script::kActL2}) if (g.number == a) return task.action+" reaches for "+std::to_string(a);
                    for (int a : {script::kActMoveCursor,script::kActMoveCursorHold,script::kActMoveCursorRepeat,script::kActButton10,script::kActButton10Repeat,script::kActButton11,
                                  script::kActButton11Repeat,script::kActTargetPress,script::kActTargetRepeat,script::kActGrenade1,script::kActGrenade2,script::kActTargetFire})
                        if (g.number == a) return task.action+" press "+std::to_string(a);
                    break;
                default: break;
                }
        return {};
    }
    // First he marks something else, whatever a man may think of, and once he has begun with the right thing he makes a sign that nobody wants. Twelve seeds have every
    // step with every one of them.
    bool errsAt(const std::string& step, int team) {
        const int before = erred[step];
        // (the other team, the map or the handset: with a grenade chosen the game takes none of them)
        const bool reaches = step.find(" reaches ") != step.npos;
        if (before && (reaches || before != 2)) return false;
        ++erred[step];
        unsigned mix = seed;
        for (const char c : step) mix += unsigned(c)*7;
        goal = wishes(), since = now, tries = 0;
        const Vec3 eye = TransformPoint(displaySample.head.Translation(),displaySample.reference), way = TransformVector(lookAlong(displaySample.head),displaySample.reference);
        const auto does = [&](const std::string& what) { log::print("pupil: wrong on purpose, %s: %s",step.c_str(),what.c_str()); };
        if (reaches) {
            const auto* scripts = script::CScriptManager::Get();
            if (scripts->locksOn && scripts->IsLocked(script::kActButton11Repeat)) return false;
            return does("chooses a grenade first"), wrist(4,true), true;
        }
        if (before == 2) {
            struct Wrong { const char* name; performer::Movement m; };
            const Wrong all[]{{"MOVE OUT",performer::moveOut()},{"COVER MY MOVE",performer::coverMyMove()},{"FIRE",performer::fire(2)},{"SUPPRESS",performer::fire(5)},
                              {"HALT",performer::halt()},{"FREEZE",performer::halt(true)},{"TAKE COVER",performer::takeCover()},{"GET DOWN",performer::getDown()},
                              {"FACE THAT WAY",performer::face(some(-30,30))},{"CEASE FIRE",performer::ceaseFire()},{"THROW",performer::throwing()},{"CANCEL",performer::crossed()}};
            const auto& w = all[(mix*5+3)%std::size(all)];
            does(std::string("signs ")+w.name);
            return sign(w.name,w.m), true;
        }
        std::optional<Vec3> wants, man;
        for (const auto& task : script::LessonTasks()) for (const auto& g : task.goals) if (!wants && (g.kind == Goal::Stand || g.kind == Goal::Cursor)) wants = g.pos;
        std::vector<Vec3> men;
        for (const auto& e : game::CHUDDesignatorManager::Get()->Enemies()) if (const auto& c = e.team[team&3]; c.visible && e.deathRemaining <= 0) men.push_back(c.position+Vec3{0,.1f,0});
        if (!men.empty()) man = men[(mix/12)%men.size()];
        const float beside = actor.chance.in(.5f) ? 4.f : -4.f;
        const Vec3 level = Normalize(Vec3{way.x,0,way.z}), side{-level.z,0,level.x};
        const Vec3 place = wants && length(*wants-eye) < 25 ? *wants+side*beside : eye+level*some(6,10)+side*(beside*.5f)-Vec3{0,::fsw::xr::place.tall,0};
        // (nobody to be seen: a place instead)
        const auto aMan = [&](float holds=0) { longer = holds, man ? point(*man,true,true) : point(place+side,true); };
        const auto aPlace = [&](float holds=0) { longer = holds, point(place,true); };
        const char* who = man ? "a man" : "(sees nobody) a place";
        switch (mix%12) {
        case 0: does(std::string("marks ")+who), aMan(); break;
        case 1: does("looks through one man's eyes"), wrist(9); break;
        case 2: does(std::string("marks ")+who+" and a place"), aMan(), aPlace(); break;
        case 3: does(std::string("marks a place and ")+who), aPlace(), aMan(); break;
        case 4: does("marks a place twice"), aPlace(), aPlace(); break;
        case 5:
            does(std::string("marks ")+who+" and has him shot"), aMan(), sign("FIRE",performer::fire(2));
            then([this,team,man](float t) { const auto is = foe(team,man); return t > 8 || !man || !is || length(*is-*man) > 2; });
            break;
        case 6: does(std::string("marks ")+who+" and takes it back by a long pinch"), aMan(), aMan(1.5f); break;
        case 7: does("marks a place and takes it back by a long pinch"), aPlace(), aPlace(1.5f); break;
        case 8: does(std::string("marks ")+who+" and crosses his wrists"), aMan(), sign("CANCEL",performer::crossed()); break;
        case 9: does("marks a place and clears it at his wrist"), aPlace(), wrist(10); break;
        case 10: does("chooses a grenade and leaves it"), wrist(4,true); break;
        default: does("pokes the key of the other team"), wrist(team == 2 ? 5 : 6); break;
        }
        return true;
    }
    // (",fiddles") What somebody does who doesn't wait for the instructor's last word
    void triesAny(int team) {
        const Vec3 eye = TransformPoint(displaySample.head.Translation(),displaySample.reference), way = TransformVector(lookAlong(displaySample.head),displaySample.reference);
        const auto man = foe(team,{});
        const unsigned what = (seed+5*fiddled++)%12;
        goal = wishes();
        static constexpr const char* names[]{"one man's eyes","the other team","marks a place","marks a man","chooses a grenade","MOVE OUT","COVER MY MOVE","FIRE","HALT","FACE THAT WAY","TAKE COVER","marks a place and COVER MY MOVE"};
        log::print("pupil: wrong on purpose, meanwhile: %s",names[what]);
        const auto place = eye+Normalize(Vec3{way.x,0,way.z})*some(6,10)-Vec3{0,::fsw::xr::place.tall,0};
        switch (what) {
        case 0: return wrist(9);
        case 1: return wrist(team == 2 ? 5 : 6);
        case 2: return point(place,true);
        case 3: return man ? point(*man,true,true) : point(place,true);
        case 4: return wrist(4,true);
        case 5: return sign("MOVE OUT",performer::moveOut());
        case 6: return sign("COVER MY MOVE",performer::coverMyMove());
        case 7: return sign("FIRE",performer::fire(2));
        case 8: return sign("HALT",performer::halt());
        case 9: return sign("FACE THAT WAY",performer::face(some(-30,30)));
        case 10: return sign("TAKE COVER",performer::takeCover());
        default: point(place,true), sign("COVER MY MOVE",performer::coverMyMove()); return;
        }
    }
    // (",strays")
    bool marksAnother(int team, const Vec3& sector) {
        if (!strays || strayed == goal) return false;
        strayed = goal;
        const auto* camera = game::GetVideoCamera();
        std::optional<Vec3> found;
        float best = .80f;
        for (const auto& e : game::CHUDDesignatorManager::Get()->Enemies()) {
            const auto& c = e.team[team&3];
            if (!camera || !c.visible || e.deathRemaining > 0) continue;
            const Vec3 body = c.position+Vec3{0,e.vehicle ? 1.f : .1f,0}, from = camera->local.Translation();
            if (const float same = Dot(Normalize(sector-from),Normalize(body-from)); same < best) best = same, found = body;
        }
        if (!found) return log::print("pupil: there is nobody else to mark"), false;
        log::print("pupil: marks another one first, %.0f degrees beside the sector",std::acos(best)/performer::deg);
        point(*found,true,true);
        return true;
    }
    // At the enemy that the lesson is about: shown first, and the sign then
    void shoot(const std::optional<Vec3>& about, int team, bool more) {
        const auto sector = script::LessonSector();
        // (who is somewhere else isn't the one that the arrow at the card shows)
        const auto at = sector && !enemyAbout(sector,{}) ? std::nullopt : foe(team,about);
        if (sector && marksAnother(team,*sector)) return;
        if (!meant(marks[team&3].target,sector)) {
            if (at) return point(*at,true,true);
            // (nobody there: he looks where they are to fire, the sign then)
            say(sector ? "sees nobody there" : "sees no enemy");
            then([=,this](float t) {
                if (t == 0) sector ? gaze(*sector,12) : about ? gaze(*about+Vec3{0,1,0},12) : face(actor.yaw+some(-70,70),some(-10,5));
                return t > 1.2f;
            });
            if (sector) firedAt = now, sign(more ? "SUPPRESS" : "FIRE",performer::fire(more ? 5 : 2));
            return;
        }
        firedAt = now;
        sign(more ? "SUPPRESS" : "FIRE",performer::fire(more ? 5 : 2));
    }
    // What the team throws or launches: the kind first, at the display, and then the place
    void throws(int action, const std::optional<Vec3>& about, int team) {
        const bool open = game::CameraInput().grenadeCursorActive, launcher = game::CTargetCursor::Get()->active && game::CTargetCursor::Get()->kind == 7;
        if (!open && !launcher) {
            if (hails) then([this](float t) {
                if (t == 0) say("signs HALT before that"), actor.make(1,performer::halt());
                return t > .3f && ((signs.show.taken && displaySample.time-signs.show.time < .4) || t > 1.8f);
            });
            return wrist(4,true);
        }
        const int item = game::CHUDDPad::Get()->grenadeItem;
        if (action == script::kActGrenade1 && item != 1) return wrist(2);
        if (action == script::kActGrenade2 && item != 2) return wrist(3);
        if (action == script::kActTargetFire && !launcher) return wrist(1);
        auto at = about ? about : foe(team,about);
        // (what is marked in the level)
        const auto* all = game::CObjectiveManager::Get();
        for (unsigned i=0;!at && i<all->GetCount();++i) if (all->IsActive(i)) at = all->GetObjectivePosition(i);
        if (!at) at = script::LessonSector();
        if (!at) return say("sees nothing to throw it at");
        firedAt = now;
        if (mends) {
            const Vec3 eyes = TransformPoint(displaySample.head.Translation(),displaySample.reference);
            point(*at+Vec3{eyes.x-at->x,0,eyes.z-at->z}*.35f,true,false,1.6f);
        }
        // (marked first, or thrown where the arc goes)
        point(launcher ? *at+Vec3{0,.9f,0} : *at,!loose && actor.chance.in(.7f),launcher && foe(team,about),1.6f);
        if (between || aims)
            then([this](float t) {
                if (t == 0) say("takes his rifle up before that");
                for (int i:{0,1}) actor.follow(i,performer::rifle(actor.who(),i,1,2,-3,.32f,0,.5f,1));
                if (t > 1.8f && aims && actor.chance.in(.6f)) actor.home(0);
                return t > 1.8f;
            });
        if (between) then([this](float t) { if (t == 0) actor.home(0), actor.home(1); return t > .7f; });
        if (belt)
            then([this](float t) {
                if (t == 0) say("his hand goes to the belt before that"), actor.go(1,{some(6,24),some(-80,-66),some(.70f,.88f),{-.1f,-1,-.25f},{-1,0,0},some(.4f,.9f)},some(.3f,.6f));
                return t > 1.2f;
            });
        // (the other hand holds the rifle)
        if (launcher) sign("FIRE",performer::fire(),aims);
        else sign("THROW",performer::throwing(),aims);
    }

    // The team is under way
    static bool moves(int team) {
        const auto* t = game::CAIManager::Get()->GetTeamFromUI(team);
        return t && std::any_of(t->soldiers.begin(),t->soldiers.end(),[](const game::CAISoldier* s) { return !s->IsDeadOrKnockedOut() && !s->IsFinished(); });
    }
    static bool marked(int team, Vec3 place, float near) {
        const auto& m = marks[team&3].place;
        return m.on && std::hypot(m.stand.x-place.x,m.stand.z-place.z) < near;
    }

    // The team to a place, shown first and the sign then
    void send(int team, Vec3 place, const char* name, const performer::Movement& m) {
        const auto* t = game::CAIManager::Get()->GetTeamFromUI(team);
        const Vec3 stands = t && t->leader ? t->leader->GetFeetPos() : Vec3{};
        // (the instructor's waypoint in one order: he takes no other place)
        const auto* scripts = script::CScriptManager::Get();
        const bool only = scripts->IsLocked(script::kActMoveCursorHold) || (scripts->locksOn && !script::LessonPlaces().empty());
        if (!onWay || length(stands-legFrom) > 1) leg = only ? place : towards(team,place), legFrom = stands, onWay = true;
        // (a place on the way is as good a step beside it. Not where he meant it: once more, the third time wherever it is)
        const float near = length(leg-place) < 1 ? 1.4f : 3.2f;
        const auto& mine = marks[team&3].place;
        // (nor where the order wasn't taken: he is told to mark it again)
        const bool refused = said.kind == Said::No && said.time > mine.time;
        if (refused || (!marked(team,leg,near) && !(tries > (only ? 6 : 2) && mine.on))) return point(leg,true,false,near-.8f);
        sign(name,m);
        sentAt = now;
    }
    // An enemy who shows himself is fired at first, and again while he is there. (From one place not for ever, at one far off twice: he may have found cover. And
    // rifles do nothing to a tank.)
    bool wantsFight(int team) const {
        if (script::CScriptManager::Get()->IsLocked(script::kActTargetPress) || game::CameraInput().grenadeCursorActive) return false;
        if (game::CMovementCursor::Get()->mode == game::CMovementCursor::kModeTarget) return false;
        const auto at = foe(team,{},false);
        const float far = at ? length(*at-TransformPoint(displaySample.head.Translation(),displaySample.reference)) : 99;
        return far < 70 && (volleys < (far < 45 ? 5 : 2) || now-firedAt > 15);
    }
    bool fights(int team) {
        if (!wantsFight(team)) return false;
        const auto at = foe(team,{},false);
        if (now-firedAt < 3) return true;
        if (now-firedAt > 15) volleys = 0;
        if (marks[team&3].target.on) ++volleys;
        goal = wishes();
        shoot(at,team,volleys > 1);
        return true;
    }
    // While they run the next place is shown already, and they go on without a stop in the open
    bool runsOn(int team, Vec3 to) {
        const auto* t = game::CAIManager::Get()->GetTeamFromUI(team);
        if (!obeys || !t || !t->leader || now-sentAt < 1 || game::CameraInput().grenadeCursorActive) return false;
        const Vec3 stands = t->leader->GetFeetPos();
        if (std::hypot(stands.x-to.x,stands.z-to.z) < 9 || std::hypot(leg.x-to.x,leg.z-to.z) < 1) return false;
        leg = towards(team,to), legFrom = stands;
        point(leg,true,false,2.4f), sign("MOVE OUT",performer::moveOut());
        ++tries, sentAt = now;
        return true;
    }
    // The next of the written steps; false: it is the lesson's turn
    bool follows(int team) {
        // (the lesson has begun again)
        if (row && !written[0].args.empty() && written[0].verb == "lesson" && !game::DevPlayer::Ran(written[0].args[0])) row = 0, begun = false;
        for (; row < written.size(); ++row, begun = false) {
            const auto& w = written[row];
            const bool first = !std::exchange(begun,true);
            if (first) {
                std::string text = w.verb;
                for (const auto& a : w.args) text += " "+a;
                log::print("pupil: step %d: %s",int(row+1),text.c_str());
                tries = 0, onWay = false, since = now;
            }
            if (w.verb == "lesson") {
                if (w.args.empty() || !game::DevPlayer::Ran(w.args[0])) return false;
            } else if (w.verb == "await") {
                if (!w.args.empty() && !game::DevPlayer::Ran(w.args[0])) {
                    // (the key that he poked didn't take: once more)
                    if (now-since > 32 && row && written[row-1].verb == "pad") --row, begun = false;
                    return true;
                }
            } else if (w.verb == "pad") {
                const float held = w.number(0);
                if (w.args.size() > 1 && w.args[1] == "triangle") {
                    // (a key that did nothing he pokes again)
                    if (first) from = team;
                    else if (team != from || ++tries > 4) continue;
                    return wrist(held > .5f ? 7 : team == 1 ? 6 : 5), true;
                }
                if (!first) continue;
                return then([=](float t) { return t > held; }), true;
            } else if (w.verb == "walk" || w.verb == "place") {
                const auto* t = game::CAIManager::Get()->GetTeamFromUI(team);
                if (!t || !t->leader) continue;
                const Vec3 stands = t->leader->GetFeetPos();
                Vec3 to{w.number(0),stands.y,w.number(1)};
                const bool there = w.verb == "walk" ? std::hypot(stands.x-to.x,stands.z-to.z) < 3 : sentAt > since;
                // (who fires isn't done with it either: there is there)
                if ((there && (!moves(team) || now-sentAt > 6)) || (w.verb == "place" && there)) continue;
                if (script::CScriptManager::Get()->IsLocked(script::kActLeftStick) || !obeys || fights(team) || (tries && now-ended < 2.2)) return true;
                const bool runs = moves(team);
                if (runs && w.verb == "walk" && runsOn(team,to)) return goal = wishes(), true;
                if (runs && now-sentAt < 25) return true;
                ++tries, goal = wishes();
                // (a grenade that he has forgotten is put away first)
                if (w.verb == "walk" && (game::CameraInput().grenadeCursorActive || (game::CTargetCursor::Get()->active && game::CTargetCursor::Get()->kind == 7)))
                    return sign("HALT",performer::halt(false)), true;
                // (the support's target: shown, and that is the order)
                if (game::CameraInput().grenadeCursorActive || game::CMovementCursor::Get()->mode == game::CMovementCursor::kModeTarget) return point(to,true), sentAt = now, true;
                return send(team,to,"MOVE OUT",performer::moveOut()), true;
            } else {
                log::print("pupil: knows no step %s",w.verb.c_str());
            }
        }
        return !written.empty();
    }

    // ",card": what the card says he does, and nothing else. (He sees where the places and the people are.) What it asks for more than once, and how long it says nothing,
    // is in the log.
    void reads(const game::CHUDCmd& hud) {
        using namespace lesson;
        const int team = hud.GetCurrTeam();
        const auto says = lesson::showing;
        const auto* scripts = script::CScriptManager::Get();
        const Vec3 eye = TransformPoint(displaySample.head.Translation(),displaySample.reference);
        goal = wishes();
        std::optional<Vec3> place, looks;
        for (const auto& task : script::LessonTasks())
            for (const auto& g : task.goals) {
                if (!place && (g.kind == Goal::Stand || g.kind == Goal::Cursor || g.kind == Goal::Lift || g.kind == Goal::Aid)) place = g.pos;
                if (!looks && g.kind == Goal::Look) looks = g.pos;
            }
        const auto sector = script::LessonSector();
        auto thing = script::LessonTarget(eye);
        const auto* all = game::CObjectiveManager::Get();
        for (unsigned i=0;!thing && i<all->GetCount();++i) if (all->IsActive(i)) thing = all->GetObjectivePosition(i);
        if (!thing) thing = sector;
        if (says != read) {
            if (read == Count && now-since > 20) log::print("pupil: the card said nothing for %.0f s",now-since);
            read = says, since = now, tries = 0;
            log::print("pupil: the card says %s (%s)",says == Count ? "nothing" : guides[says].hands,goal.c_str());
        }
        if (glassesUp && !binoculars.viewing) glassesUp = false;
        if (glassesUp) {
            if (looks) return search(*looks);
            if (says != Zoom && now-since > 1) return glasses(false);
        }
        if (says == Count || (tries && now-ended < 2.2)) return;
        if (tries++) log::print("pupil: the card still says it, try %d (%s)",tries,goal.c_str());
        const bool launcher = game::CTargetCursor::Get()->active && game::CTargetCursor::Get()->kind == 7;
        const auto turns = [&](const std::optional<Vec3>& to) {
            then([=,this](float t) { if (t == 0) say("looks there"), to ? gaze(*to+Vec3{0,1,0},8) : face(actor.yaw+(actor.chance.in(.5f) ? 60.f : -60.f),some(-6,4)); return t > 1.2f; });
        };
        switch (says) {
        case Mark:
            if (sector && !place && marksAnother(team,*sector)) return;
            if (launcher || game::CameraInput().grenadeCursorActive) {
                if (!thing) return say("sees nothing to throw it at");
                return point(launcher ? *thing+Vec3{0,.9f,0} : *thing,true,launcher && foe(team,thing),1.6f);
            }
            // (the fire sector of a bound)
            if (sector && game::CTargetCursor::Get()->active) return point(*sector,true,false,-3);
            if (!place) return point(game::CMovementCursor::Get()->loc.pos,true);
            leg = (length(*place-eye) < 25 && scripts->IsLocked(script::kActMoveCursorHold)) || !script::LessonPlaces().empty() ? *place : towards(team,*place);
            // (",strays": the instructor's waypoint is marked beside it at first)
            if (strays && !script::LessonPlaces().empty() && aside != goal+std::to_string(int(leg.x))) {
                aside = goal+std::to_string(int(leg.x));
                say("marks a place some metres before the waypoint");
                return point(leg+Normalize(Vec3{eye.x-leg.x,0,eye.z-leg.z})*4.5f,true);
            }
            return point(leg,true,false,length(leg-*place) < 1 ? .6f : 2.4f);
        case Target:
            if (sector && marksAnother(team,*sector)) return;
            if (const auto at = foe(team,sector ? sector : thing)) {
                // (and the ground a good way beside the man)
                if (strays && aside != "man "+goal) {
                    aside = "man "+goal;
                    say("marks the ground beside them");
                    const Vec3 to = *at-eye;
                    return point(eye+Vec3{.91f*to.x-.42f*to.z,to.y-2,.42f*to.x+.91f*to.z},true,false,-4);
                }
                return point(*at,true,true);
            }
            return turns(thing);
        case Fire: case Suppress:
            if (sector && marksAnother(team,*sector)) return;
            if (!meant(marks[team&3].target,sector)) turns(sector ? sector : foe(team,thing));
            return sign(says == Fire ? "FIRE" : "SUPPRESS",performer::fire(says == Fire ? 2 : 5));
        case Action: return sign("MOVE OUT",performer::moveOut());
        case Bound:
            // (",strays": a man is marked before it, whom the order isn't about)
            if (strays && aside != "bound "+goal)
                if (const auto at = foe(team,{})) {
                    aside = "bound "+goal;
                    say("marks a man before it");
                    return point(*at,true,true);
                }
            return sign("COVER MY MOVE",performer::coverMyMove());
        case Cancel: case Drop: return sign("HALT",performer::halt(says == Drop));
        case Cover: return sign("TAKE COVER",actor.chance.in(.6f) ? performer::takeCover() : performer::getDown());
        case CeaseFire: return sign("CEASE FIRE",performer::ceaseFire());
        case Throw: return sign("THROW",performer::throwing());
        case Unmark: return sign("CANCEL",performer::crossed());
        case Face: case North: case South: case East: case West:
            if (looks) turns(looks);
            return sign("FACE THAT WAY",performer::face(some(-12,20)));
        case Report: return radio();
        case GPS: return gps(true);
        case Close: return page(kCircle,"EXIT");
        case Page: return page(kCross,"PAGE");
        case Help: return page(kTriangle,"HELP");
        case Recon: return page(kSquare,"RECON");
        case Zoom: return glasses(true);
        case Camera: return turns(looks);
        case Aim: if (sector) return point(*sector,false,false,-3); [[fallthrough]];
        case Move: return point(place && says == Move ? *place : thing ? *thing : eye+TransformVector(lookAlong(displaySample.head),displaySample.reference)*6-Vec3{0,::fsw::xr::place.tall,0},false);
        case Item: return wrist(4,true);
        case WristAim: return wrist(4);
        case Pause: case WristOK: return wrist(says == Pause ? 8 : 10);
        case Shoulder: return triesRifle();
        case lesson::Magazine: newMagazine(); return then([this](float) { actor.planted = false, actor.home(0), actor.home(1); return true; });
        default: break;
        }
        if (const int key = lesson::key(says); key >= 0) return wrist(key);
        say(std::string("doesn't know what that is: ")+guides[says].hands);
    }

    void decide(const game::CHUDCmd& hud) {
        if (follows(hud.GetCurrTeam())) return;
        if (card) return reads(hud);
        // (who has come to nothing so often reads the card)
        if (errs && hopeless[wanted(hud)] > 5) return log::print("pupil: is at a loss and does what the card says"), reads(hud);
        const auto tasks = script::LessonTasks();
        const bool map = hud.state == &game::CHUDGPSState::s_Instance;
        const int team = hud.GetCurrTeam();
        const Goal *next = nullptr, *look = nullptr, *stand = nullptr;
        bool zoom = false;
        std::string text;
        for (const auto& task : tasks)
            for (const auto& g : task.goals) {
                if (g.kind == Goal::Look) look = &g;
                if ((g.kind == Goal::Stand || g.kind == Goal::Cursor) && !stand) stand = &g;
                if (g.kind == Goal::Press && g.number == script::kActL1) zoom = true;
                else if (!next && g.kind != Goal::Wait && g.kind != Goal::None) next = &g, text = task.action+" "+std::to_string(int(g.kind))+" "+std::to_string(g.number);
            }
        if (text != goal) {
            if (had > 0) log::print("pupil: had him in the binoculars' picture for %.2f s",had);
            goal = text, since = now, tries = 0, onWay = false, had = 0;
        }
        if (glassesUp && !binoculars.viewing) glassesUp = false;
        if (zoom && !glassesUp) return glasses(true);
        if (glassesUp && !zoom && !look) return glasses(false);
        if (!next) return;
        // (the instructor needs a moment, and so does what has just been done)
        if (tries && now-ended < 2.2) return;
        // ("late": the order that he is to take back he takes back too late, now and then)
        if (late && text.find("OnCanceled") != text.npos && now-since < 4.5) return;
        const auto& g = *next;
        const auto* scripts = script::CScriptManager::Get();
        const auto target = script::LessonTarget(TransformPoint(displaySample.head.Translation(),displaySample.reference));
        // (nobody can be sent anywhere while he speaks)
        if ((g.kind == Goal::Stand || g.kind == Goal::Cursor || g.kind == Goal::Bound) && scripts->IsLocked(script::kActLeftStick)) return;
        // (among enemies: who shows himself is shot at first, and nobody stops in the open)
        if (!written.empty() && g.kind == Goal::Stand && (fights(team) || (moves(team) && runsOn(team,g.pos)))) return;
        // (the map came without his wish)
        const bool maps = g.kind == Goal::Gps || g.kind == Goal::Look || (g.kind == Goal::Press && (g.number == script::kActButton11 || g.number == script::kActButton10 ||
                          g.number == script::kActMoveCursor || g.number == script::kActR2 || g.number == script::kActRightStick || g.number == script::kActLeftStick));
        if (map && !maps) return gps(false);
        // (they are on their way)
        const bool sends = g.kind == Goal::Press && (g.number == script::kActMoveCursorHold || g.number == script::kActMoveCursorRepeat);
        if ((g.kind == Goal::Stand || (sends && stand)) && (!obeys || (moves(team) && now-sentAt < 25))) return;
        // (what has been ordered has its time)
        if (g.kind == Goal::Down && now-firedAt < (g.actor ? 14 : 7)) return;
        if (tries++ == 0) log::print("pupil: %s",text.c_str());
        else ++hopeless[wanted(hud)], log::print("pupil: %s, try %d",text.c_str(),tries);
        const auto go = [&](Vec3 place, const char* name, const performer::Movement& m) { send(team,place,name,m); };
        // (a grenade that nobody wants any more is put away first)
        const bool waits = hud.state == &game::CHUDGrenadeState::s_Instance && !(hud.flags & 0x2000);
        if (waits && wayOut(hud).button &&
            (g.kind == Goal::Stand || g.kind == Goal::Cursor || g.kind == Goal::Bound || g.kind == Goal::Aim || g.kind == Goal::Lift || g.kind == Goal::Aid ||
             (g.kind == Goal::Press && (g.number == script::kActMoveCursorHold || g.number == script::kActMoveCursorRepeat || g.number == script::kActMoveCursor))))
            return sign("HALT",performer::halt(false));
        switch (g.kind) {
        case Goal::Team: return wrist(g.number == 3 ? 7 : g.number == 2 ? 6 : 5);
        case Goal::SoldierView: case Goal::TeamView: return wrist(9);
        case Goal::Gps: return gps(true);
        case Goal::Look:
            if (glassesUp) return search(g.pos);
            then([=,this](float t) { if (t == 0) say("looks there"), gaze(g.pos,12); return faces() && t > .8f; });
            return;
        case Goal::Cursor: return point(g.pos,false);
        case Goal::Stand: return go(g.pos,"MOVE OUT",performer::moveOut());
        case Goal::Aim:
            // (the sector that a bound has left open is shown the way the card's arrow points, and no man)
            if (const auto sector = script::LessonSector(); sector && game::CTargetCursor::Get()->active && hud.flags & 4) return point(*sector,true,false,-3);
            return shoot(g.pos,team,script::LessonSuppresses());
        case Goal::TargetCursor:
            // (from the movement cursor: the bounding move)
            if (stand) return go(stand->pos,"COVER MY MOVE",performer::coverMyMove());
            if (marks[team&3].place.on && !scripts->IsLocked(script::kActMoveCursorRepeat)) return sign("COVER MY MOVE",performer::coverMyMove());
            if (game::CameraInput().grenadeCursorActive) return wrist(1);
            return shoot(target,team,script::LessonSuppresses());
        case Goal::Bound: return sign("COVER MY MOVE",performer::coverMyMove());
        case Goal::GrenadeCursor: return wrist(4,true);
        case Goal::SupportCursor: return game::CameraInput().grenadeCursorActive ? wrist(0) : wrist(4,true);
        case Goal::Down:
            if (!g.actor || (scripts->IsLocked(script::kActTargetPress) && scripts->IsLocked(script::kActButton11)))
                for (int a : {script::kActGrenade1,script::kActTargetFire,script::kActGrenade2}) if (!scripts->IsLocked(a)) return throws(a,target,team);
            return shoot(target,team,false);
        case Goal::Press: break;
        default: say("knows nothing about that"); return;
        }
        switch (g.number) {
        case script::kActDPadUp: return wrist(0);
        case script::kActDPadDown: return wrist(1);
        case script::kActDPadLeft: return wrist(2);
        case script::kActDPadRight: return wrist(3);
        case script::kActSwitchTeam: return wrist(team == 2 ? 5 : 6);
        case script::kActSwitchTeamRepeat: return wrist(7);
        case script::kActMoveCursor:
            if (map) return page(kCross,"PAGE");
            if (look) then([=,this,to = look->pos](float t) { if (t == 0) gaze(to,12); return faces() && t > .5f; });
            return sign("FACE THAT WAY",performer::face(some(-12,20)));
        case script::kActMoveCursorHold:
            if (stand) return go(stand->pos,"MOVE OUT",performer::moveOut());
            if (!marks[team&3].place.on) { const auto& cursor = *game::CMovementCursor::Get(); return point(cursor.loc.pos,true); }
            return sign("MOVE OUT",performer::moveOut());
        case script::kActMoveCursorRepeat: return stand ? go(stand->pos,"COVER MY MOVE",performer::coverMyMove()) : sign("COVER MY MOVE",performer::coverMyMove());
        case script::kActButton10: return map ? gps(false) : sign("HALT",performer::halt(actor.chance.in(.3f)));
        case script::kActButton10Repeat: return sign("TAKE COVER",actor.chance.in(.6f) ? performer::takeCover() : performer::getDown());
        case script::kActR1: return wrist(9);
        case script::kActR2: return gps(!map);
        case script::kActL2: return radio();
        case script::kActButton11: return map ? page(kSquare,"RECON") : shoot(target,team,false);
        case script::kActTargetPress: return shoot(target,team,false);
        case script::kActTargetRepeat: return shoot(target,team,true);
        case script::kActButton11Repeat: return wrist(4,true);
        case script::kActGrenade1: case script::kActGrenade2: case script::kActTargetFire: return throws(g.number,target,team);
        case script::kActLeftStick: case script::kActLeftStickCursor: {
            // Somewhere on the ground before him
            const auto from = TransformPoint(actor.eyes,displaySample.reference), way = TransformVector(lookAlong(displaySample.head),displaySample.reference);
            return point(from+way*some(5,9)-Vec3{0,place.tall,0},false);
        }
        case script::kActRightStick:
            then([this](float t) { if (t == 0) say("looks round"), actor.toYaw = actor.yaw+(actor.chance.in(.5f) ? 60 : -60); return t > 1.2f; });
            return;
        default: say("knows no way for that"); return;
        }
    }
};
}
