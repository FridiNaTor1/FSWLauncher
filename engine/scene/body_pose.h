#pragma once
// The body of a player who wears a headset, from his head alone: he stands, bends, crouches, kneels, leans, turns, takes
// steps and walks with the soldier whose eyes he has. Only for the picture; nothing of it goes back into the game.
//
// Axes of a bone as in the soldiers' animation sets: x to his left, y up, z forward; with every turn at rest he stands
// upright, legs straight and arms held out. Lengths are the soldier's own, all of them times `scale` for a player who is
// smaller or taller. The state lives in the level, so a foot on the ground stays where it is.
#include "scene/arm_ik.h"

namespace fsw::scene::body {

// The soldiers' skeleton at rest (sld1_ct_*), metres above the ground between the feet
struct Rig {
    Vec3 pelvis{0,1.093f,0}, lumbar{0,1.102f,0}, thorax{.004f,1.280f,.009f}, neck{.004f,1.569f,.061f}, skull{.004f,1.659f,.095f};
    Vec3 hip{.090f,.927f,.022f};       // the left one; the right one is its mirror image
    Vec3 knee{0,-.401f,-.008f};        // in the thigh's axes
    Vec3 ankle{0,-.400f,-.055f};       // in the shin's
    Vec3 toes{0,-.087f,.142f};         // in the foot's
    Vec3 eyes{0,.045f,.091f};          // in the skull's
    float sole=.122f;                  // the ankle above the ground
    float Eyes() const { return skull.y+eyes.y; }
};
inline constexpr float kStandingEyes=1.704f;

inline float smooth(float t) { t=std::clamp(t,0.f,1.f); return t*t*(3-2*t); }
inline float ramp(float v,float from,float to) { return std::clamp((v-from)/(to-from),0.f,1.f); }
inline float wrap(float a) { return std::remainder(a,6.2831853f); }
inline Vec3 heading(float yaw) { return {std::sin(yaw),0,std::cos(yaw)}; }
inline float yawOf(Vec3 v) { return std::atan2(v.x,v.z); }
inline Mat4 axes(Vec3 left,Vec3 up,Vec3 forward,Vec3 at={}) {
    return {{{left.x,left.y,left.z,0},{up.x,up.y,up.z,0},{forward.x,forward.y,forward.z,0},{at.x,at.y,at.z,1}}};
}
inline Mat4 upright(float yaw,Vec3 at={}) { return axes({std::cos(yaw),0,-std::sin(yaw)},{0,1,0},heading(yaw),at); }
inline Mat4 at(Mat4 m,Vec3 p) { m.m[3][0]=p.x; m.m[3][1]=p.y; m.m[3][2]=p.z; return m; }
// The turn by `angle` that takes `from` towards `to` (both at right angles, of length one)
inline Mat4 tilt(Vec3 from,Vec3 to,float angle) {
    return ik::rotate(from,from*std::cos(angle)+to*std::sin(angle),{},{});
}
inline float mix(float a,float b,float t) { return a+(b-a)*t; }
inline Vec3 mix(Vec3 a,Vec3 b,float t) { return a+(b-a)*t; }

// Where a level has its floor near `p`: false, none. `normal` upwards.
struct Ground {
    bool (*trace)(const void*,Vec3 p,float* y,Vec3* normal)=nullptr;
    const void* self=nullptr;
};
// The animated soldier's own feet while he walks
struct Gait {
    bool moving=false;
    float yaw=0;            // the way he goes
    Vec3 centre;            // the ground under his hips
    Mat4 ankle[2];          // left, right, in the level
};
struct Input {
    Mat4 head;              // the eyes in the level: right, up, back
    float ground=0;         // the level's floor where the soldier stands
    float tall=kStandingEyes;  // the player's eyes above his floor when he stands upright
    float turn=0;           // the virtual turn since the last time, round `pivot`: his body turns with it, at once
    Vec3 pivot;
    Gait gait;
    Ground level;
};
enum Bone { Pelvis, Lumbar, Thorax, Neck, Skull, ThighL, ShinL, FootL, ToesL, ThighR, ShinR, FootR, ToesR, kBones };

class Body {
public:
    Mat4 bone[kBones];
    Rig rig;
    float scale=1;
    float yaw=0;            // of the hips
    bool alive=false;
    struct Foot {
        Vec3 at,from,normal{0,1,0};  // the ground under the ankle, where the step began
        float yaw=0,fromYaw=0;
        float phase=1;      // of the step: 1 stands
        float seconds=.3f;
        float raise=0;      // of a step under way: 0..1, for the picture
        Vec3 above;         // the ankle over its place in the soldier's last step, and how it was turned
        Mat4 turn;
    } foot[2];              // left, right
    float kneel=0;          // 0 on both feet, 1 on the right knee
    float walk=0;           // how much the soldier's own legs lead
    Vec3 centre;            // the ground between the feet that carries him

    void Update(const Input& in,float dt) {
        dt=std::clamp(dt,0.f,.1f);
        const Vec3 eyes=in.head.Translation(), up=in.head.Row(1), forward=in.head.Row(2)*-1;
        const float whole=std::clamp(in.tall,1.25f,2.15f)/rig.Eyes();
        const bool torn=!alive || !(Dot(eyes-last,eyes-last)<.6f*.6f) || !std::isfinite(yaw);
        if (torn) scale=whole;
        else scale+=(whole-scale)*(1-std::exp(-dt*3));
        const float k=scale;
        // The way he faces is known with his eyes on his boots as well: there the top of the head points forward
        const Vec3 face{forward.x-up.x*forward.y,0,forward.z-up.z*forward.y};
        const float faceYaw=Dot(face,face)>1e-6f ? yawOf(face) : yaw;
        const Vec3 ahead=heading(faceYaw);
        const Vec3 skull=eyes-(up*rig.eyes.y+forward*rig.eyes.z)*k;
        const Vec3 bow=Normalize(up+Vec3{0,1.2f,0});
        const Vec3 link=rig.skull-rig.neck;
        Vec3 neck=skull-(bow*link.y+ahead*link.z)*k;
        neck.y=std::max(neck.y,in.ground+.22f*k);  // (a headset that lies on the floor, or is lost)

        if (torn) {
            yaw=faceYaw;
            centre={neck.x-ahead.x*Rest()*k,in.ground,neck.z-ahead.z*Rest()*k};
            follow=false; aside=0; kneel=0; walk=in.gait.moving ? 1.f : 0.f; still=0;
            alive=true;
        } else if (in.turn!=0) Turn(in.turn,in.pivot);
        const Vec3 speed=torn || dt<=0 ? Vec3{} : (neck-lastNeck)*(1/dt);
        // (the neck's way of a tick is noisy: half a tenth of a second)
        pace=torn ? Vec3{} : mix(pace,{speed.x,0,speed.z},1-std::exp(-dt*12));
        last=eyes;
        lastNeck=neck;
        walk=std::clamp(walk+(in.gait.moving ? dt/.18f : -dt/.28f),0.f,1.f);

        // --- the hips' way of facing
        float aim=faceYaw;
        if (walk>0) {
            // (the legs go his way; walking backwards or sideways the hips turn towards it as far as they can)
            const float to=wrap(in.gait.yaw-faceYaw);
            aim=faceYaw+(std::fabs(to)>1.92f ? wrap(to+3.14159265f) : std::clamp(to,-.8f,.8f))*smooth(walk);
        }
        const float off=wrap(aim-yaw);
        // A glance leaves them alone: the farther he looks round, the shorter he may do so
        aside=std::fabs(off)>.21f ? aside+dt*(1+2*ramp(std::fabs(off),.5f,1.2f)) : 0;
        if (aside>1.3f || walk>.5f || Dot(pace,pace)>.45f*.45f) follow=true;
        else if (std::fabs(off)<.05f) follow=false;
        const float quick=!follow ? 0 : walk>.5f ? 7.f : mix(3.2f,5.f,ramp(std::fabs(off),.4f,.8f));
        // (from rest and back to rest: the turn itself has a speed)
        spin+=(quick*off-spin)*(1-std::exp(-dt*20));
        yaw=wrap(yaw+spin*dt);
        const float most=1.30f, left=wrap(faceYaw-yaw);
        if (std::fabs(left)>most) yaw=wrap(faceYaw-std::copysign(most,left));
        const Vec3 fore=heading(yaw);
        const Mat4 base=upright(yaw);

        // --- how far he is down, and whether that is a lean or a step
        const float torso=rig.neck.y-rig.hip.y;                 // hips to neck
        const float down=std::max(0.f,rig.neck.y*k-(neck.y-in.ground))/k;
        const float goal=down>(kneel>.5f ? .27f : .36f) && walk<.5f ? 1.f : 0.f;
        kneel=std::clamp(kneel+std::clamp(goal-kneel,-dt*2.8f,dt*2.8f),0.f,1.f);
        const float bend=std::min(down,torso);
        const float reach=std::min(.09f+std::sqrt(bend*(2*torso-bend)),mix(.42f,.22f,ramp(down,.2f,.36f)))*k;
        if (walk>0) centre=centre+pace*(dt*walk);
        const Vec3 rest=Vec3{centre.x,0,centre.z}+fore*(Rest()*k);
        Vec3 out{neck.x-rest.x,0,neck.z-rest.z};
        const float far=ik::distance(out);
        if (far>reach) centre=centre+out*(1-reach/far);
        // Upright beside his feet: he has moved, he does not lean. Else they stay under a lean for a while.
        const float back=walk>0 ? 8.f : down<.05f ? 4.f : .35f;
        out={neck.x-centre.x-fore.x*Rest()*k,0,neck.z-centre.z-fore.z*Rest()*k};
        centre=centre+out*(1-std::exp(-dt*back));
        centre.y=in.ground;

        Steps(in,torn,fore,dt);

        // --- hips and spine: the neck is where the head says, the hips are over the feet
        const float squat=mix(.62f*smooth(down/.36f),.10f,smooth(kneel));  // the back leans forward in a crouch
        Vec3 lean{neck.x-centre.x-fore.x*Rest()*k,0,neck.z-centre.z-fore.z*Rest()*k};
        lean=lean+fore*(std::sin(squat)*torso*k);
        const float length=torso*k, over=neck.y-in.ground;
        const float room=std::max(over-.21f*k,-.2f*k);          // (the hips never sink into the ground)
        const float least=room<length ? std::sqrt(length*length-room*std::fabs(room)) : 0;
        float wide=ik::distance(lean);
        Vec3 way=wide>1e-4f ? lean*(1/wide) : fore;
        if (wide<least) {
            // backwards, onto the heels
            const float along=Dot(lean,fore);
            const Vec3 side=lean-fore*along;
            const float sideways=ik::distance(side);
            const float need=std::sqrt(std::max(0.f,least*least-std::min(sideways*sideways,least*least)));
            lean=side+fore*std::max(along,need);
            wide=ik::distance(lean);
            way=wide>1e-4f ? lean*(1/wide) : fore;
        }
        const float angle=std::asin(std::min(wide/length,.985f));
        const float twist=std::clamp(wrap(faceYaw-yaw),-1.4f,1.4f);
        const Vec3 rise{0,1,0};
        auto turned=[&](float share,float lead) {
            return Mul(upright(yaw+twist*share),tilt(rise,way,std::min(angle*lead,1.85f)));
        };
        // (who runs aside keeps his chest where he looks)
        const Mat4 hips=turned(0,.55f), waist=turned(mix(.22f,.45f,smooth(walk)),.9f), chest=turned(mix(.48f,.82f,smooth(walk)),1.27f);
        Vec3 spine[4]{TransformVector(rig.pelvis-Middle(),hips)*k};
        spine[1]=TransformVector(rig.lumbar-Middle(),hips)*k;
        spine[2]=spine[1]+TransformVector(rig.thorax-rig.lumbar,waist)*k;
        spine[3]=spine[2]+TransformVector(rig.neck-rig.thorax,chest)*k;
        // (long steps need lower hips: the back gives a little)
        const float give=.035f*k*smooth(walk);
        const Vec3 hip=neck-spine[3]-rise*give;
        Put(Pelvis,hips,hip+spine[0]);
        Put(Lumbar,waist,hip+spine[1]+rise*(give*.35f));
        Put(Thorax,chest,hip+spine[2]+rise*(give*.75f));
        const Vec3 crown=Normalize(skull-neck);
        const Mat4 nape=upright(yaw+twist*.75f);
        Put(Neck,Mul(nape,ik::rotate(TransformVector(Normalize(link),nape),crown,{},{})),neck);
        const Vec3 brow=ahead-up*Dot(ahead,up);
        const Vec3 nose=ik::distance(brow)>.05f ? Normalize(brow) : forward;
        Put(Skull,axes(Cross(up,nose),up,nose),skull);

        Legs(in,hips,hip,fore);
        belt=axes(base.Row(0),rise,fore,hip+TransformVector(Vec3{0,1.075f,.01f}-Middle(),hips)*k);
    }
    // How far a place is from the nearer thigh's bone
    float FromThighs(Vec3 p) const {
        float least=9;
        for (int side:{int(ThighL),int(ThighR)}) {
            const Vec3 a=bone[side].Translation(),way=bone[side+1].Translation()-a;
            least=std::min(least,ik::distance(p-a-way*std::clamp(Dot(p-a,way)/std::max(Dot(way,way),1e-6f),0.f,1.f)));
        }
        return least;
    }
    // The middle of the belt: left, up, forward, level with the ground however he bends
    Mat4 belt;

private:
    Vec3 last,lastNeck,pace;
    float spin=0,aside=0,still=0;
    bool follow=false;

    Vec3 Middle() const { return {0,rig.hip.y,rig.hip.z}; }
    float Rest() const { return rig.neck.z-rig.hip.z; }  // the neck in front of the hips of one who stands
    void Put(Bone b,Mat4 turn,Vec3 p) {
        for (int i=0;i<3;++i) for (int j=0;j<3;++j) turn.m[i][j]*=scale;
        bone[b]=at(turn,p);
    }
    void Turn(float by,Vec3 pivot) {
        const Mat4 m=Mul(PoseMatrix({},pivot*-1),upright(by,pivot));
        auto move=[&](Vec3& p) { p=TransformPoint(p,m); };
        yaw=wrap(yaw+by);
        move(centre); move(last); move(lastNeck);
        pace=TransformVector(pace,m);
        for (auto& f:foot) {
            move(f.at); move(f.from);
            f.above=TransformVector(f.above,m);
            f.turn=Mul(f.turn,upright(by));
            f.yaw=wrap(f.yaw+by);
            f.fromYaw=wrap(f.fromYaw+by);
        }
    }
    void Land(const Input& in,Vec3& p,Vec3& normal) const {
        float y=in.ground;
        Vec3 n{0,1,0};
        if (!in.level.trace || !in.level.trace(in.level.self,{p.x,in.ground,p.z},&y,&n) ||
            !(std::fabs(y-in.ground)<.45f*scale) || !(n.y>.6f)) y=in.ground, n={0,1,0};
        p.y=y;
        normal=n;
    }
    // A foot's place under him
    Vec3 Home(int i,Vec3 fore,float* turn) const {
        const float side=i ? -1.f : 1.f, low=smooth(kneel);
        const Vec3 left{fore.z,0,-fore.x};
        *turn=wrap(yaw+side*mix(.14f,.05f,low));
        return centre+left*(side*mix(.115f,.13f,low)*scale)+fore*((i ? mix(-.05f,-.36f,low) : mix(0.f,.24f,low))*scale);
    }
    void Steps(const Input& in,bool torn,Vec3 fore,float dt) {
        const float speed=ik::distance(pace);
        float error[2],turn[2];
        Vec3 home[2];
        for (int i=0;i<2;++i) {
            auto& f=foot[i];
            home[i]=Home(i,fore,&turn[i]);
            if (torn) {
                f={};
                f.at=home[i];
                f.yaw=turn[i];
                Land(in,f.at,f.normal);
            }
            const Vec3 d{f.at.x-home[i].x,0,f.at.z-home[i].z};
            error[i]=ik::distance(d)/scale+std::fabs(wrap(f.yaw-turn[i]))*.24f;
        }
        if (walk>0 && in.gait.moving) {
            // The soldier's legs lead. Where they are when he stops, the feet stay.
            for (int i=0;i<2;++i) {
                auto& f=foot[i];
                const Mat4 m=Walking(in,i);
                const Vec3 a=m.Translation();
                // (from where they stood into his step)
                const float share=smooth(walk);
                f.at=mix(f.at,Vec3{a.x,f.at.y,a.z},share);
                f.yaw=wrap(f.yaw+wrap(yawOf(m.Row(2))-f.yaw)*share);
                f.phase=1;
                f.raise=0;
                Land(in,f.at,f.normal);
            }
            still=0;
            return;
        }
        still=speed<.12f ? still+dt : 0;
        // One foot at a time, the one that is worse off first, unless he hurries
        for (int n=0;n<2;++n) {
            const int i=(error[1]>error[0])!=(n==1);
            auto& f=foot[i];
            const auto& other=foot[1-i];
            if (f.phase<1 || (other.phase<1 && !(error[i]>.42f && other.phase>.55f))) continue;
            const float limit=still>.5f ? .075f : .17f;
            if (error[i]<limit) continue;
            f.from=f.at;
            f.fromYaw=f.yaw;
            f.phase=0;
            f.seconds=std::clamp(.34f-.08f*speed-.12f*std::max(0.f,error[i]-.25f),.17f,.34f);
        }
        for (int i=0;i<2;++i) {
            auto& f=foot[i];
            f.raise=0;
            if (f.phase>=1) continue;
            f.phase=std::min(1.f,f.phase+dt/f.seconds);
            Vec3 lead=pace*(f.seconds*.55f);
            if (const float l=ik::distance(lead);l>.22f*scale) lead=lead*(.22f*scale/l);
            Vec3 to=home[i]+lead*(1-f.phase);
            Vec3 normal;
            Land(in,to,normal);
            const float t=smooth(f.phase);
            f.at=mix(f.from,to,t);
            f.normal=Normalize(mix(f.normal,normal,t));
            f.yaw=wrap(f.fromYaw+wrap(turn[i]-f.fromYaw)*t);
            const Vec3 d{to.x-f.from.x,0,to.z-f.from.z};
            f.raise=std::sin(f.phase*3.14159265f)*std::clamp(.35f+2*ik::distance(d),.35f,1.f);
        }
    }
    // The soldier's own ankle, taken along under this body. Backwards the other foot does the same work.
    Mat4 Walking(const Input& in,int i) const {
        const bool backwards=std::fabs(wrap(in.gait.yaw-yaw))>1.7f;
        Mat4 m=in.gait.ankle[backwards ? 1-i : i];
        Vec3 p=m.Translation()-in.gait.centre;
        if (backwards) {
            m=axes(m.Row(0)*-1,m.Row(1),m.Row(2)*-1);
            // (heel for toe: the slope of the foot is the other way about)
            const Vec3 f=m.Row(2);
            const Vec3 flat=Normalize({f.x,0,f.z});
            m=axes(Cross({0,1,0},flat),{0,1,0},flat);
        }
        return at(m,Vec3{centre.x,0,centre.z}+p);
    }
    void Legs(const Input& in,const Mat4& hips,Vec3 hip,Vec3 fore) {
        const float k=scale, longest=(ik::distance(rig.knee)+ik::distance(rig.ankle))*k*.9985f;
        for (int i=0;i<2;++i) {
            const float side=i ? -1.f : 1.f;
            const auto& f=foot[i];
            const Vec3 root=hip+TransformVector({rig.hip.x*side,0,0},hips)*k;
            // The foot flat on its ground, then up on the ball of it as far as the step or the leg asks
            const Vec3 toe=heading(f.yaw);
            const Mat4 flat=Mul(upright(f.yaw),ik::rotate({0,1,0},f.normal,{},{}));
            const float low=i ? smooth(kneel) : 0.f;
            const Vec3 ground=f.at+Vec3{0,f.raise*.075f*k,0};
            Mat4 turn;
            Vec3 ankle;
            auto lift=[&](float pitch) {
                turn=Mul(PoseMatrix({std::sin(pitch*.5f),0,0,std::cos(pitch*.5f)},{}),flat);
                const Vec3 ball=ground+TransformVector(Vec3{0,rig.sole,0}+rig.toes,flat)*k;
                ankle=ball-TransformVector(rig.toes,turn)*k;
            };
            float pitch=std::max(low*1.05f,f.raise*.38f);
            lift(pitch);
            for (int n=0;n<3;++n) {
                const float over=ik::distance(ankle-root)-longest;
                if (over<=0) break;
                lift(pitch=std::min(pitch+over*5,std::max(pitch,.95f)));
            }
            if (walk>0) {
                auto& last=foot[i];
                const auto towards=[&](Vec3 p,const Mat4& m,float w) {
                    ankle=mix(ankle,p,w);
                    const Vec3 z=Normalize(mix(turn.Row(2),m.Row(2),w)), x=Normalize(Cross(mix(turn.Row(1),m.Row(1),w),z));
                    turn=axes(x,Cross(z,x),z);
                };
                const float w=smooth(walk);
                if (in.gait.moving) {
                    const Mat4 own=Walking(in,i);
                    towards(own.Translation()+Vec3{0,f.at.y,0},own,w);
                    last.above=ankle-f.at;
                    last.turn=turn;
                } else towards(f.at+last.above,last.turn,w);  // the last step comes down
            }
            // Knees forwards, a little outwards, between the hips' way and the foot's
            const Vec3 left{fore.z,0,-fore.x};
            const Vec3 front=Normalize(fore+toe), out{front.z,0,-front.x};
            const Vec3 pole=Normalize(Cross(Normalize(ankle-root),out))+left*(side*.16f*(1-low));
            auto leg=ik::solve(root,ankle,pole,ik::distance(rig.knee)*k,ik::distance(rig.ankle)*k);
            const float floor=f.at.y+.055f*k;
            const float thigh=ik::distance(rig.knee)*k, shin=ik::distance(rig.ankle)*k;
            const Vec3 d=(leg.elbow-root)*(1/thigh), e=(leg.wrist-leg.elbow)*(1/shin);
            // Down onto the knee the leg swings there, whichever way the foot goes meanwhile
            const auto swing=[&](Vec3 from,float high,float way) {
                const float angle=mix(std::atan2(Dot(from,fore)*way,-from.y),std::acos(std::clamp(high,-.3f,1.f)),low);
                const float aside=std::clamp(Dot(from,left),-1.f,1.f)*(1-low), rest=std::sqrt(1-aside*aside);
                return fore*(way*rest*std::sin(angle))-Vec3{0,rest*std::cos(angle),0}+left*aside;
            };
            const float room=std::clamp(root.y-floor,0.f,thigh);
            if (low>0) leg.elbow=root+swing(d,room/thigh,1)*thigh;
            const bool under=leg.elbow.y<floor;
            if (under) {
                // The knee on the ground: from there the foot goes where the shin lets it
                Vec3 dir{leg.elbow.x-root.x,0,leg.elbow.z-root.z};
                if (Dot(dir,fore)<0) dir=dir-fore*Dot(dir,fore);
                dir=ik::distance(dir)>1e-4f ? Normalize(dir) : fore;
                leg.elbow=root+dir*std::sqrt(thigh*thigh-room*room)-Vec3{0,room,0};
            }
            if (low>0) leg.wrist=leg.elbow+swing(e,(leg.elbow.y-ankle.y)/shin,-1)*shin;
            else if (under) leg.wrist=leg.elbow+Normalize(ankle-leg.elbow)*shin;
            const auto segment=[&](Vec3 from,Vec3 to,Vec3 model) {
                const Vec3 along=Normalize(to-from);
                Vec3 z=pole-along*Dot(pole,along);
                z=ik::distance(z)>1e-3f ? Normalize(z) : Normalize(Cross({1,0,0},along));
                const Mat4 m=axes(Cross(along*-1,z),along*-1,z);
                return Mul(m,ik::rotate(TransformVector(model,m),along,{},{}));
            };
            const int first=i ? ThighR : ThighL;
            Put(Bone(first),segment(root,leg.elbow,rig.knee),root);
            Put(Bone(first+1),segment(leg.elbow,leg.wrist,rig.ankle),leg.elbow);
            Put(Bone(first+2),turn,leg.wrist);
            // (the toes stay on the ground when the heel comes up)
            const float curl=low*.9f;
            const Mat4 toes=Mul(PoseMatrix({std::sin(-curl*.5f),0,0,std::cos(curl*.5f)},{}),turn);
            Put(Bone(first+3),toes,leg.wrist+TransformVector(rig.toes,turn)*k);
        }
    }
};

} // namespace fsw::scene::body
