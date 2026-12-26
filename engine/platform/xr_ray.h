#pragma once
#include "platform/xr_input.h"

namespace fsw::xr {
// Where a hand or a controller points, in LOCAL metres: calm while it rests, close behind while it moves. The finger on the menus'
// screen (xr_menu.h) and pointing in the world share it.
struct HandRay {
    bool seen=false;
    int lost=0;  // pictures since the hand was seen last; the ray stays for six
    Vec3 from{}, way{};
    float moving=0;  // 0: it rests or trembles .. 1: the hand means to go somewhere, and the ray is where the hand is

    // Once a picture, `dt` after the last one. False: the hand isn't seen in this one.
    bool update(const Sample& s, int side, float dt) {
        Vec3 start, to;
        now+=dt;
        if (!s.focused || !aim(s,side,start,to)) {
            if (!s.focused || !seen || ++lost>6) *this=HandRay();
            return false;
        }
        lost=0;
        // A hand's tremor comes back to where it was within a ninth of a second, or two; a hand that goes somewhere doesn't.
        // (each end from three pictures: one alone is as uncertain as the whole tremor)
        const unsigned kept=seen ? std::min<unsigned>(count,std::size(past)) : 0;
        const auto raw=[&](unsigned back) { return back && kept ? past[(count-std::min(back,kept))%std::size(past)].raw : to; };
        const auto here=raw(0)+raw(1)+raw(2);
        float gone=0;
        unsigned k=1;
        for (double ago:{.11,.22}) {
            while (k<kept && now-past[(count-k)%std::size(past)].at<ago-1e-4) ++k;
            const auto d=(here-raw(k)-raw(k+1)-raw(k+2))*(1/3.f);
            gone=std::max(gone,std::sqrt(Dot(d,d)));
        }
        moving=std::clamp((gone-kStill)/kWide,0.f,1.f);
        if (seen) {
            // (`d` in metres two metres away)
            const auto follow=[&](float d) { return 1-std::exp(-dt*(s.hand[side].tracked ? 10+130*d+kQuick*moving : 40+400*d+kQuick*moving)); };
            const auto step=start-from, turn=to-way;
            from=from+step*follow(std::sqrt(Dot(step,step)));
            way=Normalize(way+turn*follow(2*std::sqrt(Dot(turn,turn))));
        } else {
            from=start;
            way=to;
        }
        seen=true;
        past[count++%std::size(past)]={way,to,now};
        return true;
    }
    // The way that long ago, or the oldest it has: closing fingers turn the hand, so a press counts where it pointed before.
    Vec3 before(float seconds) const {
        Vec3 was=way;
        for (unsigned i=1;i<=std::min<unsigned>(count,std::size(past));++i) {
            const auto& p=past[(count-i)%std::size(past)];
            was=p.way;
            if (now-p.at>seconds-1e-4) break;
        }
        return was;
    }

private:
    static constexpr float kStill=.028f, kWide=.010f;  // radians in that time: from here on it goes, and surely so that much later
    static constexpr float kQuick=70;      // so fast it follows then, a second
    struct Past { Vec3 way{}, raw{}; double at=0; };
    Past past[64];  // (half a second at 120 Hz)
    unsigned count=0;
    double now=0;

public:
    // Where it points in this picture, as it is
    static bool aim(const Sample& s, int side, Vec3& from, Vec3& way) {
        const auto& h=s.hand[side];
        from=h.from, way=h.way;
        if (!h.valid || Dot(way,way)>.5f) return h.valid;
        if (!h.tracked) return false;
        // Between where the hand points and the way from the chest through the root of the index finger, which hardly moves
        // when the fingers close.
        const auto chest=TransformPoint({side ? .14f : -.14f,-.35f,.05f},yawFrame(s.head));
        from=h.joints[7];
        way=Normalize(from-chest);
        const auto along=h.joints[12]-h.joints[1];
        if (Dot(along,along)>1e-4f) way=Normalize(way+Normalize(along));
        return true;
    }
};
}
