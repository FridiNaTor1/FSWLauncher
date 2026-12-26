#pragma once
#include "dev_switch.h"
#include "game/avatar.h"
#include "game/ai.h"
#include "game/hud_designators.h"
#include "game/weapon.h"
#include "network/presence.h"
#include "network/session.h"
#include <cstdio>
#include <cstdlib>

namespace fsw::game::avatar {
// Installed only during scene recording after the simulation poses and light
// queries. The Vita snapshot copies the skin overrides along with the worlds.
struct Partner {
    struct Skin { int node, mesh; std::vector<Mat4> saved; };
    struct Attachment { int node; Mat4 local; };
    std::vector<Skin> skins;
    std::vector<Attachment> parts;

    void attach(ZeroWorld& w,int node,const Mat4& delta) {
        if (node<0) return;
        auto& n=w.NodeAt(node);
        Mat4 inv;
        if (n.parent<0 || !Inverse(w.World(n.parent),&inv)) return;
        parts.push_back({node,n.local});
        w.SetLocal(node,Mul(Mul(w.World(node),delta),inv));
    }
    void install(ZeroWorld& w) {
        auto p=coop::PartnerPose();
        if (!(p.mask&1)) return;
        auto* team=CAIManager::Get()->GetTeamFromUI(p.team);
        if (!team) return;
        auto* actor=team->leader;
        if (p.role) for (auto* a:team->soldiers)
            if (a && unsigned(HUDGetUIRole(a))==p.role) { actor=a; break; }
        auto* body=actor ? actor->human : nullptr;
        if (!body || body->world!=&w || body->RagdollActive() ||
            (stereo::immersive() && stereo::anchor.observer==body->node)) return;
        xr::Sample s;
        s.focused=true;
        auto base=p.role ? eyeCentre(*body) : body->PeekHeadPos();
        auto orientation=stereo::basis(w.World(body->node).Row(0),{});
        for (int i=0;i<3;++i) {
            if (!(p.mask>>i&1)) continue;
            auto part=p.part[i];
            if (!p.role) {
                part.offset=TransformVector(part.offset,orientation);
                part.forward=TransformVector(part.forward,orientation);
                part.up=std::abs(part.forward.y)>.98f ? Vec3{1,0,0} : Vec3{0,1,0};
            }
            auto right=Normalize(Cross(part.forward,part.up));
            auto frame=xr::frame(right,Cross(right,part.forward),part.forward*-1,base+part.offset);
            if (!i) s.head=frame;
            else {
                auto& hand=s.hand[i-1];
                hand.valid=true;
                hand.grip=frame;
                // XRP2 sends the wrist directly, legacy clients send grip centres.
                if (p.role) hand.grip=Mul(scene::PoseMatrix({},{0,0,-.065f}),frame);
            }
        }
        Mat4 motion;
        for (int node:body->bodyLods) {
            if (node<0 || (w.NodeAt(node).flags&0xb)) continue;
            std::vector<Mat4> palette;
            // Distant export LODs fuse fingertips. Use this soldier's
            // detailed palette and skin on the visible body for tracked poses.
            int source=node;
            auto rig=fingers(*body,node,p.fingers);
            if (!rig && p.fingers) {
                rig=fingers(*body,body->bodyLods[0],true);
                if (rig) source=body->bodyLods[0];
            }
            if (!skin(*body,source,s,false,palette,rig,&motion,&p)) continue;
            skins.push_back({node,w.NodeAt(node).mesh,{}});
            if (rig) w.NodeAt(node).mesh=rig->mesh;
            auto& current=w.NodeAt(node).skinMatrices;
            current.swap(skins.back().saved);
            current.swap(palette);
        }
        if (skins.empty()) return;
        if (fsw::DevSwitch("FSW_DEV_XR_LOG")) {
            static int frames=0;
            if (++frames%60==1) std::fprintf(stderr,"XR partner: actor %d role %u mask %u skin %d fingers %u matrices %u right wrist %.2f %.2f %.2f\n",
                body->node,unsigned(p.role),unsigned(p.mask),skins.front().node,p.fingers,unsigned(w.NodeAt(skins.front().node).skinMatrices.size()),
                p.part[2].offset.x,p.part[2].offset.y,p.part[2].offset.z);
        }
        auto lean=s.head.Translation()-base;
        float length=scene::ik::distance(lean);
        if (length>.25f) lean=lean*(.25f/length);
        auto turn=scene::ik::rotate(orientation.Row(2)*-1,s.head.Row(2)*-1,base,base+lean);
        attach(w,body->head,turn);
        if (auto* gun=body->weapons[0]; gun && gun->owner==body && !gun->stationary && s.hand[1].valid)
            attach(w,gun->node,motion);
    }
    void restore(ZeroWorld& w) {
        for (auto& skin:skins) {
            w.NodeAt(skin.node).mesh=skin.mesh;
            w.NodeAt(skin.node).skinMatrices.swap(skin.saved);
        }
        for (auto& part:parts) w.SetLocal(part.node,part.local);
    }
};
} // namespace fsw::game::avatar
