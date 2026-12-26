#pragma once
#include <algorithm>
#include <cmath>

#include "game/physics.h"
#include "platform/xr_input.h"
#include "render/draw2d.h"

namespace fsw::game::spatial {
using scene::Mat4;
using scene::Vec3;
using render::DisplayList;

inline bool active() { return stereo::immersive() && !xr::options.classic; }
inline Mat4 head() { return Mul(xr::displaySample.head,xr::displaySample.reference); }
inline Mat4 facing(Vec3 p) {
    auto n=Normalize(head().Translation()-p);
    auto x=Normalize(Cross({0,1,0},n));
    return xr::frame(x,Cross(n,x),n,p);
}
// The board with the rounds in the raised rifle, at the left below the sights (its origin: the middle of their ring)
inline Mat4 roundsBoard() { return facing(TransformPoint({-.37f,-.20f,-.80f},head())); }

// Reuse the game's font atlas, materials, native UI clipping and localization.
// Keep the vertices in metres until the predicted eye poses are known.
// `behind`: only what the scene hides, at this share of its opacity. `reach`: render/display_list.h DrawState (clear).
inline void mount(DisplayList& list, const DisplayList& src, Mat4 plane, float scale,
                  float x=320, float y=224, float yScale=1, bool overlay=false, float behind=0, float reach=0) {
    const auto camera=list.vertexCamera();
    list.setVertexCamera(stereo::worldCamera);
    static thread_local std::vector<render::Vertex> data;  // (keeps its room)
    for (auto& draw:src.draws()) {
        if (draw.kind!=render::DrawKind::Vertices) continue;
        data.clear(), data.reserve(draw.count);
        for (unsigned i=0;i<draw.count;++i) {
            auto a=src.vertices()[draw.first+i];
            auto v=TransformPoint({(a.x-x)*scale,(y-a.y)*scale*yScale,a.z},plane);
            a.x=v.x; a.y=v.y; a.z=v.z;
            if (behind>0) a.a=uint8_t(a.a*behind);
            data.push_back(a);
        }
        auto state=draw.state;
        state.depthTest=overlay ? render::CompareOp::Always :
                        behind>0 ? render::CompareOp::Less : render::CompareOp::GreaterOrEqual;
        state.anchor=render::Anchor::Centre;
        state.wide=true;
        state.reach=reach;
        if (draw.indexCount)
            list.addIndexed(state,data.data(),data.size(),src.indices().data()+draw.firstIndex,draw.indexCount);
        else list.add(state,draw.topology==render::Topology::Lines ? render::PrimType::Lines : render::PrimType::Triangles,
                      data.data(),data.size());
    }
    list.setVertexCamera(camera);
}
// Names, warnings and messages are read whole, as in the original, whose HUD lies over the picture: how near the eyes
// the depth test has to take them so that no wall and no man between cuts a part off. A metre is near enough for
// everything but the walls that the player leans on and the men beside them; what the player holds still covers them.
float clear(const DisplayList& src, const Mat4& plane, float scale, float x=320, float y=224, float yScale=1);
inline void whole(DisplayList& list, const DisplayList& src, const Mat4& plane, float scale,
                  float x=320, float y=224, float yScale=1) {
    mount(list,src,plane,scale,x,y,yScale,false,0,clear(src,plane,scale,x,y,yScale));
}
inline void read(DisplayList& list, const DisplayList& text) {
    render::CarriedScope carried(list);
    whole(list,text,Mul(xr::readingPanel,xr::displaySample.reference),.00265f,320,224,480.f/448);
}
// A picture over a man or a thing in the level: as far away as that, where both eyes look for it
inline void marker(DisplayList& list, const DisplayList& icon, Vec3 p, float x=320, float y=224) {
    auto delta=head().Translation()-p;
    float distance=std::sqrt(Dot(delta,delta));
    if (distance>.25f) whole(list,icon,facing(p),distance*.003f,x,y);
}
// One of the game's own symbols on a dark plate, as all that is written in the headset stands on one: a flat shape alone in the level looks like a fault.
struct Symbol {
    DisplayList icon, plate;
    float x=320, y=224, half=0;  // its middle in the frame, and half of the plate
    // (after the icon has been drawn into `icon`)
    bool any() {
        if (icon.vertices().empty()) return false;
        float left=1e9f,right=-1e9f,low=1e9f,high=-1e9f;
        int seen=0;
        for (auto& v:icon.vertices()) {
            left=std::min(left,v.x), right=std::max(right,v.x);
            low=std::min(low,v.y), high=std::max(high,v.y);
            seen=std::max(seen,int(v.a));
        }
        x=(left+right)/2, y=(low+high)/2, half=.65f*std::max(right-left,high-low);
        render::Material2D flat;
        flat.space=render::Space2D::Frame;
        flat.blend.enable=true;
        render::DrawQuad2D(plate,flat,x-half,y-half,x+half,y+half,0,0,1,1,uint32_t(float(std::min(255,seen*2))*.62f)<<24|0x13211d);
        return true;
    }
    // Over a place in the level, whole at any distance and as large to the eye. The original draws the movement cursor's symbols with the HUD
    // (DrawInterfaces 0x30b050, CCamRelStates), where no ground, kerb or wall can cut them. Where the level reaches into the lines of sight here, the
    // symbol comes nearer along them. What still hides it (hands, soldiers, props without a collision shape) lets it show faintly.
    void over(DisplayList& list, Vec3 foot) const {
        const Vec3 eye=head().Translation();
        constexpr float size=.0013f;
        const auto reach=[&](Vec3 at) { const auto d=at-eye; return std::sqrt(Dot(d,d)); };
        Vec3 centre=foot+Vec3{0,1.2f+.095f*reach(foot),0};
        const float distance=reach(centre);
        if (distance<=.25f) return;
        const auto plane=facing(centre);
        float nearest=1;
        for (float u:{-half,0.f,half}) for (float v:{-half,0.f,half}) {
            const Vec3 at=centre+(plane.Row(0)*u+plane.Row(1)*v)*(size*distance);
            Vec3 hit;
            // (the drawn cover stands a little outside its collision shape)
            if (CPhysicsManager::TraceLine(eye,at,&hit,nullptr,false,false))
                nearest=std::min(nearest,reach(hit)/reach(at)*.94f);
        }
        centre=eye+(centre-eye)*std::max(nearest,std::min(1.f,.6f/distance));
        for (const float behind:{0.f,.2f}) for (const auto* part:{&plate,&icon})
            mount(list,*part,facing(centre),reach(centre)*size,x,y,1,false,behind);
    }
    // Where it is on the panel of the messages (read)
    void read(DisplayList& list) const {
        constexpr float metres=.00265f;
        auto plane=Mul(xr::readingPanel,xr::displaySample.reference);
        const auto at=plane.Translation()+plane.Row(0)*((x-320)*metres)+plane.Row(1)*((224-y)*metres*480/448);
        plane.m[3][0]=at.x, plane.m[3][1]=at.y, plane.m[3][2]=at.z;
        render::CarriedScope carried(list);
        const float near=clear(plate,plane,metres*.7f,x,y);
        for (const auto* part:{&plate,&icon}) mount(list,*part,plane,metres*.7f,x,y,1,false,0,near);
    }
};
} // namespace fsw::game::spatial
