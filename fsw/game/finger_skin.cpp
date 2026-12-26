#include "game/finger_skin.h"
#include "interface/crc.h"
#include "scene/scene.h"
#include <algorithm>
#include <array>
#include <bit>
#include <map>
#include "data/finger_patch.h"
#include "bolt/mmifile.h"
#include "platform/iso9660.h"

namespace fsw::game {
// A skin is known by its triangles' corners, in their order. Its vertices are no mark: a prepared level has equal ones
// merged and numbers them as the triangles use them (prepared/records.cpp, the launcher's vita_scene.cpp).
uint32_t fingerKey(const scene::MeshGeometry& g) {
    uint32_t hash=0;
    for (auto i:g.indices) hash=CalcCRC(g.vertices[i].pos,sizeof g.vertices[i].pos,hash);
    return hash;
}

namespace {
using namespace fsw::finger;

// Read once per level, outside scene submission. Old and loose installs
// use the embedded weights. The render patch never enters the sync hash.
struct Installed {
    std::vector<uint8_t> bytes;
    std::unordered_map<uint32_t,std::vector<Weight>> entries;
    Installed() {
        iso::ImageFile file;
        auto root=MMI::GetBOLTPath();
#ifdef __vita__
        root/="vita";
#endif
        if (!file.open(root/path) || file.size()<4 || file.size()>1024*1024) return;
        bytes.resize(file.size());
        if (!file.read(0,bytes.data(),bytes.size()) || std::memcmp(bytes.data(),"FSH2",4)) return;
        auto word=[&](size_t i){return uint32_t(bytes[i]) | uint32_t(bytes[i+1])<<8;};
        for (size_t i=4;i+6<=bytes.size();) {
            auto key=word(i)|(word(i+2)<<16);
            size_t count=word(i+4);
            i+=6;
            if (count>(bytes.size()-i)/4) return;
            auto& rows=entries[key];
            for (size_t j=0;j<count;++j,i+=4) {
                if (bytes[i+2]>1) { entries.clear(); return; }
                rows.push_back({uint16_t(word(i)),bytes[i+2],bytes[i+3]});
            }
        }
    }
    std::span<const Weight> find(uint32_t key) const {
        if (auto it=entries.find(key);it!=entries.end()) return it->second;
        auto t=std::lower_bound(std::begin(tables),std::end(tables),key,
            [](const Table& entry,uint32_t value){return entry.key<value;});
        return t!=std::end(tables) && t->key==key ? t->weights : std::span<const Weight>{};
    }
};

using scene::Vec3;
struct Centre {
    Vec3 sum;
    unsigned count=0;
    void add(Vec3 p) { sum=sum+p; ++count; }
    Vec3 mean() const { return sum*(1.f/count); }
};

using Place=std::array<uint32_t,3>;
Place place(const render::MeshVertex& v) { return std::bit_cast<Place>(v.pos); }

// The two terminals of each fingertip and the ring at the middle joint
// define its axis. Fit to the installed skin, including the curled binds.
std::shared_ptr<const scene::MeshGeometry> patch(const scene::MeshGeometry& src,unsigned first,FingerRig& rig,const Installed& installed) {
    auto weights=installed.find(fingerKey(src));
    if (weights.empty()) return {};
    auto g=std::make_shared<scene::MeshGeometry>();
    g->vertices=src.vertices;
    g->indices=src.indices;
    g->runs=src.runs;
    g->skinned=true;
    // One corner stands for every vertex at its place.
    std::map<Place,Weight> hands;
    Centre centres[2][16]{};
    for (auto w:weights) {
        if (w.corner>=g->indices.size()) return {};
        const auto& v=g->vertices[g->indices[w.corner]];
        if (!hands.emplace(place(v),w).second) continue;
        Vec3 p{v.pos[0],v.pos[1],v.pos[2]};
        centres[w.side][w.blend&15].add(p);
        if (w.blend>>4) centres[w.side][w.blend>>4].add(p);
    }
    for (auto& v:g->vertices) {
        auto it=hands.find(place(v));
        if (it==hands.end()) continue;
        int a=it->second.blend&15,b=it->second.blend>>4;
        auto base=first+16*it->second.side;
        // Knuckles share the web with the palm, the middle ring blends
        // the adjacent phalanges. Keep the cuff's original ulna weights.
        v.bones[0]=uint8_t(base+a);
        v.bones[1]=uint8_t(base+(b ? b : a%3==2 ? a-1 : 0));
        v.weights[0]=.5f;
        v.weights[1]=0;
        v.flags=(v.flags&~0x300u)|(a%3 ? 0x200u : 0x100u);
    }
    for (int s=0;s<2;++s) for (int d=0;d<5;++d) {
        auto& joint=rig.joint[s][d];
        auto ring=&centres[s][1+d*3];
        if (!centres[s][0].count || !ring[0].count || !ring[1].count || !ring[2].count) return {};
        joint[0]=ring[0].mean();
        joint[1]=ring[1].mean();
        joint[3]=ring[2].mean();
        // Split the last span in the intermediate:distal length ratio
        // of the open tracking fixture. The thumb already has an IP ring.
        if (d) joint[2]=joint[1]+(joint[3]-joint[1])*.60f;
        else {
            joint[2]=joint[1];
            joint[1]=joint[0];
            joint[0]=joint[1]+(centres[s][0].mean()-joint[1])*.65f;
        }
    }
    return g;
}
}

void importFingers(scene::Scene& sc,FingerSkins& skins) {
    const Installed installed;
    // Soldiers share their skins' geometry, each has a mesh of his own.
    struct Made { FingerRig rig; std::shared_ptr<const scene::MeshGeometry> geometry; };
    std::map<std::pair<const scene::MeshGeometry*,size_t>,Made> made;
    const auto near=CalcLowerCRC("us01_body_lod1"), middle=CalcLowerCRC("us01_body_lod2");
    for (auto& n:sc.nodes) {
        if ((n.nameCrc!=near && n.nameCrc!=middle) || n.mesh<0 || skins.count(n.mesh)) continue;
        auto& src=sc.meshes[n.mesh];
        if (!src.skin || src.palette || src.bind.size()+32>256) continue;
        for (size_t i=0;i<src.prims.size();++i) {
            const auto& prim=src.prims[i];
            if (prim.kind!=scene::PrimitiveKind::Skinned || !prim.geometry) continue;
            auto [it,first]=made.try_emplace({prim.geometry.get(),src.bind.size()});
            auto& [rig,geometry]=it->second;
            if (first) geometry=patch(*prim.geometry,unsigned(src.bind.size()),rig,installed);
            if (!geometry) continue;
            auto mesh=src;
            mesh.prims[i].geometry=geometry;
            rig.mesh=int(sc.meshes.size());
            skins.emplace(n.mesh,rig);
            sc.meshes.push_back(std::move(mesh));
            break;
        }
    }
}
} // namespace fsw::game
