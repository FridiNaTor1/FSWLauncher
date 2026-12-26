#include "game/vr_wrist.h"
#ifdef __vita__
namespace fsw::game::wrist {
void draw(render::DisplayList&) {}
void draw(render::DisplayList&, const scene::Mat4&, int, float) {}
}
#else
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "dev_switch.h"
#include "game/ai.h"
#include "network/session.h"
#include "game/hud_cmd.h"
#include "game/hud_config.h"
#include "game/hud_dpad.h"
#include "game/hud_widgets.h"
#include "game/lesson_vr.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/rules_manager.h"
#include "game/spatial_hud.h"
#include "game/vr_prop.h"
#include "main/location.h"
#include "main/menu_text.h"

namespace fsw::game::wrist {
namespace {
using scene::Mat4;
using scene::Vec3;

constexpr float kCell=xr::kWristCell, kPadY=xr::kWristPadY;

// The dark edge of letters and signs, in metres
constexpr float kEdge=.0008f, kEdgeAlpha=.65f;

// A face that is drawn in metres (right, up): the HUD's frames, its font with the shadow, its pictures
struct Face {
    render::DisplayList list;
    float light=1;

    uint32_t shown(uint32_t colour, float alpha=1) const {
        const auto part=[&](int shift) { return uint32_t(std::min(float(colour>>shift & 0xffu)*light,255.f))<<shift; };
        return uint32_t(float(colour>>24)*std::clamp(alpha,0.f,1.f))<<24 | part(16) | part(8) | part(0);
    }
    void quad(float x0,float y0,float x1,float y1,float z,uint32_t colour) {
        const Font::Vertex v[]={{x0,-y0,colour,0,0},{x1,-y0,colour,0,0},{x1,-y1,colour,0,0},
                                {x0,-y0,colour,0,0},{x1,-y1,colour,0,0},{x0,-y1,colour,0,0}};
        plain.add(v,6,[&](int) { return z; });
    }
    void triangle(const Vec3 (&p)[3],uint32_t colour) {
        const Font::Vertex v[]={{p[0].x,-p[0].y,colour,0,0},{p[1].x,-p[1].y,colour,0,0},{p[2].x,-p[2].y,colour,0,0}};
        plain.add(v,3,[&](int i) { return p[i].z; });
    }
    // CHUDFrame::Submit's look: a dark inside and yellow corner pieces
    void frame(float x,float y,float w,float h,float z,float alpha,float fill=1) {
        const auto& k=HUDConfig();
        const float l=x-w/2,r=x+w/2,b=y-h/2,t=y+h/2, line=.0010f, cx=std::min(.0055f,w*.3f), cy=std::min(.0055f,h*.3f);
        quad(l,b,r,t,z,shown(k.Colour(kHccFrameFill),fill));
        const uint32_t c=shown(k.Colour(kHccFrameLine),alpha);
        for (float sx:{-1.f,1.f}) for (float sy:{-1.f,1.f}) {
            const float ex=sx<0 ? l : r, ey=sy<0 ? b : t;
            quad(std::min(ex,ex-sx*cx),ey-line/2,std::max(ex,ex-sx*cx),ey+line/2,z,c);
            quad(ex-line/2,std::min(ey-sy*line/2,ey-sy*cy),ex+line/2,std::max(ey-sy*line/2,ey-sy*cy),z,c);
        }
    }
    void text(float x,float y,float z,float width,float height,const char16_t* str,uint32_t colour,float alpha=1) {
        const auto f=HUDInfoText().font;
        const size_t n=str ? std::char_traits<char16_t>::length(str) : 0;
        if (!n || !f.font || !f.surface) return;
        const auto* s=reinterpret_cast<const uint16_t*>(str);
        const int w=f.font->Width(s,int(n)),h=f.font->headerByte(5);
        static std::vector<Font::Vertex> v;
        v.clear();
        f.font->Draw(v,0,0,s,unsigned(n),shown(colour,alpha));
        const float scale=std::min(width/float(std::max(w,1)),height/float(std::max(h,1)));
        // The HUD's shadow, all round: what is behind the letters may be bright sand
        const size_t one=v.size();
        const uint32_t dark=shown(HUDConfig().Colour(kHccShadow)|0xff000000u,alpha*kEdgeAlpha);
        HUDSolid round;
        round.edge=kEdge;
        for (auto& c:v) c.x=x+(c.x-float(w)*.5f)*scale, c.y=-y+(c.y-float(h)*.5f)*scale;
        v.resize(one*5);
        std::copy_n(v.begin(),one,v.begin()+ptrdiff_t(one*4));
        for (int i=0;i<4;++i) {
            const auto off=round.Around(i);
            for (size_t k=0;k<one;++k) {
                auto& c=v[one*size_t(i)+k];
                c=v[one*4+k];
                c.x+=off.x, c.y+=off.y, c.colour=dark;
            }
        }
        words.add(v.data(),v.size(),[&](int) { return z; });
    }
    void ascii(float x,float y,float z,float width,float height,const char* str,uint32_t colour,float alpha=1) {
        text(x,y,z,width,height,std::u16string(str,str+std::strlen(str)).c_str(),colour,alpha);
    }
    // What has been laid out so far, in two draws
    void draw() {
        render::Material2D flat;
        flat.space=render::Space2D::Frame;
        if (!plain.v.empty()) render::DrawTriangles2D(list,flat,plain.v.data(),plain.v.size(),nullptr,plain.z.data());
        if (const auto f=HUDInfoText().font; !words.v.empty() && f.surface) {
            auto m=f.surface->material;
            m.space=render::Space2D::Frame;
            m.blend.enable=true;
            render::DrawTriangles2D(list,m,words.v.data(),words.v.size(),nullptr,words.z.data());
        }
        plain.clear(), words.clear();
    }
private:
    struct Corners {
        std::vector<Font::Vertex> v;
        std::vector<float> z;
        template<class Height> void add(const Font::Vertex* from,size_t n,Height height) {
            v.insert(v.end(),from,from+n);
            for (size_t i=0;i<n;++i) z.push_back(height(int(i)));
        }
        void clear() { v.clear(), z.clear(); }
    } plain, words;
};

// CUICompass' strip: a tick for every 11.25 degrees and the letters under every fourth
void compass(Face& face,float x,float y,float z,float w) {
    const auto& k=HUDConfig().compass;
    const auto forward=spatial::head().Row(2)*-1;
    const float heading=std::atan2(forward.x,forward.z)*k.degPerRad;
    constexpr float fov=72;
    for (int i=0;i<k.marks;++i) {
        const float a=std::remainder(heading-float(i)*k.markStep,360.f);
        if (std::fabs(a)>fov/2) continue;
        const float seen=.65f+.35f*std::cos(a*3.1415927f/fov), at=x+a*w/fov;
        const float len=(i&3)==0 ? .0052f : (i&1)==0 ? .0038f : .0024f;
        const uint32_t c=HUDConfig().designators.colour | 0xff000000u;
        face.quad(at-.0005f-kEdge,y-len-kEdge,at+.0005f+kEdge,y+kEdge,z,face.shown(HUDConfig().Colour(kHccShadow)|0xff000000u,.85f));
        face.quad(at-.0005f,y-len,at+.0005f,y,z,face.shown(c,.3f+.7f*seen));
        // (none beyond the strip: the cross is beside it)
        const char* name=k.dirs[i>>2];
        if ((i&3)==0 && std::fabs(at-x)<w/2-(name[1] ? .0065f : .003f)) face.ascii(at,y-.0117f,z,.017f,.0130f,name,c,.6f+.4f*seen);
    }
}

// `hit`: the key that is pressed, `near`: one under a finger, `wanted`: one that is lit, so bright
void show(render::DisplayList& list,const Mat4& plane,int hit,int near,int wanted,float bright) {
    const auto& s=xr::displaySample;
    auto* hud=CHUDCmd::Get();
    auto* pad=CHUDDPad::Get();
    const auto* body=hud->viewed ? hud->viewed->human : nullptr;
    const auto* scene=body && body->world ? &body->world->Scene() : nullptr;

    static Face face;  // (keeps its room)
    face.list.clear();
    // (turned down in the dark, where it would light up the whole picture; full in the sun. A hall at night has .58, the open street .95)
    // (looked up four times a second: it goes through the level's objects)
    static double lightAt=-1;
    static float light=1;
    if (std::fabs(s.time-lightAt)>.25) {
        lightAt=s.time;
        light=scene ? .6f+.6f*std::clamp((prop::brightness(*scene,body->node)-.45f)*2.2f,0.f,1.f) : 1;
    }
    face.light=light;
    constexpr float over=.0016f;
    const uint32_t orange=HUDConfig().designators.colour | 0xff000000u;
    // (what is chosen is whiter, as in the cross)
    const uint32_t white=0xff000000u | (((orange&0xfefefeu)>>1)+0x7f7f7fu);

    // The D-pad guide by its own code: soldiers or items, who is chosen, wounded, how much ammunition
    const auto& look=HUDConfig().dpad;
    constexpr int panels[]={0,2,1,3};
    HUDSolid solid;
    const float size=kCell/(2*look.panelSize*look.scale), deep=size*.6f;
    const float lift=.010f;
    solid.place=Mat4{{{0,0,-deep,0},{0,size,0,0},{size,0,0,0},
        {-size*look.position[2],kPadY-size*look.position[1],lift+deep*look.position[0],1}}};
    solid.near=near>=0 && near<4 ? panels[near] : -1;
    solid.pressed=hit>=0 && hit<4 ? panels[hit] : -1;
    solid.sink=.004f/deep;
    solid.light=face.light;
    // (the sun would drown the letters in the original's cells)
    solid.back=2.6f, solid.layers=2;
    solid.edge=kEdge, solid.edgeAlpha=kEdgeAlpha;
    // (more of those who aren't chosen where the light is low)
    solid.rest=.72f+.11f*std::clamp((1.2f-face.light)/.6f,0.f,1.f);
    solid.tilt=.35f;
    solid.glow=.5f;
    solid.none=pad->mode && pad->grenadeItem!=3 && !CMovementCursor::MissionAreas()->supportAvailable ? 0 : -1;
    solid.weapon={-kCell,.0455f,over}, solid.weaponWide=.046f;
    solid.ammo={-kCell,.0265f,over}, solid.ammoWide=.034f;
    HUDCanvas canvas{&face.list};
    canvas.solid=&solid;
    face.draw();
    pad->Submit(canvas);
    if (!pad->hidden) {
        // The chosen cell is lit from behind
        const int chosen=pad->mode ? pad->selectedGrenade : pad->selected;
        const auto c=xr::tiles[chosen==1 ? 2 : chosen==2 ? 1 : chosen];
        const float r=kCell*.43f;
        face.quad(c.x-r,c.y-r,c.x+r,c.y+r,lift+.0004f,face.shown(orange,.20f));
        if (!pad->mode) {
            auto* name=HUDSoldierDisplayName(hud->selected ? hud->selected : hud->viewed);
            if (name) for (auto p=name;*p;++p) if (*p==u' ' && p[1]) name=p+1;
            face.text(0,-.0692f,over,.068f,.0125f,name,orange);
        } else {
            // (what the HUD says when that item is chosen)
            constexpr uint32_t items[]={0,0x17f74081,0x92acabd3,0xc4125734,0x4982cf73};
            if (unsigned(pad->grenadeItem)<std::size(items) && pad->grenadeItem) face.text(0,-.0692f,over,.068f,.0125f,LocationGetString(items[pad->grenadeItem]),orange);
        }
    }

    if (wanted>=0 && xr::offered(wanted) && !(wanted<=4 && pad->hidden)) {
        const auto t=xr::tile(wanted);
        const float w=wanted<4 ? kCell*.43f : t.w/2, h=wanted<4 ? kCell*.43f : t.h/2;
        face.quad(t.x-w,t.y-h,t.x+w,t.y+h,(wanted<=4 ? lift : over)+.0002f,face.shown(0xffffd375u,bright));
    }

    compass(face,.0420f,.0475f,over,.034f);
    if (coop::PartnerVR()) face.ascii(.0520f,-.0692f,over,.008f,.0085f,"VR",orange,.8f);

    static double heldFrom=0;
    if (hit<0 || xr::tiles[hit].button!=input::kSquare) heldFrom=s.time;
    for (int i=4;i<int(std::size(xr::tiles));++i) {
        const auto t=xr::tile(i);
        if (!xr::offered(i) || (i==4 && pad->hidden)) continue;
        const bool pressed=hit==i, close=near==i;
        const float z=over+(pressed ? -.001f : close ? .002f : 0)+(i==4 ? lift : 0);
        const float lit=pressed ? 1 : close ? .97f : .9f;
        if (t.team) {
            const bool current=hud->GetCurrTeam()==t.team;
            const float alpha=current || pressed ? 1 : close ? .95f : .85f;
            face.frame(t.x,t.y,t.w,t.h,z,alpha,2.3f);
            if (current) face.quad(t.x-t.w/2,t.y-t.h/2,t.x+t.w/2,t.y+t.h/2,z,face.shown(orange,.24f));
            // (the name that stands over the other team in the level)
            face.text(t.x,t.y,z+.0004f,t.w-.004f,.0155f,LocationGetString(HUDConfig().designators.teamNames[t.team-1]),current ? white : orange,alpha);
            // (busy)
            if (hud->teamFlags[t.team]&4) face.quad(t.x-t.w*.38f,t.y-t.h*.44f,t.x+t.w*.38f,t.y-t.h*.38f,z,face.shown(orange,.6f+.4f*std::sin(float(std::fmod(s.time,1.))*6.2831853f)));
        } else if (t.button==input::kSquare) {
            // The brackets that stand round an enemy; held, the items open
            const uint32_t c=face.shown(orange,lit);
            // (there the guide itself says in its middle how many are left)
            if (!pad->mode) {
                const float r=.0105f, line=.0017f, arm=.0054f, x=t.x, y=t.y+.0020f;
                for (float sx:{-1.f,1.f}) {
                    face.quad(x+sx*r-line/2,y-r,x+sx*r+line/2,y+r,z,c);
                    for (float sy:{-1.f,1.f}) face.quad(std::min(x+sx*r,x+sx*(r-arm)),y+sy*r-line/2,std::max(x+sx*r,x+sx*(r-arm)),y+sy*r+line/2,z,c);
                }
                face.quad(x-.0017f,y-.0017f,x+.0017f,y+.0017f,z,c);
                const float held=pressed ? std::clamp(float(s.time-heldFrom)/.5f,0.f,1.f) : 0;
                face.quad(x-r,y-r-.0052f,x-r+2*r*held,y-r-.0032f,z,face.shown(orange,1));
            }
        } else {
            const bool on=t.button==input::kR1 && xr::oneMan;
            face.frame(t.x,t.y,t.w,t.h,z,lit,2.3f);
            if (pressed || on) face.quad(t.x-t.w/2,t.y-t.h/2,t.x+t.w/2,t.y+t.h/2,z,face.shown(orange,.24f));
            if (t.button==input::kStart) for (float d:{-1.f,1.f})
                face.quad(t.x+d*.0036f-.0014f,t.y-.0062f,t.x+d*.0036f+.0014f,t.y+.0062f,z,face.shown(orange,lit));
            else if (t.button==input::kR1) {
                // The mark over one man's head
                const float r=.0044f, y=t.y+.0070f;
                face.triangle({{t.x-r,y+.0022f,z},{t.x+r,y+.0022f,z},{t.x,y-.0030f,z}},face.shown(on ? white : orange,lit));
                face.ascii(t.x,t.y-.0040f,z,t.w-.004f,.0135f,t.label,on ? white : orange,lit);
            } else if (t.button==input::kCross && xr::marked) {
                // (takes the team's mark away)
                static const char16_t clear[]=u"CLEAR";
                const auto* own=menutext::Translate("CLEAR");
                face.text(t.x,t.y,z,t.w-.004f,.0135f,own ? own : clear,orange,lit);
            } else face.ascii(t.x,t.y,z,t.w-.006f,.0165f,t.label,orange,lit);
        }
    }
    face.draw();
    spatial::mount(list,face.list,plane,1,0,0);
}
}

void draw(render::DisplayList& list) {
    const auto& s=xr::displaySample;
    if (!xr::wristVisible(s) || CHUDCmd::Get()->State()==&CHUDGPSState::s_Instance) return;
    render::CarriedScope carried(list);
    // The key that a lesson waits for breathes
    const auto& asks=xr::lesson::asks;
    const int key=asks.on && !asks.done && asks.prompt!=xr::lesson::Count ? xr::lesson::key(asks.prompt) : -1;
    const float breath=.5f-.5f*std::cos(float(std::fmod(s.time,1.3)/1.3)*6.2831853f);
    show(list,Mul(xr::wristFrame(s),s.reference),xr::wristKey,xr::wristNear,key,.06f+.42f*breath);
}
void draw(render::DisplayList& list,const Mat4& plane,int key,float pressed) {
    show(list,plane,pressed>.8f ? key : -1,pressed>.3f ? key : -1,key,.18f+.35f*pressed);
}
}
#endif
