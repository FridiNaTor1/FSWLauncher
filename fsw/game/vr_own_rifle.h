#pragma once
// The original has no lesson about the rifle in the player's own hands: nothing in it has one. So where he may fire it for the first time, the lessons' words and
// their instructor show how it comes up, and when its magazine runs low for the first time, how that is changed. Who has done it once isn't told again.
#include "game/lesson_vr.h"
#include "platform/xr_magazine.h"

namespace fsw::xr::lesson {
struct OwnRifle {
    using At=xr::Magazine::At;
    struct Now {
        bool may=false;      // he can fire it here, and nothing else is asked of him
        bool up=false;       // it is at his shoulder
        bool drill=false;    // a lesson: after the first rounds already
        bool byHand=true;    // he changes the magazine himself
        Rounds rounds;
        At at=At::Gun;
    };
    static constexpr float kCalm=2.5f, kOffers=14, kDown=3;
    Prompt shows=Count;
    bool did=false;          // it has just been done
    bool news=false;         // ... for the first time: to be kept

    bool about() const { return shows!=Count || did; }

    // `raised`, `changed`: he knows that (kept with the settings)
    void update(const Now& now, bool& raised, bool& changed, float dt) {
        const auto knows=[&](bool& what) { if (!what) what=news=true; };
        since=std::min(since+dt,9.f);
        calm=now.may ? calm+dt : 0;
        lost=now.may ? 0 : lost+dt;
        up=now.up ? up+dt : 0;
        down=now.up ? 0 : down+dt;
        if (up>.6f) {
            if (shows==Shoulder) since=0;
            knows(raised);
        }
        const auto& r=now.rounds;
        // (what the soldier does by himself teaches nobody)
        if (const auto was=std::exchange(at,now.at);was!=now.at) {
            if (now.at==At::Hand) brings=true;
            else if (now.at==At::Comes) brings=!r.loads;
            else if (now.at==At::Seats && std::exchange(brings,false) && now.byHand) {
                if (shows==Magazine) since=0;
                knows(changed);
            }
        }
        did=since<1.5f;
        const bool low=r.known() && r.spare>0 && !r.loads && (r.clip<=r.size/6 || (now.drill && r.clip+3<=r.size));
        if (!raised) {
            shows=calm>(now.drill ? .6f : kCalm) && offered<kOffers ? Shoulder : Count;
            if (shows==Shoulder) offered+=dt;
        } else if (!changed && now.byHand) {
            // (his hand is away from the rifle for it: that may sink for a moment, and the soldier may be about something else)
            if (shows!=Magazine) shows=now.may && low && up>.6f ? Magazine : Count;
            else if (lost>1 || down>kDown || (!low && !r.loads)) shows=Count;
        } else shows=Count;
    }
    // Another level: what he was told there was for there
    void rest() { shows=Count, did=brings=false, calm=lost=up=down=offered=0, since=9, at=At::Gun; }

private:
    float calm=0, lost=0, up=0, down=0, offered=0, since=9;
    At at=At::Gun;
    bool brings=false;
};
inline OwnRifle ownRifle;
}
