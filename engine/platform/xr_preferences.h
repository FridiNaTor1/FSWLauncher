#pragma once
#include "platform/settings_ini.h"
#include "platform/xr_input.h"
#include <atomic>
#include <charconv>
#include <cstdlib>
#include <vector>

namespace fsw::xr {
// These preferences belong to the local device, outside profile saves and replay data.
struct Preferences {
    bool quickOrders = false; // the pinch that marks a place sends the team there as well
    bool leftRifle = false;   // his own rifle at the left shoulder
    bool ownFire = true, manualReload = true, pinnedWarning = true;
    bool pinnedVeil = false;  // the whole view goes orange for one who never was down behind his cover, too
    // A headset that computes for itself: smaller eyes while its GPU does not keep up (eye_scale.h). Off until somebody
    // has judged it on a headset.
    bool dynamicEyes = false;
    int refresh = 0;  // Hz that the display is asked for, 0: the headset's own choice
    bool seated = false;      // the hip and the belt are nearer to the eyes
    bool smoothTurn = false;  // the right stick turns evenly, not by thirty degrees at a time
    bool wideHands = false;   // hands that the cameras can't see (WideHands)
    bool knowsRifle = false, knowsReload = false;  // he has had his own rifle up, and has changed its magazine by hand

    void load(const ini::Document& doc) {
        *this = {};
        auto enabled = [&](const char* name, bool otherwise = true) {
            const auto* value = doc.find("vr", name);
            return value ? *value!="0" && *value!="false" && *value!="off" : otherwise;
        };
        ownFire = enabled("own_fire");
        pinnedWarning = enabled("pinned_warning");
        pinnedVeil = enabled("pinned_veil",pinnedVeil);
        manualReload = enabled("manual_reload");
        dynamicEyes = enabled("dynamic_eyes",dynamicEyes);
        seated = enabled("seated",seated);
        smoothTurn = enabled("smooth_turn",smoothTurn);
        wideHands = enabled("wide_hands",wideHands);
        quickOrders = enabled("quick_orders",quickOrders);
        leftRifle = enabled("left_rifle",leftRifle);
        knowsRifle = enabled("knows_rifle",knowsRifle);
        knowsReload = enabled("knows_reload",knowsReload);
        auto number = [&](const char* name, int& value, int low, int high) {
            auto* s = doc.find("vr", name);
            if (!s) return;
            int n;
            auto end = s->data()+s->size();
            auto result = std::from_chars(s->data(),end,n);
            if (result.ec==std::errc{} && result.ptr==end) value=std::clamp(n,low,high);
        };
        number("refresh_rate",refresh,0,240);
    }
    void save(ini::Document& doc) const {
        doc.set("vr","own_fire",ownFire ? "1" : "0");
        doc.set("vr","manual_reload",manualReload ? "1" : "0");
        doc.set("vr","pinned_warning",pinnedWarning ? "1" : "0");
        // (what has never been chosen stays out)
        for (const auto& [name,on] : {std::pair{"dynamic_eyes",dynamicEyes},{"seated",seated},{"smooth_turn",smoothTurn},{"pinned_veil",pinnedVeil},
                                      {"wide_hands",wideHands},{"quick_orders",quickOrders},{"left_rifle",leftRifle},
                                      {"knows_rifle",knowsRifle},{"knows_reload",knowsReload}})
            if (on || doc.find("vr",name)) doc.set("vr",name,on ? "1" : "0");
        doc.set("vr","refresh_rate",std::to_string(refresh));
    }
};
inline Preferences preferences;
// The launcher chooses them too, for one run (Options)
inline bool seated() { return preferences.seated || options.seated || std::getenv("FSW_VR_SEATED") != nullptr; }
inline bool smoothTurn() { return preferences.smoothTurn || options.smooth || std::getenv("FSW_VR_SMOOTH") != nullptr; }
inline std::vector<int> refreshRates;  // in Hz, what the headset's display can be asked for
inline bool dynamicEyesOffered = false;  // the GPU is one that draws them smaller when it does not keep up
// Hands that the cameras can't see, from the runtime's own guess of the body (xr_tracking.h): what has become of Preferences::wideHands. Turned on, the
// system may ask the player, and he may say no.
enum class WideHands { Off, Asking, On, Refused };
inline std::atomic<WideHands> wideHands = WideHands::Off;
inline bool wideHandsOffered = false;
}
