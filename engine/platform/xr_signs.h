#pragma once
// A soldier's signs: the US Army's visual signals (TC 3-21.60), read from the movement of an arm. All of them are measured against the player's own body,
// from the shoulder, in his arm's lengths, and each one from the last three seconds as a whole: a hand that the cameras lose for a moment, half-closed
// fingers, a slow or a small movement are what real arms do. Either arm makes them.
#include "platform/xr_fingers.h"
#include "platform/xr_screen.h"
#include <array>
#include <optional>

namespace fsw::xr {
enum class Sign { None, MoveOut, Bound, Fire, CeaseFire, Halt, Cover, Face, Cancel, Throw, Count };
constexpr const char* signNames[]{"","MOVE OUT","COVER MY MOVE","FIRE","CEASE FIRE","HALT","TAKE COVER","FACE THAT WAY","CANCEL","THROW"};
static_assert(std::size(signNames)==size_t(Sign::Count));

// The player's shoulders and his arm's length, as far as a headset knows them. The chest faces where he looks, but it comes after the head.
struct Torso {
    Mat4 axes;       // LOCAL: right, up, back; between the shoulders
    Vec3 front{0,0,-1}, look{0,0,-1};
    float arm=.59f;  // metres from the shoulder to the wrist of a stretched arm
    // `tall`: his eyes above the floor when he stands
    void update(const Sample& s, float tall, float dt) {
        look=lookAlong(s.head);
        const float aside=turnTo(front,look);
        front=fresh ? look : turnedBy(front,std::abs(aside)>.80f ? aside-std::copysign(.80f,aside) : aside*(1-std::exp(-dt/.6f)));
        const Vec3 neck=s.head.Translation()-s.head.Row(1)*.10f+s.head.Row(2)*.085f;
        axes=frame({-front.z,0,front.x},{0,1,0},front*-1,neck-Vec3{0,.135f,0});
        const float usual=std::clamp(.355f*tall,.46f,.68f);
        if (fresh) arm=usual;
        // (who reaches farther has longer arms)
        float far=0;
        for (int i=0;i<2;++i)
            if (const auto& h=s.hand[i]; h.tracked && h.valid && h.unseen<=0 && !h.guessed) far=std::max(far,length(h.settled().joints[1]-shoulder(i)));
        if (far>arm && far<.80f) arm+=(far-arm)*(1-std::exp(-dt/.4f));
        arm=std::clamp(arm,usual,1.18f*usual);
        fresh=false;
    }
    Vec3 shoulder(int side) const { return axes.Translation()+axes.Row(0)*(side ? .178f : -.178f); }

private:
    bool fresh=true;
};

struct Signs {
    static constexpr float kDegrees=57.29578f;
    // An arm as it was seen at one time
    struct Moment {
        double time=0;
        Vec3 at;              // the wrist from its shoulder: outward, up, back, in arm's lengths
        float out=0, up=0, far=0;  // the same in degrees from straight ahead and from the level
        float look=0;         // degrees outward from where he looks
        Vec3 fingers, palm;   // where they point and what it faces: outward, up, back
        float open=0;         // Hand::reach: .7 a fist, 1.3 one that points, 1.5 at ease, 1.9 flat
        Vec3 head;            // the palm from his eyes, in metres: outward, up, back
    };
    struct Taken {
        Sign sign=Sign::None;
        int side=1;
        Vec3 way;             // LOCAL, level: where the arm points
        bool again=false;     // the same one goes on
        double since=1e9;     // of the launcher's FIRE: when the arm began to sweep, which may have pointed until then
    };
    // What the hand shows about it: the sign's name and how far it has got, or what was missing
    struct Show {
        Sign sign=Sign::None;
        int side=1;
        float part=0;
        const char* miss=nullptr;
        double time=-10;      // when it was taken, or missed
        bool taken=false;
    };
    struct In {
        bool free[2]{true,true};   // that hand is about nothing else
        float face[2]{1,1};        // FACE THAT WAY takes so many times longer: the arm shows a place on the ground. 0: isn't meant at all
        bool marked=false;         // a place or a man is marked: the signs that send there make sense
        bool place=false;          // a place is: a hand held up before him is meant to send them there
        bool throws=false;         // a grenade or the launcher waits: an arm that swings over the shoulder throws it, and most other signs mean nothing
        Sign asked=Sign::None;     // a lesson waits for it: told what is missing, and content with a little less
        double from[2]{-1,-1};     // (when each hand has let go of his rifle: what the arms have done since then may be the beginning of a sign)
        float tall=1.66f;
    };
    Torso torso;
    Show show;
    // One line for the log when an arm comes down that got near a sign and none was taken: which, how far, what was missing
    struct Report { bool on=false; int side=1; Sign sign=Sign::None; float part=0; const char* why=nullptr; float is=0, wants=0; } report;

    Taken update(const Sample& s, const In& in) {
        Taken out;
        report.on=false;
        if (!s.focused) { *this=Signs(); return out; }
        if (s.time==last) return out;
        const float dt=last>0 && s.time>last && s.time-last<.3 ? float(s.time-last) : .0111f;
        if (s.time<last || s.time-last>1) arms[0]=arms[1]=Arm();
        last=s.time;
        torso.update(s,in.tall,dt);
        asked=in.asked, throws=in.throws;
        for (int i=0;i<2;++i) see(s,i,in,dt);
        if (in.free[0] && in.free[1] && crossed(s,in)) {
            out.sign=Sign::Cancel;
            show={Sign::Cancel,1,1,nullptr,s.time,true};
            for (auto& a:arms) a.locked=Sign::Cancel, a.lockedAt=a.count ? a[0].at : Vec3{}, a.lockedTime=s.time;
        }
        for (int i=0;i<2 && out.sign==Sign::None && crossedAt<0;++i) {
            auto& a=arms[i];
            if (!in.free[i] || !a.count) continue;
            if (const auto t=one(a,arms[1-i],in,s.time); t.sign!=Sign::None) {
                out=t;
                out.side=i;
                out.way=direction(a[0],i);
                a.locked=t.sign, a.lockedAt=a[0].at, a.lockedTime=s.time;
                a.best=Best();
                show={t.sign,i,1,nullptr,s.time,true};
                // (the other one may still point where it has pointed for that: it orders nothing)
                if (auto& o=arms[1-i]; o.count && s.time-o[0].time<.5 && o[0].far>.55f && o[0].up>-38) o.stays=true, o.stay=o[0].at;
                break;
            }
        }
        if (out.sign==Sign::None && s.time-show.time>(show.taken ? .9 : 1.6)) preview(in,s.time);
        return out;
    }
    // The arm as it is, or null if the cameras don't see it now
    const Moment* arm(int side) const { return arms[side].count && last-arms[side][0].time<.12 ? &arms[side][0] : nullptr; }
    // The arm is up, or it has just made a sign: a pointing hand isn't meant then. (One that has shown a direction goes on pointing.)
    bool busy(int side) const {
        const auto& a=arms[side];
        return a.count && (a[0].up>16 || (a.locked!=Sign::None && last-a.lockedTime<(a.locked==Sign::Face ? .3 : 1.2)));
    }

private:
    struct Best { Sign sign=Sign::None; float part=0; const char* why=nullptr; float is=0, wants=0; };
    struct Arm {
        static constexpr unsigned kMost=320;
        std::array<Moment,kMost> m;
        unsigned count=0;
        Sign locked=Sign::None;
        Vec3 lockedAt;
        double lockedTime=-10, from=0;  // (nothing before `from` counts for the next sign)
        float away=0;
        bool held=false;                // it was about something else
        float elsewhere=0;              // ... for so long
        Vec3 lay;                       // where it was when his rifle went down,
        double laid=-1;                 // and until when it has stayed there: that arm isn't raised
        double gave=-1;                 // when it had let go of it
        bool lies=false;
        bool holds(const Moment& at) const { return at.time<=laid; }
        Vec3 stay;                      // where it was held out while the other one made a sign,
        bool stays=false;               // and still is
        int legs=0;                     // of a sign that goes on
        Best best;                      // since the arm came up
        const Moment& operator[](unsigned i) const { return m[(count-1-i)%kMost]; }
        unsigned size() const { return std::min(count,kMost); }
    };
    // How far a sign has got: `part` 1 is taken
    struct Try { float part=0; const char* why=nullptr; float is=0, wants=0; bool ended=false; };
    Arm arms[2];
    double last=-1;
    Sign asked=Sign::None;
    bool throws=false;
    double crossedAt=-1;

    float less(Sign s) const { return asked==s ? .85f : 1.f; }
    Vec3 direction(const Moment& m, int side) const {
        const Vec3 v{side ? m.at.x : -m.at.x,0,m.at.z};
        return Dot(v,v)>1e-4f ? Normalize(torso.axes.Row(0)*v.x+torso.axes.Row(2)*v.z) : torso.front;
    }
    void see(const Sample& s, int side, const In& in, float dt) {
        auto& a=arms[side];
        const auto& hand=s.hand[side];
        a.elsewhere=in.free[side] ? 0 : a.elsewhere+dt;
        if (a.elsewhere>.4f) a.locked=Sign::None, a.away=0, a.legs=0;  // (at the wrist's display it is clearly done with its last sign as well)
        if (!in.free[side]) a.from=s.time, a.best=Best(), a.held=true;
        else if (const double gave=in.from[side]; std::exchange(a.held,false) && gave>0 && a.from-gave<1.5) {
            a.from=std::min(a.from,gave-.05), a.gave=gave;  // (with the last pictures that showed it there)
            if ((a.lies=a.count>0)) a.lay=a[0].at, a.laid=a[0].time;
        }
        if (!hand.tracked || !hand.valid || hand.unseen>0 || hand.wide) {
            // (an arm that fell out of the cameras' sight hangs)
            if (a.locked!=Sign::None && a.count>6 && s.time-a[0].time>.2 && a[0].up<-14 && a[0].up<a[5].up-6) a.locked=Sign::None, a.from=s.time, a.away=0, a.legs=0;
            return;
        }
        const Hand h=hand.settled();
        const auto body=[&](Vec3 v) {
            const float x=Dot(v,torso.axes.Row(0));
            return Vec3{side ? x : -x,v.y,Dot(v,torso.axes.Row(2))};
        };
        Moment m;
        m.time=s.time;
        m.at=body(h.joints[1]-torso.shoulder(side))*(1/torso.arm);
        m.far=length(m.at);
        if (!(m.far<1.6f)) return;
        m.up=std::asin(std::clamp(m.at.y/std::max(m.far,.01f),-1.f,1.f))*kDegrees;
        m.out=std::atan2(m.at.x,-m.at.z)*kDegrees;
        m.look=m.out-(side ? 1 : -1)*turnTo(torso.front,torso.look)*kDegrees;
        m.fingers=body(Normalize(h.joints[12]-h.joints[1]));
        Vec3 palm=Normalize(Cross(h.joints[7]-h.joints[22],h.joints[12]-h.joints[1]));
        m.palm=body(side ? palm : palm*-1);
        m.open=h.reach;
        m.head=body(h.joints[0]-s.head.Translation());
        a.m[a.count++%Arm::kMost]=m;
        if (a.lies && (a.lies=length(m.at-a.lay)<.35f)) a.laid=m.time;
        a.stays&=length(m.at-a.stay)<.4f;
        if (a.count>=2*Arm::kMost) a.count-=Arm::kMost;
        // An arm that hangs again is free for the next sign, and so is one that has clearly gone elsewhere, unless it sent somebody: that sign ends with an
        // arm that points, and it has to come down. So has one that swept from side to side, or it is raised.
        if (a.locked!=Sign::None) {
            const bool down=m.up<-38 || m.at.y<-.55f;
            const bool gone=a.locked==Sign::Fire ? m.up>30 : a.locked!=Sign::MoveOut && a.locked!=Sign::Bound && a.locked!=Sign::Throw && length(m.at-a.lockedAt)>.5f;
            a.away=down || gone ? a.away+dt : 0;
            if (a.away>.08f) a.locked=Sign::None, a.from=down ? s.time : s.time-.4, a.away=0, a.legs=0;
        }
    }
    // Seconds that it has been so until now, near where it is now. Short breaks and holes don't end it.
    template<class Is> static float held(const Arm& a, float near, Is is) {
        if (!is(a[0])) return 0;
        double good=a[0].time;
        for (unsigned i=1;i<a.size();++i) {
            const auto& m=a[i];
            if (m.time<a.from || length(m.at-a[0].at)>near) break;
            if (is(m)) { if (good-m.time>.32) break; good=m.time; }
            else if (good-m.time>.09) break;
        }
        return float(a[0].time-good);
    }
    static float mean(const Arm& a, float seconds, float Moment::*what) {
        float sum=0;
        unsigned n=0;
        for (;n<a.size() && a[0].time-a[n].time<=seconds;++n) sum+=a[n].*what;
        return sum/float(std::max(n,1u));
    }
    static Try part(float is, float wants, const char* why) { return {std::clamp(is/wants,0.f,1.f),why,is,wants}; }
    // Both arms stretched out or raised together: he stretches, or lifts something.
    static bool alike(const Arm& a, const Arm& b) {
        if (!b.count) return false;
        // (the other one was last seen on its way up: it is still there)
        if (const float gone=float(a[0].time-b[0].time); gone>(b[0].up>12 && b[0].at.y>.12f ? .07f : .5f) && gone<6 && b[0].at.y>-.12f && !b.holds(b[0])) return true;
        for (unsigned i=0,k=0;i<a.size() && a[0].time-a[i].time<1.9;i+=3) {
            while (k+1<b.size() && b[k].time>a[i].time) ++k;
            if (std::abs(b[k].time-a[i].time)<.5 && !b.holds(b[k]) && a[i].far>.6f && b[k].far>.6f && a[i].up>-14 && b[k].up>-14 && std::abs(a[i].up-b[k].up)<28) return true;
        }
        return false;
    }

    // ... and for a throw that goes over the shoulder: only one that has been overhead or beside the head as well since then, or was on its way there when the cameras lost it.
    // The other hand may be held out before him all the time, because it has pointed there or its wrist shows him the display.
    static bool along(const Arm& a, const Arm& b, double since) {
        if (!alike(a,b)) return false;
        for (unsigned k=0;k<b.size();++k) {
            const auto& m=b[k];
            if ((k ? b[k-1].time : a[0].time)<since-.4) break;
            if (m.time>since-.4 && m.at.y>(m.at.z>-.34f ? -.05f : .42f)) return true;
            if ((k ? b[k-1].time : a[0].time)-m.time<.1) continue;
            unsigned i=k;
            while (i+1<b.size() && m.time-b[i].time<.1) ++i;
            if (m.at.y>.42f || m.at.y-b[i].at.y>.05f) return true;
        }
        return false;
    }

    // 2-18: the arm swings overhead and forward and stays level, the hand flat
    Try moveOut(const Arm& a, const Arm& other) const {
        const auto& now=a[0];
        const float ahead=std::min(std::abs(now.out),std::abs(now.look));
        const auto level=[](const Moment& m) { return m.up>-26 && m.up<27; };
        if (!level(now) || now.far<.5f || ahead>66) return {};
        // Since when it is level; before that the highest place, and where the cameras lost it on the way there
        unsigned i=0;
        while (i+1<a.size() && level(a[i+1]) && a[i+1].time>=a.from) ++i;
        const double there=a[i].time;
        // (it comes from above; one that comes up from the lap or the ground is another movement)
        for (unsigned k=i+1;k<a.size() && a[k].time>=a.from && a[k].up<=-26;++k) if (there-a[k].time>.3) return {};
        float top=a[i].up, high=a[i].at.y;
        double when=there;
        for (unsigned k=i+1;k<a.size();++k) {
            const auto& m=a[k];
            if (m.time<a.from || there-m.time>1.9) break;
            // (lost overhead: it was last seen going up, or is seen again as it comes down)
            const auto& next=a[k-1];
            if (next.time-m.time>.07 && next.time-m.time<1.3) {
                const bool rises=m.up>14 && m.at.y>.12f && m.far>.52f && k+4<a.size() && m.at.y-a[k+4].at.y>.02f;
                const bool falls=next.up>40 && next.at.y>.40f && next.far>.52f;
                if (rises || falls || (m.up>40 && m.far>.52f)) { if (top<62) top=62, high=.8f, when=next.time; continue; }
            }
            if (m.at.y>high) high=m.at.y, when=m.time;
            top=std::max(top,m.up);
        }
        if (top<now.up+14 || ahead>54) return {};
        const float wants=34*less(Sign::MoveOut), reach=.42f*less(Sign::MoveOut);
        if (there-when>1.25 || now.time-there>1.4) return {};
        if (alike(a,other)) return {};
        // (an arm that falls passes the level as well)
        unsigned k=0;
        while (k+1<a.size() && now.time-a[k].time<.09) ++k;
        const float falls=std::abs(now.up-a[k].up)/std::max(.02f,float(now.time-a[k].time));
        const float stays=falls<70 ? float(now.time-there) : 0;
        const float open=mean(a,.12f,&Moment::open);
        Try t=part(top,wants,"Arm higher");
        if (t.part>=1 && high<reach) t=part(high,reach,"Arm higher");
        if (t.part>=1 && now.far<.70f) t=part(now.far,.70f,"Arm out straight");
        if (t.part>=1 && open<1.32f) t=part(open,1.32f,"Flat hand");
        if (t.part>=1 && stays<.11f) return {.9f,nullptr,stays,.11f};
        t.ended=stays>.30f;
        return t;
    }
    // A throw: the hand goes up beside or behind the head and from there quickly far ahead, whatever the fingers do. Mostly the cameras lose it on its way up and
    // back and see it again when it has thrown.
    Try toss(const Arm& a, const Arm& other) const {
        const auto& now=a[0];
        if (now.at.z>-.50f || now.far<.58f || now.up>50 || now.up<-40 || std::min(std::abs(now.out),std::abs(now.look))>62) return {};
        for (unsigned k=1;k<a.size();++k) {
            const auto &m=a[k], &back=a[k-1];
            // (One that held his rifle: its grip is so near to the head that they often haven't seen it for seconds, and see nothing of its way from there. Then it went
            // when the rifle did.)
            const bool grip=a.gave>0 && m.far<.60f && m.time<a.gave+.35 && back.time>a.gave;
            const double went=grip ? std::max(m.time,a.gave) : m.time;
            if (went<a.from || now.time-went>1.6) break;
            const bool there=m.at.y>.12f && m.at.z>-.24f;
            if (const float hole=float(back.time-m.time); hole>.10f) {
                unsigned i=k;
                while (i+1<a.size() && m.time-a[i].time<.05) ++i;
                const auto way=m.at-a[i].at;
                const float dt=float(m.time-a[i].time);
                const bool goes=dt>.005f && dt<.15f && m.at.y>.18f && m.at.z>-.60f && way.y>1.1f*dt && way.z>.8f*dt;
                // (Or it was still low, but faster on its way up than one that points or goes to the visor. That one and the rifle's have to end higher than an arm that points,
                // which they would have seen on its way, too.)
                const bool rises=dt>.005f && dt<.20f && m.at.y>-.50f && way.y>3.4f*dt;
                const bool high=(rises || grip) && hole>.30f && back.at.y>.05f && back.at.z<-.62f && now.at.y>.05f;
                if (!there && !goes && !high) { if (hole<.25f) continue; return {}; }
                if (back.time-went>1.35 || now.time-back.time>.30 || now.at.z>-.60f || now.far<.66f || along(a,other,went)) return {};
                return high ? Try{1} : part(m.at.z-now.at.z,.24f*less(Sign::Throw),"Throw it");
            }
            if (!there) continue;
            if (now.time-m.time>.75 || along(a,other,m.time)) return {};
            // (a hand that only comes down from the helmet, or is held up, is slower or doesn't go far)
            float fastest=0;
            for (unsigned n=0,i=0;n<k;++n) {
                while (i+1<=k && a[n].time-a[i].time<.05) ++i;
                if (const float dt=float(a[n].time-a[i].time); dt>.03f && dt<.14f) fastest=std::max(fastest,length(a[n].at-a[i].at)/dt);
            }
            auto t=part(fastest,1.9f*less(Sign::Throw),"Throw it");
            if (t.part>=1) t=part(m.at.z-now.at.z,.38f*less(Sign::Throw),"Throw it");
            return t;
        }
        return {};
    }
    // 1-25: the hand raised to the height of the head, open, its palm ahead; 1-32: the same with a fist
    Try halt(const Arm& a, const Arm& other, bool throws=false) const {
        const auto& now=a[0];
        // (two raised hands that are close together are about something else)
        if (other.count && !other.holds(other[0]) && now.time-other[0].time<(other[0].at.y>-.1f ? 4 : .5) && other[0].at.y>-.3f && now.head.x+other[0].head.x<.30f) return {};
        const bool fist=mean(a,.2f,&Moment::open)<1.02f;
        const auto up=[&](const Moment& m) { return m.fingers.y>(fist ? .30f : .42f); };
        const auto palm=[&](const Moment& m) { return fist ? m.palm.z<.40f && m.head.x>.09f : m.palm.z<(m.far>.7f ? -.52f : -.26f); };
        const bool wanted=asked==Sign::Halt;
        const float least=wanted ? -.14f : -.06f;
        const auto shape=[&](const Moment& m) { return fist ? m.open<1.12f : m.open>1.22f; };
        const auto place=[&](const Moment& m) {
            return m.at.y>least && m.at.y<.70f && m.at.z<(throws ? -.15f : .10f) && (m.far<.62f || Dot(m.fingers,m.at)<.80f*m.far) && (m.far<.80f || (m.up<24 && !fist)) &&
                   length(m.head)>.17f;
        };
        // (a team that stops by itself is worse than a hand that has to be raised clearly)
        const float wants=wanted ? .42f : throws ? .90f : .62f;
        const float is=held(a,.13f,[&](const Moment& m) { return up(m) && palm(m) && shape(m) && place(m); });
        if (is>0 || (up(now) && palm(now) && shape(now) && place(now))) return part(is,wants,nullptr);
        // Nearly: one thing is wrong, and he holds it so
        const float low=held(a,.13f,[&](const Moment& m) { return up(m) && palm(m) && shape(m) && m.at.y>-.42f && m.at.y<=least && m.at.z<.1f && m.far<.8f; });
        if (low>.6f) return {.8f,"Hand higher",now.at.y,least,wanted || now.at.y>-.25f};
        const float turned=held(a,.13f,[&](const Moment& m) { return up(m) && !fist && !palm(m) && m.open>1.5f && place(m) && m.far<.8f && m.palm.z<.3f; });
        if (turned>.8f) return {.8f,"Palm ahead",now.palm.z,-.26f,wanted};
        return {};
    }
    // 1-41: hand and arm in the direction, held. Not the end of a swing that was meant to send the team.
    Try face(const Arm& a, const Arm& other, const In& in) const {
        const auto& now=a[0];
        // (a palm that is held up asks for something, or holds up a rifle's fore-end)
        const auto along=[](const Moment& m) { return Dot(m.fingers,m.at)>.70f*m.far && m.palm.y<.45f; };
        const auto level=[](const Moment& m) { return m.up>-11 && m.up<30; };
        // (a hand at ease on an arm that points a little down marks a place)
        const float out=.71f*(asked==Sign::Face ? .88f : 1);
        const float share=in.face[&a-arms]>1 && now.up>-3 ? 1 : in.face[&a-arms];
        const auto is=[&](const Moment& m) { return level(m) && along(m) && m.far>out && m.open>(m.up<-3 || in.face[&a-arms]>1 ? 1.74f : 1.42f); };
        if (!level(now) || !along(now) || share<=0) return {};
        if (alike(a,other) || (a.stays && asked!=Sign::Face)) return {};
        // (it came from above, but not far enough for that)
        if (in.marked)
            for (unsigned i=0;i<a.size() && now.time-a[i].time<1.9 && a[i].time>=a.from;++i) {
                if (a[i].up>now.up+22 && a[i].at.y>.3f) return {};
                // (nor one whose way there nobody has seen. An arm that hung before that has come straight up: overhead somebody would have seen it)
                if (i+1<a.size() && a[i].time-a[i+1].time>.13 && a[i].up>-12 && a[i+1].up>-35 && a[i+1].up<a[i].up+40 && length(a[i].at-a[i+1].at)>.3f)
                    return {.7f,"Not seen, once more",0,1,now.time-a[i].time>.5};
            }
        const bool wanted=asked==Sign::Face;
        const float wants=(wanted ? .55f : .85f)*share, stays=held(a,wanted ? .14f : .11f,is);
        if (is(now)) return part(stays,wants,nullptr);
        const float bent=held(a,.12f,[&](const Moment& m) { return level(m) && along(m) && m.far>.55f && m.far<=out && m.open>1.55f; });
        if (bent>.9f) return {.8f,"Arm out straight",now.far,out,true};
        const float curled=held(a,.12f,[&](const Moment& m) { return level(m) && along(m) && m.far>out && m.open<=1.42f && m.open>1.05f; });
        if (curled>.9f) return {.8f,"Flat hand",now.open,1.42f,true};
        return {};
    }
    // 1-23: from the side and above the level down to the side, palm down. 1-26, 1-27: the flat hand presses down, twice
    Try cover(const Arm& a, const Arm& other, double time) const {
        const auto& now=a[0];
        // The cameras lose an arm that falls beside the body: it goes on falling.
        const float gone=float(time-now.time);
        float down=now.up;
        if (gone>.05f && a.size()>6) {
            unsigned k=1;
            while (k+1<a.size() && now.time-a[k].time<.07) ++k;
            const float rate=(now.up-a[k].up)/std::max(.01f,float(now.time-a[k].time));
            if (rate<-60) down=std::max(-70.f,now.up+rate*std::min(gone,.5f));
        }
        if (down<18 && now.look>12 && !alike(a,other)) {
            float top=-90;
            double when=0;
            unsigned aside=0, n=0;
            bool palm=false;
            for (unsigned i=0;i<a.size();++i) {
                const auto& m=a[i];
                if (m.time<a.from || time-m.time>1.9) break;
                if (m.up>top+3) {
                    if (m.far>.68f && std::min(m.out,m.look)>(asked==Sign::Cover ? 34 : 36) && m.open>1.25f) top=m.up, when=m.time, palm=m.palm.y<-.36f;
                }
                if (m.time>when) ++n, aside+=std::min(m.out,m.look)>22 || m.far<.3f;
            }
            const float low=asked==Sign::Cover ? 14 : 22, fall=time-when>0 ? top-down : 0;
            if (when>0 && palm && top>4 && fall>22 && time-when<1.3 && aside*10>=n*8) {
                if (top<low) return {std::clamp(top/low,.5f,.95f),"Start higher",top,low,down<-30};
                if (fall<38 || down>-20) return {std::clamp(fall/58,.3f,.95f),"All the way down",down,-20,false};
                return {1};
            }
        }
        // (the same way down twice)
        const auto flat=[](const Moment& m) { return m.palm.y<-.62f && std::abs(m.fingers.y)<.55f && m.open>1.36f && m.far>.35f && std::abs(m.out)<45 && m.at.y<.1f; };
        if (!flat(now) || gone>.1f) return {};
        const auto [legs,first,turn,next]=legsOf(a,.17f*less(Sign::Cover),1.9f,flat,[](const Moment& m) { return m.at.y; });
        if (legs<2 || !first) return {};
        if (legs<3) return {.6f,"Down again",float(legs),3,false};
        return {1};
    }
    // How often something went to and fro by at least `least`, until now. `first`: its last leg went down (or inward). `begins`: the moment of its first turn, `next`: and of
    // the one after it.
    // `unseen`: how far it got between a moment and the one before that, while the cameras had lost it, if anything is known of that
    struct Legs { int legs=0; bool first=false; unsigned begins=0, next=0; };
    struct Nothing { std::optional<float> operator()(unsigned) const { return {}; } };
    template<class Is, class What, class Unseen=Nothing> static Legs legsOf(const Arm& a, float least, float window, Is is, What what, Unseen unseen={}) {
        int legs=0, way=0;
        unsigned turn=0, next=0;
        bool first=false;
        float low=what(a[0]), high=low;
        double good=a[0].time;
        const auto goes=[&](float v, unsigned i) {
            if (way==0) {
                low=std::min(low,v), high=std::max(high,v);
                if (v-low>=least) way=1, legs=1, high=v, first=true;
                else if (high-v>=least) way=-1, legs=1, low=v;
            } else if (way>0) {
                high=std::max(high,v);
                if (high-v>=least) way=-1, ++legs, low=v, next=turn;
            } else {
                low=std::min(low,v);
                if (v-low>=least) way=1, ++legs, high=v, next=turn;
            }
            if (way && v==(way>0 ? high : low)) turn=i;
        };
        for (unsigned i=0;i<a.size();++i) {
            const auto& m=a[i];
            if (m.time<a.from || a[0].time-m.time>window) break;
            if (!is(m)) { if (good-m.time>.16) break; continue; }
            good=m.time;
            if (i) if (const auto v=unseen(i-1)) goes(*v,i);
            goes(what(m),i);
        }
        return {legs,first,turn,next};
    }
    // 1-40: the arm before the body, palm down, through a wide level arc and back
    static bool sweeps(const Moment& m) { return m.palm.y<-.30f && m.open>1.25f && m.far>.48f && m.up>-50 && m.up<24; }
    Legs arcs(const Arm& a) const { return legsOf(a,.40f*less(Sign::Fire),2.4f,sweeps,[](const Moment& m) { return m.at.x; }); }
    Try fire(const Arm& a, int least) const { return sweeps(a[0]) ? part(float(arcs(a).legs),float(least),nullptr) : Try{}; }
    // When the arm's first arc began. (That may be where the arm had rested, and wandered about: the moment it left that place, not some moment of the rest.)
    double sweptFrom(const Arm& a) const {
        const auto all=arcs(a);
        const float to=a[all.next].at.x, middle=.5f*(a[all.begins].at.x+to);
        unsigned i=all.next;
        while (i<all.begins && (a[i].at.x-middle)*(to-middle)>0) ++i;
        for (unsigned k=i;i<all.begins;++i) {
            while (k<all.begins && a[i].time-a[k].time<.08) ++k;
            if (std::abs(a[i].at.x-a[k].at.x)<.6f*float(a[i].time-a[k].time)) break;
        }
        return a[i].time;
    }
    // 1-43: the hand before the forehead, its palm ahead, up and down. Hands so near to them the cameras lose, most of all in the upper half of that: one that
    // goes out of their sight there and is seen again there has been up.
    Try ceaseFire(const Arm& a, double time) const {
        const auto is=[](const Moment& m) {
            return m.palm.z<-.12f && m.open>1.25f && m.head.x<.27f && m.head.x>-.30f && m.head.y>-.34f && m.head.y<.32f && m.head.z<-.08f;
        };
        const float least=.11f/torso.arm*less(Sign::CeaseFire);
        if (!is(a[0])) return {};
        // (a lesson waits for it: there and not seen for so long is enough)
        if (const float gone=float(time-a[0].time); gone>.05f)
            return asked==Sign::CeaseFire && gone>.8f && gone<1.6f && a[0].palm.z<-.5f && a[0].fingers.y>.3f ? Try{1} : Try{};
        const auto [legs,first,turn,next]=legsOf(a,least,2.2f,is,[](const Moment& m) { return m.at.y; },[&](unsigned i) -> std::optional<float> {
            const auto &next=a[i], &m=a[i+1];
            if (const float hole=float(next.time-m.time); hole<.20f || hole>1.1f || !is(next) || !is(m) || std::max(next.palm.z,m.palm.z)>-.4f) return {};
            return std::max(next.at.y,m.at.y)+least*1.01f;
        });
        return part(float(legs),3,nullptr);
    }
    // 2-14: "extend one arm to a 45-degree angle. Bend the arm and tap the helmet. Repeat." Hardly any camera sees the hand at the helmet: it was on its
    // way there when it was lost.
    Try bound(const Arm& a, const Arm& other, double time) const {
        const auto helmet=[](const Moment& m) { return length(m.head-Vec3{0,.09f,.09f})<.23f && m.head.y>.0f && m.far<.78f; };
        const auto out=[](const Moment& m) { return m.far>.72f && m.up>14 && m.up<74 && m.at.y>.22f; };
        const auto away=[](const Moment& m) { return length(m.head-Vec3{0,.09f,.09f})>.32f; };
        unsigned i=0;
        while (i+1<a.size() && time-a[i+1].time<3.4 && a[i+1].time>=a.from) ++i;
        int step=0;  // 0 the arm out, 1 to the helmet, 2 away from it, 3 to it again
        std::optional<Vec3> lost;
        float least=9, most=0;    // from the helmet's top, since it was seen again
        double aside=0, wide=-9;  // the arm clearly up and out: since when, until when
        for (;;--i) {
            const auto& m=a[i];
            const float hole=float(i ? a[i-1].time-m.time : time-m.time), far=length(m.head-Vec3{0,.12f,.09f});
            bool there=helmet(m);
            if (!there && hole>.07f && hole<1.3f && i+8<a.size()) {
                unsigned k=i+1;
                while (k+1<a.size() && m.time-a[k].time<.08) ++k;
                const Vec3 to=Vec3{0,.12f,.09f}-m.head, way=m.head-a[k].head;
                const float speed=length(way)/std::max(.01f,float(m.time-a[k].time));
                there=speed>.45f && Dot(Normalize(way),Normalize(to))>.72f && length(to)<.44f && m.far<a[k].far;
            }
            // (It taps and lifts, and hardly comes back into their sight for that: gone where it was gone before. But a hand that rests there taps nothing, and one
            // that falls doesn't come back.)
            if (step<2 && m.up>24 && m.far>.74f) aside=wide<0 ? m.time : aside, wide=m.time;
            const bool gone=hole>.25f && hole<1.3f && wide-aside>.05 && m.time-wide<(step==3 ? 2.4 : .8);
            if (step==3 && lost) {
                least=std::min(least,far), most=std::max(most,far);
                there|=gone && length(m.head-*lost)<.16f && most-least>.02f && far<length(*lost-Vec3{0,.12f,.09f})+.04f;
            }
            if (step==0) step=out(m);
            else if (step==1) {
                step+=there;
                if (there && gone) {
                    lost=m.head;
                    if (i) ++step;
                    else if (asked==Sign::Bound && hole>.8f) return alike(a,other) ? Try{} : Try{1};  // (a lesson waits for it)
                }
            } else if (step==2) step+=away(m);
            else if (there) return alike(a,other) ? Try{} : Try{1};
            if (!i) break;
        }
        return step>=2 ? Try{step==2 ? .5f : .7f,"Tap twice",float(step-1),3,false} : Try{};
    }
    // 2-28: both arms raised, the wrists crossed, palms out. The cameras lose hands that hide each other: they went together there and are gone.
    bool crossed(const Sample& s, const In& in) {
        const Arm &l=arms[0], &r=arms[1];
        if (!l.count || !r.count || l.locked==Sign::Cancel || r.locked==Sign::Cancel) return false;
        const auto &a=l[0], &b=r[0];
        const float gone=float(s.time-std::max(a.time,b.time));
        if (s.time-std::min(a.time,b.time)>1.2) { crossedAt=-1; return false; }
        // (from the middle of the chest: each wrist beyond the other)
        const float apart=(b.at.x*torso.arm+.178f)+(a.at.x*torso.arm+.178f), high=(a.at.y-b.at.y)*torso.arm, deep=(a.at.z-b.at.z)*torso.arm;
        const auto raised=[](const Moment& m) { return m.at.y>-.38f && m.fingers.y>.25f && m.palm.z<.35f && m.at.z<-.12f; };
        const bool now=apart<.05f && std::hypot(high,deep)<.20f && raised(a) && raised(b);
        // Lost while they came together
        const bool vanished=!now && gone>.1f && apart<.24f && std::hypot(high,deep)<.22f && raised(a) && raised(b) && l.size()>9 && r.size()>9 &&
            (l[8].at.x+r[8].at.x)-(a.at.x+b.at.x)>.05f;
        if (now || vanished) { if (crossedAt<0) crossedAt=s.time; }
        else crossedAt=-1;
        return crossedAt>=0 && s.time-crossedAt>(in.asked==Sign::Cancel ? .2 : .3);
    }
    Taken one(Arm& a, const Arm& other, const In& in, double time) {
        const float gone=float(time-a[0].time);
        const auto is=[](Sign sign, bool again=false) { Taken t; t.sign=sign, t.again=again; return t; };
        const auto keep=[&](Sign sign, const Try& t) {
            if (t.part>a.best.part && t.part<1) a.best={sign,t.part,t.why,t.is,t.wants};
            // What was missing: told where a lesson waits for it, or where he will have meant it
            const bool up=sign==Sign::Halt && in.asked==Sign::None && !in.throws, sends=up && in.place;
            const char* why=sends ? "Arm higher" : t.why;
            if (t.ended && why && (in.asked==sign || (sign==Sign::MoveOut && in.marked) || up) && !(show.miss==why && time-show.time<3) && time-show.time>1)
                show={sends ? Sign::MoveOut : sign,int(&a-arms),t.part,why,time,false};
            return t.part>=1;
        };
        if (a.locked==Sign::Fire && gone<.1f && a.legs<5) {
            // The arm goes on for more than it takes to stop it, or does it again after a rest: with all they have
            if (a.legs && held(a,.18f,[](const Moment&) { return true; })>.7f) a.legs=0, a.from=a[0].time;
            if (fire(a,a.legs ? 4 : 3).part>=1) { a.legs=5; return is(Sign::Fire,true); }
        }
        if (a.locked!=Sign::None) return {};
        if (in.throws) {
            if (gone>.05f) {
                if (gone>.6f) tell(a);
                return {};
            }
            if (keep(Sign::Throw,toss(a,other))) return is(Sign::Throw);
            if (keep(Sign::Halt,halt(a,other,true))) return is(Sign::Halt);
            if (keep(Sign::Fire,fire(a,3))) { auto t=is(Sign::Fire); t.since=sweptFrom(a), a.legs=3, a.from=a[0].time; return t; }
            if (a[0].up<-45) tell(a);
            return {};
        }
        if (gone<2 && keep(Sign::Cover,cover(a,other,time))) return is(Sign::Cover);
        if (keep(Sign::Bound,bound(a,other,time))) return is(Sign::Bound);
        if (gone>.05f && gone<2 && keep(Sign::CeaseFire,ceaseFire(a,time))) return is(Sign::CeaseFire);
        if (gone>.05f) {
            // Down again and nothing taken
            if (gone>.6f) tell(a);
            return {};
        }
        if (keep(Sign::MoveOut,moveOut(a,other))) return is(Sign::MoveOut);
        if (keep(Sign::CeaseFire,ceaseFire(a,time))) return is(Sign::CeaseFire);
        if (keep(Sign::Halt,halt(a,other))) return is(Sign::Halt);
        if (keep(Sign::Fire,fire(a,3))) { a.legs=3, a.from=a[0].time; return is(Sign::Fire); }
        if (keep(Sign::Face,face(a,other,in))) return is(Sign::Face);
        if (a[0].up<-45) tell(a);
        return {};
    }
    void tell(Arm& a) {
        if (a.best.part>=.6f) report={true,int(&a-arms),a.best.sign,a.best.part,a.best.why,a.best.is,a.best.wants};
        a.best=Best();
    }
    // A sign that is held fills its ring from a third on, with its name; one that goes to and fro does from the second way on, one that taps from the first tap on.
    void preview(const In& in, double time) {
        show={};
        const auto offers=[&](Sign sign, int i, const Try& t, float from) { if (t.part>=from && t.part>show.part) show={sign,i,t.part,nullptr,time-10,false}; };
        for (int i=0;i<2;++i) {
            const auto &a=arms[i], &other=arms[1-i];
            const double gone=a.count ? time-a[0].time : 9;
            if (a.locked!=Sign::None || gone>.9) continue;
            if (gone<.1) {
                if (const auto t=halt(a,other,throws);!t.why) offers(Sign::Halt,i,t,.34f);
                if (const auto t=throws ? Try{} : face(a,other,In());!t.why) offers(Sign::Face,i,t,.34f);
                if (in.marked || asked==Sign::Fire) offers(Sign::Fire,i,fire(a,3),.6f);
            }
            // (the cameras lose these)
            if (throws) continue;
            if (in.marked || asked==Sign::Bound) offers(Sign::Bound,i,bound(a,other,time),.5f);
            offers(Sign::CeaseFire,i,gone<.1 ? ceaseFire(a,time) : Try{},.6f);
        }
    }
};
inline Signs signs;

// Whether a bare hand points somewhere: its index finger goes on where the others are curled, or it lies along an arm that is stretched towards a place
// on the ground before him.
inline bool points(const Hand& h, const Signs::Moment* arm) {
    const bool index=h.shape==Shape::Point || (h.out(10)>1.4f && h.indexOut()>.25f);
    if (index && Normalize(h.joints[10]-h.joints[7]).y<.60f) return true;
    return arm && arm->far>.74f && arm->open>1.2f && arm->up>-62 && arm->up<-3 && std::abs(arm->look)<55 &&
           Dot(arm->fingers,arm->at)>.8f*arm->far && Dot(h.speed,h.speed)<.8f*.8f;
}
}
