#include "game/vr_glove.h"
#include "interface/crc.h"
#include "scene/scene.h"
#include <set>
using namespace fsw;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1;} } while (0)

int main() {
    // Two separate primitives, a permuted bind order and a shared torso.
    scene::Scene s;
    s.nodes.resize(6);
    s.nodes[0].bones={5,2,3,1,4};
    s.nodes[1].nameCrc=CalcLowerCRC("sld1_ct_lf_humerus_root");
    s.nodes[2].nameCrc=CalcLowerCRC("sld1_ct_rt_ulna");
    s.nodes[3].nameCrc=CalcLowerCRC("sld1_ct_lf_ulna");
    s.nodes[4].nameCrc=CalcLowerCRC("sld1_ct_rt_humerus_root");
    s.meshes.emplace_back().bind.resize(5);
    for (int bone:{4,5}) {
        auto g=std::make_shared<scene::MeshGeometry>();
        g->vertices.resize(4);
        g->vertices[3].bones[0]=bone;
        g->indices={0,1,2,1,2,3};
        g->runs={{0,6,false}};
        auto& p=s.meshes.front().prims.emplace_back();
        p.kind=scene::PrimitiveKind::Skinned;
        p.geometry=g;
    }
    CHECK(s.textures.empty());
    std::set<uint32_t> prints;
    for (auto name:{"US_ch_usdesert_03","US_ch_Rangers_01","US_ch_BritshSAS_02"}) {
        game::FingerRig rig;
        rig.mesh=0;
        rig.uniform=CalcStrCRC(name);
        int id=game::glove::prepare(s,rig,0);
        CHECK(id>0 && game::glove::prepare(s,rig,0)==id);
        auto& parts=s.meshes[id].prims;
        CHECK(parts.size()==3);
        for (int i:{0,1}) {
            CHECK(parts[i].geometry->indices.size()==3);
            CHECK(s.meshes[0].prims[i].geometry->indices.size()==6);
        }
        auto& sleeves=*parts.back().geometry;
        CHECK(sleeves.skinned && sleeves.indices.size()>=30000);
        CHECK(sleeves.vertices.size()==parts.back().colours->rgba.size());
        std::set<unsigned> used;
        for (auto i:sleeves.indices) {
            CHECK(i<sleeves.vertices.size());
            auto& v=sleeves.vertices[i];
            CHECK(v.weights[0]>0 && v.weights[0]<=1);
            CHECK(v.uv[0]>=0 && v.uv[0]<=1 && v.uv[1]>=0 && v.uv[1]<=1);
            CHECK(v.bones[0]>=39 && v.bones[1]<45);
            CHECK((v.bones[0]-39)/3==(v.bones[1]-39)/3);
            used.insert(v.bones[0]);
        }
        CHECK(used.size()==6);
        int surface=s.materials[parts.back().material].surfaces[0];
        auto* image=render::Textures().get(s.textures[surface].id);
        CHECK(image && image->width==512 && image->height==1024);
        CHECK(image->levels.front().size()==512*1024);
        prints.insert(CalcCRC(image->levels.front().data(),512*1024*4));
    }
    CHECK(prints.size()==3);
}
