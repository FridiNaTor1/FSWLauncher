#include "game/vr_prop.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <future>
#include <cstring>
#include <utility>
#include "mmi/system.h"
#include "render/stereo.h"
#include "binoculars_data.h"
#include "binoculars_finish.h"
#include "receiver_data.h"
#include "receiver_finish.h"
#include "handset_data.h"
#include "handset_finish.h"
#include "glove_data.h"
#include "glove_finish.h"
#include "carbine_data.h"
#include "carbine_finish.h"
#include "saw_data.h"
#include "saw_finish.h"
#include "marksman_data.h"
#include "marksman_finish.h"
#include "launcher_data.h"
#include "trainer_data.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "../third_party/stb/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fsw::game::prop {
using namespace scene;
namespace {
constexpr size_t kLevels=6;
struct Part { uint32_t first=0,count=0; };
constexpr size_t kJoints=5*4*12, kSkin=8;  // bytes of a glove's joints, and of a corner's bones and weights

// What one step of a stream's positions is
float metres(std::span<const unsigned char> mesh) { return float(1u<<std::min(mesh[10],(unsigned char)8))/64000.f; }

// A stream of tools/vr-equipment/kit.py (its words say what is where) and the texture that belongs to it
struct Files {
    std::vector<uint8_t> corners, paint;
    std::vector<uint32_t> indices;
    std::vector<Part> parts;
    std::vector<std::vector<uint32_t>> levels;
    int width=0,height=0;
    bool borrows=false;  // it has none of its own

    Files(std::span<const unsigned char> mesh, std::span<const unsigned char> png, bool bends=false) {
        const auto word=[&](size_t at) { return unsigned(mesh[at] | mesh[at+1]<<8); };
        const auto number=[&](size_t at) { return float(int16_t(word(at)))/32767.f; };
        if (mesh.size()<12 || std::memcmp(mesh.data(),"PRP1",4)) return;
        const size_t many=word(4), triangles=word(6), pieces=word(8);
        const float metre=metres(mesh);
        size_t at=12+8*pieces;
        if (mesh.size()!=at+28*many+6*triangles+(bends ? kJoints+kSkin*many : 0)) return;
        std::vector<render::MeshVertex> vertices(many);
        std::vector<uint32_t> tints;
        for (auto& v:vertices) {
            for (int k=0;k<3;++k) v.pos[k]=int16_t(word(at+2*k))*metre, v.normal[k]=number(at+6+2*k);
            v.uv[0]=word(at+20)/4096.f;
            v.uv[1]=word(at+22)/4096.f;
            if (v.uv[0]>1.5f) v.uv[1]-=2;  // (glass)
            v.uv[2]=number(at+12);
            v.uv[3]=number(at+14);
            v.uvLightmap[0]=number(at+16);
            v.uvLightmap[1]=number(at+18);
            tints.push_back(word(at+24) | word(at+26)<<16);
            at+=28;
        }
        for (size_t i=0;i<3*triangles;++i,at+=2) indices.push_back(word(at));
        for (size_t i=0;i<pieces;++i) parts.push_back({word(12+8*i) | word(14+8*i)<<16,word(16+8*i) | word(18+8*i)<<16});
        if (bends) {
            at+=kJoints;
            for (auto& v:vertices) {
                std::copy_n(&mesh[at],3,v.bones);
                v.flags=uint32_t(mesh[at+3])<<8;
                for (int k=0;k<2;++k) v.weights[k]=word(at+4+2*k)/32768.f;
                at+=kSkin;
            }
            // the left hand: its bones mirror the right one's
            for (size_t i=0;i<many;++i) {
                auto v=vertices[i];
                for (int k=0;k<3;++k) v.bones[k]+=handBones;
                v.uvLightmap[1]*=-1;
                vertices.push_back(v);
                tints.push_back(uint32_t(tints[i]));
            }
            for (size_t i=0;i<3*triangles;++i) indices.push_back(indices[i]+uint32_t(many));
            parts[0].count*=2;
        }
        const auto bytes=[](const auto& from) {
            auto* b=reinterpret_cast<const uint8_t*>(from.data());
            return std::vector<uint8_t>(b,b+from.size()*sizeof from[0]);
        };
        corners=bytes(vertices);
        paint=bytes(tints);
        if ((borrows=png.empty())) return;

        int channels=0;
        auto* pixels=stbi_load_from_memory(png.data(),int(png.size()),&width,&height,&channels,4);
        if (!pixels) return;
        levels.resize(1);
        levels[0].resize(size_t(width)*height);
        std::memcpy(levels[0].data(),pixels,levels[0].size()*4);
        stbi_image_free(pixels);
        for (int a=width,b=height;levels.size()<kLevels && a>1 && b>1;a/=2,b/=2) {
            const auto& fine=levels.back();
            std::vector<uint32_t> half(size_t(a/2)*(b/2));
            for (int j=0;j<b/2;++j) for (int i=0;i<a/2;++i) {
                const uint32_t* p=&fine[size_t(2*j)*a+2*i];
                // two channels at a time
                const auto sum=[&](int shift) {
                    const auto part=[&](uint32_t c) { return c>>shift & 0xff00ffu; };
                    return (part(p[0])+part(p[1])+part(p[a])+part(p[a+1])+0x20002u)>>2 & 0xff00ffu;
                };
                half[size_t(j)*(a/2)+i]=sum(0) | sum(8)<<8;
            }
            levels.push_back(std::move(half));
        }
    }
};

class Prop {
public:
    // `lends`: the one whose texture it is painted with as well
    explicit Prop(Files files, const Prop* lends=nullptr) : parts(std::move(files.parts)) {
        if (files.levels.empty() && !(files.borrows && lends)) return;
        geometry=render::Meshes().create(std::move(files.corners),sizeof(render::MeshVertex),std::move(files.indices));
        colours=render::Meshes().create(std::move(files.paint),sizeof(uint32_t));
        texture=files.borrows ? lends->texture : render::Textures().create(files.width,files.height,std::move(files.levels));
    }

    void draw(render::DisplayList& list, std::span<const Mat4> world, const Scene& scene, int node,
              std::span<const Mat4> bones={}, std::span<const Mat4> bind={}, const Wearer& other={}) const {
        const auto& cameras=list.cameras();
        const auto camera=other.camera ? cameras.begin()+(std::min<size_t>(other.camera-1,cameras.size())) : std::ranges::find_if(cameras,[](const render::ViewCamera& c) {
            return c.scene==stereo::anchor.scene && c.proj[2][3]==1;
        });
        if (camera==cameras.end() || !texture) return;
        render::DrawState state=render::Display::defaults();
        state.combine=render::TextureCombine::Prop;
        state.texture=texture;
        state.sampler.mag=state.sampler.min=render::Filter::Linear;
        state.sampler.mipmap=state.sampler.mipLinear=true;
        state.lod.maxLevel=kLevels-1;
        state.lod.mipmap=state.lod.gradients=true;
        state.lod.nearestLevel=false;
        // (a level's fog may begin at the eyes: the sandstorm)
        state.fog=true;
        for (int k=0;k<3;++k) state.fogColour[k]=uint8_t(scene.fog.colour>>(16-8*k));
        state.depthTest=render::CompareOp::GreaterOrEqual;
        state.depthWrite=state.wide=true;
        if (other.alpha<1) {
            state.blend.enable=true;
            state.blend.src=render::BlendFactor::SrcAlpha;
            state.blend.dst=render::BlendFactor::OneMinusSrcAlpha;
        }
        // (bones go from tick to tick with the body's own)
        const bool bends=!bones.empty();
        const render::PoseId id{camera->scene,bends ? node : -1,-1,geometry,int(bones.size()),uint16_t(camera-cameras.begin()+1),bends,other.which,list.carrying};
        Mat4 view;
        std::memcpy(view.m,camera->viewMatrix,sizeof view.m);
        for (size_t i=0,next;i<world.size() && !parts.empty();i=next) {
            const auto& part=parts[std::min(i,parts.size()-1)];
            if (world[i].m[3][3]==0) { next=i+1; continue; }
            // parts that nobody moves go together
            uint32_t count=part.count;
            for (next=i+1;next<std::min(parts.size(),world.size()) && !std::memcmp(&world[i],&world[next],sizeof world[i]);++next) count+=parts[next].count;
            render::MeshUniforms u{};
            std::memcpy(u.proj,camera->proj,sizeof u.proj);
            u.frame[0]=2048-render::kFrameWidth/2.f;
            u.frame[1]=2048-render::kFrameHeight/2.f;
            u.frame[2]=scene.Viewport().fog.x;
            u.frame[3]=scene.Viewport().fog.y;
            u.mode[0]=render::kMeshLit;
            light(u,world[i],bends ? bones[0].Translation() : world[i].Translation(),scene,other.lighting<0 ? scene.LightingOf(node) : other.lighting,bends);
            u.material[3]=other.alpha;
            if (bends) {
                u.mode[2]=render::kMeshSkinned;
                u.mode[3]=list.addBones(reinterpret_cast<const float(*)[16]>(bones.data()),int(bones.size()),
                                        reinterpret_cast<const float(*)[16]>(bind.data()));
            }
            const auto place=Mul(world[i],view);
            std::memcpy(u.modelView,place.m,sizeof u.modelView);
            list.addMeshDraw(state,{geometry,colours,part.first,count,list.addMeshUniforms(u,id)});
        }
    }

private:
    std::vector<Part> parts;
    render::MeshBufferId geometry=0,colours=0;
    render::TextureId texture=0;

    // The light of the man who holds it (Scene's Sun2x, whose textures' 128 is white like the paint here): the level's own
    // and the sun's, which goes out in the shade, and up to three lamps or flashes that reach him
    static void light(render::MeshUniforms& u, const Mat4& world, Vec3 at, const Scene& scene, int lighting, bool beside) {
        const LightingSet* set=scene.lightingSets.empty() ? nullptr : &scene.lightingSets[size_t(lighting)];
        const auto put=[](float (&to)[4], Vec3 c) {
            to[0]=std::min(c.x,1.f), to[1]=std::min(c.y,1.f), to[2]=std::min(c.z,1.f);
        };
        const auto towards=[&](int lane, Vec3 to) {
            to=Normalize(to);
            for (int k=0;k<3;++k) u.dirAxis[k][lane]=Dot(world.Row(k),to);
        };
        put(u.ambient,scene.ambient*2);
        if (set) {
            put(u.dirColour[0],set->sun*2);
            for (int i=0;scene.dynamicLights && i<std::min(set->count,3);++i) {
                const auto way=set->pointPos[i]-at;
                const float far=std::sqrt(Dot(way,way));
                const auto* a=scene.pointAtten;
                if (far<1e-3f) continue;
                put(u.dirColour[1+i],set->pointColour[i]*(2/std::max(1.f,a[0]+far*(a[1]+far*a[2]))));
                towards(1+i,way);
            }
        }
        towards(0,scene.sunDirection*-1);
        // A sleeve's light ends at 1, which it has in the sun, and the glove next to it goes beyond. So that the two are as far
        // from each other in the shade, where neither gets there, the glove has a little more of the same light.
        if (beside) {
            const auto bright=[](const float (&c)[4]) { return .3f*c[0]+.6f*c[1]+.1f*c[2]; };
            const float more=1+.32f*(1-std::clamp((bright(u.dirColour[0])-bright(u.ambient))/.3f,0.f,1.f));
            for (int k=0;k<3;++k) {
                u.ambient[k]*=more;
                for (auto& c:u.dirColour) c[k]*=more;
            }
        }
        for (int k=0;k<3;++k) u.texMatrix2[0][k]=world.Row(k).y;
        constexpr float dust[]={.40f,.365f,.30f,1};
        std::copy_n(dust,4,u.material);
    }
};

// (reading a texture takes some 50 ms on a computer: on a thread of its own, from the program's start)
std::future<Files> coming[kinds];

std::span<const unsigned char> stream(Kind kind) {
    switch (kind) {
    case Binoculars: return binoculars_data;
    case Receiver: return receiver_data;
    case Handset: return handset_data;
    case Gloves: return glove_data;
    case Carbine: return carbine_data;
    case SupportGun: return saw_data;
    case Marksman: return marksman_data;
    case Launcher: return launcher_data;
    case Trainer: return trainer_data;
    default: return {};
    }
}
std::span<const unsigned char> finish(Kind kind) {
    switch (kind) {
    case Binoculars: return binoculars_finish;
    case Receiver: return receiver_finish;
    case Handset: return handset_finish;
    case Gloves: return glove_finish;
    case Carbine: return carbine_finish;
    case SupportGun: return saw_finish;
    case Marksman: return marksman_finish;
    default: return {};
    }
}
Files read(Kind kind) { return {stream(kind),finish(kind),kind==Gloves}; }

const Prop& get(Kind kind) {
    static std::optional<Prop> props[kinds];
    if (!props[kind]) {
        const auto* lends=finish(kind).empty() ? &get(Carbine) : nullptr;
        props[kind].emplace(coming[kind].valid() ? coming[kind].get() : read(kind),lends);
    }
    return *props[kind];
}
}

float brightness(const Scene& scene, int node) {
    const auto* set=scene.lightingSets.empty() ? nullptr : &scene.lightingSets[scene.LightingOf(node)];
    const auto light=(scene.ambient+(set ? set->sun*.6f : Vec3{}))*2;
    return std::clamp(light.x*.3f+light.y*.6f+light.z*.1f,0.f,1.f);
}

void begin() {
    for (int i=0;i<kinds;++i) coming[i]=std::async(std::launch::async,read,Kind(i));
}
void prepare() {
    static bool there=false;
    if (std::exchange(there,true)) return;
    const auto start=std::chrono::steady_clock::now();
    for (int i=0;i<kinds;++i) get(Kind(i));
    MMI::BootLog("VR: what the hands hold took the loading %.1f ms",
                 std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
}
std::span<const unsigned char> gloveSkin() {
    const std::span<const unsigned char> all=glove_data;
    const size_t many=glove_data[4] | glove_data[5]<<8;
    return all.last(kJoints+kSkin*many);
}
void draw(render::DisplayList& list, std::span<const Mat4,2*handBones> bones, std::span<const Mat4,2*handBones> bind,
          const Scene& scene, int node, const Wearer& other) {
    const Mat4 world;
    get(Gloves).draw(list,{&world,1},scene,node,bones,bind,other);
}
std::vector<Vec3> corners(Kind kind, int part) {
    const auto mesh=stream(kind);
    const auto word=[&](size_t at) { return unsigned(mesh[at] | mesh[at+1]<<8); };
    const auto number=[&](size_t at) { return word(at) | word(at+2)<<16; };
    if (part<0 || part>=int(word(8))) return {};
    const size_t from=12+8*word(8), indices=from+28*word(4)+2*number(12+8*part);
    std::vector<Vec3> all;
    for (size_t i=0;i<number(16+8*part);++i) {
        const size_t at=from+28*word(indices+2*i);
        const auto place=[&](int k) { return int16_t(word(at+2*k))*metres(mesh); };
        all.push_back({place(0),place(1),place(2)});
    }
    return all;
}
void draw(render::DisplayList& list, Kind kind, std::span<const Mat4> parts, const Scene& scene, int node, const Wearer& other) {
    get(kind).draw(list,parts,scene,node,{},{},other);
}
}
