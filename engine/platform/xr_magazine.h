#pragma once
// The magazine of the player's own rifle. His support hand goes down to the pouch and has a new one, the old one falls out of the gun, and near the gun the
// new one is in: hands that hold nothing but air can't feel an edge, and the cameras lose them at the belt more often than not. So whatever a hand does
// after it was at the pouch ends with a loaded rifle.
#include "platform/xr_input.h"
#include "platform/xr_preferences.h"
#include "platform/xr_reload.h"

namespace fsw::xr {
// What the game says of the soldier's rifle, once a tick
struct Rounds {
    int clip=0, size=0, spare=0;  // in it, as many as it takes, and what he has beside it
    bool loads=false;             // the soldier is changing the magazine
    reload::Kind gun=reload::Carbine;
    bool automatic=false;         // it fires as long as the trigger is held
    bool known() const { return size>0; }
    bool may() const { return !known() || (clip<size && spare>0); }
};
struct Magazine {
    enum class At { Gun, Hand, Comes, Seats };  // `Comes`: no hand brings it, `Seats`: it is in, the bolt isn't home yet
    static constexpr float kNear=.13f;
    At at=At::Gun;
    float since=9;         // seconds like that
    bool open=false;       // the bolt stays back behind an empty magazine
    bool wants=false;      // the game is to change it (until that is told)
    bool steady=true;      // the other hand still holds the rifle where it was
    bool shown=false;      // the player is being shown how (vr_own_rifle.h): a hand at the pouch is about nothing else
    const char* says=nullptr;                // to the player (likewise)
    int fell=0, seated=0, home=0, clicked=0;  // how often: the old one out, the new one in, the bolt home, the trigger pulled for nothing

    bool busy() const { return at!=At::Gun; }
    // How far a hand is from the pouches: they hang in a row before the hip at its side.
    static float toPouch(const Sample& s, Vec3 palm, bool left) {
        const auto belt=beltFrame(s);
        const auto d=palm-belt.Translation();
        Vec3 v{Dot(d,belt.Row(0))*(left ? 1.f : -1.f),Dot(d,belt.Row(1)),Dot(d,belt.Row(2))};
        const auto middle=reload::pouch(true);
        const Vec3 a=middle+Vec3{.13f,0,-.02f}, way=Vec3{-.10f,0,.15f}-Vec3{.13f,0,-.02f};
        // (one man's belt is higher than another's, and who sits has his knees there)
        v.y-=std::clamp(v.y-middle.y,-.08f,xr::seated() ? .30f : .12f);
        const float t=std::clamp(Dot(v-a,way)/Dot(way,way),0.f,1.f);
        const auto off=v-a-way*t;
        return std::sqrt(Dot(off,off));
    }
    // One picture. `o`: the support hand where it is seen, its palm; `gun`: the rifle's axes (reload::Gun); `under`: that hand is at the fore-end;
    // `returns`: it has just come back there from below
    void update(const Sample& s, const Hand& o, Vec3 palm, bool left, bool sees, bool under, bool returns, const Mat4& gun, const Rounds& r, bool byHand, float dt) {
        since+=dt, asked+=dt;
        heard|=busy() && (!r.known() || r.loads || r.clip>had);
        // (an order that found him still firing is lost)
        if (busy() && !heard && asked>.5f) wants=true, asked=0;
        const float away=toPouch(s,palm,left);
        switch (at) {
        case At::Gun:
            if (r.known() && !r.clip) open=true;
            else if (open && !r.loads) open=false, ++home;
            if (r.loads && since>1) { old(r); wants=false, heard=true, comes=.9f; to(At::Comes); break; }  // (he does it by himself)
            if (!byHand) break;
            {
                const bool holds=o.tracked || o.squeeze;
                inside=sees && holds && !under && away<reload::kReach ? inside+dt : 0;
                // One that the cameras lost on its way there arrives.
                // (one that only comes by is fast)
                bool there=inside>(Dot(o.speed,o.speed)>.7f*.7f ? .22f : open || shown ? .05f : 2*r.clip>r.size ? .25f : .13f);
                if (!sees && holds && o.there() && o.unseen<1.2f) {
                    const auto target=palm-way(s,palm,left,away);
                    const Going goes(o,palm,target);
                    if (const float t=goes.arrives(reload::kReach);t>0 && o.unseen>=t) there=true;
                    there|=away<reload::kReach+(Dot(o.speed,o.speed)>.2f*.2f ? .04f : 0.f) && o.unseen>.1f;
                }
                if (away>reload::kReach+.10f && sees) told=false;
                if (there && !told && steady) {
                    told=true;
                    if (r.may()) { old(r); wants=true; to(At::Hand); }
                    else says=r.clip>=r.size ? "Magazine is full" : "No magazines left";
                } else if (returns && !told && r.may() && passed<.30f) whole(r,.10f);
                // (so near it came to them, as far as it was seen, or where it was when it was seen last)
                passed=returns || under ? 9 : std::min(passed,away);
                if (returns) told=false;
            }
            break;
        case At::Hand:
            if (since>.15f && ((sees && (under || toGun(palm,gun,r.gun)<kNear)) || (!sees && o.unseen>1.2f) || since>6)) seat();
            break;
        case At::Comes:
            if (since>comes) seat();
            break;
        case At::Seats:
            if (since>.18f && ((heard && !r.loads) || since>4)) {
                if (open && (r.clip>0 || !r.known())) open=false, ++home;
                told=true;  // (the hand is still on its way from there)
                to(At::Gun);
            }
        }
        if (at==At::Gun && sees && away>reload::kReach+.10f) told=false;
    }
    // Changed without a hand that brings the new one: by a button
    void whole(const Rounds& r, float after=.55f) {
        if (busy() || !r.may()) return;
        old(r);
        wants=true, comes=after;
        to(At::Comes);
    }
    // The rifle goes down. What was begun is done.
    void lower() {
        if (busy()) to(At::Gun), open=false;
        inside=0, told=false;
    }
    // From below the well to the fore-end
    static float toGun(Vec3 palm, const Mat4& gun, reload::Kind kind) {
        const auto& g=reload::guns[kind];
        const auto a=TransformPoint(g.well+g.down*.20f,gun), b=TransformPoint({0,.03f,g.well.z-.10f},gun), way=b-a;
        const auto off=palm-a-way*std::clamp(Dot(palm-a,way)/Dot(way,way),0.f,1.f);
        return std::sqrt(Dot(off,off));
    }
    float comes=0;  // (Comes) so many seconds until it is in

private:
    float asked=0, inside=0, passed=9;
    int had=0;
    bool heard=false, told=false;

    static Vec3 way(const Sample& s, Vec3 palm, bool left, float away) {
        // (the way from the pouches: downhill of the distance)
        constexpr float e=.01f;
        const Vec3 up{toPouch(s,palm+Vec3{e,0,0},left)-away,toPouch(s,palm+Vec3{0,e,0},left)-away,toPouch(s,palm+Vec3{0,0,e},left)-away};
        return Dot(up,up)>1e-10f ? Normalize(up)*away : Vec3{};
    }
    void to(At next) { at=next, since=0; }
    void old(const Rounds& r) { ++fell, had=r.clip, heard=!r.known(), asked=0; }
    void seat() { ++seated; to(At::Seats); }
};
}
