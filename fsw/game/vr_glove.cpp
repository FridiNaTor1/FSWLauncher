#include <algorithm>
#include <array>
#include <map>
#include <tuple>
#include "game/vr_glove.h"
#include "game/vr_grip.h"
#include "game/vr_prop.h"
#include "scene/scene.h"
#include "sleeve_data.h"
#include "cloth_data.h"
#include "interface/crc.h"

namespace fsw::game::glove {
const bool available=true;
namespace {
unsigned sleeveWord(size_t i) { return sleeve_data[i]+256u*sleeve_data[i+1]; }
const unsigned count=sleeveWord(4),faces=sleeveWord(6);

scene::Primitive sleeves(unsigned base) {
    auto g=std::make_shared<scene::MeshGeometry>();
    auto c=std::make_shared<scene::MeshColours>();
    g->skinned=true;
    for (unsigned side=0;side<2;++side) {
        size_t at=8;
        for (unsigned i=0;i<count;++i,at+=38) {
            auto& v=g->vertices.emplace_back();
            auto src=sleeve_data+at;
            std::memcpy(v.pos,src,12);
            std::memcpy(v.normal,src+12,12);
            std::memcpy(v.uv,src+24,8);
            v.bones[0]=uint8_t(base+34+3*side+src[32]);
            v.bones[1]=uint8_t(base+34+3*side+src[33]);
            v.flags=src[32]==src[33] ? 0x100 : 0x200;
            std::memcpy(v.weights,src+34,4);
            unsigned shade=unsigned(119+25*v.normal[1]+9*v.normal[2]);
            c->rgba.push_back(0x80000000u|0x010101u*shade);
        }
        for (unsigned i=0;i<faces*3;++i,at+=2)
            g->indices.push_back(side*count+sleeveWord(at));
    }
    g->runs.push_back({0,6*faces,false});
    scene::Primitive p;
    p.kind=scene::PrimitiveKind::Skinned;
    p.geometry=std::move(g);
    p.colours=std::move(c);
    return p;
}

int fabric(scene::Scene& sc,int width,int height,std::vector<uint32_t> pixels) {
    auto& cloth=sc.textures.emplace_back();
    cloth.width=width;
    cloth.height=height;
    cloth.id=render::Textures().create(width,height,{std::move(pixels)});
    scene::MaterialDesc desc;
    desc.type=8;
    desc.b5c=1;
    desc.surfaceCount=1;
    auto& material=sc.materials.emplace_back();
    material.m=scene::CreateMaterial(desc);
    material.surfaceCount=1;
    material.surfaces[0]=int(sc.textures.size()-1);
    return int(sc.materials.size()-1);
}

// Indexed ripstop print with three independent dye sets. Both arms
// share one texture and are submitted as a single skinned draw.
int print(scene::Scene& sc,unsigned dye) {
    static_assert(sizeof(cloth_data)==3*768+512*1024);
    std::vector<uint32_t> pixels(512*1024);
    for (size_t i=0;i<pixels.size();++i) {
        auto rgb=cloth_data+768*dye+3*cloth_data[3*768+i];
        pixels[i]=0x80000000u | rgb[0] | rgb[1]<<8 | rgb[2]<<16;
    }
    return fabric(sc,512,1024,std::move(pixels));
}

// What the men of a level share: the cloth, the sleeves for a number of bones, and the skins without what these cover.
struct Wardrobe {
    using Arms=std::array<bool,256>;
    struct Cut { std::shared_ptr<const scene::MeshGeometry> from,to; bool hands=false; };
    uint32_t scene=0;
    int print[3]{-1,-1,-1};
    std::map<unsigned,scene::Primitive> sleeves;
    std::map<std::tuple<const scene::MeshGeometry*,Arms,bool>,Cut> skins;
};
Wardrobe wardrobe;

// `whole`: he is seen from outside. What joins the arms to the chest stays then: under a raised arm one would look into him.
const Wardrobe::Cut& cut(const std::shared_ptr<const scene::MeshGeometry>& skin,const Wardrobe::Arms& arms,unsigned base,bool whole) {
    auto [it,first]=wardrobe.skins.try_emplace({skin.get(),arms,whole});
    auto& cut=it->second;
    if (!first) return cut;
    auto& src=*skin;
    cut.from=cut.to=skin;
    auto hand=[&](uint32_t i){return src.vertices[i].bones[0]>=base;};
    // (at the armpit the arm may have the most of a corner without being its first bone)
    auto arm=[&](uint32_t i) {
        const auto& v=src.vertices[i];
        const int n=v.flags>>8&3;
        const float w[3]{n>1 ? v.weights[0] : 1,n>2 ? v.weights[1] : 1-v.weights[0],1-v.weights[0]-v.weights[1]};
        float share=0;
        for (int k=0;k<n;++k) if (arms[v.bones[k]]) share+=w[k];
        return share>.6f;
    };
    auto remove=[&](uint32_t i){return hand(i) || arms[src.vertices[i].bones[0]] || arm(i);};
    if (std::none_of(src.indices.begin(),src.indices.end(),remove)) return cut;
    cut.hands=std::any_of(src.indices.begin(),src.indices.end(),hand);
    auto g=std::make_shared<scene::MeshGeometry>();
    g->vertices=src.vertices;
    g->skinned=true;
    for (auto run:src.runs) {
        auto first=uint32_t(g->indices.size());
        for (unsigned i=run.first;i+2<run.first+run.count;i+=3) {
            auto tri=src.indices.data()+i;
            const int away=remove(tri[0])+remove(tri[1])+remove(tri[2]);
            if (whole ? away<3 : !away)
                g->indices.insert(g->indices.end(),tri,tri+3);
        }
        if (g->indices.size()>first)
            g->runs.push_back({first,uint32_t(g->indices.size())-first,run.culled});
    }
    cut.to=std::move(g);
    return cut;
}
}

const scene::Vec3 (&pivots())[5][4] {
    struct Hand { scene::Vec3 joint[5][4]; };
    static const Hand hand=[] {
        Hand h;
        std::memcpy(&h,prop::gloveSkin().data(),sizeof h);
        return h;
    }();
    return hand.joint;
}

scene::Vec3 size(const scene::Vec3 (&p)[26],float holds) {
    using scene::Vec3;
    const auto far=[](Vec3 v) { return std::sqrt(Dot(v,v)); };
    const auto& own=pivots();
    const auto middle=[](const Vec3& a,const Vec3& b,const Vec3& c,const Vec3& d) { return (a+b+c+d)*.25f; };
    const float length=std::clamp(far(middle(p[7],p[12],p[17],p[22])-p[1])/far(middle(own[1][0],own[2][0],own[3][0],own[4][0])),.76f,1.15f);
    const float width=std::clamp(far(p[7]-p[22])/far(own[1][0]-own[4][0]),.9f*length,1.18f*length);
    const auto held=[&](float v) { return v+(1-v)*holds; };
    return {held(width),held(length),held((width+length)*.5f)};
}

void fitDigits(scene::Vec3 (&p)[26]) {
    // The tracker measures bare hands. Give adjacent padded joints room
    // while retaining the direction of the measured gap on either hand.
    using scene::Vec3;
    auto length=[](Vec3 v) { return std::sqrt(Dot(v,v)); };
    constexpr float kLies=.016f, kRests=.0165f;  // two gloved segments on each other; the thumb on a finger
    constexpr float clearance[]={.020f,.018f,.016f,.015f};
    for (int pass=0;pass<3;++pass) {
        for (int d=0;d<3;++d) for (int k=0;k<4;++k) {
            auto& a=p[7+5*d+k];
            auto& b=p[12+5*d+k];
            auto gap=b-a;
            float distance=length(gap);
            if (distance>=clearance[k] || distance<1e-6f) continue;
            auto move=gap*(.5f*(clearance[k]-distance)/distance);
            a=a-move;
            b=b+move;
        }
    }
    // Pinch fixtures leave a few millimetres of air between the tips.
    // Close that gap progressively, distributing the reach over the last
    // two segments.
    auto close=[&](int tip,Vec3 delta) {
        p[tip-1]=p[tip-1]+delta*.45f;
        p[tip]=p[tip]+delta;
    };
    auto gap=p[10]-p[5];
    float separation=length(gap);
    if (separation<.018f) {
        float weight=std::clamp((.018f-separation)/.007f,0.f,1.f);
        close(5,gap*(.5f*weight));
        close(10,gap*(-.5f*weight));
    }
    const auto off=[&](Vec3 at,Vec3 a,Vec3 b) {
        const auto axis=b-a;
        const float squared=Dot(axis,axis);
        return squared<1e-8f ? Vec3{1,0,0} : at-(a+axis*std::clamp(Dot(at-a,axis)/squared,0.f,1.f));
    };
    // In a fist the last segment lies on the first: leather on leather, with no light between them
    for (int d=1;d<5;++d) {
        auto* f=p+2+5*d;
        for (int k:{2,3}) {
            const auto gap=off(f[k],f[0],f[1]);
            const float distance=length(gap);
            if (distance>kLies && distance<.027f)
                f[k]=f[k]-gap*(std::min(distance-kLies,.027f-distance)/distance);
        }
    }
    // and the thumb's first segment on the index finger's end: else there is a hole between them
    if (length(off(p[9],p[7],p[8]))<.0265f) {
        Vec3 gap;
        float near=1;
        for (int i=0;i<=8;++i) {
            const auto way=off(p[3]+(p[4]-p[3])*(i/8.f),p[9],p[10]);
            if (const float far=length(way);far<near) near=far, gap=way;
        }
        if (near>.004f && near<.030f) {
            const auto move=gap*((near<kRests ? kRests-near : -std::min(near-kRests,.030f-near))/near);
            p[3]=p[3]+move, p[4]=p[4]+move*.8f;
        }
    }
    // The thumb's tip lies on what it is close to of the first two fingers' middle segments, not in it
    if (separation>=.018f) for (int pass=0;pass<2;++pass) for (int d=1;d<3;++d) {
        const auto* f=p+2+5*d;
        const auto gap=off(p[5],f[1],f[2]);
        const float distance=length(gap);
        if (distance>1e-4f && distance<.028f)
            close(5,gap*((distance<kRests ? kRests-distance : -std::min(distance-kRests,.028f-distance))/distance));
    }
}

void draw(render::DisplayList& list,std::span<const scene::Mat4,40> hands,const scene::Scene& sc,int node,const prop::Wearer* other) {
    using scene::Mat4;
    using scene::Vec3;
    constexpr int many=prop::handBones, half=17, wrist=32;
    static const std::array<Mat4,2*many> bind=[] {
        std::array<Mat4,2*many> all;
        for (int side=0;side<2;++side) for (int d=0;d<5;++d) for (int k=0;k<3;++k)
            for (int i:{1,half}) {
                const auto at=pivots()[d][k];
                auto& m=all[many*side+i+3*d+k];
                m.m[3][0]=-at.x, m.m[3][1]=-at.y, m.m[3][2]=-at.z;
            }
        return all;
    }();
    // A joint's skin passes over a bone that stands half way between its two, so it stays as thick as they are
    const auto between=[](const Mat4& a,const Mat4& b,Vec3 pivot) {
        Mat4 m;
        for (int i=0;i<3;++i) {
            const auto p=a.Row(i), q=b.Row(i), sum=p+q;
            const float far=std::sqrt(Dot(sum,sum));
            const auto row=far>1e-4f ? sum*((std::sqrt(Dot(p,p))+std::sqrt(Dot(q,q)))/(2*far)) : q;
            m.m[i][0]=row.x, m.m[i][1]=row.y, m.m[i][2]=row.z;
        }
        const auto at=TransformPoint(pivot,b)-TransformVector(pivot,m);
        m.m[3][0]=at.x, m.m[3][1]=at.y, m.m[3][2]=at.z;
        return m;
    };
    // What is inside a closed joint is pressed out, and the web beside the thumb goes up against a closed index finger: a fist
    // has no holes. (Round a thing the fingers are fitted as they are)
    const auto folded=[](const Mat4& a,const Mat4& b,float from,float to) {
        const float t=std::clamp((1-Dot(Normalize(a.Row(1)),Normalize(b.Row(1)))-from)/(to-from),0.f,1.f);
        return t*t*(3-2*t);
    };
    const auto press=[](Mat4& m,int way,float more,Vec3 stays) {
        const auto was=TransformPoint(stays,m);
        for (int k=0;k<3;++k) m.m[way][k]*=1+more;
        const auto off=was-TransformPoint(stays,m);
        m.m[3][0]+=off.x, m.m[3][1]+=off.y, m.m[3][2]+=off.z;
    };
    constexpr float pressed[]={1.1f,1,.3f};
    std::array<Mat4,2*many> bones;
    for (int side=0;side<2;++side) {
        const float free=other ? 1 : 1-std::clamp(grip::hands[side].weight,0.f,1.f);
        const auto* from=&hands[16*side];
        auto* to=&bones[many*side];
        std::copy_n(from,16,to);
        to[16]=hands[32+side];
        for (int d=0;d<5;++d) for (int k=0;k<3;++k)
        {
            const auto& before=from[k ? 3*d+k : 0];
            const auto& after=from[1+3*d+k];
            auto& m=to[half+3*d+k]=between(before,after,pivots()[d][k]);
            if (d) press(m,2,pressed[k]*folded(before,after,.5f,1.3f)*free,pivots()[d][k]+Vec3{0,0,.009f});
        }
        // (and it is dark in there: prop.vert)
        for (int d=1;d<5;++d) {
            const float shut=.9f*folded(from[1+3*d],from[2+3*d],.6f,1.5f)*free;
            for (int k=0;k<3;++k) to[1+3*d+k].m[2][3]=shut, to[half+3*d+k].m[2][3]=k ? shut : .5f*shut;
        }
        press(to[half],1,.42f*folded(from[0],from[4],.35f,.85f)*free,pivots()[0][0]);
        to[wrist]=between(to[16],to[0],{});
    }
    prop::draw(list,bones,bind,sc,node,other ? *other : prop::Wearer{});
}

int prepare(scene::Scene& sc,const FingerRig& rig,int node,bool whole) {
    int& known=whole ? rig.whole : rig.detail;
    if (known>=0) return known;
    auto mesh=sc.meshes[rig.mesh];
    unsigned base=unsigned(mesh.bind.size());
    if (base+40>256) return -1;
    if (wardrobe.scene!=sc.Number()) wardrobe={}, wardrobe.scene=sc.Number();
    // Bind order varies by soldier and by edition. Locate the two
    // shoulder and elbow roots on this instance before cutting the skin.
    Wardrobe::Arms arms{};
    int found=0;
    if (node>=0 && sc.nodes[node].bones.size()==base) {
        for (unsigned i=0;i<base;++i) {
            int b=sc.nodes[node].bones[i];
            if (b<0) continue;
            auto key=sc.nodes[b].nameCrc;
            arms[i]=key==CalcLowerCRC("sld1_ct_rt_humerus_root") || key==CalcLowerCRC("sld1_ct_rt_ulna") ||
                    key==CalcLowerCRC("sld1_ct_lf_humerus_root") || key==CalcLowerCRC("sld1_ct_lf_ulna");
            if (arms[i]) ++found;
        }
    }
    const bool sleeved=found==4 && sizeof(sleeve_data)==8+38*count+6*faces;
    if (!sleeved) arms={};
    bool hands=false;
    for (auto& p:mesh.prims) {
        if (!p.geometry || p.kind!=scene::PrimitiveKind::Skinned) continue;
        const auto& bare=cut(p.geometry,arms,base,whole);
        hands|=bare.hands;
        p.geometry=bare.to;
    }
    if (!hands) return -1;
    auto wear=[&](auto& worn,auto make,int material) {
        auto [it,first]=worn.try_emplace(base);
        if (first) it->second=make(base);
        mesh.prims.push_back(it->second);
        mesh.prims.back().material=material;
    };
    if (sleeved) {
        unsigned dye=rig.uniform==CalcLowerCRC("US_ch_Rangers_01") ? 1 :
            (rig.uniform==CalcLowerCRC("US_ch_BritshSAS_01") || rig.uniform==CalcLowerCRC("US_ch_BritshSAS_02")) ? 2 : 0;
        auto& printed=wardrobe.print[dye];
        if (printed<0) printed=print(sc,dye);
        wear(wardrobe.sleeves,sleeves,printed);
    }
    known=int(sc.meshes.size());
    sc.meshes.push_back(std::move(mesh));
    return known;
}
}
