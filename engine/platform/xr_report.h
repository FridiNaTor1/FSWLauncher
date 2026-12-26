#pragma once
#include "platform/log.h"
#include "platform/xr_input.h"
#include <string>

namespace fsw::xr {
// For fsw.log, always: what becomes of the things that hands hold, and once a minute how well a headset sees bare hands. No places.
struct HeldReport {
    struct Side { float time=0, seen=0, guessed=0, longest=0, held=0; int holes=0; bool was=false; } side[2];
    float minute=0;
    int lines=0, few=0;
    void event(const char* thing, const char* what) {
        if (!what || ++few>20 || ++lines>1000) return;
        log::print("hands: %s %s",thing,what);
    }
    // Once a picture in the world; `holds`: something is in that hand.
    void picture(const Sample& s, const bool (&holds)[2], float dt) {
        for (int i=0;i<2;++i) {
            const auto& h=s.hand[i];
            auto& v=side[i];
            if (!h.tracked || !h.there()) { v.was=false; continue; }
            v.time+=dt;
            if (!h.unseen) v.seen+=dt, v.guessed+=h.guessed ? dt : 0;
            else {
                v.holes+=v.was;
                auto& most=holds[i] ? v.held : v.longest;
                most=std::max(most,h.unseen);
            }
            v.was=!h.unseen;
        }
        if ((minute+=dt)<60) return;
        std::string line;
        for (int i=0;i<2;++i) {
            const auto& v=side[i];
            if (v.time<1) continue;
            char text[160];
            std::snprintf(text,sizeof text,"%s%s seen %.0f %%, partly %.0f %%, %d holes up to %.1f s (%.1f s holding)",line.empty() ? "" : "; ",i ? "right" : "left",
                          100*v.seen/v.time,100*v.guessed/v.time,v.holes,double(v.longest),double(v.held));
            line+=text;
        }
        if (!line.empty() && ++lines<=1000) log::print("hands: in the last minute %s",line.c_str());
        side[0]=side[1]={};
        minute=0;
        few=0;
    }
};
inline HeldReport heldReport;
}
