#include "dev_switch.h"
#include "platform/xr_equipment.h"
#include "platform/xr_menu.h"
#include "platform/xr_place.h"
#include "platform/xr_rifle.h"
#include "platform/openxr.h"
#include "platform/frame_pacer.h"
#include "platform/log.h"
#include "platform/xr_report.h"
#include "platform/stand_still.h"
#include "render/display_list.h"
#include "render/stereo.h"
#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
#ifdef __ANDROID__
#include <jni.h>
#define XR_USE_PLATFORM_ANDROID
#endif
#define XR_USE_GRAPHICS_API_VULKAN
#define XR_NO_PROTOTYPES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "platform/xr_actions.h"
#include "platform/xr_pointer.h"
#include "platform/xr_tracking.h"
#include "platform/xr_pace.h"

namespace fsw::xr {
namespace {
using namespace stereo;
constexpr auto stereoType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr XrPosef identity{{0,0,0,1},{}};
#define FUNCTIONS(X) X(DestroyInstance) X(GetSystem) X(GetVulkanGraphicsRequirements2KHR) X(CreateVulkanInstanceKHR) \
 X(GetVulkanGraphicsDevice2KHR) X(CreateVulkanDeviceKHR) X(CreateSession) X(DestroySession) X(CreateReferenceSpace) \
 X(DestroySpace) X(EnumerateSwapchainFormats) X(EnumerateViewConfigurationViews) X(CreateSwapchain) X(DestroySwapchain) \
 X(EnumerateSwapchainImages) X(AcquireSwapchainImage) X(WaitSwapchainImage) X(ReleaseSwapchainImage) X(PollEvent) \
 X(BeginSession) X(EndSession) X(WaitFrame) X(BeginFrame) X(LocateViews) X(EndFrame)
struct Chain {
    XrSwapchain handle{};
    XrExtent2Di extent{};
    std::vector<XrSwapchainImageVulkanKHR> images;
    std::vector<VkImageView> views; // all layers, for images the renderer can draw to
};
struct Runtime {
    void* loader{};
#ifdef __ANDROID__
    jobject activity{};
#endif
    XrInstance instance{};
    XrSystemId system{};
    XrSession session{};
    XrSpace local{};
    XrSpace floor{};
    bool localFloor{};
    XrFrameState frame{XR_TYPE_FRAME_STATE};
    bool asked{}; // `frame` is waited for and not begun yet
    double time{}; // next()
    HeadsetClock clock;
    XrView views[2]{};
    Actions actions;
    Tracking tracking;
    Pace pace;
    bool turning = false;
    Chain chains[2]; // with `layers` only the first, a layer for each eye
    Chain* acquired{};
    VkDevice device{};
    bool layers{};
    int eachEye{}; // pictures that still get a pass for each eye (0: one pass draws both)
    uint64_t unplaced{}; // the list that the observer changed with (dark)
    bool running{}, focused{}, wasFocused{}, calibrated{}, immersive{}, lost{};
    XrTime moves{}; // when the player's new middle counts (0: no change is on its way)
    Vec3 startForward{}, lastOrigin{};
    Ahead ahead;
    Rim rim;
    int observer = -1, frames{}, worlds{};
    double waitedMs{};
    Eye eyes[2]{};
    PFN_xrGetInstanceProcAddr get{};
#define FIELD(name) PFN_xr##name name{};
    FUNCTIONS(FIELD)
#undef FIELD
    template<typename T> bool load(T& fn, const char* name) {
        PFN_xrVoidFunction ptr{};
        if (XR_FAILED(get(instance, name, &ptr)) || !ptr) return false;
        fn = reinterpret_cast<T>(ptr);
        return true;
    }
} r;
// Time blocked in the runtime, for the frame costs (frameClock)
struct Waiting {
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    ~Waiting() { r.waitedMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count(); }
};
bool check(XrResult result, const char* operation) {
    if (XR_SUCCEEDED(result)) return true;
    log::print("OpenXR: %s failed (%d)", operation, int(result));
    return false;
}
bool open() {
#ifdef _WIN32
    r.loader = SDL_LoadObject("openxr_loader.dll");
#elif defined(__ANDROID__)
    r.loader = SDL_LoadObject("libopenxr_loader.so");
#else
    r.loader = SDL_LoadObject("libopenxr_loader.so.1");
#endif
    if (!r.loader) return false;
    r.get = reinterpret_cast<PFN_xrGetInstanceProcAddr>(SDL_LoadFunction(r.loader, "xrGetInstanceProcAddr"));
    PFN_xrCreateInstance create{};
    if (!r.get) return false;
#ifdef __ANDROID__
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    JavaVM* vm = nullptr;
    PFN_xrInitializeLoaderKHR init{};
    if (!env || env->GetJavaVM(&vm)!=JNI_OK || !r.load(init,"xrInitializeLoaderKHR")) return false;
    auto local = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!local) return false;
    r.activity = env->NewGlobalRef(local);
    env->DeleteLocalRef(local);
    XrLoaderInitInfoAndroidKHR loaderInfo{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR,nullptr,vm,r.activity};
    if (!r.activity || !check(init(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loaderInfo)),
                              "Android loader")) return false;
#endif
    if (!r.load(create, "xrCreateInstance")) return false;
    std::vector<const char*> extensions{XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
    PFN_xrEnumerateInstanceExtensionProperties enumerate{};
    std::vector<XrExtensionProperties> offered;
    uint32_t count{};
    if (r.load(enumerate,"xrEnumerateInstanceExtensionProperties") && XR_SUCCEEDED(enumerate(nullptr,0,&count,nullptr))) {
        offered.resize(count,{XR_TYPE_EXTENSION_PROPERTIES});
        if (XR_FAILED(enumerate(nullptr,count,&count,offered.data()))) offered.clear();
    }
    const auto use = [&](const char* name) {
        for (const auto& p:offered) if (!std::strcmp(p.extensionName,name)) { extensions.push_back(name); return true; }
        return false;
    };
    r.tracking.available = !options.controllers && !std::getenv("FSW_VR_CONTROLLERS") && use(XR_EXT_HAND_TRACKING_EXTENSION_NAME);
    r.localFloor = use(XR_EXT_LOCAL_FLOOR_EXTENSION_NAME);
    r.tracking.sources = r.tracking.available && use(XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME);
    r.tracking.aiming = r.tracking.available && use(XR_FB_HAND_TRACKING_AIM_EXTENSION_NAME);
    wideHandsOffered = r.tracking.sources && use(XR_META_HAND_TRACKING_WIDE_MOTION_MODE2_EXTENSION_NAME);
    r.pace.rates = use(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
#ifdef __ANDROID__
    r.pace.levels = use(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
#endif
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
#ifdef __ANDROID__
    extensions.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR,nullptr,vm,r.activity};
    info.next = &androidInfo;
#endif
    std::strcpy(info.applicationInfo.applicationName, "FSWLauncher");
    info.applicationInfo.apiVersion = XR_MAKE_VERSION(1,0,0);
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.enabledExtensionNames = extensions.data();
    auto made = create(&info, &r.instance);
    if (XR_FAILED(made) && wideHandsOffered) {
        // (a runtime may want its player's word for this one already)
        wideHandsOffered = false;
        std::erase_if(extensions, [](const char* name) { return !std::strcmp(name,XR_META_HAND_TRACKING_WIDE_MOTION_MODE2_EXTENSION_NAME); });
        info.enabledExtensionCount = uint32_t(extensions.size());
        info.enabledExtensionNames = extensions.data();
        made = create(&info, &r.instance);
    }
    if (!check(made, "create instance")) return false;
#define LOAD(name) if (!r.load(r.name, "xr" #name)) return false;
    FUNCTIONS(LOAD)
#undef LOAD
    XrSystemGetInfo sys{XR_TYPE_SYSTEM_GET_INFO};
    sys.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrGraphicsRequirementsVulkan2KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    return check(r.GetSystem(r.instance, &sys, &r.system), "headset") &&
           check(r.GetVulkanGraphicsRequirements2KHR(r.instance, r.system, &req), "Vulkan requirements") &&
           req.minApiVersionSupported <= XR_MAKE_VERSION(1,1,0);
}
bool setup(XrGraphicsBindingVulkan2KHR& binding, bool layers) {
    XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO, &binding};
    info.systemId = r.system;
    if (!check(r.CreateSession(r.instance, &info, &r.session), "session")) return false;
    if (!r.actions.init(r)) return false;
    r.tracking.init(r);
    r.pace.init(r);
    XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    ref.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    ref.poseInReferenceSpace = identity;
    if (!check(r.CreateReferenceSpace(r.session, &ref, &r.local), "local space")) return false;
    // Only for the height of the floor (floorHeight)
    for (auto type : {XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT,XR_REFERENCE_SPACE_TYPE_STAGE}) {
        if (type == XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT && !r.localFloor) continue;
        ref.referenceSpaceType = type;
        if (XR_SUCCEEDED(r.CreateReferenceSpace(r.session, &ref, &r.floor))) break;
        r.floor = {};
    }
    uint32_t count{};
    XrViewConfigurationView view[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    if (XR_FAILED(r.EnumerateViewConfigurationViews(r.instance, r.system, stereoType, 2, &count, view)) || count != 2)
        return false;
    if (XR_FAILED(r.EnumerateSwapchainFormats(r.session, 0, &count, nullptr))) return false;
    std::vector<int64_t> formats(count);
    if (XR_FAILED(r.EnumerateSwapchainFormats(r.session, count, &count, formats.data()))) return false;
    XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    ci.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    ci.sampleCount = ci.faceCount = ci.arraySize = ci.mipCount = 1;
    for (VkFormat f : {VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_B8G8R8A8_UNORM,VK_FORMAT_R8G8B8A8_SRGB,VK_FORMAT_B8G8R8A8_SRGB}) {
        VkFormatProperties props;
        vkGetPhysicalDeviceFormatProperties(binding.physicalDevice, f, &props);
        if ((props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) &&
            std::find(formats.begin(), formats.end(), f) != formats.end()) { ci.format = f; break; }
    }
    if (!ci.format) return false;
    r.device = binding.device;
    r.layers = layers && view[0].recommendedImageRectWidth == view[1].recommendedImageRectWidth &&
               view[0].recommendedImageRectHeight == view[1].recommendedImageRectHeight;
    if (r.layers) ci.arraySize = 2;
    // Development captures read a picture back that was drawn into the runtime's image.
    if (fsw::DevSwitch("FSW_DEV_XR_FRAMES") || fsw::DevSwitch("FSW_DEV_XR_CAPTURE") || fsw::DevSwitch("FSW_DEV_HOLD_SHOTS"))
        ci.usageFlags |= XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
    for (int i = 0; i < (r.layers ? 1 : 2); ++i) {
        auto& c = r.chains[i];
        ci.width = view[i].recommendedImageRectWidth;
        ci.height = view[i].recommendedImageRectHeight;
        c.extent = {int32_t(ci.width),int32_t(ci.height)};
        if (!check(r.CreateSwapchain(r.session, &ci, &c.handle), "eye swapchain") ||
            XR_FAILED(r.EnumerateSwapchainImages(c.handle, 0, &count, nullptr)) || !count) return false;
        c.images.assign(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        if (XR_FAILED(r.EnumerateSwapchainImages(c.handle, count, &count,
                          reinterpret_cast<XrSwapchainImageBaseHeader*>(c.images.data())))) return false;
        if (!r.layers || ci.format != VK_FORMAT_R8G8B8A8_UNORM) continue;
        for (const auto& image : c.images) {
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image = image.image;
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
            vi.format = VK_FORMAT_R8G8B8A8_UNORM;
            vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 2};
            VkImageView out{};
            if (vkCreateImageView(r.device, &vi, nullptr, &out) != VK_SUCCESS) return false;
            c.views.push_back(out);
        }
    }
    log::print("OpenXR: stereo %ux%u format %d%s", ci.width, ci.height, int(ci.format), r.layers ? ", one image for both eyes" : "");
    return true;
}

Vec3 position(const XrPosef& p) { return {p.position.x,p.position.y,p.position.z}; }
Mat4 matrix(const XrPosef& p) {
    const auto q = p.orientation;
    return scene::PoseMatrix({q.x,q.y,q.z,q.w}, position(p));
}
// The player's floor in LOCAL, where the runtime knows it
std::optional<float> floorHeight() {
    if (const char* at = fsw::DevSwitch("FSW_DEV_XR_FLOOR")) {  // development: metres, or "none"
        if (!std::strcmp(at,"none")) return {};
        return std::strtof(at,nullptr);
    }
    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
    if (!r.floor || XR_FAILED(r.actions.LocateSpace(r.floor,r.local,r.frame.predictedDisplayTime,&loc)) ||
        !(loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) return {};
    return loc.pose.position.y;
}
void locate() {
    // Repeatable capture with the runtime FOV and IPD. Samples: frame,yaw-degrees,x,y,z[,pitch-degrees] separated by ';'.
    // "sway" among them: the head is never quite still, as a real one.
    // "glide": evenly from each sample to the next one, not at once.
    // "quick": the head looks round and leans as fast as a head can, all the time; "quick+N": N frames ahead of that,
    // "quick=N": still, where it is in frame N. With " low" behind it the head is a metre lower, with " high" six metres higher.
    if (const char* path = fsw::DevSwitch("FSW_DEV_XR_HEAD"); path || performer::actor) {
        if (!path) path = "";
        const auto ipd = position(r.views[1].pose) - position(r.views[0].pose);
        const float half = std::round(.5e5f * std::sqrt(Dot(ipd,ipd))) * 1e-5f;  // (its last digits differ from frame to frame)
        Vec3 p{};
        float angle = 0, pitch = 0, lean = 0;
        int from = 0;
        const bool glide = std::strstr(path,"glide") != nullptr;
        for (auto* row = path; row;) {
            int at;
            float yaw;
            Vec3 delta;
            float tilt=0;
            if (std::sscanf(row, "%d,%f,%f,%f,%f,%f", &at,&yaw,&delta.x,&delta.y,&delta.z,&tilt) >= 5) {
                const float way = r.frames >= at ? 1 : glide && r.frames > from ? float(r.frames-from)/float(at-from) : 0;
                pitch += (tilt*.01745329252f-pitch)*way;
                p = p + (delta-p)*way;
                angle += (yaw*.01745329252f-angle)*way;
                if (r.frames >= at) from = at;
                else if (glide) break;
            }
            auto* next = std::strchr(row,';');
            row = next ? next + 1 : nullptr;
        }
        if (std::strstr(path,"sway")) {
            const float t = float(r.frames) / 90;
            angle += .012f*std::sin(.9f*t) + .0004f*std::sin(53*t);
            pitch += .008f*std::sin(1.3f*t+1) + .0004f*std::sin(47*t);
            p = p + Vec3{.008f*std::sin(.8f*t),.003f*std::sin(1.7f*t),.006f*std::sin(1.1f*t+2)};
        }
        if (!std::strncmp(path,"quick",5)) {
            const float t = float((path[5] == '=' ? 0 : r.frames) + (path[5] ? std::atoi(path + 6) : 0)) / 90;
            angle = 1.4f * std::sin(5.1f*t) + .35f*t;  // up to 430 degrees a second
            pitch = .35f * std::sin(3.7f*t);
            lean = .5f * std::sin(2.3f*t);
            p = {.45f*std::sin(4.3f*t),-.25f+.25f*std::sin(2.9f*t),.35f*std::sin(3.3f*t)};
            p.y += std::strstr(path,"low") ? -1.f : std::strstr(path,"high") ? 6.f : 0.f;
        }
        if (auto* a = performer::actor) {
            a->update(double(r.frame.predictedDisplayTime)*1e-9);
            angle = -a->look().first, pitch = a->look().second, lean = 0, p = a->eyes;
        }
        for (int i = 0; i < 2; ++i) {
            const float offset = i ? half : -half;
            const float sy=std::sin(angle*.5f), cy=std::cos(angle*.5f), sx=std::sin(pitch*.5f), cx=std::cos(pitch*.5f);
            const float sz=std::sin(lean*.5f), cz=std::cos(lean*.5f);
            const XrQuaternionf q{cy*sx*cz+sy*cx*sz,sy*cx*cz-cy*sx*sz,cy*cx*sz-sy*sx*cz,cy*cx*cz+sy*sx*sz};
            const Vec3 right{1-2*(q.y*q.y+q.z*q.z),2*(q.x*q.y+q.w*q.z),2*(q.x*q.z-q.w*q.y)};
            auto& pose = r.views[i].pose;
            pose = {q,{p.x + offset*right.x,p.y + offset*right.y,p.z + offset*right.z}};
            // (a runtime works out each eye's turn by itself, so the last digits differ: here five degrees out and back)
            if (i) for (float s : {.0436194f,-.0436194f}) {
                const auto q = pose.orientation;
                constexpr float c = .9990482f;
                pose.orientation = {q.x*c-q.z*s,q.y*c+q.w*s,q.z*c+q.x*s,q.w*c-q.y*s};
            }
        }
    }
    const auto head = (position(r.views[0].pose) + position(r.views[1].pose)) * .5f;
    if (!r.calibrated) {
        const auto floor = floorHeight();
        place.measure(head,floor);
        const char* path = fsw::DevSwitch("FSW_DEV_XR_HEAD");
        if (path && !std::strncmp(path,"quick",5)) place.centre = {0,-.25f,0};  // (the middle of its ways, whenever it starts)
        log::print("OpenXR: the eyes are %.2f m above the floor%s",place.eyes(),
                   place.floorKnown ? "" : floor ? " (it lies where no floor can be, taken as standing)" : " (no floor known, taken as standing)");
        r.calibrated = true;
        r.observer = -1;
        screen.open = false;
        r.ahead.lost();
    }
    auto hmd = matrix(r.views[0].pose);
    hmd.m[3][0]=head.x; hmd.m[3][1]=head.y; hmd.m[3][2]=head.z;
    if (!r.immersive) screen.update(hmd,resting,float(r.frame.predictedDisplayPeriod*1e-9));
    r.actions.sync(r,hmd);
    r.actions.feel(r);
    if (r.actions.sample.focused) r.tracking.sync(r,r.actions.sample);
    if (auto& s = r.actions.sample; s.focused && r.immersive) {
        auto& t = r.tracking;
        static double before;
        bool holds[2];
        for (int i=0;i<2;++i) {
            const bool touched = (gpsOpen && gpsHand==i) || (!i && t.watch);
            holds[i] = touched || radioHand==i || (!i && binoculars.held) || rifleControl.raised;
            t.memory[i].update(s.hand[i],i,s.head,s.time,holds[i],touched);
        }
        s.watch = t.watch;
        rifleControl.picture(s);
        if (auto& text = rifleControl.tried.text; *text) {
            static double told = -9;
            if (s.time-told > 1 || text[0]=='u') log::print("rifle: %s",text), told = s.time;
            *text = 0;
        }
        s.busy = handsBusy(s,xr::seated(),binoculars.held || binoculars.taking() || radioHand==0 || (gpsOpen && gpsHand==0) || rifleControl.ready>.4f);
        panelHold.update(s,t.watch,std::clamp(float(s.time-before),0.f,.1f));
        t.watch = wristVisible(s);
        heldReport.picture(s,holds,std::clamp(float(s.time-before),0.f,.1f));
        before = s.time;
    } else {
        r.tracking.memory[0] = r.tracking.memory[1] = HandMemory();
        r.tracking.watch = false;
        panelHold = {};
    }
    if (fsw::DevSwitch("FSW_DEV_XR_LOG")) {
        static int last = -1;
        const auto& h = r.actions.sample.hand;
        const int state = h[0].valid + 2*h[0].tracked + 4*h[1].valid + 8*h[1].tracked;
        if (state != last) {
            const auto a = h[0].grip.Translation(), b = h[1].grip.Translation();
            log::print("OpenXR hands %d: left valid %d tracked %d %.2f %.2f %.2f, right valid %d tracked %d %.2f %.2f %.2f, head %.2f %.2f %.2f",
                       r.frames,h[0].valid,h[0].tracked,a.x,a.y,a.z,h[1].valid,h[1].tracked,b.x,b.y,b.z,head.x,head.y,head.z);
        }
        last = state;
    }
    fsw::stereo::pointing = {};
    if (!r.immersive) { displaySample = {}; r.observer = -1; return; }
    bool cut = r.observer != anchor.observer;
    if (cut) {
        r.unplaced = anchor.serial;
        r.observer = anchor.observer;
        r.startForward = chase ? anchor.forward : r.ahead.enter(hmd,anchor.observer,anchor.feet,anchor.forward,screen.open);
        screen.open = false;
        // (it goes by way of black: what he has walked about his room before is over)
        if (const char* path = fsw::DevSwitch("FSW_DEV_XR_HEAD"); !path || std::strncmp(path,"quick",5)) place.recentre(head);
        log::print("OpenXR: observer %d at %.2f %.2f %.2f from picture %d", r.observer,
                   anchor.origin.x, anchor.origin.y, anchor.origin.z, r.frames);
    }
    const float period = float(r.frame.predictedDisplayPeriod*1e-9);
    // The place between the last two ticks, as everything else in the picture
    const auto origin = anchor.eyes(place.eyes(),between);
    const auto delta = origin - r.lastOrigin;
    const float way = cut ? 0 : std::sqrt(delta.x*delta.x+delta.z*delta.z);
    if (cut) r.rim = {};
    const float travel = r.rim.update(period>0 ? way/period : 0,period);
    r.lastOrigin = place.origin = origin;
    if (!chase) {
        place.look(head,period);
        place.travel(head,way);
    }
    const float turn = gpsOpen ? 0 : r.actions.sample.sticks[2];
    if (std::abs(turn) < .35f) r.turning = false;
    const bool smooth = smoothTurn();
    if (std::abs(turn) > (smooth ? .2f : .75f) && (smooth || !r.turning)) {
        const float angle = smooth ? turn * float(r.frame.predictedDisplayPeriod * 1e-9) * 1.57f :
                                    std::copysign(.52359878f,turn);
        auto f = r.startForward;
        r.startForward = {f.x*std::cos(angle)-f.z*std::sin(angle),0,f.z*std::cos(angle)+f.x*std::sin(angle)};
        r.turning = true;
    }
    if (!chase) r.ahead.keep(hmd,anchor.feet,anchor.forward,r.startForward);
    const auto apart = position(r.views[1].pose) - position(r.views[0].pose);
    const auto ref = basis(r.startForward, origin);
    r.actions.sample.reference = Mul(scene::PoseMatrix({},place.centre * -1),ref);
    for (int i = 0; i < 2; ++i) {
        const auto& v = r.views[i];
        auto pose = matrix(v.pose);
        pose.m[3][0] -= place.centre.x;
        pose.m[3][1] -= place.centre.y;
        pose.m[3][2] -= place.centre.z;
        const auto f = v.fov;
        // The main camera owns the L1 ramp. Preserve the runtime's
        // asymmetric optical centres while changing the angular scale.
        float zoom=std::max(1.f,magnification);
        // (the view's z axis points forward, the pose's backward)
        const Vec3 move = i ? Vec3{-Dot(apart,pose.Row(0)), -Dot(apart,pose.Row(1)), Dot(apart,pose.Row(2))} : Vec3{};
        r.eyes[i] = {eyeView(pose, ref), std::tan(f.angleLeft)/zoom, std::tan(f.angleRight)/zoom,
                     std::tan(f.angleUp)/zoom, std::tan(f.angleDown)/zoom, travel, move};
    }
    // From one way to the other every attachment is made anew, for which the GPU has to stand still: never to and fro.
    const double angle = angleBetween(r.views[0].pose.orientation, r.views[1].pose.orientation);
    const float ahead = std::abs(r.eyes[1].move.z);
    if (angle < kSameWay && ahead < 1e-3f) {
        r.eachEye = std::max(0, r.eachEye - 1);
    } else {
        if (!r.eachEye) log::print("OpenXR: the eyes look %.6f rad apart, one %.4f m ahead: a pass for each", angle, ahead);
        r.eachEye = 90;
    }
    // A stable reading direction inside the dead band. Ease towards large turns.
    auto forward = yawFrame(hmd).Row(2);
    auto last = readingPanel.Row(2);
    if (!cut && Dot(last,forward)>.1f) {
        float weight = Dot(last,forward)>.96f ? 0.f : 1-std::exp(-float(r.frame.predictedDisplayPeriod*1e-9)*6);
        forward = Normalize(last*(1-weight)+forward*weight);
    }
    readingPanel = basis(forward*-1,head-forward*1.65f);
    displaySample = r.actions.sample;
    Vec3 finger, pointing;
    fsw::stereo::pointing = HandRay::aim(displaySample,1,finger,pointing) ? TransformVector(pointing,displaySample.reference) : Vec3{};
    ++r.worlds;
    // (development: where each picture's eyes stand, for a look at how evenly the player travels)
    if (static const char* file = fsw::DevSwitch("FSW_DEV_XR_EYE"); file) {
        static std::FILE* out = std::fopen(file,"w");
        const auto at = TransformPoint(head,r.actions.sample.reference);
        if (out) std::fprintf(out,"%d %.6f %d %.5f %.5f %.5f\n",r.frames,double(r.frame.predictedDisplayTime)*1e-9,r.observer,at.x,at.y,at.z);
    }
}
} // namespace

bool start() {
    if (open()) return true;
    log::print("OpenXR unavailable, continuing flat");
    stop();
    return false;
}
VkResult instance(const VkInstanceCreateInfo& ci, VkInstance* out) {
    if (!r.instance) return vkCreateInstance(&ci, nullptr, out);
    XrVulkanInstanceCreateInfoKHR info{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR,nullptr,r.system,0,vkGetInstanceProcAddr,&ci};
    VkResult result{};
    return check(r.CreateVulkanInstanceKHR(r.instance,&info,out,&result),"Vulkan instance") ? result : VK_ERROR_INITIALIZATION_FAILED;
}
VkPhysicalDevice physical(VkInstance vk) {
    if (!r.instance) return {};
    XrVulkanGraphicsDeviceGetInfoKHR info{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR,nullptr,r.system,vk};
    VkPhysicalDevice gpu{};
    if (!check(r.GetVulkanGraphicsDevice2KHR(r.instance,&info,&gpu),"Vulkan adapter")) stop();
    return gpu;
}
VkResult device(VkPhysicalDevice gpu, const VkDeviceCreateInfo& ci, VkDevice* out) {
    if (!r.instance) return vkCreateDevice(gpu,&ci,nullptr,out);
    XrVulkanDeviceCreateInfoKHR info{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR,nullptr,r.system,0,vkGetInstanceProcAddr,gpu,&ci};
    VkResult result{};
    return check(r.CreateVulkanDeviceKHR(r.instance,&info,out,&result),"Vulkan device") ? result : VK_ERROR_INITIALIZATION_FAILED;
}
void bind(VkInstance vk, VkPhysicalDevice gpu, VkDevice dev, uint32_t family, bool layers) {
    if (!r.instance) return;
    XrGraphicsBindingVulkan2KHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR,nullptr,vk,gpu,dev,family,0};
    if (!setup(binding, layers)) { stop(); return; }
    enabled = true;
    chase = options.chase || std::getenv("FSW_VR_CHASE") != nullptr;
}
// The mirror never determines eye size. Use the larger recommendation if a
// runtime has asymmetric render targets, then blit to each exact chain extent.
void targetSize(int& width, int& height) {
    // (with layers the second chain is empty)
    width=std::max(r.chains[0].extent.width,r.chains[1].extent.width);
    height=std::max(r.chains[0].extent.height,r.chains[1].extent.height);
}
void stop() {
    if (r.session) log::print("OpenXR: %d frames, %d immersive", r.frames, r.worlds);
    for (auto& c : r.chains) {
        for (auto view : c.views) vkDestroyImageView(r.device, view, nullptr);
        if (c.handle) r.DestroySwapchain(c.handle);
    }
    for (auto tracker:r.tracking.tracker) if (tracker) r.tracking.destroy(tracker);
    for (auto space : r.actions.spaces) if (space) r.DestroySpace(space);
    if (r.actions.set) r.actions.DestroyActionSet(r.actions.set);
    if (r.floor) r.DestroySpace(r.floor);
    if (r.local) r.DestroySpace(r.local);
    if (r.session) r.DestroySession(r.session);
    if (r.instance && r.DestroyInstance) r.DestroyInstance(r.instance);
    if (r.loader) SDL_UnloadObject(r.loader);
#ifdef __ANDROID__
    if (r.activity) {
        if (auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())) env->DeleteGlobalRef(r.activity);
    }
#endif
    r = Runtime();
    enabled = false;
    current = nullptr;
    displaySample = {};
    currentTeam = 0;
    indexButtons=gpsOpen=charlie=false;
    scopeHand=-1;
    receiver={};
    binoculars={};
    worn={};
    magnification=1;
    radioHand = -1;
    anchor = {};
}

static bool standing = false;
void stand(bool on) { standing = on; }
int frames() { return r.frames; }
double next() {
    if (r.asked) return r.time;
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (r.PollEvent(r.instance, &event) == XR_SUCCESS) {
        if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            const auto state = reinterpret_cast<const XrEventDataSessionStateChanged&>(event).state;
            log::print("OpenXR: session state %d", int(state));
            r.focused = state == XR_SESSION_STATE_FOCUSED;
            if (state == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo info{XR_TYPE_SESSION_BEGIN_INFO,nullptr,stereoType};
                r.running = check(r.BeginSession(r.session,&info), "begin session");
                r.calibrated = false;
            } else if (state == XR_SESSION_STATE_STOPPING && r.running) {
                r.EndSession(r.session);
                r.running = false;
            } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) r.lost = true;
        } else if (event.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED) r.actions.profile(r);
        else if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            // (never more than a second away, whatever the runtime says)
            const XrTime at = reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event).changeTime;
            r.moves = std::clamp<XrTime>(at,1,r.frame.predictedDisplayTime+1000000000);
        }
        else if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) r.lost = true;
        else if (event.type == XR_TYPE_EVENT_DATA_PERF_SETTINGS_EXT)
            r.pace.notice(reinterpret_cast<const XrEventDataPerfSettingsEXT&>(event));
        else if (event.type == XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB) {
            const auto& e = reinterpret_cast<const XrEventDataDisplayRefreshRateChangedFB&>(event);
            r.pace.changed(e.fromDisplayRefreshRate,e.toDisplayRefreshRate);
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
    if (r.lost) { enabled = false; return 0; }
    if (!r.running) return 0;
    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    {
        const standstill::Place place(nullptr);  // (the display's next period: a wait that is meant)
        if (XR_FAILED(r.WaitFrame(r.session,&wait,&r.frame))) return 0;
    }
    // (runs that are compared: what follows the head by time does so in even steps too)
    if (static const char* rate = fsw::DevSwitch("FSW_DEV_XR_RATE"); rate && std::atoi(rate) > 0) r.frame.predictedDisplayPeriod = 1000000000 / std::atoi(rate);
    r.pace.frame(r.frame);
    r.asked = true;
    r.time = r.clock.frame(double(r.frame.predictedDisplayTime) * 1e-9,
                           std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
    return r.time;
}
double refresh() { return double(r.frame.predictedDisplayPeriod) * 1e-9; }
int heat() {
    const int worst = std::max(r.pace.heat[0],r.pace.heat[1]);
    return worst >= XR_PERF_SETTINGS_NOTIF_LEVEL_IMPAIRED_EXT ? 2 : worst >= XR_PERF_SETTINGS_NOTIF_LEVEL_WARNING_EXT;
}
bool left() { return enabled && r.wasFocused && !r.focused; }
int begin() {
    if (!standing) r.actions.sample = {};
    double time;
    { Waiting timer; time = next(); }
    standstill::at("the runtime: begin a picture");
    if (!time) return 0;
    r.asked = false;
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    if (XR_FAILED(r.BeginFrame(r.session,&bi))) return 0;
    ++r.frames;
    if (const char* row = fsw::DevSwitch("FSW_DEV_XR_LEFT")) {  // development: FIRST,LAST picture without the player
        int first, last;
        if (std::sscanf(row,"%d,%d",&first,&last) == 2) r.focused = r.frames < first || r.frames > last;
    }
    r.wasFocused |= r.focused;
    // The middle is measured in the first picture that is shown after the change. Before it the head's place is still the old middle's.
    if (r.moves && r.frame.predictedDisplayTime >= r.moves) r.calibrated = false, r.moves = 0;
    if (standing && r.immersive && r.frame.shouldRender) return 2;
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO,nullptr,stereoType,r.frame.predictedDisplayTime,r.local};
    XrViewState state{XR_TYPE_VIEW_STATE};
    uint32_t count{};
    for (auto& v : r.views) v = {XR_TYPE_VIEW};
    constexpr auto valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    if (!r.frame.shouldRender || XR_FAILED(r.LocateViews(r.session,&li,&state,2,&count,r.views)) ||
        count != 2 || (state.viewStateFlags & valid) != valid) { end(false); return 0; }
    static const bool told = fsw::DevSwitch("FSW_DEV_XR_LOG") != nullptr;
    if (const auto& at = r.views[0].pose; told && r.frames % 144 == 0)
        log::print("OpenXR: head at %.3f %.3f %.3f, turned %.3f %.3f %.3f %.3f",at.position.x,at.position.y,at.position.z,
                   at.orientation.x,at.orientation.y,at.orientation.z,at.orientation.w);
    const bool world = anchor.scene && anchor.serial == render::GetDisplay().shownSerial();
    if (world != r.immersive && fsw::DevSwitch("FSW_DEV_XR_LOG"))
        log::print("OpenXR: picture %d: %s", r.frames, world ? "the world" : "the theatre screen");
    r.immersive = world;
    r.pace.work(r,!resting,!resting || r.immersive);
    r.pace.rate(r,preferences.refresh);
    locate();
    return r.immersive ? 2 : 1;
}
static EyeImage acquire(Chain& c) {
    XrSwapchainImageAcquireInfo info{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO,nullptr,XR_INFINITE_DURATION};
    uint32_t index{};
    const standstill::Place place("the runtime: an image to draw in");
    if (XR_FAILED(r.AcquireSwapchainImage(c.handle,&info,&index))) return {};
    XrResult waited;
    { Waiting timer; waited = r.WaitSwapchainImage(c.handle,&wait); }
    if (XR_FAILED(waited)) { r.lost = true; return {}; }
    r.acquired = &c;
    return {c.images[index].image, index < c.views.size() ? c.views[index] : VkImageView{}, c.extent.width, c.extent.height, 0};
}
EyeImage acquire(int i) {
    // With layers the second eye goes on in the image that the first one acquired.
    static EyeImage shared;
    EyeImage out;
    if (r.layers && i) out = shared;
    else if (out = acquire(r.chains[r.layers ? 0 : i]); !out.image) return out;
    shared = out;
    out.view = {};
    out.layer = r.layers && i;
    current = r.immersive ? &r.eyes[i] : nullptr;
    return out;
}
// From the theatre screen into the world, and from one man to another, by way of black: the first list there still has the
// hands and the tags for where the head was before, or none. The next tick's is right.
bool dark() { return r.immersive && r.unplaced == anchor.serial; }
bool together() { return r.layers && r.immersive && !r.eachEye; }
EyeImage acquireBoth() {
    const auto out = acquire(r.chains[0]);
    if (out.image) current = &r.eyes[0], second = &r.eyes[1];
    return out;
}
void release(bool last) {
    current = second = nullptr;
    if (r.layers && !last) return;
    const standstill::Place place("the runtime: release the image");
    XrSwapchainImageReleaseInfo info{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    if (!check(r.ReleaseSwapchainImage(r.acquired->handle,&info),"release image")) r.lost = true;
    r.acquired = nullptr;
}
void end(bool rendered, int width, int height) {
    XrCompositionLayerProjectionView views[2]{};
    for (int i = 0; i < 2; ++i) {
        auto& c = r.chains[r.layers ? 0 : i];
        const auto extent = width && height ? XrExtent2Di{width,height} : c.extent;
        views[i] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW,nullptr,r.views[i].pose,r.views[i].fov,
                    {c.handle,{{0,0},extent},uint32_t(r.layers ? i : 0)}};
    }
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION,nullptr,0,r.local,2,views};
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD,nullptr,0,r.local,XR_EYE_VISIBILITY_BOTH,
                                views[0].subImage,identity,{menuWidth*menuShown,menuHeight*menuShown}};
    // Theatre content is drawn in the centred 4:3 rectangle. Exclude any
    // letterboxing when mapping it to the 4:3 quad.
    auto& rect=quad.subImage.imageRect;
    auto& area=rect.extent;
    const auto wide=std::min(area.width,area.height*4/3);
    const auto high=std::min(area.height,area.width*3/4);
    rect.offset={(area.width-wide)/2,(area.height-high)/2};
    area={wide,high};
    const auto turn = scene::QuatFromMatrix(screen.place);
    const auto middle = screen.place.Translation();
    quad.pose = {{turn.x,turn.y,turn.z,turn.w},{middle.x,middle.y,middle.z}};
    auto layer = r.immersive ? reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection)
                             : reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO,nullptr,r.frame.predictedDisplayTime,XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
                        rendered ? 1u : 0u,&layer};
    standstill::at("the runtime: end the picture");
    if (!check(r.EndFrame(r.session,&info),"end frame")) r.lost = true;
    standstill::at("between pictures");
}
FrameClock frameClock() {
    FrameClock clock{r.frame.predictedDisplayTime, r.frame.predictedDisplayPeriod, r.waitedMs};
    r.waitedMs = 0;
    return clock;
}
// Absolute presentation frames, matching the scripted joint and controller inputs.
int captureFrame() {
    if (dark()) return 0;  // (nobody sees it)
    for (auto row=fsw::DevSwitch("FSW_DEV_XR_FRAMES"); row && *row;) {
        char* end=nullptr;
        long frame=std::strtol(row,&end,10);
        if (end==row) break;
        if (frame==r.frames) return r.frames;
        if (*end!=',') break;
        row=end+1;
    }
    return 0;
}
bool capture() {
    const auto* at = fsw::DevSwitch("FSW_DEV_XR_CAPTURE");
    return at && r.immersive && r.worlds == std::atoi(at);
}
const Sample& sample() { return r.actions.sample; }
void report(bool menus) {
    if (!enabled) return;
    constexpr const char* names[]{"no profile","touch","index","simple","other profile"};
    handReport(sample(),{names[int(r.actions.side[0])],names[int(r.actions.side[1])]},menus);
}
void apply(PadState& pad, int mode, float dt) {
    if (!enabled) return;
    auto before = pad.buttons;
    auto s = sample();
    const bool seated=xr::seated();
    const bool wasHeld=binoculars.held;
    binoculars.update(s,(mode==1 || mode==2) && !rifleControl.raised && displaySample.focused && !stereo::chase,seated,dt);
    if (binoculars.held) {
        s.hand[0]={}; // Grip belongs to the optics, not a watch or body command.
        if (binoculars.viewing) s.buttons|=kL1;
    }
    heldReport.event("binoculars",binoculars.event);
    if (wasHeld!=binoculars.held && fsw::DevSwitch("FSW_DEV_XR_LOG"))
        log::print("OpenXR binoculars %d held %d",r.frames,binoculars.held);
    static PauseSign pause;
    if (pause(sample(),mode,wasHeld || binoculars.held || radioHand>=0 || rifleControl.raised)) pad.buttons|=kStart;
    if (receiver.update(s,mode==3)) s.hand[1-gpsHand]={};
    if (!mode && handMenu) {
        r.actions.controls={};
        calling=0;
        scopeHand=-1;
        gpsOpen=oneMan=false;
        return;
    }
    if (!mode) s.buttons &= ~menuRay.taken;  // (fingers on the menus' screen)
    s.buttons &= ~rifleControl.consumed;
    if (rifleControl.raised) s.hand[0]=s.hand[1]={};
    scopeHand=binoculars.mask ? 0 : -1;
    gpsOpen=mode==3;
    r.actions.controls.update(s,pad,mode,seated,dt);
    heldReport.event("GPS",r.actions.controls.gps);
    heldReport.event("handset",r.actions.controls.radio);
    if (const auto& c=r.actions.controls; c.missed) {
        static double told=-9;
        if (s.time-told>1) log::print("wrist: a finger came to %.0f mm before %s and pressed nothing",1000*c.short_,c.missed);
        if (s.time-told>1) told=s.time;
    }
    if (static const bool on = fsw::DevSwitch("FSW_DEV_XR_LOG"); on && mode && mode!=3 && wristVisible(s) && s.hand[1].there()) {
        const auto& f = r.actions.controls.finger;
        Mat4 inv;
        if (Inverse(wristFrame(s),&inv))
            if (const auto p = TransformPoint(s.hand[1].tip,inv); std::abs(p.x)<.12f && std::abs(p.y)<.13f && std::abs(p.z)<.06f)
                log::print("OpenXR key %d tip %.0f %.0f %.0f mm%s%s, still %.2f, blind %.2f, front %.2f, near %d aimed %d pressed %d, left unseen %.2f, held %.2f",
                           r.frames,1000*p.x,1000*p.y,1000*p.z,s.hand[1].valid ? "" : " lost",s.hand[1].guessed ? " guessed" : "",f.calm,f.blind,f.front,wristNear,
                           f.aimed,f.pressed,s.hand[0].unseen,panelHold.share);
    }
    handled.tick(binoculars.event || r.actions.controls.gps || r.actions.controls.radio,dt);
    if (fsw::DevSwitch("FSW_DEV_XR_LOG") && mode && r.frames%90==0) {
        const auto a=Binoculars::belt(s,seated), b=pocket(s,seated);
        log::print("OpenXR belt %d binoculars %.3f %.3f %.3f GPS %.3f %.3f %.3f",r.frames,a.x,a.y,a.z,b.x,b.y,b.z);
    }
    // (this runs once a tick, which may never meet a certain picture)
    static int told=0;
    if (fsw::DevSwitch("FSW_DEV_XR_LOG") && r.frames>=told+30 && wristVisible(s)) {
        told=r.frames;
        const auto face=wristFrame(s);
        const auto eyes=s.head.Translation()-face.Translation();
        log::print("OpenXR wrist %d %.3f m from the eyes, turned to them %.2f, up %.2f",r.frames,std::sqrt(Dot(eyes,eyes)),
                   Dot(Normalize(eyes),face.Row(2)),Dot(Normalize(eyes),face.Row(1)));
        for (int i=0;i<int(std::size(tiles));++i) {
            if (!offered(i)) continue;
            const auto t=tile(i);
            auto v=TransformPoint({t.x,t.y,0},wristFrame(s));
            log::print("OpenXR wrist %d team %d %s %.4f %.4f %.4f",r.frames,currentTeam,t.label,v.x,v.y,v.z);
        }
    }
    if (fsw::DevSwitch("FSW_DEV_XR_LOG") && r.frames%10==0 && (pad.rx!=128 || pad.ry!=128 || s.hand[1].pointing))
        log::print("OpenXR aim %d look %d %d ray %d",r.frames,int(pad.rx),int(pad.ry),s.hand[1].pointing);
    if (fsw::DevSwitch("FSW_DEV_XR_LOG") && before != pad.buttons)
        log::print("OpenXR input: frame %d pad %04x",r.frames,unsigned(pad.buttons));
}

} // namespace fsw::xr
