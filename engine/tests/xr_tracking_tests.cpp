// The hands as a runtime gives them (xr_tracking.h), from one that is made here: which hand trackers it is asked for, and what becomes of the switch for
// hands that the cameras can't see when the player, the system or the runtime says no.
#include "platform/xr_fingers.h"
#include "platform/log.h"
#define XR_NO_PROTOTYPES
#include "../../third_party/openxr/openxr.h"
#include "platform/xr_tracking.h"
#include "xr_poses.h"
#include <cstdio>
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)

using namespace fsw::xr;
namespace {
bool permitted=false;
int questions=0;
std::function<void(bool)> answer;
}
// (in place of permission.cpp)
namespace fsw::platform {
bool allowed(const char*) { return permitted; }
void ask(const char*, std::function<void(bool)> a) { ++questions; answer=std::move(a); }
}
namespace {
int trackers=0, made=0, wanted[2]{};  // that there are; that there have ever been; the sources that each hand's was made with (0: any)
bool knowsWide=true;
XrHandTrackingDataSourceEXT source=XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT;
bool active=true;
int pose=0;
XrResult XRAPI_CALL create(XrSession,const XrHandTrackerCreateInfoEXT* info,XrHandTrackerEXT* out) {
    const auto* from=static_cast<const XrHandTrackingDataSourceInfoEXT*>(info->next);
    for (uint32_t i=0;from && i<from->requestedDataSourceCount;++i)
        if (from->requestedDataSources[i]==XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_WIDE_MOTION_META && !knowsWide) return XR_ERROR_FEATURE_UNSUPPORTED;
    wanted[info->hand==XR_HAND_RIGHT_EXT]=from ? int(from->requestedDataSourceCount) : 0;
    ++trackers;
    *out=reinterpret_cast<XrHandTrackerEXT>(uintptr_t(++made));
    return XR_SUCCESS;
}
XrResult XRAPI_CALL destroy(XrHandTrackerEXT) { --trackers; return XR_SUCCESS; }
XrResult XRAPI_CALL locate(XrHandTrackerEXT hand,const XrHandJointsLocateInfoEXT*,XrHandJointLocationsEXT* out) {
    const bool left=reinterpret_cast<uintptr_t>(hand)&1;  // (made in this order)
    out->isActive=active;
    for (int k=0;k<26;++k) {
        const auto p=poses[pose][k]+Vec3{left ? -.2f : .2f,-.3f,-.4f};
        out->jointLocations[k].pose={{0,0,0,1},{left ? -.4f-p.x : p.x,p.y,p.z}};
        out->jointLocations[k].locationFlags=XR_SPACE_LOCATION_POSITION_VALID_BIT|XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    }
    if (auto* state=static_cast<XrHandTrackingDataSourceStateEXT*>(out->next)) state->isActive=active, state->dataSource=source;
    return XR_SUCCESS;
}
struct Runtime {
    XrSession session{};
    XrSpace local{};
    XrFrameState frame{};
    int frames=0;
    bool immersive=true;
    struct { bool held=false; bool holds(int) const { return held; } } actions;
    template<class T> bool load(T& f,const char* name) {
        const std::string_view n=name;
        f=reinterpret_cast<T>(n=="xrCreateHandTrackerEXT" ? reinterpret_cast<PFN_xrVoidFunction>(create) :
                              n=="xrDestroyHandTrackerEXT" ? reinterpret_cast<PFN_xrVoidFunction>(destroy) : reinterpret_cast<PFN_xrVoidFunction>(locate));
        return true;
    }
};
}

int main() {
    Runtime r;
    const auto start=[&](Tracking& t,bool sources) {
        wideHands=WideHands::Off;
        trackers=made=questions=0;
        t.available=true;
        t.sources=sources;
        t.init(r);
    };
    const auto picture=[&](Tracking& t) {
        Sample s;
        ++r.frames;
        t.sync(r,s);
        return s;
    };
    wideHandsOffered=true;
    {
        // Off, nobody is asked and the trackers give only what the cameras see.
        preferences={};
        Tracking t;
        start(t,true);
        auto s=picture(t);
        CHECK(s.hand[0].valid && s.hand[1].valid && s.hand[1].tip.x>0 && !s.hand[1].wide && wanted[0]==1 && wanted[1]==1 && trackers==2 && !questions);
        // Turned on: the system asks. Until the player answers, and when he says no, everything is as it was.
        preferences.wideHands=true;
        for (int i=0;i<3;++i) s=picture(t);
        CHECK(questions==1 && wideHands==WideHands::Asking && wanted[1]==1 && made==2 && s.hand[1].valid);
        answer(false);
        for (int i=0;i<3;++i) s=picture(t);
        CHECK(questions==1 && wideHands==WideHands::Refused && made==2 && s.hand[1].valid);
        // Off and on again asks again, and an answer that comes after it was turned off counts for nothing.
        preferences.wideHands=false;
        picture(t);
        CHECK(wideHands==WideHands::Off);
        preferences.wideHands=true;
        picture(t);
        CHECK(questions==2 && wideHands==WideHands::Asking);
        preferences.wideHands=false;
        picture(t);
        answer(true);
        picture(t);
        CHECK(wideHands==WideHands::Off && made==2);
        // He agrees.
        preferences.wideHands=true;
        picture(t);
        answer(permitted=true);
        s=picture(t);
        CHECK(questions==3 && wideHands==WideHands::On && wanted[0]==2 && wanted[1]==2 && trackers==2 && made==4 && s.hand[0].valid && !s.hand[0].wide);
        // Out of view a hand has its place and nothing else, whatever its fingers seem to do.
        source=XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_WIDE_MOTION_META;
        for (pose=0;pose<6;++pose) {
            s=picture(t);
            for (const auto& h:s.hand) CHECK(h.wide && h.tracked && !h.valid && !h.press && !h.squeeze && !h.pointing && !h.menu && Dot(h.way,h.way)==0 && length(h.joints[1])>.3f);
        }
        pose=0;
        r.immersive=false;
        s=picture(t);
        CHECK(!s.hand[1].valid && Dot(s.hand[1].way,s.hand[1].way)==0);
        r.immersive=true;
        // (the controller's own place is better)
        r.actions.held=true;
        ++r.frames;
        Sample c;
        c.hand[1].valid=true;
        c.hand[1].grip=fsw::scene::PoseMatrix({},{.1f,.2f,.3f});
        t.sync(r,c);
        CHECK(c.hand[1].valid && !c.hand[1].wide && c.hand[1].grip.Translation().z==.3f && c.hand[0].wide);
        r.actions.held=false;
        // Turned off, the trackers are the old ones.
        preferences.wideHands=false;
        source=XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT;
        s=picture(t);
        CHECK(wideHands==WideHands::Off && wanted[0]==1 && wanted[1]==1 && trackers==2 && made==6 && s.hand[0].valid);
    }
    {
        // Chosen in an earlier run: on from the first picture, without a question. If the headset has taken it back since, it is refused, and nobody is asked
        // before he turns it on himself.
        preferences={};
        preferences.wideHands=true;
        for (bool yes:{true,false}) {
            permitted=yes;
            Tracking t;
            start(t,true);
            for (int i=0;i<3;++i) picture(t);
            CHECK(!questions && wideHands==(yes ? WideHands::On : WideHands::Refused) && wanted[1]==(yes ? 2 : 1) && trackers==2);
            if (yes) continue;
            wideHands=WideHands::Off;  // (the page's row)
            picture(t);
            CHECK(questions==1 && wideHands==WideHands::Asking);
        }
    }
    {
        // A runtime that has the word and not the thing
        knowsWide=false;
        permitted=true;
        preferences={};
        Tracking t;
        start(t,true);
        picture(t);
        preferences.wideHands=true;
        for (int i=0;i<3;++i) {
            const auto s=picture(t);
            CHECK(s.hand[0].valid && s.hand[1].valid && wideHands==WideHands::Refused && wanted[0]==1 && wanted[1]==1 && trackers==2 && made==4);
        }
        knowsWide=true;
    }
    for (bool offered:{false,true}) {
        // One that can't tell the sources apart, one that has nothing of it
        wideHandsOffered=offered;
        preferences={};
        preferences.wideHands=true;
        Tracking t;
        start(t,offered);
        const auto s=picture(t);
        CHECK(s.hand[0].valid && s.hand[1].valid && !questions && wideHands==(offered ? WideHands::On : WideHands::Off) && wanted[1]==(offered ? 2 : 0));
    }
}
