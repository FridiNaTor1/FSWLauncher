#pragma once
#include "dev_switch.h"
#include "platform/xr_rifle.h"
#include "game/vr_body.h"
#include "game/vr_glove.h"
#ifndef __vita__
#include "game/vr_grip.h"
#include "game/vr_gun.h"
#endif
#include "game/objects.h"
#include "game/rifle.h"
#include "game/weapon.h"
#include <cstdio>
#include <cstdlib>
#include "game/zero_world.h"
#include "interface/crc.h"
#include "platform/xr_input.h"
#include "platform/xr_equipment.h"
#include "scene/arm_ik.h"
#include "network/presence.h"

namespace fsw::game::avatar {
using scene::Vec3;
using scene::Mat4;

// Headset origin at the midpoint of CAnimHead's eye bones. The game eye
// query also updates an idle cache, so keep using the read-only posture.
inline Vec3 eyeCentre(CSoldier& body) {
    auto neck=body.PeekHeadPos();
    if (!body.world || body.head<0 || body.effectors[0]<0) return neck;
    if (body.animHead) body.animHead->PrepareDrawing();
    auto& w=*body.world;
    int left=w.Find(body.head,CalcStrID("sld1_ct_eye_lf"));
    int right=w.Find(body.head,CalcStrID("sld1_ct_eye_rt"));
    if (left<0 || right<0) return neck;
    // CAnimHead::Update moves faded eyes a million units down. Read the
    // authored local eye position in that case, without moving the bones.
    auto local=[&](int node) {
        auto m=w.NodeAt(node).local;
        if (m.Translation().y> -1000 || !body.animHead || !body.animHead->set) return m;
        auto& a=*body.animHead;
        auto i=std::find(a.bones.begin(),a.bones.end(),node)-a.bones.begin();
        int base=a.set->Find(CalcStrCRC("sld1_head_basepose"));
        if (base>=0 && size_t(i)<a.bones.size() && size_t(i)<a.set->anims[base].tracks.size())
            m=scene::PoseMatrix({},scene::TrackPosition(a.set->anims[base].tracks[i],0));
        return m;
    };
    auto pos=[&](int node) {
        int parent=w.NodeAt(node).parent;
        return parent<0 ? w.World(node).Translation() : TransformPoint(local(node).Translation(),w.World(parent));
    };
    auto offset=(pos(left)+pos(right))*.5f-w.World(body.effectors[0]).Translation();
    if (Dot(offset,offset)>.09f) return neck;
    if (fsw::DevSwitch("FSW_DEV_XR_LOG") && body.set) {
        static int last=-1;
        if (body.node!=last) {
            last=body.node;
            int clip=body.set->Find(CalcStrCRC("sld1_std_idle0"));
            if (clip>=0) {
                auto& tracks=body.set->anims[clip].tracks;
                auto point=[&](int bone) {
                    Vec3 p;
                    for (int i=bone;i>=0 && i!=body.node;i=w.NodeAt(i).parent) {
                        auto b=std::find(body.bones.begin(),body.bones.end(),i)-body.bones.begin();
                        if (size_t(b)<body.bones.size() && size_t(b)<tracks.size())
                            p=TransformPoint(p,scene::PoseMatrix(scene::TrackRotation(tracks[b],0),scene::TrackPosition(tracks[b],0)));
                        else p=TransformPoint(p,local(i));
                    }
                    return p;
                };
                auto standing=(point(left)+point(right))*.5f;
                std::fprintf(stderr,"XR scale: sld1_std_idle0 eye height %.4f, separation %.4f, current neck to eyes %.4f m\n",
                        standing.y-point(body.effectors[3]).y,scene::ik::distance(point(left)-point(right)),scene::ik::distance(offset));
            }
        }
    }
    return neck+offset;
}

// Tangent along the fingers and thumb edge, orthonormal even on a curled grip.
inline Mat4 palm(Vec3 fingers,Vec3 edge,Vec3 wrist) {
    auto x=Normalize(fingers);
    auto n=Normalize(Cross(x,edge));
    return xr::frame(x,Cross(n,x),n,wrist);
}

struct Limb {
    int shoulder,elbow,wrist,index,ring,thumb;
    explicit Limb(CSoldier& s,bool right) {
        auto find=[&](const char* name) {
            std::string key=right ? "sld1_ct_rt_" : "sld1_ct_lf_";
            return s.world->Find(s.node,CalcStrID((key+name).c_str()));
        };
        shoulder=find("humerus_root");
        elbow=find("ulna");
        wrist=find("wrist_eff");
        index=find("indexA");
        ring=find("ringA");
        thumb=find("thumbA");
    }
    bool valid() const { return shoulder>=0 && elbow>=0 && wrist>=0 && index>=0 && ring>=0; }
};

inline const FingerRig* fingers(CSoldier& body,int node,bool tracked) {
    if (!tracked || node<0) return nullptr;
    auto& rigs=body.world->fingers;
    auto it=rigs.find(body.world->NodeAt(node).mesh);
    return it==rigs.end() ? nullptr : &it->second;
}

// Start each chain at its own bind knuckle. Successive rotations move
// the distal pivots too, preserving each segment length through a curl.
inline void articulate(const Vec3 (&joints)[5][4],Mat4 wrist,const Vec3* directions,Mat4* out,
                       const Vec3* tracked=nullptr) {
    *out++=wrist;
    for (int d=0;d<5;++d) {
        auto motion=wrist;
        for (int k=0;k<3;++k) {
            auto pivot=TransformPoint(joints[d][k],motion);
            auto from=TransformVector(joints[d][k+1]-joints[d][k],motion);
            auto to=directions[3*d+k];
            if (Dot(to,to)>1e-10f && Dot(from,from)>1e-10f)
                motion=Mul(motion,scene::ik::rotate(from,to,pivot,pivot));
            // With a local tracker we also know the actual hand size. Map
            // the segment endpoints onto the measured joints so a pinch
            // meets even when the actor has much longer fingers.
            if (tracked) {
                int j=2+5*d+k;
                Vec3 start=tracked[j], span=tracked[j+1]-start;
                auto axis=Normalize(joints[d][k+1]-joints[d][k]);
                auto length=scene::ik::distance(joints[d][k+1]-joints[d][k]);
                if (length>1e-5f && Dot(span,span)>1e-8f) {
                    auto correction=(span-TransformVector(joints[d][k+1]-joints[d][k],motion))*(1.f/length);
                    auto fit=motion;
                    for (int i=0;i<3;++i) {
                        float component=i==0 ? axis.x : i==1 ? axis.y : axis.z;
                        fit.m[i][0]+=component*correction.x;
                        fit.m[i][1]+=component*correction.y;
                        fit.m[i][2]+=component*correction.z;
                    }
                    auto origin=start-TransformVector(joints[d][k],fit);
                    fit.m[3][0]=origin.x;
                    fit.m[3][1]=origin.y;
                    fit.m[3][2]=origin.z;
                    *out++=fit;
                    continue;
                }
            }
            *out++=motion;
        }
    }
}

// Build a private bind * world palette. Never pose the actual animation or collision bones. `figure`: whose bones these are, if not
// the soldier's own.
inline bool skin(CSoldier& body,int node,const xr::Sample& s,bool local,std::vector<Mat4>& palette,
                 const FingerRig* rig,Mat4* weapon=nullptr,const coop::Presence* peer=nullptr,bool detailed=false,
                 const own::Figure* figure=nullptr) {
    if (!body.world || node<0 || !s.focused) return false;
    auto& sc=body.world->Scene();
    const auto& n=sc.nodes[node];
    if (n.mesh<0 || n.bones.empty()) return false;
    const auto& bind=sc.meshes[n.mesh].bind;
    if (bind.size()!=n.bones.size()) return false;
    Limb arms[]={Limb(body,false),Limb(body,true)};
    if (!arms[0].valid() || !arms[1].valid()) return false;
    // The player's own body follows him, not the soldier's animation
    if (local && own::player.of(body)) figure=&own::player;
    auto world=[&](int b) { return figure ? figure->World(sc,b) : sc.World(b); };
    auto pos=[&](int b) { return world(b).Translation(); };
    const Mat4 torso;
    auto eyes=Mul(s.head,s.reference);
    auto basis=xr::yawFrame(eyes);
    palette.resize(bind.size()+(detailed ? 40 : rig ? 32 : 0));
    for (size_t i=0;i<bind.size();++i) {
        int b=n.bones[i];
        palette[i]=b<0 ? bind[i] : Mul(Mul(bind[i],world(b)),torso);
    }
    for (int side=0;side<2;++side) {
        // Lower the whole local limb from the first frame at the eyecups.
        // Keeping live joint targets after moving the wrist would stretch
        // the detailed fingers back across the lenses.
        static constexpr xr::Hand lowered{};
        const bool hide=local && ((side==0 && xr::binoculars.hideModel(s)) ||
                                  (side==xr::scopeHand && xr::magnification>1 && !xr::binoculars.held));
        const auto& h=hide ? lowered : s.hand[side];
        const bool there=h.there();  // (one that the cameras have lost sinks by itself: xr_memory.h)
        const auto& arm=arms[side];
        auto drawFingers=[&](Mat4 gloveMotion) {
            if (!rig) return;
            const auto end=n.bones.end();
            auto it=std::find(n.bones.begin(),end,arm.wrist);
            if (it==end) return;
            auto wrist=palette[it-n.bones.begin()];
            Vec3 directions[15]{},targets[26]{};
            if (peer && (peer->fingers&(2u<<side)))
                std::copy_n(peer->direction[side],15,directions);
            else if (h.tracked) {
                auto solved=TransformPoint(pos(arm.wrist),gloveMotion);
                for (int i=0;i<26;++i)
                    targets[i]=solved+TransformVector(h.joints[i]-h.joints[1],s.reference);
                for (int k=0;k<15;++k) {
                    int j=2+5*(k/3)+k%3;
                    directions[k]=targets[j+1]-targets[j];
                }
            }
            articulate(rig->joint[side],wrist,directions,palette.data()+bind.size()+16*side,h.tracked ? targets : nullptr);
        };
        if (!h.valid && !local) { drawFingers({}); continue; }
        auto a=pos(arm.shoulder),b=pos(arm.elbow),c=pos(arm.wrist);
        float upper=scene::ik::distance(b-a),lower=scene::ik::distance(c-b);
        if (std::min(upper,lower)<.01f) continue;
        auto shoulder=TransformPoint(a,torso);
        if (local && !side) {
            auto v=shoulder-eyes.Translation();
            xr::fit={{Dot(v,basis.Row(0)),v.y,Dot(v,basis.Row(2))},upper,lower,detailed ? xr::kReach : 1.f};
        }
        auto grip=Mul(h.grip,s.reference);
        auto finger=grip.Row(2)*-1,edge=grip.Row(1);
        auto target=grip.Translation()-finger*.065f;
        auto joint=[&](int j){return TransformPoint(h.joints[j],s.reference);};
        if (h.tracked) {
            target=joint(1);
            finger=joint(12)-target;
            edge=joint(7)-joint(22);
        }
#ifndef __vita__
        // What it holds may lead the hand.
        auto* grips=!detailed || hide ? nullptr : local ? &game::grip::hands[side] : figure && figure->holds ? figure->holds+side : nullptr;
        const bool bound=grips && grips->bound && there;
        if (bound) {
            const auto palm=Mul(grips->palm,s.reference);
            target=palm.Translation();
            finger=palm.Row(1);
            edge=palm.Row(0)*-1;
        }
#endif
        const float sign=side ? 1.f : -1.f;
        auto hint=xr::elbowHint(finger,edge*sign,basis,sign);
        if (!there) {
            finger={0,-1,0};
            edge=basis.Row(2)*-1;
            target=shoulder+finger*(upper+lower);
        }
        if (detailed && (local || figure) && there) {
            const float longer=scene::ik::longer(shoulder,target,upper+lower,xr::kReach);
            upper*=longer, lower*=longer;
        }
        auto chain=scene::ik::solve(shoulder,target,hint,upper,lower);
        const auto humerus=scene::ik::rotate(b-a,chain.elbow-shoulder,a,shoulder);
        auto ulna=scene::ik::rotate(c-b,chain.wrist-chain.elbow,b,chain.elbow);
        auto index=pos(arm.index),ring=pos(arm.ring);
        Mat4 inv;
        // Roll the sleeve with the glove. A shortest-arc elbow rotation alone
        // puts the wrist seam through the band on a pronated forearm.
        auto lowerAxis=chain.wrist-chain.elbow;
        auto edgeVector=Normalize(edge);
        if (Inverse(palm(c-b,index-ring,b),&inv) &&
            std::abs(Dot(Normalize(lowerAxis),edgeVector))<.95f)
            ulna=Mul(inv,palm(lowerAxis,edge,chain.elbow));
        auto glove=ulna;
        if (Inverse(palm((index+ring)*.5f-c,index-ring,c),&inv) && Dot(Cross(finger,edge),Cross(finger,edge))>1e-9f)
            glove=Mul(inv,palm(finger,edge,chain.wrist));
        if (side && weapon) *weapon=glove;
        // The skinned model has a thumb, index and grouped remaining fingers.
        // Follow the corresponding tracked phalanges where this LOD has them.
        struct Bend { int bone; Mat4 motion; };
        Bend bends[8];
        int count=0;
        auto curl=[&](int root,int first,int length) {
            auto motion=glove;
            for (int k=0;root>=0 && k<length;++k) {
                int next=sc.nodes[root].child;
                if (next<0) break;
                auto start=TransformPoint(pos(root),motion);
                auto delta=TransformVector(pos(next)-pos(root),motion);
                auto dir=joint(first+k+1)-joint(first+k);
                motion=Mul(motion,scene::ik::rotate(delta,dir,start,start));
                bends[count++]={root,motion};
                root=next;
            }
        };
        if (h.tracked && !rig) {
            curl(arm.index,7,3);
            curl(arm.ring,17,3);
            curl(arm.thumb,2,2);
        }
        for (size_t i=0;i<bind.size();++i) {
            int bone=n.bones[i];
            if (bone<0) continue;
            const Mat4* motion=nullptr;
            for (int j=bone;j>=0 && !motion;j=sc.nodes[j].parent) {
                if (j==arm.shoulder) motion=&humerus;
                else if (j==arm.elbow) motion=&ulna;
                else if (j==arm.wrist) motion=&glove;
                for (int k=0;k<count;++k) if (j==bends[k].bone) motion=&bends[k].motion;
            }
            if (motion) palette[i]=Mul(Mul(bind[i],world(bone)),*motion);
        }
#ifndef __vita__
        if (detailed) {
            auto basisFor=[&](Vec3 along) {
                auto y=Normalize(along);
                auto normal=Cross(y,edge);
                if (Dot(normal,normal)<1e-7f)
                    normal=Cross(y,std::abs(y.x)<.8f ? Vec3{1,0,0} : Vec3{0,1,0});
                auto z=Normalize(normal);
                return xr::frame(Cross(y,z),y,z*sign,chain.wrist);
            };
            auto axis=h.tracked && there && !bound ? (joint(7)+joint(22))*.5f-target : finger;
            auto pose=basisFor(axis);
            // A second projection of the thumb edge onto the forearm
            // flips when the wrist bends across it. Carry the palm frame
            // around the bend so both ends of the band share one roll.
            auto bend=scene::ik::rotate(pose.Row(1),lowerAxis,{},{});
            auto cuff=xr::frame(TransformVector(pose.Row(0),bend),Normalize(lowerAxis),
                                TransformVector(pose.Row(2),bend),chain.wrist);
            Vec3 targets[26]{},directions[15]{};
            if (h.tracked) {
                for (int i=0;i<26;++i) targets[i]=chain.wrist+joint(i)-target;
                glove::fitDigits(targets);
                for (int k=0;k<15;++k) {
                    int j=2+5*(k/3)+k%3;
                    directions[k]=targets[j+1]-targets[j];
                }
            } else {
                // A controller occupies the palm. Leave the index free
                // until the trigger is pulled.
                bool trigger=s.buttons&(side ? xr::kCross : xr::kL1);
                if (h.squeeze) {
                    // Oppose the thumb across the grip, leaving space
                    // between it and the moving index.
                    directions[0]=TransformVector({-.60f,.64f,-.50f},pose);
                    directions[1]=TransformVector({-.15f,.85f,-.50f},pose);
                    directions[2]=TransformVector({.31f,.91f,-.27f},pose);
                }
                for (int d=1;d<5;++d) for (int k=0;k<3;++k) {
                    float curl=(d==1 ? (trigger ? .68f : .13f) :
                                h.squeeze ? 1.f : .62f)*(k+1);
                    directions[3*d+k]=TransformVector({0,std::cos(curl),-std::sin(curl)},pose);
                }
            }
            if (grips) {
                const float w=there ? grips->weight : 0;
                const auto miss=chain.wrist-target;
                const auto& to=s.reference;
                grips->missed=there ? Vec3{Dot(miss,to.Row(0)),Dot(miss,to.Row(1)),Dot(miss,to.Row(2))} : Vec3{};
                const auto& pivots=game::glove::pivots();
                for (int d=0;d<5 && w>0;++d) {
                    // The glove's own fingers, from its own knuckles
                    auto at=TransformPoint(pivots[d][0],pose);
                    for (int k=0;k<4;++k) {
                        auto& own=targets[2+5*d+k];
                        own=own+(at-own)*w;
                        if (k==3) break;
                        const auto way=TransformVector(grips->ways[3*d+k],pose);
                        at=at+way*scene::ik::distance(pivots[d][k+1]-pivots[d][k]);
                        auto& turn=directions[3*d+k];
                        if (!h.tracked) turn=Normalize(Normalize(turn)*(1-w)+way*w);
                    }
                    for (int k=0;k<3 && h.tracked;++k) directions[3*d+k]=targets[3+5*d+k]-targets[2+5*d+k];
                }
            }
            // As large as the hand that is measured, except round what it holds
            Vec3 size{1,1,1};
            if (h.tracked && there) size=glove::size(h.joints,grips ? grips->weight : 0);
            const auto sized=[&](Mat4 m) {
                for (int k=0;k<3;++k) m.m[0][k]*=size.x, m.m[1][k]*=size.y, m.m[2][k]*=size.z;
                return m;
            };
            articulate(game::glove::pivots(),sized(pose),directions,palette.data()+bind.size()+16*side,
                       h.tracked && there ? targets : nullptr);
            // (the forearm is in a sleeve that is as wide for every hand)
            size=(size+Vec3{1,1,1}*2)*(1/3.f);
            palette[bind.size()+32+side]=sized(cuff);
            // Parallel transport the cuff around the bend. A third frame
            // on the bisector keeps cloth volume when the elbow closes.
            auto sleeve=[&](Vec3 direction,float scale) {
                auto turn=scene::ik::rotate(lowerAxis,direction,{},{});
                return xr::frame(TransformVector(cuff.Row(0),turn),Normalize(direction)*scale,
                                 TransformVector(cuff.Row(2),turn),chain.elbow);
            };
            auto* cloth=palette.data()+bind.size()+34+side*3;
            auto upperAxis=chain.elbow-shoulder;
            cloth[0]=sleeve(upperAxis,upper/.26f);
            cloth[1]=sleeve(Normalize(upperAxis)+Normalize(lowerAxis),1.f);
            cloth[2]=sleeve(lowerAxis,lower/.28f);
            continue;
        }
#endif
        drawFingers(glove);
    }
    return true;
}

// Where the eyes and the feet of the headset's player are in this tick's picture
inline void place(CSoldier& body,const Mat4& camera,uint32_t scene,uint64_t serial) {
    static uint32_t last=0;
    const uint32_t now=MMI::BOLTVBlankCount;
    const float dt=float(std::min(now-last,6u))/MMI::VBlankRate();
    last=now;
    auto& at=stereo::anchor;
    at.scene=scene, at.serial=serial, at.observer=body.node, at.forward=camera.Row(0);
    at.stands=true;
    static Vec3 seen;  // the camera behind him, a tick ago
    static bool behind=false;
    if (stereo::chase) {
        at.origin=at.feet=camera.Translation();
        const bool cut=!behind || scene::ik::distance(at.origin-seen)>1.5f;
        at.before=cut ? at.feet : seen;
        at.sits=true;
        seen=at.origin;
    } else {
        auto& stand=stand::local;
        stand.Update(body.node,body.curPos,eyeCentre(body),body.RagdollActive(),dt);
        at.sits=xr::seated();
        at.feet=stand.feet, at.before=stand.before;
        at.seat=stand.seat, at.seatBefore=stand.seatBefore;
        at.origin=at.eyes(xr::place.eyes(),1);
    }
    behind=stereo::chase;
    // The hands and the head of the last picture, where this tick ends
    auto& reference=xr::displaySample.reference;
    const Vec3 way=at.origin-xr::place.origin;
    reference.m[3][0]+=way.x, reference.m[3][1]+=way.y, reference.m[3][2]+=way.z;
    xr::place.origin=at.origin;
    if (!stereo::chase) {
        own::player.Update(body,dt);
        if (own::buried.update(body.curPos,TransformPoint(xr::displaySample.head.Translation(),reference),dt)) xr::place.recentre(xr::displaySample.head.Translation());
        if (fsw::DevSwitch("FSW_DEV_XR_LOG")) {
            static bool dark=false;
            if (const bool now=own::buried.value>.4f;now!=dark) {
                dark=now;
                const auto eyes=TransformPoint(xr::displaySample.head.Translation(),reference);
                std::fprintf(stderr,"XR eyes %s a wall: %.2f %.2f %.2f, the soldier at %.2f %.2f %.2f\n",dark ? "in" : "out of",
                             eyes.x,eyes.y,eyes.z,body.curPos.x,body.curPos.y,body.curPos.z);
            }
        }
    } else own::buried={}, xr::worn={};
}

#ifndef __vita__
// The triangles of a rifle in the axes of what hands hold (vr_grip.h). Its own go ahead, up and to the right.
inline std::vector<Vec3> corners(ZeroWorld& w,int root) {
    std::vector<Vec3> all;
    Mat4 to;
    if (!Inverse(w.World(root),&to)) return all;
    const auto& sc=w.Scene();
    const auto add=[&](const auto& self,int node) -> void {
        const auto& n=sc.nodes[node];
        if (node!=root && n.flags&0xb) return;
        const auto at=Mul(w.World(node),to);
        // (but not the hull that only casts its shadow)
        if (n.mesh>=0 && !(sc.meshes[n.mesh].flags&1)) for (const auto& p:sc.meshes[n.mesh].prims) if (p.kind==scene::PrimitiveKind::Static && p.geometry)
            for (auto i:p.geometry->indices) {
                const auto& v=p.geometry->vertices[i].pos;
                const auto c=TransformPoint({v[0],v[1],v[2]},at);
                all.push_back({c.z,c.y,-c.x});
            }
        for (int c=n.child;c>=0;c=sc.nodes[c].sibling) self(self,c);
    };
    add(add,root);
    return all;
}

// How hands hold his rifle: the one that he sees
inline void learn(CSoldier& body,const CWeapon& gun) {
    if (grip::learned(gun.typeCrc)) return;
    auto all=guns::surface(gun.typeCrc);
    const auto* own=guns::of(gun.typeCrc);
    grip::learn(gun.typeCrc,all.empty() ? corners(*body.world,gun.node) : std::move(all),own ? own->fore : -.27f,own ? prop::corners(own->kind,guns::Magazine) : std::vector<Vec3>{});
}
#endif

// While the mission loads: the gloves and sleeves of a man whose eyes the player can have, and how they hold his rifle. The first look down would wait for them.
inline void dress([[maybe_unused]] CSoldier& body) {
#ifndef __vita__
    if (const auto* gun=body.weapons[0];gun && gun->node>=0) learn(body,*gun);
    for (int node:body.bodyLods) if (auto rig=fingers(body,node,glove::available)) {
        glove::prepare(body.world->Scene(),*rig,node);
        break;
    }
#endif
}

inline void self(CSoldier& body,render::DisplayList& list) {
    if (!stereo::immersive() || stereo::chase || !body.world) return;
    xr::fit={};
    // Scene submission omits the observer. Submit just the body skin, never
    // the separate head, helmet or weapon hierarchy.
    auto& sc=body.world->Scene();
    std::vector<Mat4> palette;
    const auto& sample=xr::displaySample;
    const auto lit=sc.LightingOf(body.node);
#ifndef __vita__
    // The radio on his back, if he leads a team
    auto& radio=grip::radio;
    const int hook=body.radio>=0 ? body.world->Find(body.node,CalcStrID("phone_null")) : -1;
    const int shoulder=Limb(body,false).shoulder;
    radio.on=hook>=0 && shoulder>=0;
    if (Mat4 room;radio.on && Inverse(sample.reference,&room)) {
        const auto at=[&](int node) { return own::player.of(body) ? own::player.World(sc,node) : sc.World(node); };
        radio.hook=TransformPoint(at(hook).Translation(),room);
        // (from the joint of the arm up and in to where a strap lies)
        const auto joint=TransformPoint(at(shoulder).Translation(),room);
        radio.shoulder=joint+xr::beltFrame(sample).Row(0)*.08f+Vec3{0,.075f,0};
    }
    // Temporarily pose the held rifle for this eye submission only. The
    // firing action always queries the animated muzzle on the game thread.
    auto* gun=body.weapons[0];
    const auto& trigger=sample.hand[xr::Rifle::side()];
    const bool holds=xr::rifleControl.raised && trigger.there() && gun && gun->node>=0 && gun->owner==&body && !gun->stationary;
    if (holds) learn(body,*gun);
    const auto* own=holds ? guns::of(gun->typeCrc) : nullptr;
    grip::gun.on=holds, grip::gun.trigger=xr::Rifle::side(), grip::gun.pulls=xr::rifleControl.squeezes(), grip::gun.line=xr::rifleControl.line;
    if (holds) grip::gun.kind=gun->typeCrc;
    // (what the ring over the target is seen from, or the eye behind the sights)
    static double before=0;
    if (own && sample.time>before) {
        auto& control=xr::rifleControl;
        control.nearest=std::min(control.nearest,grip::gun.eye);
        if (sample.time-before<.3) control.through+=float(sample.time-before)*grip::gun.aimed;
    }
    before=sample.time;
    const auto eyeAt=TransformPoint({(xr::Rifle::side() ? .032f : -.032f)*grip::gun.aimed,0,0},sample.head);
    if ((grip::gun.sights=own)) grip::gun.sight=own->sight, grip::gun.relief=own->relief;
    rifle::shown.weapon=nullptr;
    if (own) {
        using At=xr::Magazine::At;
        const auto& magazine=xr::rifleControl.magazine;
        const auto& way=xr::reload::guns[xr::rifleControl.rounds.gun];
        auto& hands=guns::hands;
        hands.update(*own,sample.time,rifle::shown.rounds,magazine,xr::rifleControl.rounds,grip::gun.pulls,Mul(grip::gun.at,sample.reference),body.curPos.y);
        grip::gun.kick=hands.kick, grip::gun.climbs=hands.climbs;
        grip::gun.fresh=magazine.at==At::Hand ? grip::Gun::New::Hand : magazine.at==At::Seats || (magazine.at==At::Comes && magazine.since>magazine.comes-.1f) ? grip::Gun::New::Seats : grip::Gun::New::None;
        grip::gun.since=magazine.at==At::Comes ? 0 : magazine.since, grip::gun.out=way.down*way.deep;
    } else grip::gun.kick=grip::gun.climbs=0, grip::gun.fresh=grip::Gun::New::None;
    grip::update(sample);
    if (own && guns::hands.falls) prop::draw(list,own->kind,guns::alone(guns::hands.fallen,!guns::hands.spent && !own->belt),sc,body.node);
    if (own && grip::rifle(gun->typeCrc)) {
        const auto at=Mul(grip::gun.at,sample.reference);
        prop::draw(list,own->kind,guns::place(*own,guns::hands.moves,at),sc,body.node);
        guns::dress(list,gun->typeCrc,*own,at,sc,body.node);
        if (grip::gun.fresh!=grip::Gun::New::None) prop::draw(list,own->kind,guns::alone(Mul(grip::gun.magazine,sample.reference),!own->belt),sc,body.node);
        // The next one, in the pouch at the belt with its lower end up
        if (xr::rifleControl.rounds.spare>0 && xr::preferences.manualReload && !xr::rifleControl.magazine.busy()) {
            const auto belt=xr::beltFrame(sample);
            const auto place=TransformPoint(xr::reload::pouch(xr::Rifle::side()==1),belt);
            const auto down=xr::frame(belt.Row(0)*-1,belt.Row(1)*-1,belt.Row(2),{});
            prop::draw(list,own->kind,guns::alone(Mul(xr::frame(down.Row(0),down.Row(1),down.Row(2),place-TransformVector(own->belt ? own->middle : Vec3{0,-.05f,-.135f},down)),sample.reference),!own->belt),sc,body.node);
        }
        rifle::shown={gun,TransformPoint(eyeAt,sample.reference),TransformPoint(own->muzzle,at),Normalize(at.Row(2)*-1),TransformPoint(own->port,at),Normalize(at.Row(0)+at.Row(1)*.35f+at.Row(2)*.25f),rifle::shown.rounds};
    } else if (holds && grip::rifle(gun->typeCrc)) {
        auto& w=*body.world;
        auto& n=w.NodeAt(gun->node);
        const auto at=Mul(grip::gun.at,sample.reference);
        const auto pose=xr::frame(at.Row(2)*-1,at.Row(1),at.Row(0),at.Translation());
        const auto seen=[&](int node,Vec3 otherwise) {
            Mat4 to;
            return node>=0 && Inverse(w.World(gun->node),&to) ? TransformPoint(TransformPoint(w.World(node).Translation(),to),pose) : TransformPoint(otherwise,at);
        };
        rifle::shown={gun,TransformPoint(eyeAt,sample.reference),seen(gun->muzzle,{0,.10f,-.6f}),Normalize(at.Row(2)*-1),seen(gun->shell,{.02f,.1f,-.12f}),Normalize(at.Row(0)+at.Row(1)*.35f+at.Row(2)*.25f),rifle::shown.rounds};
        Mat4 inv;
        if (n.parent>=0 && Inverse(w.World(n.parent),&inv)) {
            auto saved=n.local;
            auto flags=n.flags;
            n.flags&=~0xbu;
            w.SetLocal(gun->node,Mul(pose,inv));
            sc.RenderNow(gun->node,list,nullptr,0xf,nullptr,0xffffffffu,0,lit);
            w.SetLocal(gun->node,saved);
            n.flags=flags;
        }
    }
#endif
    for (int node:body.bodyLods) {
        auto rig=fingers(body,node,glove::available || sample.hand[0].tracked || sample.hand[1].tracked);
        int detail=-1;
#ifndef __vita__
        if (rig) detail=glove::prepare(sc,*rig,node);
#endif
        if (fsw::DevSwitch("FSW_DEV_XR_LOG")) {
            static int last=-1;
            int mask=sample.hand[0].tracked+2*sample.hand[1].tracked;
            if (node>=0 && last!=mask) {
                last=mask;
                std::fprintf(stderr,"XR glove: skin %d tracked %d variant %d rigs %u\n",sc.nodes[node].mesh,mask,rig ? rig->mesh : -1,unsigned(body.world->fingers.size()));
            }
        }
        if (!skin(body,node,sample,true,palette,rig,nullptr,nullptr,detail>=0)) continue;
        auto& n=sc.nodes[node];
        auto flags=n.flags;
        int original=n.mesh;
        if (rig) n.mesh=detail>=0 ? detail : rig->mesh;
        n.flags&=~0xbu;
        n.skinMatrices.swap(palette);
        sc.RenderNow(node,list,nullptr,0xf,nullptr,0xffffffffu,0,lit);
        n.skinMatrices.swap(palette);
#ifndef __vita__
        if (detail>=0) glove::draw(list,std::span(palette).last<40>(),sc,body.node);
#endif
        n.mesh=original;
        n.flags=flags;
        break;
    }
}
} // namespace fsw::game::avatar
