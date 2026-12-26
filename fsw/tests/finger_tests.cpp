// Verify the patch on the private install, as it lies there and as a prepared level holds it. No reference geometry in fixtures.
#include "assets/vfs.h"
#include "bolt/mmifile.h"
#include "game/avatar.h"
#include "import/pc/files.h"
#include "import/pc/scene.h"
#include "main/scene_pak.h"
#include "prepared/records.h"
#include <set>
using namespace fsw;
using namespace fsw::game;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1;} } while (0)

int main() {
    auto root=std::getenv("FSW_TEST_INSTALL");
    if (!root) return 77;
    MMI::SetBOLTPath(root);
    int count=0,numbered=0;
    auto names=ListFSWPaks();
    if (pc::installed()) {
        names.clear();
        for (auto& name:assets::List(MMI::GetBOLTPath()/"Chapters"))
            if (name.ends_with(".PAK")) names.push_back("Chapters/"+name);
    }
    for (auto& name:names) {
        PakView pak;
        CHECK(pak.Load(pc::installed() ? pc::readFile(name) : ReadFSWFile(name.c_str())));
        scene::Scene sc;
        RecordPakNames(pak);
        auto info=pak.Pc() ? pc::buildScene(*pak.Pc(),sc,false,false) : BuildScene(pak,&sc,false,false);
        CHECK(info.ok);
        FingerSkins skins;
        auto before=sc.meshes.size();
        importFingers(sc,skins);
        CHECK(sc.meshes.size()==before+skins.size());
        for (auto& n:sc.nodes) {
            if (n.nameCrc!=CalcLowerCRC("us01_body_lod1") || n.mesh<0) continue;
            if (!skins.count(n.mesh)) {
                // A civilian reuses the body node name on a mitten.
                bool civilian=false;
                int root=n.parent;
                const auto* own=pak.Pc();
                const uint32_t table=own ? own->tableOffset(pc::Pak::NamedMesh) : pak.Header(0xec);
                const uint32_t templates=own ? own->count(pc::Pak::NamedMesh) : pak.Header(0x164);
                for (unsigned i=0;i<templates;++i) {
                    uint32_t pair[2];
                    std::memcpy(pair,pak.Main()+table+8*i,8);
                    if (own) pair[1]=own->mainOffset(pair[1]);
                    auto it=std::find(info.nodeOffset.begin(),info.nodeOffset.end(),pair[1]);
                    if (it==info.nodeOffset.end()) continue;
                    for (int k=int(it-info.nodeOffset.begin());k>=0;k=sc.nodes[k].sibling)
                        if (k==root) {
                            auto label=InvertCRC(pair[0]);
                            civilian=label && std::string_view(label).starts_with("CV_");
                        }
                }
                CHECK(civilian);
                continue;
            }
            ++count;
            auto& rig=skins.at(n.mesh);
            auto& original=sc.meshes[n.mesh];
            auto& posed=sc.meshes[rig.mesh];
            CHECK(original.prims.size()==posed.prims.size());
            std::set<unsigned> weights;
            for (size_t i=0;i<posed.prims.size();++i) {
                auto& p=posed.prims[i];
                auto& src=original.prims[i];
                if (p.geometry==src.geometry) continue;
                CHECK(p.colours==src.colours && p.geometry->indices==src.geometry->indices);
                CHECK(p.geometry->vertices.size()==src.geometry->vertices.size());
                for (size_t j=0;j<p.geometry->vertices.size();++j) {
                    auto& v=p.geometry->vertices[j];
                    CHECK(!std::memcmp(v.pos,src.geometry->vertices[j].pos,sizeof v.pos));
                    for (unsigned k=0;k<((v.flags>>8)&3);++k) {
                        CHECK(v.bones[k]<n.bones.size()+32);
                        if (v.bones[k]>=n.bones.size()) weights.insert(v.bones[k]);
                    }
                }
            }
            CHECK(weights.size()==32);
            for (auto& joints:rig.joint) {
                scene::Vec3 dir[15]{};
                scene::Mat4 out[16];
                avatar::articulate(joints,{},dir,out);
                for (auto& matrix:out) CHECK(Dot(matrix.Translation(),matrix.Translation())==0);
                for (int d=0;d<5;++d) {
                    int i=3*d;
                    dir[i]=scene::Normalize(scene::Cross(joints[d][1]-joints[d][0],{0,1,0}));
                    avatar::articulate(joints,{},dir,out);
                    auto a=TransformPoint(joints[d][0],out[i+1]);
                    auto b=TransformPoint(joints[d][1],out[i+1]);
                    CHECK(scene::ik::distance(a-joints[d][0])<1e-5f);
                    CHECK(Dot(scene::Normalize(b-a),dir[i])>.999f);
                    CHECK(scene::ik::distance(b-TransformPoint(joints[d][1],out[i+2]))<1e-5f);
                    int other=(d+1)%5;
                    CHECK(scene::ik::distance(out[3*other+3].Translation())==0);
                    dir[i]={};
                }
                scene::Vec3 tracked[26]{};
                for (int d=0;d<5;++d) for (int k=0;k<3;++k) {
                    int j=2+5*d+k;
                    dir[3*d+k]={0,0,-.025f};
                    tracked[j+1]=tracked[j]+dir[3*d+k];
                }
                avatar::articulate(joints,{},dir,out,tracked);
                for (int d=0;d<5;++d) for (int k=0;k<3;++k) {
                    auto m=out[1+3*d+k];
                    auto end=TransformPoint(joints[d][k+1],m);
                    CHECK(scene::ik::distance(end-tracked[3+5*d+k])<1e-5f);
                }
            }
        }
        // A prepared level merges equal vertices and numbers them anew: the same hands, vertex by vertex of every triangle.
        for (auto& [mesh,rig]:skins) for (auto& p:sc.meshes[mesh].prims) {
            if (p.kind!=scene::PrimitiveKind::Skinned || !p.geometry) continue;
            auto g=std::make_shared<scene::MeshGeometry>();
            auto c=std::make_shared<scene::MeshColours>();
            prepared::Buffer bytes;
            CHECK(prepared::encodeMesh(*p.geometry,*p.colours,bytes) && prepared::decodeMesh(bytes,*g,*c));
            numbered+=g->indices!=p.geometry->indices;
            p.geometry=g;
            p.colours=c;
        }
        FingerSkins loaded;
        importFingers(sc,loaded);
        CHECK(loaded.size()==skins.size());
        for (auto& [mesh,rig]:skins) {
            auto& other=loaded.at(mesh);
            CHECK(!std::memcmp(rig.joint,other.joint,sizeof rig.joint));
            for (size_t i=0;i<sc.meshes[mesh].prims.size();++i) {
                auto a=sc.meshes[rig.mesh].prims[i].geometry,b=sc.meshes[other.mesh].prims[i].geometry;
                CHECK(bool(a)==bool(b));
                if (!a) continue;
                CHECK(a->indices.size()==b->indices.size());
                for (size_t k=0;k<a->indices.size();++k)
                    CHECK(!std::memcmp(&a->vertices[a->indices[k]],&b->vertices[b->indices[k]],sizeof(render::MeshVertex)));
            }
        }
    }
    std::printf("%d articulated skins, %d numbered anew when prepared\n",count,numbered);
    CHECK(count>0 && numbered>0);
}
