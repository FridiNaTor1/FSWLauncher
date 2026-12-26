#pragma once
#include "platform/log.h"
#include "platform/xr_ray.h"
#include "platform/xr_screen.h"
#include <cstdio>
#include <string>

namespace fsw::xr {
// The size of the flat screen (xr_screen.h) in metres. What points at it and what is drawn there share it.
constexpr float menuWidth=2.4f, menuHeight=1.8f, menuDistance=Screen::kFar;
inline float menuShown=1;  // the picture's part of that size, for a film that is not for a screen this near; nothing points then

// The pointer of one hand or controller on the theatre's screen.
struct MenuBeam : HandRay {
    bool past=false;    // it points past the screen; the pointer waits at the edge
    bool asleep=false;  // a controller whose sticks choose
    bool held=false, open=false;  // (a press begins with a hand that was open before)
    Vec3 hit{}, origin{}, left{};
};
// Each has one from the moment it is seen, whatever the fingers do. Thumb and index finger together, or the trigger, are a finger on a
// touch screen at that place. `side` leads: the menus have one finger.
struct MenuRay {
    MenuBeam beam[2];
    int side=-1;
    bool down=false, visible=false, cancel=false;
    uint16_t taken=0;  // the triggers that are a finger now, and no buttons
    Vec3 origin{}, hit{};

    // `sticks`: the player chooses with those. `takes`: whether a press at that place is a finger's, by hand or controller and
    // whether it points at the screen; else a trigger stays a button.
    template<class Takes> void update(const Sample& s, bool sticks, Takes takes) {
        const float dt=s.time>last && s.time-last<.1 ? float(s.time-last) : 1/60.f;
        last=s.time;
        cancel=visible=false;
        int fresh=-1;
        for (int i=0;i<2;++i) {
            const auto& h=s.hand[i];
            auto& b=beam[i];
            const uint16_t trigger=h.tracked ? 0 : i ? kCross : kL1;
            if (!b.update(s,i,dt)) {
                if (!b.seen) b=MenuBeam(), taken&=~(i ? kCross : kL1);
                continue;
            }
            // (in the screen's own axes)
            auto uv=[](Vec3 p) { return Vec3{.5f+p.x/menuWidth,.5f-p.y/menuHeight,0}; };
            const auto from=screen.at(b.from);
            const auto on=[&](Vec3 to) {
                const auto way=screen.along(to);
                if (way.z<-.05f && from.z>.05f) return uv(from-way*(from.z/way.z));
                // Turned away from the screen: the edge on that side.
                const float most=std::max({std::abs(way.x),std::abs(way.y),1e-3f});
                return Vec3{.5f+way.x/most,.5f-way.y/most,0};
            };
            const auto inside=[](Vec3 at) { return Vec3{std::clamp(at.x,0.f,1.f),std::clamp(at.y,0.f,1.f),0}; };
            auto at=on(b.way);
            b.past=at.x<-.08f || at.x>1.08f || at.y<-.08f || at.y>1.08f;
            b.hit=at=inside(at);
            const auto eye=screen.at(s.head.Translation()), hand=screen.at(h.tracked ? h.joints[7] : b.from);
            b.origin=hand.z<eye.z-.05f && hand.z>0 ? uv(eye+(hand-eye)*(eye.z/(eye.z-hand.z))) : Vec3{at.x+(i ? .12f : -.12f),1.3f,0};
            if (h.tracked) b.asleep=false;
            else if (sticks) b.asleep=true, b.left=at;
            else if (b.asleep && metres(at-b.left)>.12f) b.asleep=false;
            const bool begins=h.press && b.open && !b.held;
            b.held=h.press;
            if (!h.press) b.open=true, taken&=~trigger;
            const auto place=h.tracked ? inside(on(b.before(.07f))) : at;
            if (begins && !down && fresh<0 && takes(place,h.tracked,!b.past && !b.asleep)) {
                fresh=i;
                taken|=trigger;
                anchor=place;
                start=at;
            }
        }
        const auto shown=[&](int i) { return beam[i].seen && !beam[i].asleep && (s.hand[i].tracked || beam[i].lost || !beam[i].past); };
        if (down) {
            const auto& b=beam[side];
            if (!b.seen) {
                cancel=true;
                down=false;
                side=-1;
                return;
            }
            // Further than a press shakes, it is a drag.
            const float len=metres(b.hit-start), slack=s.hand[side].tracked ? .07f : .03f;
            if (len>slack) hit=anchor+(b.hit-start)*(1-slack/len);
            hit={std::clamp(hit.x,0.f,1.f),std::clamp(hit.y,0.f,1.f),0};
            down=b.held;
        } else if (fresh>=0) {
            side=fresh;
            down=true;
            hit=anchor;
        } else {
            if (side<0 || !shown(side) || (beam[side].past && shown(1-side) && !beam[1-side].past))
                side=shown(1) && !(beam[1].past && shown(0) && !beam[0].past) ? 1 : shown(0) ? 0 : -1;
            if (side<0) return;
            hit=beam[side].hit;
        }
        origin=beam[side].origin;
        visible=true;
    }
    void update(const Sample& s) { update(s,false,[](Vec3,bool,bool) { return true; }); }

private:
    Vec3 anchor{}, start{};
    double last=0;
    static float metres(Vec3 v) { return std::hypot(v.x*menuWidth,v.y*menuHeight); }
};
inline MenuRay menuRay;
inline bool handMenu=false;

// What the headset gives for the hands, a line whenever it changes: a player's log shows why a page didn't go on. Never a place.
struct HandReport {
    std::string last;
    const char* kind[2]{"not seen","not seen"};
    double at=-1;
    int lines=0;
    void operator()(const Sample& s, const char* const (&profile)[2], bool menus) {
        if (lines>=500 || (at>=0 && s.time-at<.3 && s.time>=at)) return;
        constexpr const char* shapes[]{"rest","point","pinch","fist","blade","spread","down","pair","V","cup","thumb","scope"};
        std::string line=s.focused ? "" : "no focus; ";
        for (int i=0;i<2;++i) {
            const auto& h=s.hand[i];
            const auto& b=menuRay.beam[i];
            // (in the world hands come and go all the time: xr_report.h counts that)
            if (h.valid || menus) kind[i]=!h.valid ? "not seen" : h.tracked ? "hand" : "controller";
            line+=i ? ", right " : "left ";
            line+=std::string(kind[i])+" ("+profile[i]+")";
            if (!menus || !h.valid) continue;
            if (h.tracked) line+=std::string(" ")+shapes[int(h.shape)]+(Dot(h.way,h.way)>.5f ? "" : " own ray");
            line+=h.press ? " pressing" : h.menu ? " menu sign" : "";
            line+=b.asleep ? ", the sticks choose" : b.past ? ", points past the screen" : ", on the screen";
        }
        if (menus) {
            line+=handMenu ? "; menus by hand" : "; menus by controller";
            line+=!menuRay.visible ? ", no pointer" : menuRay.side ? ", right pointer" : ", left pointer";
            line+=menuRay.down ? ", finger down" : "";
        }
        if (line==last) return;
        last=line;
        at=s.time;
        ++lines;
        log::print("hands: %s",line.c_str());
    }
};
inline HandReport handReport;
}
