#pragma once
#include "scene/scene_math.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>

namespace fsw::coop {
struct Marker {
    scene::Vec3 offset, forward, up{0,1,0};
};
// One byte per phalanx. Fold the lower hemisphere of the octahedron
// onto the corners of the square. Interpolate decoded directions in world space.
inline scene::Vec3 fold(scene::Vec3 v) {
    return {std::copysign(1-std::abs(v.y),v.x),std::copysign(1-std::abs(v.x),v.y),v.z};
}
inline uint8_t packDirection(scene::Vec3 v) {
    v=v*(1.f/(std::abs(v.x)+std::abs(v.y)+std::abs(v.z)));
    if (v.z<0) v=fold(v);
    auto nibble=[](float a){return int(std::round((a+1)*7.5f));};
    return uint8_t(nibble(v.x) | nibble(v.y)<<4);
}
inline scene::Vec3 unpackDirection(uint8_t b) {
    scene::Vec3 v{(b&15)/7.5f-1,(b>>4)/7.5f-1,0};
    v.z=1-std::abs(v.x)-std::abs(v.y);
    return Normalize(v.z<0 ? fold(v) : v);
}
struct Presence {
    unsigned mask = 0, team = 0;
    Marker part[3]; // Head, left wrist and right wrist. XRP2 axes in world space, origin at the viewed soldier.
    unsigned role = 0; // 0 is legacy LOCAL space
    unsigned fingers = 0; // same mask as the two wrist markers
    scene::Vec3 direction[2][15]{};
};

class PoseBuffer {
    using Time = std::chrono::steady_clock::time_point;
    struct Stamp {
        Presence pose;
        Time at;
        uint16_t seq, sent;
    };
    std::deque<Stamp> history;
    static constexpr auto expiry = std::chrono::milliseconds(350);
public:
    static std::string encode(const Presence& p, uint16_t seq, Time now) {
        if (p.fingers && (!p.role || (p.fingers & ~(p.mask&6u)))) return {};
        std::string s = p.fingers ? "XRP3" : p.role ? "XRP2" : "XRP1";
        auto word = [&](int n) { s.push_back(char(n)); s.push_back(char(unsigned(n)>>8)); };
        word(seq);
        word(int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() & 65535));
        s.push_back(char(p.mask));
        s.push_back(char(p.team));
        if (p.role) s.push_back(char(p.role));
        for (auto& m:p.part) for (auto v:{&m.offset,&m.forward,&m.up}) {
            if (v==&m.up && !p.role) continue;
            for (auto f:{v->x,v->y,v->z}) {
                if (!std::isfinite(f)) return {};
                word(int(std::round(std::clamp(f,-2.f,2.f)*10000)));
            }
        }
        if (p.fingers) {
            s.push_back(char(p.fingers));
            for (int side=0;side<2;++side) for (auto v:p.direction[side]) {
                if (!(p.fingers&(2u<<side))) s.push_back(0);
                else {
                    if (!(std::abs(Dot(v,v)-1)<.02f)) return {};
                    s.push_back(char(packDirection(v)));
                }
            }
        }
        return s;
    }
    bool receive(std::string_view s, Time now) {
        bool hands=s.size()==96 && s.substr(0,4)=="XRP3";
        bool arms=hands || (s.size()==65 && s.substr(0,4)=="XRP2");
        if (!arms && (s.size()!=46 || s.substr(0,4)!="XRP1")) return false;
        auto word = [&](int i) { return uint16_t(uint8_t(s[i]) | (unsigned(uint8_t(s[i+1]))<<8)); };
        const auto seq = word(4), sent = word(6);
        Presence p;
        p.mask=uint8_t(s[8]);
        p.team=uint8_t(s[9]);
        if (p.team<1 || p.team>3 || !(p.mask&1) || p.mask>7) return false;
        int at=10;
        if (arms) {
            p.role=uint8_t(s[at++]);
            if (!p.role || p.role>4) return false;
        }
        for (int i=0;i<3;++i) {
            auto& m=p.part[i];
            for (auto* v:{&m.offset,&m.forward,&m.up}) {
                if (!arms && v==&m.up) continue;
                for (auto* f:{&v->x,&v->y,&v->z}) {
                    *f=int16_t(word(at))*.0001f;
                    if (std::abs(*f)>2.001f) return false;
                    at+=2;
                }
            }
            if (!(p.mask>>i&1)) continue;
            if (std::abs(Dot(m.forward,m.forward)-1)>.02f) return false;
            if (arms && (std::abs(Dot(m.up,m.up)-1)>.02f || std::abs(Dot(m.forward,m.up))>.02f)) return false;
        }
        if (hands) {
            p.fingers=uint8_t(s[at++]);
            if (!p.fingers || (p.fingers & ~(p.mask&6u))) return false;
            for (auto& hand:p.direction) for (auto& v:hand) v=unpackDirection(uint8_t(s[at++]));
        }
        if (!history.empty()) {
            const auto& prev=history.back();
            if (now-prev.at>expiry) history.clear();
            else if (uint16_t(seq-prev.seq-1)>=0x7fff) return false;
            else if (p.role!=prev.pose.role || p.team!=prev.pose.team || Dot(p.part[0].offset-prev.pose.part[0].offset,
                                                     p.part[0].offset-prev.pose.part[0].offset)>1) history.clear();
            else {
                // Preserve send spacing across packet bursts, ease back to arrival time.
                const uint16_t delta=sent-prev.sent;
                if (!delta || delta>350) history.clear();
                else {
                    const auto predicted=prev.at+std::chrono::milliseconds(delta);
                    now=std::max(prev.at+std::chrono::milliseconds(1),predicted+(now-predicted)/4);
                }
            }
        }
        history.push_back({p,now,seq,sent});
        if (history.size()>8) history.pop_front();
        return true;
    }
    Presence sample(Time now) const {
        using namespace std::chrono;
        if (history.empty() || now-history.back().at>expiry) return {};
        auto t=std::min(now-milliseconds(80),history.back().at+milliseconds(40));
        if (history.size()==1 || t<=history.front().at) return history.front().pose;
        size_t i=1;
        while (i+1<history.size() && history[i].at<t) ++i;
        const auto& a=history[i-1];
        const auto& b=history[i];
        const auto f=std::min(2.f,duration<float>(t-a.at).count()/duration<float>(b.at-a.at).count());
        auto out=b.pose;
        for (int k=0;k<3;++k) {
            if (!(a.pose.mask>>k&1)) continue;
            auto& m=out.part[k];
            const auto& prev=a.pose.part[k];
            m.offset=prev.offset+(m.offset-prev.offset)*f;
            const auto weight=std::min(1.f,f);
            if (Dot(prev.forward,m.forward)>-.99f && Dot(prev.up,m.up)>-.99f) {
                auto dir=Normalize(prev.forward+(m.forward-prev.forward)*weight);
                auto up=prev.up+(m.up-prev.up)*weight;
                if (std::abs(Dot(dir,Normalize(up)))<.995f) {
                    m.forward=dir;
                    m.up=Normalize(up-dir*Dot(dir,up));
                }
            }
        }
        for (int i=0;i<2;++i) if (a.pose.fingers & out.fingers & (2u<<i)) {
            for (int j=0;j<15;++j) {
                auto& dir=out.direction[i][j];
                auto prev=a.pose.direction[i][j];
                if (Dot(prev,dir)>-.99f) dir=Normalize(prev+(dir-prev)*std::min(f,1.f));
            }
        }
        return out;
    }
};
}
