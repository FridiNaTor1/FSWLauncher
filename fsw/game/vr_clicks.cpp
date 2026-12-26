#include "game/vr_clicks.h"
#include <cmath>
#include <initializer_list>
#include <memory>
#include <vector>
#include "mmi/audio.h"
#include "sound/sound_engine.h"

namespace fsw::game::clicks {
namespace {
constexpr int kRate=24000;
struct Tone { float pitch, loud, rings; };  // Hz; until it is down to a third, seconds
struct Sound {
    std::vector<float> all;
    unsigned seed=7;
    explicit Sound(float seconds) : all(size_t(seconds*kRate)) {}
    float noise() { seed=seed*1664525u+1013904223u; return float(int(seed>>8)-0x800000)/float(0x800000); }
    // Two pieces of metal meet
    void hit(float at, float loud, std::initializer_list<Tone> tones, float dull=.0015f) {
        const size_t from=size_t(at*kRate);
        float was=0;
        for (size_t i=from;i<all.size();++i) {
            const float t=float(i-from)/kRate;
            float v=0;
            for (const auto& tone:tones) v+=tone.loud*std::exp(-t/tone.rings)*std::sin(6.2831853f*tone.pitch*t*(1+.02f*std::exp(-t/.004f)));
            was+=(noise()-was)*.55f;
            v+=1.1f*was*std::exp(-t/dull);
            all[i]+=loud*v*std::min(1.f,t*kRate/6);
        }
    }
    // One slides along the other
    void slide(float at, float lasts, float loud, float bright) {
        float low=0, lower=0;
        for (size_t i=size_t(at*kRate), end=std::min(all.size(),size_t((at+lasts)*kRate));i<end;++i) {
            const float t=(float(i)/kRate-at)/lasts;
            const float n=noise();
            low+=(n-low)*bright, lower+=(low-lower)*.12f;
            all[i]+=loud*(low-lower)*std::sin(3.1415927f*t)*(.7f+.3f*std::sin(t*61));
        }
    }
    std::shared_ptr<const audio::SoundData> done(float loud) const {
        float most=.01f;
        for (float v:all) most=std::max(most,std::abs(v));
        auto to=std::make_shared<audio::SoundData>();
        to->rate=kRate;
        auto& pcm=to->channels.emplace_back().pcm;
        for (float v:all) pcm.push_back(int16_t(std::lround(v/most*loud*32000)));
        return to;
    }
};
std::shared_ptr<const audio::SoundData> make(Click click) {
    switch (click) {
    case Out: {
        Sound s(.30f);
        s.hit(0,.7f,{{2350,.6f,.012f},{4100,.5f,.008f},{6200,.3f,.006f}});
        s.slide(.02f,.10f,.5f,.6f);
        s.hit(.12f,.25f,{{900,.6f,.03f},{1730,.5f,.02f}});
        return s.done(.45f);
    }
    case In: {
        Sound s(.35f);
        s.slide(0,.05f,.45f,.5f);
        s.hit(.045f,1.f,{{310,.9f,.022f},{760,.8f,.026f},{1640,.5f,.018f},{3300,.3f,.010f}},.004f);
        s.hit(.070f,.6f,{{2600,.7f,.010f},{4700,.5f,.007f}});
        return s.done(.65f);
    }
    case Home: {
        Sound s(.45f);
        s.slide(0,.03f,.6f,.7f);
        s.hit(.028f,1.f,{{540,.8f,.035f},{1380,.8f,.040f},{2900,.6f,.028f},{5300,.35f,.014f}},.003f);
        s.hit(.050f,.35f,{{1900,.6f,.03f},{3700,.4f,.02f}});
        s.hit(.060f,.10f,{{2210,.8f,.11f},{2330,.6f,.09f}});  // (the spring in the stock)
        return s.done(.75f);
    }
    default: {
        Sound s(.15f);
        s.hit(0,1.f,{{1750,.7f,.010f},{3600,.6f,.008f},{6400,.3f,.004f}});
        s.hit(.016f,.3f,{{2800,.6f,.007f}});
        return s.done(.4f);
    }
    }
}
}

void play(Click click) {
    auto* engine=CSoundEngine::Get();
    if (!engine->IsSetUp()) return;
    static MMI::AudioSample samples[clicks];
    auto& sample=samples[click];
    if (!sample.sound) sample.sound=make(click), sample.info.rate=kRate;
    const float loud=engine->GetCategoryVolume(CSoundEngine::kEffects);
    if (loud>0) MMI::PlaySampleWithFlagsVolumeRatePriChain(&sample,0,0,loud,loud,1,nullptr);
}
}
