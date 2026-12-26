#pragma once
// The body of the player who wears the headset (scene/body_pose.h) on the bones of the soldier whose eyes he has. The
// soldier's own bones are only read: for his fingers and his feet while he travels.
#include "game/objects.h"
#include "game/physics.h"
#include "game/vr_stand.h"
#include "game/vr_vest.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "mmi/controller.h"
#include "platform/xr_input.h"
#include "platform/xr_place.h"
#include "scene/body_pose.h"

namespace fsw::game::grip { struct Hand; }
namespace fsw::game::own {
using scene::Mat4;
using scene::Vec3;

// A body that a soldier's bones follow, in place of their own animation
struct Figure {
    scene::body::Body body;
    int man=-1;
    grip::Hand* holds=nullptr;  // his hands round what he holds, if it isn't the player (vr_grip.h)

    bool of(const CSoldier& s) const { return man==s.node && world==s.world && body.alive; }
    // Where a bone of his skin is. What the pose doesn't know follows the bone it hangs on, as the soldier holds it.
    Mat4 World(scene::Scene& sc,int node) const {
        Mat4 way;
        for (int n=node;n>=0;n=sc.nodes[n].parent) {
            for (const auto& at:nodes) if (at.node==n) return Mul(way,at.pose);
            way=Mul(way,sc.nodes[n].local);
        }
        return sc.World(node);
    }
    Vec3 Shoulder(int side) const { return nodes[side ? HumerusR : HumerusL].pose.Translation(); }

protected:
    enum Arm { ClavL=scene::body::kBones, HumerusL, UlnaL, WristL, ClavR, HumerusR, UlnaR, WristR, kAll };
    struct Bone { int node=-1; Mat4 pose; } nodes[kAll];
    ZeroWorld* world=nullptr;

    // False: he hasn't got the bones
    bool Find(const CSoldier& s) {
        man=s.node;
        world=s.world;
        body.alive=false;
        static constexpr const char* names[kAll]={
            "pelvis","lumbarA","thorA","cervA","cervB",
            "lf_femur_root","lf_knee","lf_ankle_eff_root","lf_toes_eff_root",
            "rt_femur_root","rt_knee","rt_ankle_eff_root","rt_toes_eff_root",
            "lf_clav","lf_humerus_root","lf_ulna","lf_wrist_eff",
            "rt_clav","rt_humerus_root","rt_ulna","rt_wrist_eff"};
        for (int i=0;i<kAll;++i)
            nodes[i].node=world->Find(s.node,CalcStrID((std::string("sld1_ct_")+names[i]).c_str()));
        for (int i:{int(scene::body::Pelvis),int(scene::body::FootL),int(scene::body::FootR)})
            if (nodes[i].node<0) nodes[scene::body::Pelvis].node=-1;
        return nodes[scene::body::Pelvis].node>=0;
    }
    void Pose() {
        for (int i=0;i<scene::body::kBones;++i) nodes[i].pose=body.bone[i];
        // The arms at rest, held out: the hands' places bend them (avatar.h skin)
        for (int side=0;side<2;++side) {
            const float x=side ? -1.f : 1.f;
            const Vec3 steps[]={{.029f*x,.225f,.022f},{.170f*x,-.017f,-.013f},{.260f*x,0,-.011f},{.280f*x,.002f,.010f}};
            Mat4 at=body.bone[scene::body::Thorax];
            for (int k=0;k<4;++k) nodes[(side ? ClavR : ClavL)+k].pose=at=Mul(scene::PoseMatrix({},steps[k]),at);
        }
    }
    static bool Floor(const void*,Vec3 p,float* y,Vec3* normal) {
        Vec3 hit;
        if (!CPhysicsManager::TraceLineNoDyn(p+Vec3{0,.55f,0},p-Vec3{0,.55f,0},&hit,normal,false)) return false;
        *y=hit.y;
        if (normal->y<0) *normal=*normal*-1;
        return true;
    }
};

struct Own : Figure {
    static constexpr float kThigh=.105f;  // a thigh with its trousers, and the thing's own thickness

    // After the soldier's place is known (stand::local) and the view stands there
    void Update(CSoldier& s,float dt) {
        namespace b=scene::body;
        const auto& stand=stand::local;
        const auto& sample=xr::displaySample;
        xr::worn={};
        if (!s.world || !sample.focused) { man=-1; return; }
        if (man!=s.node || world!=s.world) Find(s), Dress(s);
        if (nodes[b::Pelvis].node<0) return;
        if (stand.jumped) body.alive=false, speed={};
        b::Input in;
        in.head=Mul(sample.head,sample.reference);
        in.ground=stand.feet.y;
        in.tall=stereo::anchor.sits ? stand::kStanding : xr::place.tall;
        const float yaw=b::yawOf(sample.reference.Row(2));
        if (body.alive) in.turn=b::wrap(yaw-heading);
        heading=yaw;
        in.pivot=in.head.Translation();
        in.level={Floor,nullptr};
        const Vec3 way=dt>0 && !stand.jumped ? (s.curPos-from)*(1/dt) : Vec3{};
        from=s.curPos;
        speed=speed+(Vec3{way.x,0,way.z}-speed)*(1-std::exp(-dt*12));
        const float pace=scene::ik::distance(speed);
        moving=!s.RagdollActive() && pace>(moving ? .25f : .45f);
        in.gait.moving=moving;
        in.gait.yaw=pace>.1f ? b::yawOf(speed) : body.yaw;
        const auto hips=s.world->World(nodes[b::Pelvis].node).Translation();
        in.gait.centre={hips.x,s.curPos.y,hips.z};
        in.gait.ankle[0]=s.world->World(nodes[b::FootL].node);
        in.gait.ankle[1]=s.world->World(nodes[b::FootR].node);
        body.Update(in,dt);
        Pose();
        auto belt=body.belt;  // (left, up, forward)
        for (int j=0;j<3;++j) belt.m[0][j]*=-1, belt.m[2][j]*=-1;
        xr::worn.put(belt,sample);
        xr::worn.hang(Binoculars(s),sample);
    }
    // Where the binoculars lie on his vest: right, away from the chest, up
    Mat4 Binoculars(CSoldier& s) const {
        auto& sc=s.world->Scene();
        Mat4 bones[256];
        bool known[256]{};
        return vest.place(body.bone[scene::body::Thorax],body.scale,[&](int b) -> const Mat4& {
            if (!known[b]) {
                known[b]=true;
                const auto& n=sc.nodes[skinned];
                bones[b]=n.bones[b]<0 ? sc.meshes[n.mesh].bind[b] : Mul(sc.meshes[n.mesh].bind[b],World(sc,n.bones[b]));
            }
            return bones[b];
        },[&](Vec3 low) { return body.FromThighs(low)-kThigh*body.scale; });
    }

private:
    Vec3 from,speed;
    float heading=0;
    bool moving=false;
    Vest vest;
    int skinned=-1;  // the skin's node

protected:
    // The skin that avatar::self draws
    void Dress(const CSoldier& s) {
        vest={};
        skinned=-1;
        const auto& sc=world->Scene();
        for (int node:s.bodyLods) {
            if (node<0 || sc.nodes[node].mesh<0 || sc.nodes[node].bones.empty()) continue;
            const auto& n=sc.nodes[node];
            const auto& mesh=sc.meshes[n.mesh];
            const auto chest=std::find(n.bones.begin(),n.bones.end(),nodes[scene::body::Thorax].node);
            if (mesh.bind.size()!=n.bones.size() || n.bones.size()>256 || chest==n.bones.end()) continue;
            std::vector<std::shared_ptr<const scene::MeshGeometry>> skins;
            for (const auto& p:mesh.prims) if (p.kind==scene::PrimitiveKind::Skinned) skins.push_back(p.geometry);
            vest.find(skins,mesh.bind[size_t(chest-n.bones.begin())],[&](int b) {
                if (size_t(b)>=n.bones.size()) return false;
                for (int k=n.bones[size_t(b)];k>=0;k=sc.nodes[k].parent) for (int arm:{HumerusL,HumerusR,ClavL,ClavR}) if (nodes[arm].node==k) return false;
                return true;
            });
            skinned=node;
            if (fsw::DevSwitch("FSW_DEV_XR_LOG"))
                std::fprintf(stderr,"XR vest: skin %d, the binoculars at %.3f %.3f %.3f%s\n",n.mesh,vest.at.x,vest.at.y,vest.at.z,vest.found() ? "" : " (as usual)");
            return;
        }
    }
};
inline Own player;

// How dark the view is for one who puts his eyes into a wall or a ceiling: he may walk about his room and be taller than
// his soldier, and what is inside the walls is not for him to see.
struct Buried {
    float value=0, lasts=0;
    static float depth(Vec3 from,Vec3 to) {
        const Vec3 way=to-from;
        const float length=scene::ik::distance(way);
        if (length<.02f) return 0;
        const Vec3 on=way*(1/length);
        Vec3 at=from, hit;
        for (int n=0;n<4;++n) {
            uint32_t material=0;
            if (!CHavokUtils::CastRay(at,to,&material,&hit,nullptr,nullptr,1)) return 0;
            // (what bullets pass is nothing to see either)
            if (material>>12!=0xe && material>>12!=0xb) return scene::ik::distance(to-hit);
            at=hit+on*.05f;
            if (Dot(to-at,on)<=0) return 0;
        }
        return 0;
    }
    // `foot`: the soldier on his ground. `eyes`: the player's
    // True once when he has stood within a wall for a while: he may not know which way leads out, so his room has to come to the soldier. He sees nothing of it.
    bool update(Vec3 foot,Vec3 eyes,float dt) {
        const Vec3 low=foot+Vec3{0,.7f,0}, high{foot.x,std::max(eyes.y,low.y),foot.z};
        const Vec3 aside{eyes.x-foot.x,0,eyes.z-foot.z};
        const float far=scene::ik::distance(aside);
        if (far>4) { value=0; return false; }  // (the picture before was at another place)
        // (a little room before the wall, for the near plane and the other eye)
        const float up=depth(low,high+Vec3{0,.06f,0});
        const float across=up>0 || far<.02f ? 0 : depth({foot.x,eyes.y,foot.z},eyes+aside*(.06f/far));
        const float goal=scene::body::ramp(std::max(up,across),.02f,.16f);
        value+=(goal-value)*(1-std::exp(-dt*(goal>value ? 14.f : 7.f)));
        if (value<.004f) value=0;
        lasts=across>0 && value>.98f ? lasts+dt : 0;
        if (lasts<1.2f) return false;
        lasts=0;
        return true;
    }
};
inline Buried buried;
} // namespace fsw::game::own
