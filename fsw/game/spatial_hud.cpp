#include "game/spatial_hud.h"
#ifndef __vita__
#include "game/ai.h"
#include "game/objects.h"

#include <vector>
#endif

namespace fsw::game::spatial {
#ifdef __vita__
float clear(const DisplayList&, const Mat4&, float, float, float, float) { return 0; }
#else
float clear(const DisplayList& src, const Mat4& plane, float scale, float x, float y, float yScale) {
    if (src.vertices().empty()) return 0;
    float left=1e9f,right=-1e9f,low=1e9f,high=-1e9f;
    for (auto& v:src.vertices()) {
        left=std::min(left,v.x-x); right=std::max(right,v.x-x);
        low=std::min(low,y-v.y); high=std::max(high,y-v.y);
    }
    constexpr float limit=1.2f;
    constexpr float round=.45f;  // a man with all that he carries
    const Mat4 at=head();
    // The men beside the player, from their helmets down
    struct Man { Vec3 top,bottom; };
    static thread_local std::vector<Man> men;
    men.clear();
    if (const auto* ai=CAIManager::Get()) for (const CAISoldier* s:ai->AllSoldiers()) {
        const CHuman* const h=s->body;
        if (!h || !h->world || !(s->actorFlags&2) || h->node==stereo::anchor.observer) continue;
        const Vec3 top=h->PeekHeadPos(), away=top-at.Translation();
        if (away.x*away.x+away.z*away.z>(limit+round)*(limit+round) || std::fabs(away.y)>3) continue;
        const float ground=std::min(h->world->World(h->node).Translation().y,top.y);
        men.push_back({top+Vec3{0,.1f,0},{top.x,ground,top.z}});
    }
    float reach=1;
    for (float side:{-.032f,.032f}) {
        const Vec3 eye=TransformPoint({side,0,0},at);
        for (float u:{left,(left+right)*.5f,right}) for (float v:{low,high}) {
            const Vec3 to=TransformPoint({u*scale,v*scale*yScale,0},plane)-eye;
            const float far=std::sqrt(Dot(to,to));
            if (far<=.05f) continue;
            const Vec3 end=eye+to*std::min(1.f,limit/far);
            Vec3 hit;
            // (what is drawn of a wall stands a little outside its collision shape)
            if (CPhysicsManager::TraceLine(eye,end,&hit,nullptr,false,false)) {
                hit=hit-eye;
                reach=std::min(reach,std::sqrt(Dot(hit,hit))*.9f-.03f);
            }
            for (const Man& m:men) {
                Vec3 on,in;
                ZeroRayRayDistance(eye,end,m.top,m.bottom,on,in);
                const Vec3 gap=on-in, way=on-eye;
                if (Dot(gap,gap)<round*round) reach=std::min(reach,std::sqrt(Dot(way,way))-round);
            }
        }
    }
    return std::max(reach,.06f);
}
#endif
} // namespace fsw::game::spatial
