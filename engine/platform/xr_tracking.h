#pragma once
#include "dev_switch.h"
#include "platform/xr_preferences.h"
#include "platform/permission.h"
#include "platform/xr_actor.h"
#include "platform/xr_memory.h"
#include "platform/xr_played.h"
#include <cstring>
#include <fstream>
#include <vector>

namespace fsw::xr {
struct Tracking {
    bool available = false;
    bool sources = false, aiming = false;  // the runtime tells bare hands from held controllers; it has a ray for menus
    XrHandTrackerEXT tracker[2]{};
    PFN_xrCreateHandTrackerEXT create{};
    PFN_xrDestroyHandTrackerEXT destroy{};
    PFN_xrLocateHandJointsEXT locate{};
    Fingers fingers[2];
    bool told[2]{};
    HandMemory memory[2];
    bool watch=false;
    struct Frame { int number, side; Joints joints; };
    std::vector<Frame> playback;
    PlayedCameras cameras;
    bool poor = false;
    template<class Runtime> void init(Runtime& r) {
        if (const char* file = fsw::DevSwitch("FSW_DEV_XR_JOINTS")) {
            // Frame, side, then 26 LOCAL positions in XR order. Side -1 clears both hands, -2 the left, -3 the right one.
            std::ifstream in(file);
            Frame f;
            while (in >> f.number >> f.side) {
                if (f.side>=2) break;
                if (f.side>=0) for (int i=0;i<26;++i) {
                    auto& p=f.joints.p[i];
                    f.joints.tracked[i]=bool(in>>p.x>>p.y>>p.z);
                }
                if (in) playback.push_back(f);
            }
        }
        // (a number for the chances; ",poor" behind it: ones that miss a lot, in the world; ",close": that see a hand at the eyes)
        if (const char* seed = fsw::DevSwitch("FSW_DEV_XR_CAMERAS")) cameras = PlayedCameras(unsigned(std::atoi(seed))), poor = std::strstr(seed,"poor"), cameras.close = std::strstr(seed,"close");
        staged = fsw::DevSwitch("FSW_DEV_XR_WIDE") != nullptr;
        if (staged) wideHandsOffered = true;
        if (!available || !r.load(create,"xrCreateHandTrackerEXT") ||
            !r.load(destroy,"xrDestroyHandTrackerEXT") || !r.load(locate,"xrLocateHandJointsEXT")) {
            create = {};
            return;
        }
        make(r);
        log::print("OpenXR: hand trackers %d %d, bare hands told apart %d %d, the runtime's ray %d, hands out of view %s",
                   tracker[0]!=nullptr,tracker[1]!=nullptr,told[0],told[1],aiming,wideHandsOffered ? "offered" : "not offered");
    }
    template<class Runtime> void make(Runtime& r) {
        if (!create) return;
        const bool more = wide && !staged;
        for (int i=0;i<2;++i) {
            if (tracker[i]) destroy(tracker[i]);
            tracker[i] = {}, told[i] = false;
            XrHandTrackerCreateInfoEXT info{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
            info.hand = i ? XR_HAND_RIGHT_EXT : XR_HAND_LEFT_EXT;
            info.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT;
            // Bare hands only: a hand round a controller is the controller's.
            XrHandTrackingDataSourceEXT from[]{XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT,XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_WIDE_MOTION_META};
            XrHandTrackingDataSourceInfoEXT source{XR_TYPE_HAND_TRACKING_DATA_SOURCE_INFO_EXT,nullptr,more ? 2u : 1u,from};
            info.next = &source;
            if (sources && XR_SUCCEEDED(create(r.session,&info,&tracker[i]))) {
                told[i] = true;
                continue;
            }
            if (more) {
                wide = false;
                wideHands = WideHands::Refused;
                return make(r);
            }
            tracker[i] = {}, info.next = nullptr;
            if (XR_FAILED(create(r.session,&info,&tracker[i]))) tracker[i] = {};
        }
    }
    // Hands that the cameras can't see, as the runtime makes them out from the rest of the body (XR_META_hand_tracking_wide_motion_mode2). Only when the
    // player turns it on, and only then the system may ask him; refused, everything is as without it. Nothing of it is kept, logged or sent.
    bool wide = false, begun = false;
    bool staged = false;  // development: only for hands that are played back
    WideHands logged = WideHands::Off;
    template<class Runtime> void choose(Runtime& r) {
        static constexpr const char* permission = "com.oculus.permission.BODY_TRACKING";
        auto was = wideHands.load();
        auto now = was;
        if (!wideHandsOffered || !preferences.wideHands) now = WideHands::Off;
        else if (was==WideHands::Off)  // (what was chosen in an earlier run asks nobody)
            now = platform::allowed(permission) ? WideHands::On : begun ? WideHands::Asking : WideHands::Refused;
        begun = true;
        if (now!=was && !wideHands.compare_exchange_strong(was,now)) return;  // (he has just answered)
        if (now==WideHands::Asking && was!=now) platform::ask(permission,[](bool yes) {
            auto asking = WideHands::Asking;
            wideHands.compare_exchange_strong(asking,yes ? WideHands::On : WideHands::Refused);
        });
        if ((now==WideHands::On)!=wide) wide = !wide, make(r), now = wideHands;
        if (now!=logged && now!=WideHands::Asking) {
            logged = now;
            log::print("OpenXR: hands out of view: %s",now==WideHands::On ? "on" : now==WideHands::Off ? "off" : "refused");
        }
    }
    template<class Runtime> void sync(Runtime& r, Sample& sample) {
        choose(r);
        // The menus on their screen need the runtime's ray, not every finger.
        const bool menus = !r.immersive;
        for (int i=0;i<2;++i) {
            Joints j;
            Vec3 from{}, way{};
            bool active = false, bare = false, pinching = false, system = false, menu = false;
            // Asked always where the runtime tells the sources apart, else unless the side's profile is a controller's.
            if (tracker[i] && (told[i] || !sample.hand[i].valid || !r.actions.holds(i) || options.hands || std::getenv("FSW_VR_HANDS"))) {
                XrHandJointsLocateInfoEXT info{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT,nullptr,
                                               r.local,r.frame.predictedDisplayTime};
                XrHandJointLocationEXT joints[XR_HAND_JOINT_COUNT_EXT]{};
                XrHandJointLocationsEXT out{XR_TYPE_HAND_JOINT_LOCATIONS_EXT,nullptr,XR_FALSE,26,joints};
                XrHandTrackingDataSourceStateEXT source{XR_TYPE_HAND_TRACKING_DATA_SOURCE_STATE_EXT};
                XrHandTrackingAimStateFB aim{XR_TYPE_HAND_TRACKING_AIM_STATE_FB};
                if (told[i]) out.next = &source;
                if (aiming) aim.next = out.next, out.next = &aim;
                if (XR_SUCCEEDED(locate(tracker[i],&info,&out)) && out.isActive && (!told[i] || source.isActive)) {
                    active = bare = true;
                    j.wide = told[i] && source.dataSource==XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_WIDE_MOTION_META;
                    for (int k=0;k<26;++k) {
                        const auto& p = joints[k].pose.position;
                        j.p[k] = {p.x,p.y,p.z};
                        j.tracked[k] = joints[k].locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT;
                        // (fingers hide one another: a fist without its guessed fingertips would be no hand at all)
                        j.guessed |= !(joints[k].locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT);
                    }
                    if (aiming && !j.wide && (aim.status & XR_HAND_TRACKING_AIM_VALID_BIT_FB)) {
                        const auto& p = aim.aimPose;
                        from = {p.position.x,p.position.y,p.position.z};
                        way = scene::PoseMatrix({p.orientation.x,p.orientation.y,p.orientation.z,p.orientation.w},{}).Row(2)*-1;
                    }
                    pinching = aiming && (aim.status & XR_HAND_TRACKING_AIM_INDEX_PINCHING_BIT_FB);
                    system = aiming && (aim.status & XR_HAND_TRACKING_AIM_SYSTEM_GESTURE_BIT_FB);
                    menu = aiming && (aim.status & XR_HAND_TRACKING_AIM_MENU_PRESSED_BIT_FB);
                }
            }
            const Joints* played[2]{};
            for (const auto& row:playback) {
                if (row.number>r.frames) break;
                if (row.side>=0) played[row.side]=&row.joints;
                else for (int k=0;k<2;++k) if (row.side==-1 || row.side==-2-k) played[k]=nullptr;
            }
            if (auto* a=performer::actor) played[0]=&a->joints[0], played[1]=&a->joints[1];
            if (played[i]) j=*played[i], active=true;
            else if (!playback.empty() && playback.front().number<=r.frames) active=false;
            if (played[i] && fsw::DevSwitch("FSW_DEV_XR_CAMERAS")) {
                cameras.poor = poor && !menus;
                active=cameras(j,i,sample.head,played[1-i] ? &played[1-i]->p[0] : nullptr,sample.time);
                if (!active && wide) cameras.guess(j,i), active=true;
            }
            if (const auto* a=performer::actor; a && !a->seen[i]) active=false;
            auto& hand = sample.hand[i];
            if (j.wide && !played[i] && hand.valid && r.actions.holds(i)) active=false;  // (a controller is in that hand)
            if (!active) { fingers[i]={}; continue; }
            if (bare) {
                // (the runtime may drive a profile's buttons with the same hand)
                sample.buttons &= uint16_t(~(i ? kCross|kSquare|kCircle|kR3 : kL1|kR1|kTriangle|kStart|kL3));
                sample.sticks[i*2] = sample.sticks[i*2+1] = 0;
            }
            if (j.wide) {
                fingers[i]={};
                hand=unseenHand(j);
                continue;
            }
            if (!fingers[i].read(j,hand)) {
                fingers[i]={};
                hand={};
                if (!menus || Dot(way,way)<.5f) continue;
                hand.valid = hand.tracked = true;
                hand.tip = from;
                hand.grip = scene::PoseMatrix({},from);
            }
            hand.from = from, hand.way = way;
            // (the palm turned to the face opens the headset's own menu: no press of ours)
            hand.press = (hand.press || pinching) && !system && !menu;
            hand.menu = menu;
        }
    }
};
}
