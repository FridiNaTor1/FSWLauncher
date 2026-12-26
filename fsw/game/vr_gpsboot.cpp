#include "game/vr_gpsboot.h"
#ifndef __vita__
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "audio/mixer.h"
#include "game/hud_config.h"
#include "game/spatial_hud.h"
#include "main/level.h"
#include "main/menu_text.h"
#include "mmi/audio.h"
#include "platform/xr_equipment.h"
#include "render/draw2d.h"
#include "sound/sound_engine.h"

namespace fsw::game::gpsboot {
namespace {
constexpr float kWide=xr::Receiver::wide, kHigh=xr::Receiver::high;
constexpr float kGlass[]={-.145f,-.110f,.145f,.100f};  // (tools/vr-equipment/receiver.py: the screen, and the lighter bar at its lower edge)
constexpr float kBar=-.100f;
constexpr float kOver=.0046f;                           // before the map (hud_gps.cpp)
constexpr uint32_t kPale=0xeaf4ee, kGreen=0x7ed65a, kGrid=0x4f9a35, kBlue=0x8fc4dc, kDark=0x050d12;

float ramp(float x,float a,float b) { return std::clamp((x-a)/(b-a),0.f,1.f); }
float ease(float x,float a,float b) { const float t=ramp(x,a,b); return t*t*(3-2*t); }

// Flat shapes and letters in metres on the device, to the right and up
struct Pen {
    std::vector<Font::Vertex> flat, words;
    float shade=1;  // the light behind the screen
    static uint32_t colour(uint32_t rgb,float alpha) { return uint32_t(255*std::clamp(alpha,0.f,1.f))<<24 | rgb; }
    void corner(float x,float y,uint32_t c) { flat.push_back({x,-y,c,0,0}); }
    void quad(float x0,float y0,float x1,float y1,uint32_t rgb,float alpha,float above=-1) {
        if (alpha<=.004f && above<=.004f) return;
        const auto low=colour(rgb,alpha), high=above<0 ? low : colour(rgb,above);
        corner(x0,y0,low), corner(x1,y0,low), corner(x1,y1,high), corner(x0,y0,low), corner(x1,y1,high), corner(x0,y1,high);
    }
    void line(float x0,float y0,float x1,float y1,float w,uint32_t rgb,float alpha) {
        const float dx=x1-x0, dy=y1-y0, far=std::hypot(dx,dy);
        if (far<1e-5f || alpha<=.004f) return;
        const float a=-dy/far*w/2, b=dx/far*w/2;
        const auto c=colour(rgb,alpha);
        corner(x0-a,y0-b,c), corner(x1-a,y1-b,c), corner(x1+a,y1+b,c), corner(x0-a,y0-b,c), corner(x1+a,y1+b,c), corner(x0+a,y0+b,c);
    }
    // `part` of a circle, clockwise from north
    void ring(float x,float y,float r,float w,uint32_t rgb,float alpha,float part=1) {
        constexpr int n=48;
        if (alpha<=.004f) return;
        const auto c=colour(rgb,alpha);
        for (int i=0;i<n && float(i)<part*n;++i) {
            const float a=6.2831853f*float(i)/n, b=6.2831853f*std::min(float(i+1),part*n)/n;
            const float s0=std::sin(a), c0=std::cos(a), s1=std::sin(b), c1=std::cos(b), in=r-w/2, out=r+w/2;
            corner(x+s0*in,y+c0*in,c), corner(x+s0*out,y+c0*out,c), corner(x+s1*out,y+c1*out,c);
            corner(x+s0*in,y+c0*in,c), corner(x+s1*out,y+c1*out,c), corner(x+s1*in,y+c1*in,c);
        }
    }
    void box(float x,float y,float r,float w,uint32_t rgb,float alpha) {
        line(x-r-w/2,y-r,x+r+w/2,y-r,w,rgb,alpha), line(x-r-w/2,y+r,x+r+w/2,y+r,w,rgb,alpha);
        line(x-r,y-r+w/2,x-r,y+r-w/2,w,rgb,alpha), line(x+r,y-r+w/2,x+r,y+r-w/2,w,rgb,alpha);
    }
    // `align`: 0 begins at x, .5 is around it, 1 ends there. `y`: its middle
    void text(const Font& font,const char16_t* str,float x,float y,float high,float room,uint32_t rgb,float alpha,float align=0) {
        const auto n=std::char_traits<char16_t>::length(str);
        if (!n || alpha<=.004f) return;
        const auto* s=reinterpret_cast<const uint16_t*>(str);
        for (size_t i=0;i<n;++i) font.glyphW(s[i]);  // (a font's picture may grow for a new letter)
        const float w=float(std::max(font.Width(s,int(n)),1)), h=float(std::max<int>(font.headerByte(5),1));
        const float tall=high/h, across=std::min(tall,room/w);
        const size_t first=words.size();
        font.Draw(words,0,0,s,unsigned(n),colour(rgb,alpha));
        for (size_t i=first;i<words.size();++i) words[i].x=x+(words[i].x-w*align)*across, words[i].y=-y+(words[i].y-h/2)*tall;
    }
    void ascii(const Font& font,const char* str,float x,float y,float high,uint32_t rgb,float alpha,float align=0) {
        char16_t wide[32];
        size_t n=0;
        for (;str[n] && n<31;++n) wide[n]=char16_t(str[n]);
        wide[n]=0;
        text(font,wide,x,y,high,1,rgb,alpha,align);
    }
};

// When each part begins and ends on the way from 0 to 1
struct Cues {
    float light, test[2], sky[3], found[2], grid[2], place[2], map;
};
constexpr Cues kFull{.15f,{.13f,.35f},{.35f,.43f,.72f},{.42f,.68f},{.65f,.80f},{.73f,.86f},.86f};
constexpr Cues kAgain{.09f,{0,0},{.07f,.15f,.64f},{.17f,.56f},{.56f,.73f},{.66f,.83f},.84f};

// Lamps behind such a screen catch at the second try
float lamp(float t) {
    constexpr float steps[][2]={{0,0},{.16f,0},{.18f,.62f},{.30f,.50f},{.32f,.08f},{.44f,.05f},{.46f,.85f},{.60f,.62f},{1,1}};
    for (size_t i=1;i<std::size(steps);++i)
        if (t<steps[i][0]) return steps[i-1][1]+(steps[i][1]-steps[i-1][1])*ramp(t,steps[i-1][0],steps[i][0]);
    return 1;
}

struct Satellite { int number; float around, up, strength; };
constexpr Satellite kSky[]={{3,20,62,.90f},{7,78,36,.72f},{11,117,10,.55f},{14,165,52,.84f},{19,214,30,.63f},{22,262,68,.96f},{28,301,14,.30f},{31,338,42,.78f}};

void tests(Pen& pen,const Font& font,float at,const Cues& cue) {
    // (their names are the same in every language)
    constexpr const char* rows[]={"ROM","RAM","RF","ANT","BAT"};
    constexpr float level[]={1,1,1,1,.83f};
    const float gone=1-ramp(at,cue.test[1]-.02f,cue.test[1]+.01f), each=(cue.test[1]-cue.test[0]-.03f)/6.5f;
    if (gone<=0) return;
    for (int i=0;i<5;++i) {
        const float from=cue.test[0]+each*float(i), t=ramp(at,from,from+each*1.6f), y=.060f-.027f*float(i);
        if (at<from) break;
        pen.ascii(font,rows[i],-.118f,y,.0135f,kPale,gone);
        pen.quad(-.062f,y-.0045f,.080f,y+.0045f,kDark,.40f*gone);
        // (cells, as it counts)
        constexpr int cells=20;
        for (int k=0;k<cells && float(k)<t*level[i]*cells;++k) {
            const float x=-.0605f+.139f/cells*float(k);
            pen.quad(x,y-.0030f,x+.0052f,y+.0030f,kBlue,.9f*gone);
        }
        if (t<1) continue;
        pen.line(.098f,y+.0005f,.1025f,y-.0045f,.0020f,kGreen,gone);
        pen.line(.1018f,y-.0045f,.1120f,y+.0065f,.0020f,kGreen,gone);
    }
}

// Where the satellites stand (north above, the horizon outside) and how well each is heard. Returns how many are found.
int sky(Pen& pen,const Font& font,float at,const Cues& cue,double time) {
    constexpr float x0=-.066f, y0=.003f, r=.070f, left=.026f, pitch=.0137f, foot=-.058f, tall=.112f;
    const float seen=1-ease(at,cue.sky[2]-.05f,cue.sky[2]);
    const float drawn=ease(at,cue.sky[0],cue.sky[1]);
    int found=0;
    const int n=int(std::size(kSky));
    if (seen>0 && drawn>0) {
        pen.ring(x0,y0,r,.0014f,kBlue,.9f*seen,drawn);
        pen.ring(x0,y0,r*2/3,.0010f,kBlue,.5f*seen,drawn);
        pen.ring(x0,y0,r/3,.0010f,kBlue,.5f*seen,drawn);
        pen.line(x0-r*drawn,y0,x0+r*drawn,y0,.0010f,kBlue,.5f*seen);
        pen.line(x0,y0-r*drawn,x0,y0+r*drawn,.0010f,kBlue,.5f*seen);
        pen.ascii(font,"N",x0,y0+r+.0085f,.0110f,kPale,seen*drawn,.5f);
        pen.line(left-.004f,foot,left-.004f+(pitch*float(n)+.004f)*drawn,foot,.0012f,kBlue,.9f*seen);
        // (above this one can be used)
        const float need=foot+tall*.42f;
        for (int i=0;i<16 && float(i)<drawn*16;++i) pen.quad(left-.003f+float(i)*pitch*float(n)/16,need-.0004f,left+.0005f+float(i)*pitch*float(n)/16,need+.0004f,kPale,.45f*seen);
    }
    for (int i=0;i<n;++i) {
        // (not one after the other as they stand)
        const auto& s=kSky[i];
        const float turn=float((i*3+5)%n)/float(n), span=cue.found[1]-cue.found[0];
        const float comes=cue.found[0]+span*.42f*turn, locks=cue.found[0]+span*(.34f+.60f*turn);
        const bool heard=s.strength>.42f, got=heard && at>=locks;
        found+=got;
        if (seen<=0 || at<comes) continue;
        const float a=s.around*.01745329f, away=r*(1-s.up/90), x=x0+std::sin(a)*away, y=y0+std::cos(a)*away;
        const float in=ramp(at,comes,comes+.02f);
        const bool blinks=!got && std::fmod(time*3.1+turn,1.)>.55;
        if (got) {
            pen.quad(x-.0042f,y-.0042f,x+.0042f,y+.0042f,kGreen,seen);
            pen.box(x,y,.0042f+.008f*(1-ramp(at,locks,locks+.035f)),.0010f,kGreen,seen*(1-ramp(at,locks+.01f,locks+.045f)));
        } else pen.box(x,y,.0036f,.0012f,kPale,(blinks ? .35f : .95f)*in*seen);
        char number[8];
        std::snprintf(number,sizeof number,"%02d",s.number);
        pen.ascii(font,number,x+(x<x0+r*.55f ? .0065f : -.0065f),y+.0002f,.0108f,kPale,in*seen,x<x0+r*.55f ? 0.f : 1.f);
        // The bar of what is heard of it: noise at first, and never quite still
        const float noise=.10f+.07f*float(std::sin(time*9.7+i*2.1)*std::sin(time*6.1+i));
        const float rest=s.strength+.018f*float(std::sin(time*5.3+i*1.7));
        const float up=heard ? noise+(rest-noise)*ease(at,locks-.05f,locks+.03f) : noise+.12f*in;
        const float bx=left+pitch*float(i);
        pen.quad(bx,foot+.0010f,bx+.0098f,foot+tall*up*in,got ? kGreen : kBlue,(got ? .95f : .70f)*seen);
        pen.ascii(font,number,bx+.0049f,foot-.0085f,.0092f,kPale,in*seen,.5f);
    }
    return found;
}

// The map's own grid is at every quarter of its picture: the lines are where the map will have them
void grid(Pen& pen,float at,const Cues& cue,const Map& map,float seen) {
    const float t=ramp(at,cue.grid[0],cue.grid[1]);
    if (t<=0 || seen<=0) return;
    // (the map goes up to the glass' edge, its frame stays on the glass)
    const float top=map.up+kHigh, foot=map.up-kHigh, rim=std::min(top,kGlass[3]-.0075f);
    pen.line(-kWide,foot,-kWide+2*kWide*ease(t,0,.6f),foot,.0010f,kGrid,.8f*seen);
    pen.line(kWide,rim,kWide-2*kWide*ease(t,0,.6f),rim,.0010f,kGrid,.8f*seen);
    pen.line(-kWide,rim,-kWide,rim-(rim-foot)*ease(t,0,.6f),.0010f,kGrid,.8f*seen);
    pen.line(kWide,foot,kWide,foot+(rim-foot)*ease(t,0,.6f),.0010f,kGrid,.8f*seen);
    int n=0;
    for (int k=1;k<16;++k) {
        const float u=(float(k)/16-map.u0)/(map.u1-map.u0), v=(float(k)/16-map.v0)/(map.v1-map.v0);
        const float go=ease(t,.12f+.05f*float(n%6),.62f+.05f*float(n%6));
        // (sixteenths as marks at the edge)
        if (u>0 && u<1) {
            const float x=-kWide+2*kWide*u;
            if (k%4) pen.line(x,rim,x,rim-.0045f,.0010f,kGrid,.9f*seen*go), pen.line(x,foot,x,foot+.0045f,.0010f,kGrid,.9f*seen*go);
            else pen.line(x,rim,x,rim-(rim-foot)*go,.0014f,kGreen,.75f*seen);
            ++n;
        }
        if (v>0 && v<1) {
            const float y=top-2*kHigh*v;
            if (k%4) pen.line(-kWide,y,-kWide+.0045f,y,.0010f,kGrid,.9f*seen*go), pen.line(kWide,y,kWide-.0045f,y,.0010f,kGrid,.9f*seen*go);
            else pen.line(-kWide,y,-kWide+2*kWide*go,y,.0014f,kGreen,.75f*seen);
            ++n;
        }
    }
}

// Two hairs run to the player's place and corners close round it
void place(Pen& pen,float at,const Cues& cue,const Map& map,float seen) {
    const float t=ramp(at,cue.place[0],cue.place[1]), in=ease(t,0,.75f);
    if (t<=0 || seen<=0) return;
    const float foot=map.up-kHigh, rim=std::min(map.up+kHigh,kGlass[3]-.0075f);
    // (what is left of a line on the glass)
    const auto line=[&](float x0,float y0,float x1,float y1,float w,float alpha) {
        const auto in=[](float v,float low,float high) { return v>=low && v<=high; };
        if (y0==y1 ? !in(y0,foot,rim) : !in(x0,-kWide,kWide)) return;
        pen.line(std::clamp(x0,-kWide,kWide),std::clamp(y0,foot,rim),std::clamp(x1,-kWide,kWide),std::clamp(y1,foot,rim),w,kPale,alpha);
    };
    const float x=kWide-(kWide-map.x)*in, y=foot+(map.y-foot)*in, hair=.65f*seen*(1-ramp(t,.75f,1));
    line(x,foot,x,rim,.0010f,hair), line(-kWide,y,kWide,y,.0010f,hair);
    const float r=.0115f+.030f*(1-in), arm=.0055f, w=.0016f, seenAt=seen*ramp(t,0,.2f);
    for (float a:{-1.f,1.f}) for (float b:{-1.f,1.f}) {
        const float cx=map.x+a*r, cy=map.y+b*r;
        line(cx+a*w/2,cy,cx-a*arm,cy,w,seenAt), line(cx,cy-b*w/2,cx,cy-b*arm,w,seenAt);
    }
    if (t>=.75f) pen.quad(map.x-.0022f,map.y-.0022f,map.x+.0022f,map.y+.0022f,kPale,seen);
}
}

bool Boot::update(bool held,bool map,float wait,double time) {
    const float dt=before<0 ? 0.f : std::clamp(float(time-before),0.f,.1f);
    before=time;
    if (!on || (closed && held)) {
        on=held && !map;
        at=after=reached=0, shown=closed=told=false, full=!known, since=time;
        return on;
    }
    if (!shown && !closed) {
        if (map) shown=known=true, reached=at, at=1;
        else if (!held) closed=true;
        // As much of the way as this picture has of the time that is left. Unknown, it goes on looking for satellites.
        else if (wait>=0) at+=(1-at)*std::min(1.f,dt/std::max(wait,1e-4f));
        else at=std::max(at,std::min(at+dt/3,full ? .60f : .48f));
    } else after+=dt;
    on=after<.3f;
    return on;
}

bool Boot::fix() {
    if (told || shown || closed || at<(full ? kFull : kAgain).place[1]) return false;
    return told=true;
}

namespace {
// A small piezo sounder heard through its housing: 2.35 kHz for 85 ms, soft edges, weak overtones, at most -20 dB. Ours, not the game's.
void beep() {
    auto* mixer=MMI::AudioMixer();
    if (!mixer) return;
    static const auto sound=[] {
        constexpr int rate=audio::Mixer::kOutputRate;
        constexpr float turn=6.2831853f*2350;
        std::vector<int16_t> pcm(size_t(rate)*16/100*2);
        for (size_t i=0;i<pcm.size()/2;++i) {
            const float t=float(i)/float(rate);
            const float level=t<.085f ? (.5f-.5f*std::cos(3.1415927f*std::min(1.f,t/.004f)))*(1-.18f*t/.085f)
                                      : .82f*std::exp((.085f-t)/.007f)*std::min(1.f,(.16f-t)/.01f);
            const float wave=std::sin(turn*t)+.16f*std::sin(2*turn*t+.4f)+.09f*std::sin(3*turn*t+1.1f);
            pcm[2*i]=pcm[2*i+1]=int16_t(std::lround(wave*level*.085f*32767));
        }
        return pcm;
    }();
    const float loud=MMI::gAudioVolumes.master*gfMMIAVolumeEffects;
    mixer->SetPcmGain(loud,loud);
    mixer->QueuePcm(sound.data(),sound.size()/2);
}
}

void draw(render::DisplayList& list,const scene::Mat4& screen,const FontRef& f,const Map& map,const std::function<void(float)>& roll) {
    static Pen pen;
    static render::DisplayList card;
    pen.flat.clear(), pen.words.clear(), card.clear();
    const double time=xr::displaySample.time;
    if (boot.fix()) beep();
    const auto& b=boot;
    const Cues& cue=b.full ? kFull : kAgain;
    const float at=b.at;
    if (b.closed) pen.quad(kGlass[0],kGlass[1],kGlass[2],kGlass[3],kDark,.9f*ramp(b.after,0,.1f));
    else if (b.shown) place(pen,1,cue,map,map.page ? 1-ramp(b.after,0,.25f) : 0);
    else {
        const float part=ramp(at,cue.map,1), light=lamp(ramp(at,0,cue.light));
        if (map.page && part>0) roll(part);
        pen.quad(kGlass[0],kGlass[1],kGlass[2],kGlass[3],kDark,.92f*(1-light));
        int found=0;
        if (f.font && light>.3f) {
            const Font& font=*f.font;
            if (b.full) tests(pen,font,at,cue);
            found=sky(pen,font,at,cue,time);
            const bool testing=at<cue.sky[0], fixed=at>=cue.place[1];
            const char16_t* says=testing ? u"Self test" : fixed ? u"Position found" : u"Searching for satellites";
            pen.text(font,menutext::Tr(says),-.128f,kBar,.0148f,.175f,kPale,testing && !b.full ? 0 : 1);
            char figures[32]="";
            if (fixed) std::snprintf(figures,sizeof figures,"%05d %05d",map.east,map.north);
            else if (!testing) std::snprintf(figures,sizeof figures,"%d / %d",found,int(std::size(kSky)));
            pen.ascii(font,figures,.128f,kBar,.0148f,kPale,1,1);
        }
        const float top=map.up+kHigh, edge=top-2*kHigh*part;
        grid(pen,at,cue,map,1);
        place(pen,at,cue,map,1);
        // The map rolls out behind a bright line
        if (map.page && part>0 && part<1) {
            pen.quad(-kWide,edge,kWide,std::min(edge+.022f,top),kGreen,.38f,0);
            pen.quad(-kWide,edge-.0009f,kWide,edge+.0009f,kPale,.95f);
        }
    }
    render::Material2D ink;
    ink.space=render::Space2D::Frame;
    ink.blend.enable=true;
    if (!pen.flat.empty()) render::DrawTriangles2D(card,ink,pen.flat.data(),pen.flat.size());
    if (!pen.words.empty() && f.surface) {
        ink=f.surface->material;
        ink.space=render::Space2D::Frame;
        ink.blend.enable=true;
        render::DrawTriangles2D(card,ink,pen.words.data(),pen.words.size());
    }
    spatial::mount(list,card,Mul(scene::PoseMatrix({},{0,0,kOver}),screen),1,0,0);
}

}
#endif
