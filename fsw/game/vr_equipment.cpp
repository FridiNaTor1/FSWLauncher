#include "game/vr_equipment.h"
#include "game/hud_widgets.h"
#include "game/hud_cmd.h"
#include "game/ai.h"
#include "game/objects.h"
#include "game/spatial_hud.h"
#include "game/vr_prop.h"
#ifndef __vita__
#include "game/vr_grip.h"
#include "platform/xr_preferences.h"
#include "dev_switch.h"
#include <cstdio>
#include <cstring>
#include <span>
#include "scene/scene.h"
#endif

namespace fsw::game::equipment {
#ifndef __vita__
using namespace scene;
namespace {
void legend(render::DisplayList& list,Mat4 plane,const char16_t* text,float room,uint32_t colour) {
    auto f=HUDInfoText().font;
    if (!f.font || !f.surface) return;
    auto str=reinterpret_cast<const uint16_t*>(text);
    int n=int(std::char_traits<char16_t>::length(text)), w=f.font->Width(str,n);
    std::vector<Font::Vertex> v;
    f.font->Draw(v,-w/2,-f.font->headerByte(5)/2,str,n,colour);
    auto ink=f.surface->material;
    ink.space=render::Space2D::Frame;
    ink.blend.enable=true;
    render::DisplayList card;
    render::DrawTriangles2D(card,ink,v.data(),v.size());
    spatial::mount(list,card,plane,std::min(.00084f,room/std::max(1,w)),0,0);
}

// Whose eyes the player has: the light that falls on this man falls on what he holds
void hold(render::DisplayList& list, prop::Kind kind, std::span<const Mat4> parts, const Owner* by=nullptr) {
    if (by) return prop::draw(list,kind,parts,by->scene,by->node,by->wearer);
    const auto* man=CHUDCmd::Get()->viewed;
    const auto* body=man ? man->human : nullptr;
    if (body && body->world) prop::draw(list,kind,parts,body->world->Scene(),body->node);
}

// FSW_DEV_XR_SHOW=[KIND:]YAW,PITCH,METRES;..: the thing (prop::Kind: 0 the binoculars, 1 the GPS, 2 the handset, 4 the carbine, 5 the machine gun) alone before the eyes, turned so, each for 30 pictures
void show(render::DisplayList& list, const char* turns) {
    auto kind=prop::Binoculars;
    if (turns[0]>='0' && turns[0]<'0'+prop::kinds && turns[1]==':') kind=prop::Kind(turns[0]-'0'), turns+=2;
    static int picture=0;
    int n=1;
    for (auto* p=turns;*p;++p) n+=*p==';';
    for (int skip=picture++/30%n;skip;--skip) turns=std::strchr(turns,';')+1;
    float yaw=0,pitch=0,far=.3f;
    std::sscanf(turns,"%f,%f,%f",&yaw,&pitch,&far);
    yaw*=.0087266f, pitch*=.0087266f;
    const auto turned=Mul(PoseMatrix({0,std::sin(yaw),0,std::cos(yaw)},{}),PoseMatrix({std::sin(pitch),0,0,std::cos(pitch)},{0,0,-far}));
    const auto plane=Mul(turned,spatial::head());
    if (kind==prop::Handset) {
        const Vec3 down[]={TransformPoint({0,-.22f,-.004f},plane),TransformPoint({.03f,-.33f,-.004f},plane)};
        return handset(list,plane,down);
    }
    Mat4 parts[1+xr::Receiver::count];
    std::fill(std::begin(parts),std::end(parts),plane);
    hold(list,kind,std::span(parts).first(kind==prop::Receiver || kind>=prop::Carbine ? std::size(parts) : 1));
}
}
void prepare() { prop::prepare(); }
void receiver(render::DisplayList& list,Mat4 plane,const Owner* by) {
    static const xr::Receiver rests;
    const auto& state=by ? rests : xr::receiver;
    Mat4 parts[1+xr::Receiver::count];
    std::fill(std::begin(parts),std::end(parts),plane);
    for (int i=0;i<xr::Receiver::count;++i) {
        auto part=state.parts[i];
        bool held=i==state.contact;
        auto at=Vec3{part.x,part.y,0};
        float turn=held && state.grabbed ? state.angle : i==2 && state.zoom ? -.78f : 0;
        float push=held && i>=3 ? -.005f : 0;
        if (!turn && !push) continue;
        auto pivot=PoseMatrix({0,0,std::sin(turn*.5f),std::cos(turn*.5f)},at+Vec3{0,0,push});
        parts[1+i]=Mul(Mul(PoseMatrix({},at*-1),pivot),plane);
    }
    hold(list,prop::Receiver,parts,by);
    if (by && by->wearer.alpha<1) return;
    legend(list,Mul(PoseMatrix({},{0,-.141f,-.003f}),plane),u"US ARMY GPS",.094f,0xffd8d6cc);
    for (int i=0;i<xr::Receiver::rocker;++i) {
        auto part=state.parts[i];
        auto pos=Vec3{part.x,part.y+(i<3 ? -.001f : .002f),i<3 ? .027f : .015f};
        legend(list,Mul(PoseMatrix({},pos),parts[i<3 ? 0 : i+1]),part.label,i<3 ? .031f : part.r*1.8f,
               i==state.contact || (i==2 && state.zoom) ? 0xff7effbb : 0xfffff4cd);
    }
}

constexpr Vec3 kCordEnd{0,-.121f,-.004f};  // (tools/vr-equipment/shape.py, CORD)
constexpr float kCoil=.1f;                 // the length of its cord's one piece
void handset(render::DisplayList& list,Mat4 plane,std::span<const Vec3> cord,const Owner* by) {
    std::vector<Mat4> parts{plane};
    auto from=TransformPoint(kCordEnd,plane);
    auto right=plane.Row(0);
    for (const auto to:cord) {
        // whole turns, stretched to the next place, and turned no more than it has to be: one piece goes on where the last one ends
        const auto up=(from-to)*(1/kCoil);
        const float far=std::sqrt(Dot(up,up));
        if (far<.05f) continue;
        const auto y=up*(1/far);
        right=Normalize(right-y*Dot(right,y));
        const auto back=Cross(right,y);
        parts.push_back(xr::frame(right,up,back,from-up*kCordEnd.y-right*kCordEnd.x-back*kCordEnd.z));
        from=to;
    }
    hold(list,prop::Handset,parts,by);
}
std::vector<Vec3> cord(const Mat4& plane,Vec3 shoulder,Vec3 radio) {
    const Vec3 way[]={TransformPoint(kCordEnd,plane),TransformPoint(kCordEnd+Vec3{0,-.13f,0},plane),
                      // (such a curve goes about half way to what it is drawn to)
                      shoulder+(shoulder-(TransformPoint(kCordEnd,plane)+radio)*.5f)*.6f,radio};
    float length=0;
    for (int i=0;i<3;++i) length+=std::sqrt(Dot(way[i+1]-way[i],way[i+1]-way[i]));
    const int pieces=std::clamp(int(length/(1.3f*kCoil)),3,5);
    std::vector<Vec3> all;
    for (int i=1;i<=pieces;++i) {
        const float t=float(i)/pieces, s=1-t;
        all.push_back(way[0]*(s*s*s)+way[1]*(3*s*s*t)+way[2]*(3*s*t*t)+way[3]*(t*t*t));
    }
    return all;
}
void optics(render::DisplayList& list) {
    using namespace xr;
    const auto& sample=displaySample;
    if (!sample.focused || stereo::chase || gpsOpen) return;
    if (const char* turns=fsw::DevSwitch("FSW_DEV_XR_SHOW")) {
        show(list,turns);
        return;
    }
    if (!binoculars.hideModel(sample)) {
        grip::update(sample);
        const auto plane=Mul(grip::binoculars,sample.reference);
        hold(list,prop::Binoculars,{&plane,1});
    }
    if (!binoculars.mask || magnification<=1) return;

    // Both optical fields overlap at the centre. Fade the edge with
    // the main camera ramp. Keep instruments in angular coordinates.
    float weight=std::clamp((magnification-1)/3,0.f,1.f);
    std::vector<Font::Vertex> rim;
    auto ring=[&](int i,float size,float opacity) {
        const float a=6.2831853f*i/128;
        float x=std::cos(a), y=std::sin(a);
        float r=.75f+.18f*std::abs(x);
        return Font::Vertex{r*x*size,r*y*size,uint32_t(255*opacity*weight)<<24,0,0};
    };
    for (int i=0;i<128;++i) {
        for (int band=0;band<2;++band) {
            float a=band ? 1.f : .79f, b=band ? 5.f : 1.f;
            auto p=ring(i,a,band),q=ring(i+1,a,band),r=ring(i+1,b,1),s=ring(i,b,1);
            rim.insert(rim.end(),{p,q,r,r,s,p});
        }
    }
    render::DisplayList card;
    render::Material2D ink;
    ink.space=render::Space2D::Frame;
    render::DrawTriangles2D(card,ink,rim.data(),rim.size());
    auto ticks=(uint32_t(weight*180)<<24)|0x151913;
    for (int i=-5;i<=5;++i) {
        float x=i*.036f, h=i%5 ? .008f : .018f;
        render::DrawQuad2D(card,ink,x-.0015f,-h,x+.0015f,h,0,0,1,1,ticks);
    }
    render::DrawQuad2D(card,ink,-.2f,-.0015f,.2f,.0015f,0,0,1,1,ticks);
    auto plane=Mul(PoseMatrix({},{0,0,-6}),spatial::head());
    spatial::mount(list,card,plane,6/magnification,0,0,1,true);
}
#else
void optics(render::DisplayList&) {}
void handset(render::DisplayList&,scene::Mat4,std::span<const scene::Vec3>,const Owner*) {}
std::vector<scene::Vec3> cord(const scene::Mat4&,scene::Vec3,scene::Vec3) { return {}; }
void receiver(render::DisplayList&,scene::Mat4,const Owner*) {}
void prepare() {}
#endif
}
