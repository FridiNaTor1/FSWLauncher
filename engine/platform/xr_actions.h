#pragma once
#include "dev_switch.h"
#include "platform/xr_input.h"
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace fsw::xr {
struct Actions {
    enum Id { LeftGrip,RightGrip,LeftAim,RightAim,LeftStick,RightStick,GrabL,GrabR,Zoom,Action,
              Target,Back,Soldier,Team,Pause,L3,R3,Point,FeelL,FeelR,Count };
    XrActionSet set{};
    XrAction action[Count]{};
    XrSpace spaces[4]{};
    Sample sample;
    Controls controls;
#define ACTION_FUNCTIONS(X) X(CreateActionSet) X(DestroyActionSet) X(CreateAction) X(StringToPath) X(SuggestInteractionProfileBindings) \
 X(CreateActionSpace) X(AttachSessionActionSets) X(SyncActions) X(GetActionStateBoolean) X(GetActionStateVector2f) \
 X(GetActionStatePose) X(LocateSpace) X(GetCurrentInteractionProfile) X(ApplyHapticFeedback)
#define FIELD(name) PFN_xr##name name{};
    ACTION_FUNCTIONS(FIELD)
#undef FIELD
    template<class Runtime> bool init(Runtime& r) {
#define LOAD(name) if (!r.load(name, "xr" #name)) return false;
        ACTION_FUNCTIONS(LOAD)
#undef LOAD
        XrActionSetCreateInfo info{XR_TYPE_ACTION_SET_CREATE_INFO};
        std::strcpy(info.actionSetName,"squad");
        std::strcpy(info.localizedActionSetName,"Squad");
        if (XR_FAILED(CreateActionSet(r.instance,&info,&set))) return false;
        const char* names[]{"left_grip","right_grip","left_aim","right_aim","cursor","look","grab_left","grab_right",
                            "zoom","action","target","back","soldier","team","pause","formation","face","point","feel_left","feel_right"};
        for (int i=0; i<Count; ++i) {
            XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
            ci.actionType = i < LeftStick ? XR_ACTION_TYPE_POSE_INPUT :
                            i < GrabL ? XR_ACTION_TYPE_VECTOR2F_INPUT : i < FeelL ? XR_ACTION_TYPE_BOOLEAN_INPUT : XR_ACTION_TYPE_VIBRATION_OUTPUT;
            std::strcpy(ci.actionName,names[i]);
            std::strcpy(ci.localizedActionName,names[i]);
            if (XR_FAILED(CreateAction(set,&ci,&action[i]))) return false;
        }
        auto path = [&](const std::string& text) {
            XrPath value{};
            StringToPath(r.instance,text.c_str(),&value);
            return value;
        };
        auto suggest = [&](const char* profile, bool index, bool simple) {
            std::vector<XrActionSuggestedBinding> list;
            auto bind = [&](Id id, bool right, const char* component) {
                list.push_back({action[id], path(std::string(right ? "/user/hand/right/input/" : "/user/hand/left/input/")+component)});
            };
            for (int i=0;i<2;++i) {
                bind(i ? RightGrip : LeftGrip,i,"grip/pose");
                bind(i ? RightAim : LeftAim,i,"aim/pose");
                list.push_back({action[i ? FeelR : FeelL],path(i ? "/user/hand/right/output/haptic" : "/user/hand/left/output/haptic")});
                if (!simple) {
                    bind(i ? RightStick : LeftStick,i,"thumbstick");
                    bind(i ? R3 : L3,i,"thumbstick/click");
                    bind(i ? GrabR : GrabL,i,"squeeze/value");
                    bind(i ? Action : Zoom,i,"trigger/value");
                }
            }
            if (simple) {
                bind(Action,true,"select/click"); bind(Point,true,"menu/click"); bind(GrabL,false,"select/click");
                bind(Back,false,"menu/click");
            } else {
                bind(Target,true,"a/click"); bind(Back,true,"b/click");
                bind(Soldier,false,index?"a/click":"x/click");
                bind(Team,false,index?"b/click":"y/click");
                bind(Point,true,"thumbstick/touch");
            }
            if (!index && !simple) bind(Pause,false,"menu/click");
            XrInteractionProfileSuggestedBinding suggestion{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
            suggestion.interactionProfile = path(profile);
            suggestion.countSuggestedBindings = uint32_t(list.size());
            suggestion.suggestedBindings = list.data();
            const auto result = SuggestInteractionProfileBindings(r.instance,&suggestion);
            if (XR_FAILED(result)) log::print("OpenXR: ignored %s (%d)",profile,int(result));
        };
        suggest("/interaction_profiles/oculus/touch_controller",false,false);
        suggest("/interaction_profiles/valve/index_controller",true,false);
        // (on the Quest bare hands drive this one too, and nobody holds such a controller)
        if (!fsw::Handheld()) suggest("/interaction_profiles/khr/simple_controller",false,true);
        for (int i=0;i<4;++i) {
            XrActionSpaceCreateInfo ci{XR_TYPE_ACTION_SPACE_CREATE_INFO};
            ci.action = action[i];
            ci.poseInActionSpace.orientation.w = 1;
            if (XR_FAILED(CreateActionSpace(r.session,&ci,&spaces[i]))) return false;
        }
        XrSessionActionSetsAttachInfo ai{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO,nullptr,1,&set};
        return XR_SUCCEEDED(AttachSessionActionSets(r.session,&ai));
    }
    // Once a picture: what has happened since the last one goes to the controllers. Bare hands feel nothing.
    template<class Runtime> void feel(Runtime& r) {
        for (int i=0;i<2;++i) {
            const auto pulse=std::exchange(pulses[i],{});
            if (pulse.strength<=0 || !r.focused || !holds(i)) continue;
            XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO,nullptr,action[FeelL+i]};
            XrHapticVibration shake{XR_TYPE_HAPTIC_VIBRATION};
            shake.duration=XrDuration(double(pulse.seconds)*1e9);
            shake.amplitude=pulse.strength<1 ? pulse.strength : 1;
            shake.frequency=XR_FREQUENCY_UNSPECIFIED;
            ApplyHapticFeedback(r.session,&info,reinterpret_cast<const XrHapticBaseHeader*>(&shake));
        }
    }
    // What the runtime takes each side for.
    enum class Profile { None, Touch, Index, Simple, Other };
    Profile side[2]{};
    // A controller is in that hand. Bare hands can drive the simple profile.
    bool holds(int i) const { return side[i]!=Profile::None && side[i]!=Profile::Simple; }
    template<class Runtime> void profile(Runtime& r) {
        for (int i=0;i<2;++i) {
            XrPath hand{};
            XrInteractionProfileState state{XR_TYPE_INTERACTION_PROFILE_STATE};
            side[i]=Profile::None;
            if (XR_FAILED(StringToPath(r.instance,i ? "/user/hand/right" : "/user/hand/left",&hand)) ||
                XR_FAILED(GetCurrentInteractionProfile(r.session,hand,&state)) || !state.interactionProfile) continue;
            side[i]=Profile::Other;
            constexpr std::pair<const char*,Profile> known[]{{"/interaction_profiles/oculus/touch_controller",Profile::Touch},
                {"/interaction_profiles/valve/index_controller",Profile::Index},
                {"/interaction_profiles/khr/simple_controller",Profile::Simple}};
            for (const auto& [text,which]:known) {
                XrPath path{};
                if (XR_SUCCEEDED(StringToPath(r.instance,text,&path)) && path==state.interactionProfile) side[i]=which;
            }
        }
        indexButtons=side[0]==Profile::Index;
    }
    template<class Runtime> void sync(Runtime& r, Mat4 head) {
        sample = {};
        XrActiveActionSet active{set,XR_NULL_PATH};
        XrActionsSyncInfo syncInfo{XR_TYPE_ACTIONS_SYNC_INFO,nullptr,1,&active};
        if (!r.focused || SyncActions(r.session,&syncInfo) != XR_SUCCESS) return;
        auto& s = sample;
        s.head = head;
        s.focused = true;
        s.frame = r.frames;
        s.time = double(r.frame.predictedDisplayTime) * 1e-9;
        // (development: the pictures of an even run are as far apart for the hands as for the game)
        if (const char* rate = fsw::DevSwitch("FSW_DEV_XR_RATE"); rate && std::atoi(rate) > 0) s.time = double(r.frames) / std::atoi(rate);
        auto down = [&](Id id) {
            XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO,nullptr,action[id]};
            XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
            return XR_SUCCEEDED(GetActionStateBoolean(r.session,&get,&state)) && state.isActive && state.currentState;
        };
        constexpr uint16_t buttons[]{kL1,kCross,kSquare,kCircle,kR1,kTriangle,kStart,kL3,kR3};
        for (int i=Zoom;i<=R3;++i) if (down(Id(i))) s.buttons |= buttons[i-Zoom];
        auto pose = [&](int i, Mat4& m) {
            XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO,nullptr,action[i]};
            XrActionStatePose state{XR_TYPE_ACTION_STATE_POSE};
            XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
            constexpr auto valid = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
            if (XR_FAILED(GetActionStatePose(r.session,&get,&state)) || !state.isActive ||
                XR_FAILED(LocateSpace(spaces[i],r.local,r.frame.predictedDisplayTime,&loc)) ||
                (loc.locationFlags & valid) != valid) return false;
            auto q = loc.pose.orientation;
            auto p = loc.pose.position;
            m = scene::PoseMatrix({q.x,q.y,q.z,q.w},{p.x,p.y,p.z});
            return true;
        };
        for (int i=0;i<2;++i) {
            XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO,nullptr,action[LeftStick+i]};
            XrActionStateVector2f axis{XR_TYPE_ACTION_STATE_VECTOR2F};
            if (XR_SUCCEEDED(GetActionStateVector2f(r.session,&get,&axis)) && axis.isActive) {
                s.sticks[i*2] = axis.currentState.x;
                s.sticks[i*2+1] = axis.currentState.y;
            }
            auto& hand = s.hand[i];
            hand.squeeze = down(i ? GrabR : GrabL);
            hand.valid = pose(i,hand.grip);
            // (a controller that the headset has not seen yet lies at the origin, for the runtime: nobody holds one there)
            const auto apart = hand.grip.Translation() - head.Translation();
            if (Dot(apart,apart) < .08f*.08f) hand.valid = false;
            const bool aimed = pose(2+i,hand.aim);
            hand.pointing = aimed && i && down(Point);
            hand.tip = TransformPoint({0,0,-.09f},hand.grip);
            hand.press = down(i ? Action : Zoom);
            if (aimed) hand.from = hand.aim.Translation(), hand.way = hand.aim.Row(2)*-1;
        }
        // Inclusive frame range, button mask in hex, optional right stick.
        for (auto* row=fsw::DevSwitch("FSW_DEV_XR_PAD");row;) {
            int first,last;
            unsigned mask;
            float x=0,y=0;
            int n=std::sscanf(row,"%d,%d,%x,%f,%f",&first,&last,&mask,&x,&y);
            if (n>=3 && first<=r.frames && r.frames<=last) {
                s.buttons|=uint16_t(mask);
                if (mask & kL1) s.hand[0].press = true;
                if (mask & kCross) s.hand[1].press = true;
                if (n==5) { s.sticks[2]=x; s.sticks[3]=y; }
            }
            auto* next=std::strchr(row,';');
            row=next ? next+1 : nullptr;
        }
        // frame,side,grip xyz,grab,yaw,pitch,point and, if wanted, the grip's turn,roll,lean. Independent rows persist until the next sample for that side.
        for (auto* row = fsw::DevSwitch("FSW_DEV_XR_HANDS"); row;) {
            int frame,side,grab,point;
            float x,y,z,yaw,pitch;
            if (std::sscanf(row,"%d,%d,%f,%f,%f,%d,%f,%f,%d",&frame,&side,&x,&y,&z,&grab,&yaw,&pitch,&point)==9 &&
                unsigned(side)<2 && frame<=r.frames) {
                auto& h = s.hand[side];
                h.valid = true;
                h.squeeze = grab != 0;
                h.pointing = point != 0;
                float turn=0,roll=0,lean=0;
                if (std::sscanf(row,"%*d,%*d,%*f,%*f,%*f,%*d,%*f,%*f,%*d,%f,%f,%f",&turn,&roll,&lean)<1) turn=0;
                h.grip = Mul(scene::PoseMatrix({0,std::sin(turn/2),0,std::cos(turn/2)},{}),
                             scene::PoseMatrix({std::sin(lean/2),0,0,std::cos(lean/2)}, {x,y,z}));
                h.grip=Mul(scene::PoseMatrix({0,0,std::sin(roll/2),std::cos(roll/2)},{}),h.grip);
                h.tip = TransformPoint({0,0,-.09f},h.grip);
                h.aim = Mul(scene::PoseMatrix({std::sin(pitch/2),0,0,std::cos(pitch/2)},{}),
                            scene::PoseMatrix({0,std::sin(yaw/2),0,std::cos(yaw/2)}, {x,y,z}));
                h.from = h.aim.Translation(), h.way = h.aim.Row(2)*-1;
            }
            auto* next = std::strchr(row,';');
            row = next ? next + 1 : nullptr;
        }
    }
};
} // namespace fsw::xr
