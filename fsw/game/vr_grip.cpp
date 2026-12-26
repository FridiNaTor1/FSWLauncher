#include "game/vr_grip.h"
#include <future>
#include <map>
#include "game/vr_glove.h"
#include "game/vr_prop.h"
#include "platform/xr_preferences.h"

namespace fsw::game::grip {
using scene::ik::distance;
namespace {
float smooth(float t) { t=std::clamp(t,0.f,1.f); return t*t*(3-2*t); }

// From one pose to another; both only turn and move
Mat4 between(const Mat4& a,const Mat4& b,float t) {
    if (t<=0) return a;
    if (t>=1) return b;
    const auto p=a.Translation(), q=b.Translation();
    return PoseMatrix(Interpolate(QuatFromMatrix(a),QuatFromMatrix(b),t),p+(q-p)*t);
}
Mat4 inverse(const Mat4& m) { Mat4 to; Inverse(m,&to); return to; }

// The palm of the left hand (or of the right one in a mirror) against a thing: `back` out of the back of the hand, `along` the fingers. The point
// `up` metres from the wrist, where it is `deep` thick below the joints, lies on `meets`.
Mat4 against(Vec3 back,Vec3 along,Vec3 meets,float up,float deep,int side) {
    if (side) back.x=-back.x, along.x=-along.x, meets.x=-meets.x;
    back=Normalize(back), along=Normalize(along);
    const auto away=Cross(back,along)*(side ? -1.f : 1.f);
    return xr::frame(away,along,back,meets-along*up+back*deep);
}
Hold closed(std::span<const Vec3> mesh,const Mat4& palm,const Close& way) {
    Hold h;
    h.palm=palm;
    const Surface surface(mesh,inverse(palm));
    h.shut=close(glove::pivots(),surface,way);
    h.open=opened(glove::pivots(),surface,way);
    return h;
}

Hold closed(Thing thing,const Mat4& palm,const Close& way) { return closed(prop::corners(prop::Kind(thing),0),palm,way); }

// The left hand at the left barrel of the binoculars: the palm at the side of the prism's housing, above its middle, the fingers over the top
// and into the gap between the barrels, the thumb below.
Hold binocularGrip() {
    constexpr float side=2.820f, ahead=.174f;
    const Vec3 back{std::cos(side),std::sin(side),0};
    const auto over=Vec3{back.y,-back.x,0}*std::cos(ahead)-Vec3{0,0,std::sin(ahead)};
    // The housing's outline is a rounded square of 59 x 61 mm round (-39, 0).
    const auto edge=[](float v,float half) { return std::copysign(half*std::pow(std::abs(v),2/3.2f),v); };
    return closed(Binoculars,against(back,over,{-.039f+edge(back.x,.0294f),edge(back.y,.0307f),.0083f},.0937f,.0132f,0),
                  {{{-.66f,.02f,-.75f},{-.45f,-.30f,-.84f},{-.35f,-.35f,-.87f}},{{-.30f,.62f,-.72f},{.05f,.75f,-.66f},{.1f,.95f,-.30f}}});
}
// The GPS by the rubber handle at its side: the palm round the edge, the fingers behind the case, the thumb on the front of the handle.
Hold receiverGrip(int side) {
    constexpr float round=.474f, rise=.762f;
    const Vec3 back{-std::cos(round),0,-std::sin(round)};
    const auto behind=Vec3{std::sin(round),0,-std::cos(round)}*std::cos(rise)+Vec3{0,std::sin(rise),0};
    return closed(Receiver,against(back,behind,{-.166f,-.3068f,-.040f},.0744f,.0339f,side),
                  {{{-.55f,.10f,-.83f},{-.35f,.10f,-.93f},{-.25f,.20f,-.95f}},{{-.35f,.50f,-.80f},{-.15f,.80f,-.55f},{-.1f,.99f,-.1f}}});
}
// The handset in the fist, deep in the palm: the fingers round the front edge, the thumb along the other edge
Hold handsetGrip(int side) {
    constexpr float rear=.156f, rise=.217f;
    const Vec3 back{-std::sin(rear),0,-std::cos(rear)};
    const auto round=Vec3{std::cos(rear),0,-std::sin(rear)}*std::cos(rise)+Vec3{0,std::sin(rise),0};
    return closed(Handset,against(back,round,{back.x*.018f,-.0049f,back.z*.014f},.0993f,.0147f,side),
                  {{{-.55f,.30f,-.75f},{-.92f,-.05f,-.39f},{-.93f,.05f,-.36f}},{{.03f,.93f,-.36f},{-.07f,.76f,-.65f},{.61f,.56f,-.56f}}});
}

// The rifle's pistol grip: the palm at its side, the web of the thumb behind it, three fingers round it below the trigger guard, the index finger along that
Hold triggerGrip(std::span<const Vec3> mesh,int side) {
    const auto back=Normalize(Vec3{-.985f,0,.17f}), along=Vec3{0,-.26f,-.965f};
    Close way{{{-.66f,.02f,-.75f},{-.45f,-.30f,-.84f},{-.35f,-.35f,-.87f}},{{-.30f,.62f,-.72f},{.05f,.75f,-.66f},{.1f,.95f,-.30f}}};
    for (int d:{1,2,3}) way.from[d]=.8f;
    return closed(mesh,against(back,along-back*Dot(along,back),{-.018f,.010f,.010f},.083f,.0185f,side),way);
}
// Under the fore-end: the palm up, the thumb at its near side, the fingers up the other one
Hold foreGrip(std::span<const Vec3> mesh,float below,float at,int side) {
    const auto back=Normalize(Vec3{.02f,-.99f,-.12f}), along=Vec3{.74f,.13f,-.66f};
    // (as far below it as the knuckles need to be outside of it: one fore-end is wider than another)
    Mat4 palm;
    for (float deep=.020f;deep<.034f;deep+=.001f) {
        palm=against(back,along-back*Dot(along,back),{-.010f,below,at},.083f,deep,side);
        const Surface surface(mesh,inverse(palm));
        const auto& j=glove::pivots();
        bool free=true;
        for (int d=1;d<5;++d) for (float t:{0.f,.25f}) free&=surface.distance(j[d][0]+(j[d][1]-j[d][0])*t,.03f)>girth[d][0]-.002f;
        if (free) break;
    }
    return closed(mesh,palm,
                  {{{-.66f,.02f,-.75f},{-.45f,-.30f,-.84f},{-.35f,-.35f,-.87f}},{{-.30f,.62f,-.72f},{.05f,.75f,-.66f},{.1f,.95f,-.30f}}});
}
// A magazine, held below the well: the palm at its side, the fingers round its front edge, the thumb behind it
Hold magazineGrip(std::span<const Vec3> mesh,int side) {
    float low=1, front=1, rear=-1, wide=0;
    for (const auto& v:mesh) low=std::min(low,v.y);
    const float at=low+.045f;
    for (const auto& v:mesh) if (std::abs(v.y-at)<.03f) front=std::min(front,v.z), rear=std::max(rear,v.z), wide=std::max(wide,std::abs(v.x));
    const auto back=Normalize(Vec3{-.98f,-.10f,-.12f}), along=Vec3{.10f,.20f,-.97f};
    return closed(mesh,against(back,along-back*Dot(along,back),{-wide,at,front+.3f*(rear-front)},.083f,.0185f,side),
                  {{{-.66f,.02f,-.75f},{-.45f,-.30f,-.84f},{-.35f,-.35f,-.87f}},{{-.30f,.62f,-.72f},{.05f,.75f,-.66f},{.1f,.95f,-.30f}}});
}
// The index finger with its tip before the trigger
void reach(const Mat4& palm,Vec3 trigger,Vec3 (&ways)[3]) {
    const auto& j=glove::pivots()[1];
    const auto to=TransformPoint(trigger,inverse(palm));
    float best=1;
    for (float first=-.2f;first<1.2f;first+=.05f) for (float second=.1f;second<1.7f;second+=.05f) for (float spread=-.35f;spread<.36f;spread+=.05f) {
        const float bend[3]{first,second,.6f*second};
        Vec3 now[3];
        bent(j,bend,spread,now);
        auto p=j[0];
        for (int k=0;k<3;++k) p=p+now[k]*(distance(j[k+1]-j[k])-(k==2 ? .006f : 0));
        if (const float off=distance(p-to)+.004f*std::abs(spread);off<best) best=off, std::copy_n(now,3,ways);
    }
}
Rifle hold(std::vector<Vec3> mesh,float middle,const std::vector<Vec3>& magazine) {
    // How low it is there: the hand lies along the fore-end where that goes on
    const auto below=[&](float z) {
        float low=1;
        for (size_t i=0;i+2<mesh.size();i+=3) for (int k=0;k<3;++k) {
            const auto a=mesh[i+k], b=mesh[i+(k+1)%3];
            if ((a.z-z)*(b.z-z)<=0 && a.z!=b.z) low=std::min(low,(a+(b-a)*((z-a.z)/(b.z-a.z))).y);
        }
        return low;
    };
    Rifle r;
    float low=1;
    for (int i=-3;i<4;++i) low=std::min(low,below(middle+.01f*i));
    for (int side:{0,1}) {
        r.trigger[side]=triggerGrip(mesh,side), r.fore[side]=foreGrip(mesh,low,middle,side);
        if ((r.brings=!magazine.empty())) r.magazine[side]=magazineGrip(magazine,side);
        reach(r.trigger[side].palm,{side ? .004f : -.004f,.039f,-.066f},r.pull[side]);
    }
    // It lies where the whole of it, to the tips of its fingers, is on that.
    float first=0, last=0;
    for (int d=1;d<5;++d) {
        const auto& j=glove::pivots()[d];
        auto at=j[0];
        for (int k=0;k<4;++k) {
            const float z=TransformPoint(at,r.fore[0].palm).z-middle;
            first=std::min(first,z), last=std::max(last,z);
            if (k<3) at=at+r.fore[0].shut[3*d+k]*distance(j[k+1]-j[k]);
        }
    }
    const auto goes=[&](float way,float takes) {
        float far=0;
        while (far<.25f && std::abs(below(middle+way*(far+.01f))-low)<.006f) far+=.01f;
        return std::max(0.f,far-takes);
    };
    r.ahead=goes(-1,-first), r.back=goes(1,last);
    return r;
}
std::map<uint32_t,std::future<Rifle>> solving;
std::map<uint32_t,Rifle> rifles;

using Holds=std::array<std::array<Hold,2>,things>;
Holds solve() {
    const auto optics=binocularGrip();
    return {{{optics,optics},{receiverGrip(0),receiverGrip(1)},{handsetGrip(0),handsetGrip(1)}}};
}
std::future<Holds> coming;
}

void begin() { coming=std::async(std::launch::async,solve); }
const Hold& hold(Thing thing,int side) {
    static const Holds all=coming.valid() ? coming.get() : solve();
    return all[thing][side];
}

bool learned(uint32_t kind) { return solving.contains(kind) || rifles.contains(kind); }
void learn(uint32_t kind,std::vector<Vec3> corners,float fore,std::vector<Vec3> magazine) {
    if (!learned(kind) && corners.size()>300) solving[kind]=std::async(std::launch::async,[mesh=std::move(corners),magazine=std::move(magazine),fore]() mutable { return hold(std::move(mesh),fore,magazine); });
}
const Rifle* rifle(uint32_t kind) {
    if (const auto it=solving.find(kind);it!=solving.end() && it->second.wait_for(std::chrono::seconds(0))==std::future_status::ready) rifles[kind]=it->second.get(), solving.erase(it);
    const auto it=rifles.find(kind);
    return it==rifles.end() ? nullptr : &it->second;
}

Mat4 glove(const xr::Hand& h,int side) {
    auto along=h.grip.Row(2)*-1, thumb=h.grip.Row(1);
    auto wrist=h.grip.Translation()-along*.065f;
    if (h.tracked) {
        wrist=h.joints[1];
        along=(h.joints[7]+h.joints[22])*.5f-wrist;
        thumb=h.joints[7]-h.joints[22];
    }
    const auto y=Normalize(along);
    auto z=Cross(y,thumb);
    if (Dot(z,z)<1e-10f) z=Cross(y,std::abs(y.x)<.8f ? Vec3{1,0,0} : Vec3{0,1,0});
    z=Normalize(z);
    return xr::frame(Cross(y,z),y,z*(side ? 1.f : -1.f),wrist);
}

Mat4 Carry::operator()(const Mat4& place,const Mat4& hand,bool held,double time,bool jump,const Vec3* over) {
    const auto& to=held ? hand : place;
    if (jump || before<0) gripped=held, done=1;
    else if (held!=gripped) {
        gripped=held;
        done=0;
        from=Mul(at,inverse(to));
        // (into the hand as fast as it closes; back it has further to go)
        takes=held ? .13f : std::clamp(.14f+.4f*distance(from.Translation()),.16f,.36f);
    } else done=std::min(1.f,done+std::max(0.f,float(time-before))/takes);
    before=time;
    at=done<1 ? Mul(between(from,{},smooth(done)),to) : to;
    if (over && done<1) {
        const float t=smooth(done);
        const auto way=(*over-(hand.Translation()+place.Translation())*.5f)*(4*t*(1-t));
        at=xr::frame(at.Row(0),at.Row(1),at.Row(2),at.Translation()+way);
    }
    return at;
}

namespace {
// The ways of the player's own fingers in the glove's axes
Ways tracked(const xr::Hand& h,const Mat4& glove) {
    Ways w;
    for (int d=0;d<5;++d) for (int k=0;k<3;++k) {
        const auto v=h.joints[3+5*d+k]-h.joints[2+5*d+k];
        w[3*d+k]=Normalize(Vec3{Dot(v,glove.Row(0)),Dot(v,glove.Row(1)),Dot(v,glove.Row(2))});
    }
    return w;
}
// How far the end of a finger is bent: 0 straight, 3.1 back to the wrist
float bend(Vec3 way) { const float a=std::atan2(-way.z,way.y); return a<-1.2f ? a+6.2831853f : a; }
float angle(Vec3 a,Vec3 b) { return std::acos(std::clamp(Dot(a,b),-1.f,1.f)); }

// The fingers of one hand: open towards a thing that is near, closed round one that it holds
struct Fingers {
    const Hold* grip=nullptr;
    float shut=0, near=0, loose[5]{};

    void operator()(Hand& out,const xr::Hand& h,const Mat4& palm,const Hold* held,const Hold* wants,float nearness,float dt,bool jump) {
        if (held) grip=held;
        else if (shut<=0 && wants) grip=wants;
        const float step=jump ? 1 : dt/.12f;
        shut=std::clamp(shut+(held ? step : -step),0.f,1.f);
        near=std::clamp(wants && !held ? nearness : 0.f,near-step,near+step);
        if (!grip) { out.weight=0; return; }
        const float closed=smooth(shut);
        // A finger that the player lifts from it is lifted: none is ever nearer to the thing than the grip has it.
        const auto own=h.tracked ? tracked(h,palm) : Ways{};
        for (int d=0;d<5;++d) {
            float lift=0;
            if (h.tracked && h.valid) {
                const auto &mine=own[3*d+2], &closed=grip->shut[3*d+2], &open=grip->open[3*d+2];
                if (d) lift=(bend(closed)-bend(mine)-.3f)/std::max(.3f,bend(closed)-bend(open));
                else if (const float in=angle(mine,closed), away=angle(mine,open);in>.5f) lift=(in/(in+away)-.62f)/.3f;
                lift=std::clamp(lift,0.f,1.f);
            }
            loose[d]+=(lift-loose[d])*(jump ? 1 : 1-std::exp(-dt/.06f));
            for (int k=0;k<3;++k) out.ways[3*d+k]=mixed(grip->open[3*d+k],grip->shut[3*d+k],closed*(1-loose[d]));
        }
        out.weight=std::max(closed,near);
    }
};

struct Things {
    Carry optics, receiver, handset;
    Fingers fingers[2];
    bool left[2]{};    // it has just let go of something: it opens there although the player's own is still closed
    float leads[2]{};  // how far a thing that stands by itself has its hand
    float grips[2]{};  // and the rifle
    Mat4 last[2];      // where a thing had the hand: turned from the player's own, and how far from it
    float lets[2]{};   // how far the hand is still there after it let go
    bool brought=false;  // his hand has the new magazine; where that was as it came to the gun, in the rifle's axes
    Mat4 from;
    double time=-1;
};
Things all;

// Where the binoculars hang: on the vest as it is drawn, else before the belt, with their fronts down
Mat4 hanging(const xr::Sample& s) {
    if (xr::worn.hung) return xr::Worn::at(xr::worn.optics,s);
    const auto belt=xr::beltFrame(s);
    constexpr float down=1.38f;
    return xr::frame(belt.Row(0),belt.Row(1)*std::cos(down)-belt.Row(2)*std::sin(down),belt.Row(2)*std::cos(down)+belt.Row(1)*std::sin(down),
                     xr::Binoculars::belt(s,xr::seated()));
}
// The GPS at the left hip: upright, its face to the side. It is only seen as it comes and goes.
Mat4 pocketed(const xr::Sample& s) {
    const auto belt=xr::beltFrame(s);
    const auto right=belt.Row(2)*-1, up=belt.Row(1), out=belt.Row(0)*-1;
    return xr::frame(right,up,out,xr::pocket(s,xr::seated())+right*.05f+up*.22f);
}
// The handset at the ear on that side of the head: its cups to the head, the lower one before the mouth
Mat4 talking(const xr::Sample& s,int side) {
    const float out=side ? 1.f : -1.f;
    const auto towards=Normalize(Vec3{-out,0,-.10f});
    auto up=Vec3{out*.10f,.60f,.78f};
    up=Normalize(up-towards*Dot(up,towards));
    const Vec3 ear{out*.088f,-.030f,.088f};
    return Mul(xr::frame(Cross(up,towards),up,towards,ear-up*.078f-towards*.030f),s.head);
}
}

void update(const xr::Sample& s) {
    const bool jump=all.time<0 || s.time<all.time || s.time-all.time>.3;
    const float dt=jump ? 0 : float(s.time-all.time);
    all.time=s.time;
    const Hold* held[2]{};
    const Hold* wants[2]{};
    float near[2]{}, closest[2]{1,1};
    const Mat4 palms[2]{glove(s.hand[0],0),glove(s.hand[1],1)};
    for (auto& h:hands) h.bound=false;
    // The hand goes where the grip has it on a thing that is at `at`.
    const auto lead=[&](int side,const Hold& grip,const Mat4& at) {
        hands[side].bound=true;
        hands[side].palm=Mul(grip.palm,at);
    };
    // An empty hand near a thing, whose grip would have its palm at `at`
    const auto offer=[&](int side,const Hold& grip,Vec3 at) {
        const auto& h=s.hand[side];
        const float far=distance(TransformPoint({0,.06f,-.022f},palms[side])-at);
        if (!h.valid || far>closest[side]) return;
        closest[side]=far;
        wants[side]=&grip;
        const float close=smooth((.17f-far)/.11f);
        const bool fist=h.squeeze || h.shape==xr::Shape::Fist;
        near[side]=all.left[side] ? close : fist ? 0 : close*(h.tracked ? .65f : 1.f);
    };
    const auto carried=[&](Carry& carry,const Mat4& place,const Mat4& hand,int side,const Vec3* over=nullptr) {
        const bool has=side>=0;
        const auto at=carry(place,hand,has,s.time,jump,over);
        if (!has) return at;
        return xr::frame(at.Row(0),at.Row(1),at.Row(2),at.Translation()+hands[side].missed*carry.in());
    };

    {
        const auto& grip=hold(Binoculars);
        const auto place=hanging(s);
        const bool has=xr::binoculars.held && s.hand[0].there();
        auto hand=place;
        if (has) {
            hand=Mul(inverse(grip.palm),palms[0]);
            // Before the eyes they come square to them, and the hand with them.
            const float far=xr::Binoculars::fromEyes(s,xr::Binoculars::palm(s));
            if (const float at=smooth((.26f-far)/.08f);at>0) {
                const auto& head=s.head;
                hand=between(hand,xr::frame(head.Row(0),head.Row(1),head.Row(2),TransformPoint({0,-.012f,-.115f},head)),at);
                lead(0,grip,hand);
            }
            held[0]=&grip;
        } else offer(0,grip,TransformPoint(TransformPoint({0,.06f,-.022f},grip.palm),place));
        binoculars=carried(all.optics,place,hand,has ? 0 : -1);
    }
    {
        // It stands before the eyes by itself (xr::receiverFrame), beside the hand that has it: the hand goes to its handle.
        const int side=xr::gpsHand;
        const bool has=xr::gpsOpen && s.hand[side].there();
        const auto stands=xr::receiverFrame(s);
        for (int i=0;i<2;++i) {
            auto& leads=all.leads[i];
            const float step=jump ? 1 : dt/.15f;
            leads=std::clamp(leads+(has && i==side ? step : -step),0.f,1.f);
            if (leads<=0 || i!=side) continue;
            const auto& grip=hold(Receiver,i);
            lead(i,grip,between(Mul(inverse(grip.palm),palms[i]),stands,smooth(leads)));
        }
        const auto place=pocketed(s);
        if (has) held[side]=&hold(Receiver,side);
        else for (int i=0;i<2;++i) if (!held[i]) offer(i,hold(Receiver,i),xr::pocket(s,xr::seated()));
        receiver=all.receiver(place,stands,has,s.time,jump);
        receiverShown=has || all.receiver.moves();
    }
    {
        static int last=0;
        const int side=xr::radioHand;
        const bool has=side>=0 && radio.on && s.hand[side].there();
        if (has) last=side;
        auto hand=talking(s,last);
        if (has) {
            const auto& grip=hold(Handset,side);
            const auto mine=Mul(inverse(grip.palm),palms[side]);
            const float at=smooth((.28f-distance(mine.Translation()-hand.Translation()))/.16f);
            hand=between(mine,hand,at);
            // (as it is taken at the ear the hand goes to it as fast as it comes)
            if (at>0) lead(side,grip,between(mine,hand,smooth(all.handset.in())));
            held[side]=&grip;
        } else if (radio.on && !xr::gpsOpen) {
            // (where it is with the elbow raised, and as with a telephone)
            for (int i=0;i<2;++i) if (!held[i]) {
                const auto& grip=hold(Handset,i);
                offer(i,grip,TransformPoint({-.18f,.08f,0},xr::yawFrame(s.head)));
                offer(i,grip,TransformPoint(TransformPoint({0,.06f,-.022f},grip.palm),talking(s,i)));
            }
        }
        const auto belt=xr::beltFrame(s);
        const auto place=xr::frame(belt.Row(0),belt.Row(1),belt.Row(2),radio.hook);
        handset=carried(all.handset,place,hand,has ? side : -1,&radio.shoulder);
        handsetShown=radio.on && (has || all.handset.moves());
    }
    const auto* rifle=gun.on ? grip::rifle(gun.kind) : nullptr;
    const int pulls=gun.trigger;
    {
        const float step=jump ? 1 : dt/.15f;
        const auto leads=[&](int i,bool has) { return all.grips[i]=std::clamp(all.grips[i]+(has ? step : -step),0.f,1.f); };
        if (rifle && !held[pulls]) {
            constexpr Vec3 middle{0,.083f,-.020f};  // of a palm
            const int other=1-pulls;
            const auto back=Normalize(gun.line*-1), right=Normalize(Cross({0,1,0},back)), up=Cross(back,right);
            const auto& grip=rifle->trigger[pulls];
            const auto turn=xr::frame(right,up,back,{});
            // The grip is where his palm is, whatever way his hand lies.
            const auto mine=TransformPoint(middle,palms[pulls])+hands[pulls].missed;
            gun.at=xr::frame(right,up,back,mine-TransformVector(TransformPoint(middle,grip.palm),turn));
            // Hands in the air can't feel a stock at the cheek. When the eye of that side comes close behind the rear sight, the rifle goes the rest of the way,
            // so that the line of sight goes through it, along where it pointed already.
            const auto eye=TransformPoint({pulls ? .032f : -.032f,0,0},s.head)-TransformPoint(gun.sight,gun.at);
            const float aside=Dot(eye,right), above=Dot(eye,up), behind=Dot(eye,back), wide=std::hypot(aside,above);
            // (and as he looks along it: a rifle that lies near his face while he looks about, or down for a magazine, isn't aimed)
            const float looks=-Dot(s.head.Row(2),gun.line), aims=gun.sights && behind>.02f && behind<.42f ?
                smooth(((gun.aimed>.5f ? .15f : .12f)-wide)/.04f)*smooth((looks-(gun.aimed>.5f ? .88f : .92f))/.03f) : 0;
            gun.eye=behind>-.1f && behind<.5f ? wide : 1;
            gun.aimed=jump ? aims : gun.aimed+(aims-gun.aimed)*(1-std::exp(-dt/.07f));
            // (and so near that the ring of the hole is wide open round the front sight; not nearer, where the picture would cut into a cover below it)
            const float nearer=std::clamp(behind-gun.relief,-.065f,.09f);
            gun.at=xr::frame(right,up,back,gun.at.Translation()+(right*aside+up*above+back*nearer)*gun.aimed);
            if (gun.kick || gun.climbs) {
                // (about the shoulder)
                constexpr Vec3 butt{0,.06f,.26f};
                const float half=.5f*gun.climbs;
                gun.at=Mul(Mul(PoseMatrix({},butt*-1),PoseMatrix({std::sin(half),0,0,std::cos(half)},butt+Vec3{0,0,gun.kick})),gun.at);
            }
            lead(pulls,grip,between(Mul(inverse(grip.palm),palms[pulls]),gun.at,smooth(leads(pulls,true))));
            held[pulls]=&grip;
            // The other one brings a new magazine: in his hand where that is, and then the last bit by itself, with the hand on it.
            if (gun.fresh==Gun::New::None) all.brought=false;
            else if (rifle->brings) {
                const auto& grip=rifle->magazine[other];
                const auto mine=Mul(inverse(grip.palm),palms[other]);
                if (gun.fresh==Gun::New::Hand) {
                    all.brought=s.hand[other].there();
                    gun.magazine=mine;
                    all.from=Mul(mine,inverse(gun.at));
                    if (all.brought && !held[other]) lead(other,grip,mine), held[other]=&grip;
                } else {
                    const float t=std::clamp(gun.since/.15f,0.f,1.f);
                    const auto below=PoseMatrix({},gun.out);
                    gun.magazine=Mul(t<.55f ? between(all.brought ? all.from : PoseMatrix({},gun.out*2.5f),below,smooth(t/.55f)) : PoseMatrix({},gun.out*(1-(t-.55f)/.45f)),gun.at);
                    if (all.brought && gun.since<.26f && s.hand[other].there() && !held[other]) lead(other,grip,gun.magazine), held[other]=&grip;
                }
            }
            // The other hand is where along the fore-end his own is.
            const auto& fore=rifle->fore[other];
            const auto lies=TransformPoint(middle,fore.palm), his=TransformPoint(TransformPoint(middle,palms[other]),inverse(gun.at));
            const float along=std::clamp(his.z-lies.z,-rifle->ahead,rifle->back), off=distance(lies+Vec3{0,0,along}-his);
            const bool near=!held[other] && s.hand[other].there() && (off<(all.grips[other]>0 ? .20f : .15f) || (all.grips[other]>0 && !s.hand[other].valid));
            if (const float has=leads(other,near);has>0 && !held[other]) {
                auto at=gun.at;
                const auto moved=TransformPoint({0,0,along},gun.at);
                at.m[3][0]=moved.x, at.m[3][1]=moved.y, at.m[3][2]=moved.z;
                lead(other,fore,between(Mul(inverse(fore.palm),palms[other]),at,smooth(has)));
                if (near) held[other]=&fore;
            }
        } else leads(0,false), leads(1,false), gun.aimed=0, gun.eye=1;
    }
    for (int i=0;i<2;++i) {
        const auto& h=s.hand[i];
        // From where a thing had it the hand comes back to the player's own.
        if (hands[i].bound) {
            const auto turn=Mul(hands[i].palm,inverse(palms[i]));
            all.last[i]=xr::frame(turn.Row(0),turn.Row(1),turn.Row(2),hands[i].palm.Translation()-palms[i].Translation());
            all.lets[i]=1;
        } else if (all.lets[i]>0 && h.there() && !jump) {
            all.lets[i]=std::max(0.f,all.lets[i]-dt/.15f);
            hands[i].bound=all.lets[i]>0;
            const auto off=between({},all.last[i],smooth(all.lets[i]));
            const auto turn=Mul(off,palms[i]);
            hands[i].palm=xr::frame(turn.Row(0),turn.Row(1),turn.Row(2),palms[i].Translation()+off.Translation());
        } else all.lets[i]=0;
        all.left[i]=held[i] || (all.left[i] && h.there() && (h.squeeze || h.shape==xr::Shape::Fist));
        all.fingers[i](hands[i],h,palms[i],held[i],wants[i],near[i],dt,jump);
        if (rifle && i==pulls) for (int k=0;k<3;++k) hands[i].ways[3+k]=mixed(hands[i].ways[3+k],rifle->pull[i][k],smooth(gun.pulls));
    }
}
}
