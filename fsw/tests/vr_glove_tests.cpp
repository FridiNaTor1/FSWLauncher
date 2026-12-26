#include "game/ai.h"
#include "game/avatar.h"
#include "game/hud_cmd.h"
#include "game/vr_equipment.h"
#include "game/vr_prop.h"
#include "platform/xr_equipment.h"
#include "scene/scene.h"
#include <set>
#include "../../engine/tests/xr_poses.h"
using namespace fsw;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1;} } while (0)
int main() {
    scene::Scene s;
    auto& mesh=s.meshes.emplace_back();
    mesh.bind.resize(5);
    auto src=std::make_shared<scene::MeshGeometry>();
    src->indices={0,1,2,1,2,3};
    src->vertices.resize(4);
    src->vertices[3].bones[0]=5;
    src->runs={{0,6,true}};
    auto& p=mesh.prims.emplace_back();
    p.kind=scene::PrimitiveKind::Skinned;
    p.geometry=src;
    game::FingerRig rig;
    rig.mesh=0;
    CHECK(game::glove::prepare(s,rig)==1 && game::glove::prepare(s,rig)==1);
    CHECK(s.meshes.size()==2 && s.meshes[0].prims.size()==1 && src->indices.size()==6);
    auto& parts=s.meshes[1].prims;
    CHECK(parts.size()==1 && parts[0].geometry->indices.size()==3);
    {
        // The glove's stream: what the three weights of a corner say, and that every bone has something to do
        const auto skin=game::prop::gloveSkin();
        const size_t many=(skin.size()-240)/8;
        CHECK(skin.size()==240+8*many && many>3000 && many<4000);
        CHECK(game::prop::corners(game::prop::Gloves,0).size()<=3*6000);
        std::set<int> used;
        for (size_t i=0;i<many;++i) {
            const auto* v=&skin[240+8*i];
            const int w0=v[4]|v[5]<<8, w1=v[6]|v[7]<<8;
            CHECK(v[3]>=1 && v[3]<=3 && w0>0 && w0+w1<=32768+1);
            for (int k=0;k<v[3];++k) {
                CHECK(v[k]<game::prop::handBones);
                used.insert(v[k]);
            }
        }
        CHECK(used.size()==game::prop::handBones);
    }
    for (auto& chain:game::glove::pivots()) for (int i=0;i<3;++i) {
        auto delta=chain[i+1]-chain[i];
        CHECK(Dot(delta,delta)>.0001f && Dot(delta,delta)<.004f);
    }

    // A tracked fist at the eyecup must leave with the lowered sleeve.
    // Exercise the actual draw palette, including the separate finger bones.
    game::ZeroWorld world;
    game::CSoldier body;
    body.world=&world;
    body.node=world.NewObject();
    auto& scene=world.Scene();
    scene.nodes[body.node].mesh=0;
    xr::Sample sample;
    sample.focused=true;
    for (int side:{0,1}) {
        float x=side ? .16f : -.16f;
        auto bone=[&](const char* name,scene::Vec3 p) {
            std::string prefix=side ? "sld1_ct_rt_" : "sld1_ct_lf_";
            int id=world.NewObject(CalcStrID((prefix+name).c_str()));
            world.Attach(id,body.node);
            world.SetLocal(id,scene::PoseMatrix({},p));
            scene.nodes[body.node].bones.push_back(id);
        };
        bone("humerus_root",{x,-.15f,0});
        bone("ulna",{x,-.41f,0});
        bone("wrist_eff",{x,-.69f,0});
        bone("indexA",{x+.02f,-.77f,0});
        bone("ringA",{x-.02f,-.77f,0});
        auto& hand=sample.hand[side];
        hand.valid=true;
        auto wrist=side ? scene::Vec3{.14f,-.17f,-.31f} : scene::Vec3{-.08f,-.018f,-.078f};
        hand.grip=scene::PoseMatrix({},wrist);
        hand.joints[1]=wrist;
        for (int d=0;d<5;++d) for (int k=0;k<4;++k)
            hand.joints[2+5*d+k]=wrist+scene::Vec3{.015f*(d-2),.045f,-.025f*(k+1)};
    }
    const auto base=scene.nodes[body.node].bones.size();
    scene.meshes.emplace_back().bind.resize(base);
    std::vector<scene::Mat4> palette;
    auto pose=[&] { return game::avatar::skin(body,body.node,sample,true,palette,&rig,nullptr,nullptr,true); };
    for (bool tracked:{true,false}) {
        for (auto& h:sample.hand) h.tracked=tracked;
        CHECK(pose());
        auto right=palette[base+16].Translation();
        CHECK(palette[base].Translation().y>-.1f);
        // The display pose arrives before the input tick starts L1.
        xr::binoculars.held=true;
        CHECK(pose() && palette[base].Translation().y<-.45f);
        xr::scopeHand=0;
        xr::binoculars.mask=true;
        for (float zoom:{4.f,2.f,1.f}) {
            xr::magnification=zoom;
            CHECK(pose());
            for (int i=0;i<16;++i) CHECK(palette[base+i].Translation().y<-.45f);
            CHECK(palette[base+32].Translation().y<-.45f);
            CHECK(scene::ik::distance(palette[base+16].Translation()-right)<1e-5f);
        }
        xr::binoculars={};
        xr::scopeHand=-1;
        CHECK(pose() && palette[base].Translation().y>-.1f);
    }
    // Exercise the calibrated hands in the same draw path as the wearer.
    // Fitting the mesh must not edit the raw samples (input and replay).
    for (const auto& fixture:poses) {
        for (int side:{0,1}) {
            auto& h=sample.hand[side];
            h.tracked=true;
            float sign=side ? 1.f : -1.f;
            for (int j=0;j<26;++j) {
                auto v=fixture[j]-fixture[1];
                h.joints[j]={sign*(.12f+v.x),-.1f+v.y,-.27f+v.z};
            }
        }
        auto raw=sample;
        CHECK(pose());
        const auto& bind=game::glove::pivots();
        for (int side:{0,1}) {
            auto* bones=palette.data()+base+side*16;
            const auto& cuff=palette[base+32+side];
            auto& h=sample.hand[side];
            for (int j=0;j<26;++j)
                CHECK(scene::ik::distance(h.joints[j]-raw.hand[side].joints[j])==0);
            auto length=scene::ik::distance;
            CHECK(length(cuff.Translation()-bones[0].Translation())<1e-5f);
            // No twist between the glove band and the sleeve.
            auto roll=scene::ik::rotate(bones[0].Row(1),cuff.Row(1),{},{});
            CHECK(Dot(scene::Normalize(TransformVector(bones[0].Row(0),roll)),scene::Normalize(cuff.Row(0)))>.999f);
            scene::Vec3 tips[5]{};
            for (int d=0;d<5;++d) {
                auto* finger=bones+1+3*d;
                for (int k=0;k<3;++k) {
                    auto a=TransformPoint(bind[d][k],finger[k]);
                    auto b=TransformPoint(bind[d][k+1],finger[k]);
                    auto j=2+5*d+k;
                    auto span=h.joints[j+1]-h.joints[j];
                    CHECK(Dot(scene::Normalize(b-a),scene::Normalize(span))>.88f);
                    CHECK(std::abs(length(b-a)-length(span))<.007f);
                    CHECK(Dot(Cross(finger[k].Row(0),finger[k].Row(1)),finger[k].Row(2))*
                          (side ? 1.f : -1.f)>.25f);
                    if (k) CHECK(length(a-TransformPoint(bind[d][k],finger[k-1]))<1e-5f);
                    tips[d]=b;
                }
            }
            if (&fixture==&poses[3]) CHECK(length(tips[0]-tips[1])<.002f);
            for (int d=2;d<5;++d) CHECK(length(tips[d]-tips[d-1])>.014f);
        }
    }
    {
        // A closed fist has no light between a finger's segments, and the thumb lies on the fingers, not in them. A hand that is
        // open stays as it is measured
        using scene::Vec3;
        const auto off=[](Vec3 at,Vec3 a,Vec3 b) {
            const auto axis=b-a;
            return scene::ik::distance(at-(a+axis*std::clamp(Dot(at-a,axis)/Dot(axis,axis),0.f,1.f)));
        };
        for (float deep:{.020f,.030f}) {
            Vec3 p[26]{};
            for (int d=1;d<5;++d) {
                const float x=.022f*(d-2);
                p[7+5*d-5]={x,.09f,0}, p[8+5*d-5]={x,.092f,-.042f};
                p[9+5*d-5]={x,.092f-deep,-.040f}, p[10+5*d-5]={x,.092f-deep,-.020f};
            }
            p[2]={-.02f,.02f,-.01f}, p[3]={-.05f,.05f,-.035f}, p[4]={-.04f,.06f,-.055f};
            p[5]={-.012f,.075f,-.050f};
            Vec3 was[26];
            std::copy_n(p,26,was);
            game::glove::fitDigits(p);
            for (int d=1;d<5;++d) {
                const auto* f=p+2+5*d;
                if (deep<.027f) CHECK(off(f[2],f[0],f[1])<.0175f && off(f[3],f[0],f[1])<.0175f && off(f[2],f[0],f[1])>.0145f);
                else for (int k=0;k<4;++k) CHECK(scene::ik::distance(f[k]-was[2+5*d+k])<1e-6f);
            }
            if (deep<.027f) CHECK(off(p[5],p[8],p[9])>.0145f && off(p[5],p[13],p[14])>.0145f);
        }
    }
    // Touch binds left trigger to L1 and right trigger to Action.
    for (auto& h:sample.hand) h.tracked=false;
    auto tip=[&](int side,int d) {
        return TransformPoint(game::glove::pivots()[d][3],palette[base+16*side+3+3*d]);
    };
    CHECK(pose());
    scene::Vec3 ready[]={tip(0,1),tip(1,1)};
    for (int trigger:{0,1}) {
        sample.buttons=trigger ? xr::kCross : xr::kL1;
        CHECK(pose());
        CHECK(scene::ik::distance(tip(trigger,1)-ready[trigger])>.02f);
        CHECK(scene::ik::distance(tip(1-trigger,1)-ready[1-trigger])<1e-5f);
    }

    // The binoculars hang from the belt. Nothing of them is a vertex of the list: they are buffers that stay with the
    // GPU, placed by one matrix, and a picture sees them from its own eye.
    xr::binoculars={};
    xr::displaySample={};
    xr::displaySample.focused=true;
    xr::displaySample.head=scene::PoseMatrix({0,.3826834f,0,.9238795f},{.2f,1.7f,-.1f});
    xr::displaySample.reference=stereo::basis({1,0,0},{40,3,-25});
    render::DisplayList list;
    game::equipment::optics(list);
    CHECK(list.draws().empty());  // no level in the picture
    scene::ZeroCameraView camera;
    camera.proj.m[2][0]=1.5f;
    camera.proj.m[1][1]=2;
    camera.view=scene::PoseMatrix({0,.6f,0,.8f},{38,5,-20});
    scene::ViewportState vp;
    scene::XbSetCamera(&vp,camera);
    stereo::anchor.scene=scene.Number();
    list.useCamera(scene.Number(),vp.view.m,vp.proj.m,0);
    game::equipment::optics(list);
    CHECK(list.draws().empty());  // nobody's eyes
    game::CAISoldier man;
    man.human=&body;
    game::CHUDCmd::Get()->viewed=&man;
    game::equipment::optics(list);
    game::CHUDCmd::Get()->viewed=nullptr;
    CHECK(list.draws().size()==1 && list.vertices().empty() && list.uniformCount()==1);
    const auto& draw=list.draws()[0];
    const auto* triangles=render::Meshes().get(draw.mesh.geometry);
    CHECK(draw.kind==render::DrawKind::Mesh && triangles && triangles->indices.size()==draw.mesh.indexCount);
    CHECK(draw.mesh.indexCount>3*3000 && draw.mesh.indexCount<=3*6000 && triangles->vertices.size()/triangles->stride<6000);
    CHECK(draw.state.combine==render::TextureCombine::Prop && draw.state.texture);
    const auto corners=game::prop::corners(game::prop::Binoculars,0);
    CHECK(corners.size()==draw.mesh.indexCount && game::prop::corners(game::prop::Binoculars,1).empty());
    for (size_t i=0;i<corners.size();++i) {
        const auto* v=reinterpret_cast<const render::MeshVertex*>(triangles->vertices.data()+size_t(triangles->indices[i])*triangles->stride);
        CHECK(corners[i].x==v->pos[0] && corners[i].y==v->pos[1] && corners[i].z==v->pos[2]);
    }
    const auto belt=TransformPoint(xr::Binoculars::belt(xr::displaySample,false),
                                   xr::displaySample.reference);
    auto origin=[](const render::MeshUniforms& u) { return scene::Vec3{u.modelView[3][0],u.modelView[3][1],u.modelView[3][2]}; };
    CHECK(scene::ik::distance(origin(list.meshUniforms()[0])-TransformPoint(belt,vp.view))<1e-4f);
    // The radio's handset: its cord starts where the boot ends, goes on without a gap, and is one draw to a place
    const auto held=scene::PoseMatrix({.1f,.2f,.3f,.927f},{39.8f,4.4f,-25.3f});
    const auto cord=game::equipment::cord(held,{39.85f,4.55f,-25.1f},{39.9f,4.3f,-24.9f});
    CHECK(cord.size()>=3 && cord.size()<=5);
    render::DisplayList radio;
    radio.useCamera(scene.Number(),vp.view.m,vp.proj.m,0);
    game::CHUDCmd::Get()->viewed=&man;
    game::equipment::handset(radio,held,cord);
    game::equipment::handset(radio,held,{});
    game::CHUDCmd::Get()->viewed=nullptr;
    CHECK(radio.draws().size()==cord.size()+2);
    unsigned most=0;
    for (size_t i=0;i<=cord.size();++i) most+=radio.draws()[i].mesh.indexCount/3;
    CHECK(most<=7000);
    auto from=TransformPoint({0,-.121f,-.004f},held);
    for (size_t i=0;i<cord.size();++i) {
        scene::Mat4 place;
        std::memcpy(place.m,radio.meshUniforms()[1+i].modelView,sizeof place.m);
        CHECK(scene::ik::distance(TransformPoint({0,-.121f,-.004f},place)-TransformPoint(from,vp.view))<1e-4f);
        CHECK(scene::ik::distance(TransformPoint({0,-.221f,-.004f},place)-TransformPoint(cord[i],vp.view))<1e-4f);
        from=cord[i];
    }
    const auto handle=game::prop::corners(game::prop::Handset,0);
    CHECK(!handle.empty() && !game::prop::corners(game::prop::Handset,1).empty());
    // (what the hand's grip counts on: the handle's thickness)
    for (const auto& p:handle) if (std::abs(p.y)<.04f) CHECK(p.x>-.0185f && p.x<.0225f && std::abs(p.z)<.0145f);
    stereo::Eye eye{stereo::eyeView(scene::PoseMatrix({0,.1f,0,.995f},{.23f,1.68f,-.1f}),xr::displaySample.reference),-1,1,1,-1};
    stereo::current=&eye;
    render::MeshUniforms seen{};
    list.writePose(&seen,nullptr,nullptr,1);
    stereo::current=nullptr;
    stereo::anchor={};
    CHECK(scene::ik::distance(origin(seen)-TransformPoint(belt,eye.view))<1e-4f);
}
