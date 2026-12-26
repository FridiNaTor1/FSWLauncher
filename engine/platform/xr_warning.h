#pragma once
#include "platform/audio.h"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fsw::xr {
// Called on the render thread with predicted OpenXR time. Repeated eyes
// and frames spent above the wall cannot retrigger the warning. The veil
// is for one who was down behind this wall and rises: a player who stands
// upright in his room while his soldier kneels gets the banner only.
struct Exposure {
    uint32_t actor=0;
    double last=0, next=0, until=0, began=0, fade=0;
    double opacity() const { return fade*fade*(3-2*fade); }
    bool above=false, ducked=false;
    bool update(uint32_t wearer, double time, bool pinned, float clearance, bool strong=false) {
        if (time<last) *this={};
        const double previous=last;
        last=time;
        if (actor!=wearer || !actor) fade=0;
        if (actor!=wearer || !pinned || clearance<-.035f) {
            above=false;
            until=0;
        }
        ducked=pinned && (clearance<-.035f || (ducked && actor==wearer));
        // Cooldown limits the sound and short banner only. Integrate
        // elapsed time once per stereo pair, including partial reversals.
        if (above && (ducked || strong) && time>began+2.5)
            fade=std::min(1.,fade+(time-std::max(previous,began+2.5))/1.6);
        else
            fade=std::max(0.,fade-(time-previous)/.32);
        actor=wearer;
        if (!actor || !pinned || above || clearance<.055f) return false;
        began=time;
        above=true;
        if (time<next) return false;
        until=time+2.2;
        next=time+9;
        return true;
    }
    bool visible() const { return above && last<until; }
};

// A falling double chirp in the output mix, outside the game sound pools
// and random streams. Only the audio thread owns the oscillator cursor.
struct WarningTone {
    static constexpr int rate=audio::kSampleRate, length=rate/4;
    std::atomic<int> request{0};
    int cursor=length;
    float gain=0;
    void play(float volume) {
        request.store(int(std::clamp(volume,0.f,1.f)*1000),std::memory_order_relaxed);
    }
    void mix(float* out,int frames) {
        if (int v=request.exchange(0,std::memory_order_relaxed)) {
            gain=.000105f*v;
            cursor=0;
        }
        for (int i=0;i<frames && cursor<length;++i,++cursor) {
            int t=cursor%(rate/8);
            float envelope=std::clamp(std::min(t,rate/12-t)/240.f,0.f,1.f);
            float frequency=cursor<rate/8 ? 1040.f : 780.f;
            float wave=gain*envelope*std::sin(6.2831853f*frequency*t/rate);
            for (int c=0;c<2;++c) out[2*i+c]=std::clamp(out[2*i+c]+wave,-1.f,1.f);
        }
    }
};
inline WarningTone warningTone;
}
