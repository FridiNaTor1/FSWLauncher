#pragma once
#include "platform/xr_fingers.h"

namespace fsw::xr {
// Development: played-back hands as a headset's cameras would give them. They tremble; close to the face, behind the other hand and outside the
// cameras' view they are lost, and anywhere for some pictures; now and then, and near the face more often, fingers are seen straight that are not.
// `poor`: at the belt, the hip, the ear and the eyes, and where thumb and index finger meet, mostly also for a fifth of a second to a whole one.
// `close`: they see a hand at the eyes most of the time, as those of a Quest 3S do, but now and then a hand's breadth or two beside its place.
class PlayedCameras {
public:
    bool poor, close=false;
    explicit PlayedCameras(unsigned s=1, bool poor=false) : poor(poor), seed(s) {}
    // `other`: the other hand's palm. False: this hand is not seen.
    bool operator()(Joints& j, int side, const Mat4& head, const Vec3* other, double time) {
        auto& h=hand[side];
        const float dt=h.at<0 ? 0.f : std::clamp(float(time-h.at),0.f,.1f);
        h.at=time;
        Mat4 inv;
        if (!Inverse(head,&inv)) return false;
        const auto place=[&](Vec3 p) { return TransformPoint(p,inv)-Vec3{0,0,-.09f}; };
        const auto p=place(j.p[0]);
        const float distance=length(p);
        const auto way=Normalize(p);
        bool blind=distance<(close ? .04f : .12f) || std::atan2(std::abs(p.x),-p.z)>1.85f || way.y>.90f || way.y<-.975f;
        if (other) {
            const auto q=place(*other);
            blind|=length(q)<distance-.04f && Dot(Normalize(q),way)>.985f;
        }
        if (blind) h.gone=std::max(h.gone,time+.12+.25*chance());
        else if (chance()<.7f*dt) h.gone=std::max(h.gone,time+.01+.09*chance());
        if (poor) {
            // Once soon after it has come there, and now and then while it stays
            const auto low=j.p[0]-head.Translation();
            const bool bad[]{(low.y<-.36f && std::hypot(low.x,low.z)<.30f) || distance<.24f,length(j.p[5]-j.p[10])<.45f*length(j.p[7]-j.p[22])};
            for (int i=0;i<2;++i) {
                if (bad[i] && !h.bad[i] && chance()<(i ? .5f : .75f)) h.goes=time+(i ? .06 : .35)*chance();
                h.bad[i]=bad[i];
            }
            if (bad[0] && chance()<.4f*dt) h.goes=time;
            if (h.goes>=0 && time>=h.goes) h.goes=-1, h.gone=std::max(h.gone,time+.2+.8*chance());
        }
        if (close && distance<.24f && chance()<1.2f*dt) h.strays=time+.05+.35*chance(), h.stray=Normalize(Vec3{wave(),wave(),wave()})*(.08f+.27f*chance());
        if (chance()<(distance<.22f ? 6.f : .4f)*dt) h.wrong=time+.04+.12*chance(), h.flat=chance()<.6f;
        for (int i=0;i<3;++i) {
            float& v=i==0 ? h.drift.x : i==1 ? h.drift.y : h.drift.z;
            v+=-v*dt/.4f+.003f*std::sqrt(5*dt)*wave();
        }
        if (time<h.gone) return false;
        for (auto& v:j.p) v=v+h.drift+Vec3{.0012f*wave(),.0012f*wave(),.0012f*wave()};
        if (time<h.strays) for (auto& v:j.p) v=v+h.stray;
        if (time<h.wrong) {
            j.guessed=true;
            for (int d=0;d<(h.flat ? 4 : 1);++d) {
                const auto along=Normalize(j.p[7+5*d]-j.p[6+5*d]);
                for (int k=8+5*d;k<=10+5*d;++k) j.p[k]=j.p[k-1]+along*std::max(.018f,length(j.p[k]-j.p[k-1]));
            }
        }
        return true;
    }
    // One that is not seen, as the runtime makes it out from the rest of the body: some centimetres beside its place
    void guess(Joints& j, int side) const {
        for (auto& v:j.p) v=v+hand[side].drift*9;
        j.guessed=j.wide=true;
    }

private:
    struct Side { double at=-1, gone=-1, wrong=-1, goes=-1, strays=-1; Vec3 drift{}, stray{}; bool flat=false, bad[2]{}; };
    Side hand[2];
    unsigned seed;
    float chance() { seed=seed*1664525u+1013904223u; return float(seed>>8)/16777216.f; }
    float wave() { return (chance()+chance()+chance()+chance()-2)*1.73f; }  // (about a normal distribution)
};
}
