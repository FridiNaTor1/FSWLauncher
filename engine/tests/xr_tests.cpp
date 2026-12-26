#include "platform/xr_menu.h"
#include "platform/xr_equipment.h"
#include "platform/xr_pointer.h"
#include "scene/arm_ik.h"
#include "platform/xr_fingers.h"
#include "xr_poses.h"
#include <cstdio>
#include <vector>
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)

// A real hand (xr_poses.h) with the root of its index finger at `at`: pointing, open, relaxed, a fist, or pinching.
static fsw::xr::Hand hand(int side, int pose, fsw::xr::Vec3 at) {
    using namespace fsw::xr;
    Joints j;
    for (int k=0;k<26;++k) {
        auto p=poses[pose][k]-poses[pose][7];
        if (!side) p.x=-p.x;
        j.p[k]=at+p;
        j.tracked[k]=true;
    }
    Hand h;
    Fingers f;
    if (!f.read(j,h)) h={};
    return h;
}

// The ray of a hand or a controller, at every refresh rate: calm, close behind, there through short losses, and it knows where it was.
static int handRay() {
    using namespace fsw::xr;
    const auto degrees=[](Vec3 a, Vec3 b) { const auto d=a-b; return 2*std::asin(std::min(1.f,.5f*std::sqrt(Dot(d,d))))*57.29578f; };
    const auto turned=[](float yaw, float pitch) { return Normalize(Vec3{std::tan(yaw/57.29578f),std::tan(pitch/57.29578f),-1}); };
    for (int rate:{60,72,90,120}) for (int side:{0,1}) for (bool bare:{true,false}) {
        const float dt=1.f/rate;
        Sample s;
        s.focused=true;
        auto& h=s.hand[side];
        h.valid=true;
        h.tracked=bare;
        h.from={side ? .18f : -.18f,-.3f,-.3f};
        // It is there at once, and rests where the hand rests although the tracking trembles.
        HandRay ray;
        unsigned seed=1;
        const auto noise=[&](float size) { seed=seed*1103515245+12345; return size*(float((seed>>16)&0x7fff)/16384-1); };
        float worst=0;
        for (int i=0;i<4*rate;++i) {
            h.way=turned(bare ? noise(1) : noise(.2f),bare ? noise(1) : noise(.2f));
            CHECK(ray.update(s,side,dt) && ray.seen);
            if (i>rate) worst=std::max(worst,degrees(ray.way,turned(0,0)));
        }
        CHECK(worst<(bare ? .6f : .2f));
        // A quarter of a turn a second: close behind, and `before` gives the way of that time.
        std::vector<Vec3> was;
        for (int i=0;i<rate/2;++i) {
            h.way=turned(-20+90.f*i/rate,0);
            CHECK(ray.update(s,side,dt));
            was.push_back(ray.way);
            if (i>rate/4) CHECK(degrees(ray.way,h.way)<(bare ? 4 : 1.5f));
        }
        for (float back:{.07f,.2f,.35f}) {
            const int pictures=int(std::ceil(back*rate-.001f));
            CHECK(degrees(ray.before(back),was[was.size()-1-pictures])<.01f);
        }
        CHECK(degrees(ray.before(0),ray.way)<.01f);
        // Six pictures without the hand, and it goes on from there without a jump; after more it starts anew where the hand is.
        const auto way=ray.way;
        h.valid=false;
        for (int i=0;i<6;++i) CHECK(!ray.update(s,side,dt) && ray.seen && degrees(ray.way,way)<.01f);
        h.valid=true;
        CHECK(ray.update(s,side,dt) && degrees(ray.way,way)<(bare ? 2.5f : 2.f));
        h.valid=false;
        for (int i=0;i<7;++i) ray.update(s,side,dt);
        CHECK(!ray.seen);
        h.valid=true;
        h.way=turned(40,-20);
        CHECK(ray.update(s,side,dt) && degrees(ray.way,h.way)<.01f && degrees(ray.before(.35f),h.way)<.01f);
        s.focused=false;
        CHECK(!ray.update(s,side,dt) && !ray.seen);
    }
    return 0;
}

// The pointer on the menus' screen: a finger on a touch screen, for either hand and whatever its fingers do.
static int menuPointer() {
    using namespace fsw::xr;
    screen=Screen();
    const auto still=[](MenuRay& ray, const Sample& s, int updates=60) { for (int i=0;i<updates;++i) ray.update(s); };
    for (int side:{0,1}) {
        const float x=side ? .18f : -.18f;
        for (int pose=0;pose<int(std::size(poses));++pose) {
            // Seen: the pointer is there at once, also with the arm on a rest, and stays on the screen wherever the hand is.
            for (Vec3 at:{Vec3{x,-.22f,-.35f},Vec3{x,-.38f,-.3f},Vec3{x*2,-.6f,-.1f},Vec3{x,.1f,-.4f},Vec3{x,-.3f,.2f}}) {
                Sample s;
                s.focused=true;
                s.hand[side]=hand(side,pose,at);
                CHECK(s.hand[side].valid);
                MenuRay ray;
                ray.update(s);
                CHECK(ray.visible && ray.side==side && !ray.down);
                CHECK(ray.hit.x>=0 && ray.hit.x<=1 && ray.hit.y>=0 && ray.hit.y<=1);
            }
        }
        // Relaxed on the arm's rest it points at the screen, and it can reach every corner.
        Sample s;
        s.focused=true;
        s.hand[side]=hand(side,1,{x,-.35f,-.33f});
        MenuRay ray;
        still(ray,s);
        CHECK(!ray.beam[side].past);

        // The runtime's own ray comes first.
        const auto aim=[&](float u, float v) {
            auto& h=s.hand[side];
            h.from={x,-.3f,-.3f};
            h.way=Normalize(Vec3{(u-.5f)*menuWidth,(.5f-v)*menuHeight,-2}-h.from);
        };
        aim(.25f,.7f);
        still(ray,s);
        CHECK(std::abs(ray.hit.x-.25f)<.002f && std::abs(ray.hit.y-.7f)<.002f);

        // Any shape presses with thumb and index finger. The press stays where the hand pointed before the fingers closed, for as long
        // as it only shakes; further away it is a drag, without a jump.
        const auto before=ray.hit;
        aim(.26f,.71f);
        s.hand[side].press=true;
        ray.update(s);
        CHECK(ray.down && ray.visible && std::hypot(ray.hit.x-before.x,ray.hit.y-before.y)<.002f);
        const auto pressed=ray.hit;
        still(ray,s);
        CHECK(ray.down && ray.hit.x==pressed.x && ray.hit.y==pressed.y);
        for (float u=.26f;u<.6f;u+=.01f) {
            const auto was=ray.hit;
            aim(u,.71f);
            ray.update(s);
            CHECK(ray.hit.x>=was.x && ray.hit.x-was.x<.05f);
        }
        still(ray,s);
        CHECK(ray.down && ray.hit.x>.5f && ray.hit.x<.6f);
        s.hand[side].press=false;
        ray.update(s);
        CHECK(!ray.down && !ray.cancel && ray.visible && ray.hit.x>.5f);

        // A hand that is lost for a moment goes on, for longer it lets go without a press.
        s.hand[side].press=true;
        ray.update(s);
        CHECK(ray.down);
        const auto kept=s.hand[side];
        s.hand[side]={};
        still(ray,s,4);
        CHECK(ray.down && ray.visible);
        s.hand[side]=kept;
        ray.update(s);
        CHECK(ray.down);
        s.hand[side]={};
        bool let=false;
        for (int i=0;i<20;++i) ray.update(s), let|=ray.cancel;
        CHECK(let && !ray.down && !ray.visible);
        // One that comes into sight pinching has to open first.
        s.hand[side]=kept;
        still(ray,s,5);
        CHECK(!ray.down && ray.visible);

        // Past the screen nothing is pressed where there is something to choose, and everything goes on where there isn't.
        s.hand[side].press=false;
        aim(.5f,2.5f);
        still(ray,s);
        CHECK(ray.visible && ray.beam[side].past && ray.hit.y>.99f);
        s.hand[side].press=true;
        const auto choose=[](Vec3, bool, bool on) { return on; };
        ray.update(s,false,choose);
        CHECK(!ray.down);
        s.hand[side].press=false;
        ray.update(s,false,choose);
        s.hand[side].press=true;
        ray.update(s);
        CHECK(ray.down);
    }
    // Both hands: the one that pinches leads, the one past the screen doesn't.
    Sample s;
    s.focused=true;
    for (int i:{0,1}) {
        s.hand[i]=hand(i,1,{i ? .18f : -.18f,-.3f,-.3f});
        s.hand[i].from={i ? .18f : -.18f,-.3f,-.3f};
        s.hand[i].way=Normalize(Vec3{i ? .5f : -.5f,0,-2}-s.hand[i].from);
    }
    MenuRay ray;
    still(ray,s);
    CHECK(ray.side==1 && ray.hit.x>.6f);
    s.hand[0].press=true;
    ray.update(s);
    CHECK(ray.side==0 && ray.down && ray.hit.x<.4f);
    s.hand[0].press=false;
    still(ray,s);
    CHECK(ray.side==0 && !ray.down);
    s.hand[0].way={0,-1,0};
    still(ray,s);
    CHECK(ray.side==1);

    // Controllers: the trigger is the finger where there is something to press, and then no button. The sticks put the pointer to sleep
    // until it is moved again.
    for (int side:{0,1}) {
        Sample c;
        c.focused=true;
        auto& h=c.hand[side];
        h.valid=true;
        h.from={side ? .2f : -.2f,-.3f,-.3f};
        const auto aim=[&](float u, float v) { h.way=Normalize(Vec3{(u-.5f)*menuWidth,(.5f-v)*menuHeight,-2}-h.from); };
        aim(.3f,.4f);
        MenuRay ray;
        still(ray,c,20);
        CHECK(ray.visible && ray.side==side && std::abs(ray.hit.x-.3f)<.001f);
        h.press=true;
        ray.update(c,false,[](Vec3, bool hand, bool on) { return hand && on; });
        CHECK(!ray.down && !ray.taken);
        h.press=false;
        ray.update(c);
        h.press=true;
        ray.update(c);
        CHECK(ray.down && ray.taken==(side ? kCross : kL1));
        h.press=false;
        ray.update(c);
        CHECK(!ray.down && !ray.taken);
        ray.update(c,true,[](Vec3, bool, bool) { return true; });
        still(ray,c,5);
        CHECK(!ray.visible);
        aim(.4f,.5f);
        still(ray,c,20);
        CHECK(ray.visible);
        c.focused=false;
        ray.update(c);
        CHECK(!ray.visible && !ray.down);
    }
    return 0;
}

// A head at `at` that looks `yaw` degrees to the right and `pitch` up.
static fsw::scene::Mat4 headAt(fsw::scene::Vec3 at, float yaw, float pitch) {
    const float a=-yaw*.0087266f, b=pitch*.0087266f;
    using fsw::scene::PoseMatrix;
    return Mul(PoseMatrix({std::sin(b),0,0,std::cos(b)},{}),PoseMatrix({0,std::sin(a),0,std::cos(a)},at));
}

// The flat screen opens where the player looks and stays there; what points at it goes by its own axes.
static int flatScreen() {
    using namespace fsw::xr;
    using fsw::scene::Vec3;
    const auto degrees=[](float a) { return a*57.29578f; };
    const float dt=1/90.f;
    for (float yaw:{0.f,35.f,-120.f,179.f}) for (float pitch:{0.f,-50.f,-88.f,20.f,65.f,89.f}) {
        const Vec3 eyes{.4f,1.2f,-.3f};
        const auto head=headAt(eyes,yaw,pitch);
        CHECK(std::abs(degrees(turnTo(turnedBy({0,0,-1},yaw/57.29578f),lookAlong(head))))<.1f);
        Screen s;
        s.update(head,1,dt);
        const auto middle=s.place.Translation()-eyes;
        CHECK(std::abs(length(middle)-Screen::kFar)<1e-4f);
        CHECK(std::abs(degrees(turnTo(s.way,{middle.x,0,middle.z})))<.1f);
        // At the height of the eyes, a little lower at the most for one who looks down, higher for one who lies.
        const float up=degrees(std::asin(middle.y/Screen::kFar));
        CHECK(up>-5.5f && up<30.5f && (std::abs(pitch)>12 || std::abs(up)<.1f) && (pitch<60 || up>25));
        // Its face is towards him, and it stands upright.
        CHECK(Dot(Normalize(middle*-1),s.place.Row(2))>.9999f && std::abs(s.place.Row(0).y)<1e-5f && s.place.Row(1).y>.8f);
        CHECK(length(Cross(s.place.Row(0),s.place.Row(1))-s.place.Row(2))<1e-5f);
        const auto same=fsw::scene::PoseMatrix(fsw::scene::QuatFromMatrix(s.place),s.place.Translation());
        for (int i=0;i<4;++i) CHECK(length(same.Row(i)-s.place.Row(i))<1e-4f);
        CHECK(length(s.at(eyes)-Vec3{0,0,Screen::kFar})<1e-4f);
    }
    // It stays while he looks round, also when a film follows the menu, unless he looks elsewhere then. What is behind him for a while comes to him.
    Screen s;
    s.update(headAt({},0,0),1,dt);
    for (int i=0;i<300;++i) s.update(headAt({.1f,-.05f,0},i%2 ? 50.f : -45.f,-20),1,dt);
    s.update(headAt({},20,0),0,dt);
    CHECK(length(s.way-Vec3{0,0,-1})<1e-5f);
    s.update(headAt({},50,0),1,dt);
    CHECK(std::abs(degrees(turnTo({0,0,-1},s.way))-50)<.1f);
    for (int i=0;i<90;++i) s.update(headAt({},-60,0),1,dt);
    CHECK(std::abs(degrees(turnTo({0,0,-1},s.way))-50)<.1f);
    for (int i=0;i<30;++i) s.update(headAt({},-60,0),1,dt);
    CHECK(std::abs(degrees(turnTo({0,0,-1},s.way))+60)<.1f);
    s.open=false;
    s.update(headAt({},170,0),1,dt);
    CHECK(std::abs(degrees(turnTo({0,0,-1},s.way))-170)<.1f);

    // What a hand points at is the same wherever it stands.
    for (float yaw:{0.f,140.f}) {
        const auto head=headAt({.2f,.1f,.3f},yaw,0);
        screen=Screen();
        screen.update(head,1,dt);
        Sample in;
        in.focused=true;
        in.head=head;
        auto& h=in.hand[1];
        h.valid=h.tracked=true;
        h.from=TransformPoint({.2f,-.3f,-.35f},head);
        const auto spot=TransformPoint({(.7f-.5f)*menuWidth,(.5f-.2f)*menuHeight,0},screen.place);
        h.way=Normalize(spot-h.from);
        MenuRay ray;
        for (int i=0;i<60;++i) ray.update(in);
        CHECK(ray.visible && !ray.beam[1].past && std::abs(ray.hit.x-.7f)<.002f && std::abs(ray.hit.y-.2f)<.002f);
        h.way=h.way*-1;
        for (int i=0;i<60;++i) ray.update(in);
        CHECK(ray.beam[1].past);
    }
    screen=Screen();
    return 0;
}

// Straight ahead in the world: a pause changes nothing that he sees, a film begins it anew where he looks.
static int straightAhead() {
    using namespace fsw::xr;
    using fsw::scene::Vec3;
    const auto north=turnedBy({0,0,-1},.7f);
    // Where in the level he looks, with the room's straight ahead at `start`
    const auto sees=[](Vec3 start, float yaw) { return turnedBy(start,yaw/57.29578f); };
    const auto off=[](Vec3 a, Vec3 b) { return std::abs(turnTo(a,b))*57.29578f; };
    screen=Screen();
    Ahead a;
    auto start=a.enter(headAt({},30,0),4,{},north,false);
    CHECK(off(sees(start,30),north)<.1f);
    // Another man, elsewhere: he goes on looking the same way.
    a.keep(headAt({},-70,0),{},sees(start,-70),start);
    const auto before=sees(start,-70);
    start=a.enter(headAt({},-70,0),9,{30,0,8},north,false);
    CHECK(off(sees(start,-70),before)<.1f);
    a.keep(headAt({},-70,0),{30,0,8},before,start);
    // The pause menu, and back: as it was, also if he looks a little beside; and if he has turned in his chair meanwhile, what he saw is ahead again.
    screen.update(headAt({},-70,0),1,.01f);
    CHECK(off(a.enter(headAt({},-60,0),9,{30,0,8},before,true),start)<.1f);
    a.keep(headAt({},-70,0),{30,0,8},before,start);
    start=a.enter(headAt({},90,0),9,{30,0,8},before,true);
    CHECK(off(sees(start,90),before)<.1f);
    // A film that has moved him or turned the camera: ahead as the camera looks, where the screen stood.
    a.keep(headAt({},90,0),{30,0,8},before,start);
    screen=Screen();
    screen.update(headAt({},100,0),0,.01f);
    start=a.enter(headAt({},80,0),9,{50,0,8},north,true);
    CHECK(off(sees(start,100),north)<.1f);
    // ... or where he looks, if that is somewhere else by then.
    start=a.enter(headAt({},-20,0),9,{90,0,8},north,true);
    CHECK(off(sees(start,-20),north)<.1f);
    a.lost();
    start=a.enter(headAt({},10,0),9,{90,0,8},north,false);
    CHECK(off(sees(start,10),north)<.1f);
    screen=Screen();
    return 0;
}

int main() {
    using namespace fsw::xr;
    using namespace fsw::scene::ik;
    for (auto goal:{Vec3{0,0,0}, Vec3{.1f,-.2f,-.3f}, Vec3{0,-1,0}, Vec3{0,0,-3}}) {
        auto arm=solve({},goal,{0,-1,0},.27f,.28f);
        CHECK(std::abs(distance(arm.elbow)-.27f)<1e-4f);
        CHECK(std::abs(distance(arm.wrist-arm.elbow)-.28f)<1e-4f);
        CHECK(distance(arm.wrist)<=.5501f);
        if (distance(goal)>.01f && distance(goal)<.55f) CHECK(distance(arm.wrist-goal)<1e-5f);
        const auto m=rotate({1,0,0},arm.elbow,{1,0,0},{});
        CHECK(distance(TransformPoint({1.27f,0,0},m)-arm.elbow)<1e-4f);
    }
    if (handRay() || menuPointer() || flatScreen() || straightAhead()) return 1;
    Sample s;
    Controls controls;
    s.focused = true;
    auto& left=s.hand[0];
    auto& right=s.hand[1];
    left.valid=right.valid=true;
    left.grip=fsw::scene::PoseMatrix({}, {-.15f,-.2f,-.45f});
    right.grip=fsw::scene::PoseMatrix({}, {.2f,-.3f,-.4f});
    auto tick = [&] {
        PadState pad;
        controls.update(s,pad,true,false);
        return pad.buttons;
    };
    CHECK(!wristVisible(s));
    left.grip=fsw::scene::PoseMatrix({-.70710678f,0,.70710678f,0},{.03f,-.15f,-.46f});
    CHECK(wristVisible(s));
    // A finger that waits before a place on the panel, comes to it from there and goes on to `to`. What it presses first, within a tenth of a second.
    auto poke=[&](float x,float y,Vec3 from={0,0,.09f},Vec3 to={}) {
        // (it is elsewhere at once, as if misread: that is waited for)
        right.tip=TransformPoint(Vec3{x,y,0}+from,wristFrame(s));
        for (int i=0;i<13;++i) tick();
        for (int i=-40;i<=16;++i) {
            right.tip=TransformPoint(Vec3{x,y,0}+from*(1-std::clamp(.1f*i,0.f,1.f))+to*std::clamp(.1f*(i-10),0.f,1.f),wristFrame(s));
            if (const auto b=tick()) return i>=10 ? b : uint16_t(0xffff);
        }
        return uint16_t(0);
    };
    for (auto t:tiles) {
        if (t.team || t.button==kR1) continue;
        CHECK(poke(t.x,t.y)==t.button);
        // It stays pressed: the finger goes on until it meets the arm, and trembles.
        for (Vec3 off:{Vec3{0,0,-.02f},Vec3{.004f,.005f,-.05f},Vec3{-.026f,.018f,-.03f},Vec3{0,0,.022f}}) {
            right.tip=TransformPoint(Vec3{t.x,t.y,0}+off,wristFrame(s));
            CHECK(tick()==t.button && wristKey>=0 && tiles[wristKey].button==t.button);
        }
        // (it has just been elsewhere at once, as if misread: that is waited for)
        right.tip=TransformPoint({t.x,t.y,.04f},wristFrame(s));
        for (int i=0;i<12;++i) tick();
        CHECK(!tick() && wristKey<0);
        // A tap: it has turned back at once.
        CHECK(poke(t.x,t.y,{0,0,.09f},{0,0,.05f})==t.button);
        // It isn't pressed by a finger that passes along the panel, goes on through it or comes from behind, nor by one that has been there.
        CHECK(!poke(t.x,t.y,{.12f,-.06f,.05f}) && !poke(t.x,t.y,{-.10f,.12f,.07f}) && !poke(t.x,t.y,{0,0,-.09f}) && !poke(t.x,t.y,{}));
        CHECK(!poke(t.x,t.y,{-.03f,.02f,.09f},{.02f,0,-.14f}));
    }
    // ONE: his view from one press to the next
    for (bool on:{true,false,true,false}) {
        const auto before=[&](float z) { right.tip=TransformPoint({tiles[9].x,tiles[9].y,z},wristFrame(s)); return tick(); };
        for (int i=0;i<30;++i) CHECK(before(.09f)==(on ? 0 : kR1));
        for (int i=1;i<=10;++i) before(.09f-.009f*i);
        for (int i=0;i<30;++i) before(0);
        CHECK(oneMan==on && before(.09f)==(on ? kR1 : 0));
    }
    // A finger that trembles needs room: 2 cm at least, nothing over another key, all of it on the display
    for (bool third:{true,false}) {
        charlie=third;
        for (int i=0;i<int(std::size(tiles));++i) {
            const auto a=tile(i);
            CHECK(std::min(a.w,a.h)>.0199f && std::abs(a.x)+a.w/2<kWristWide+.0001f && std::abs(a.y)+a.h/2<kWristHigh+.0001f);
            for (int j=0;j<i;++j) {
                const auto b=tile(j);
                CHECK(!offered(i) || !offered(j) || std::abs(a.x-b.x)>(a.w+b.w)/2-.0001f || std::abs(a.y-b.y)>(a.h+b.h)/2-.0001f);
            }
        }
    }
    // What trembles beside a man's cell means him, not the key next to it; and the rim belongs to the key at it
    for (int i=0;i<4;++i) for (float along:{-.012f,0.f,.012f}) {
        const float out=kWristCell/2+.004f;
        const auto t=tiles[i];
        const float dx=t.x ? std::copysign(out,t.x) : along, dy=t.x ? along : std::copysign(out,t.y-kWristPadY);
        CHECK(tileUnder({t.x+dx,t.y+dy,0},-1)==i);
    }
    CHECK(tileUnder({-.030f,kWristHigh+.004f,0},-1)==5 && tileUnder({-kWristWide-.004f,-.069f,0},-1)==8 && tileUnder({0,kWristHigh+.007f,0},-1)<0);
    CHECK(!offered(7) && !poke(-kWristCell,kWristPadY+kWristCell));  // (no Charlie; the weapon is no key)
    for (bool available:{false,true}) {
        charlie=available;
        for (int from=1;from<=(available?3:2);++from) for (int i:{5,6,7}) {
            currentTeam=from;
            auto t=tile(i);
            if (!available && t.team==3) continue;
            const auto first=poke(t.x,t.y);
            CHECK(first==(t.team==from ? 0 : kTriangle));
            int frames=first!=0;
            for (int j=1;j<70;++j) {
                if (j==1 && from==1) right.tip={};
                auto b=tick();
                CHECK(!b || b==kTriangle);
                frames+=b!=0;
            }
            CHECK(t.team==from ? frames==0 : t.team==3 || (from==3 && t.team==2) ?
                  frames>=31 && frames<45 : frames==1);
            right.tip={};
            CHECK(!tick());
        }
    }
    charlie=false;
    currentTeam=0;
    right.tip=TransformPoint({tiles[0].x,tiles[0].y,.03f},wristFrame(s));
    CHECK(!tick());
    left.grip=fsw::scene::PoseMatrix({}, {-.22f,-.68f,-.06f});
    left.squeeze=true;
    CHECK(tick()==kR2);
    CHECK(!tick());
    left.squeeze=false;
    CHECK(!tick());
    left.grip=fsw::scene::PoseMatrix({}, {-.18f,.08f,0});
    left.squeeze=true;
    CHECK(tick()==kL2);
    left.valid=false;
    CHECK(!tick());
    left.valid=true;
    CHECK(!tick());
    left.squeeze=false;
    CHECK(!tick());
    left.grip=fsw::scene::PoseMatrix({}, {.18f,.08f,0});
    left.squeeze=true;
    CHECK(!tick());
    s.buttons=kCross;
    s.focused=false;
    CHECK(!tick());
    s.focused=true;
    CHECK(!tick());
    s.buttons=0;
    left.squeeze=false;
    CHECK(!tick());
    s.buttons=kR3;  // FACE: one press when the click is let go
    CHECK(!tick());
    s.buttons=0;
    CHECK(tick()==kR3);
    CHECK(!tick());
    s.buttons=kR3;  // both sticks are Pause only, whichever goes down first or stays longer
    CHECK(!tick());
    s.buttons=kL3|kR3;
    CHECK(tick()==kStart);
    s.buttons=kR3;
    CHECK(!tick());
    s.buttons=0;
    CHECK(!tick());
    for (int holder:{0,1}) {
        Sample map;
        map.focused=true;
        auto& palm=map.hand[holder];
        palm.valid=true;
        palm.grip=fsw::scene::PoseMatrix({}, {-.22f,-.68f,-.06f});
        palm.squeeze=true;
        Controls control;
        auto tickGPS=[&](int mode) {
            PadState pad;
            control.update(map,pad,mode,false);
            return pad.buttons;
        };
        CHECK(tickGPS(1)==kR2 && gpsHand==holder);
        CHECK(!tickGPS(3));
        palm.grip=fsw::scene::PoseMatrix({}, {-.13f,-.25f,-.43f});
        CHECK(!tickGPS(3));
        auto& free=map.hand[1-holder];
        free.tracked=free.valid=true;
        palm.grip=fsw::scene::PoseMatrix({}, {-.22f,-.68f,-.06f});
        CHECK(tickGPS(3)==kR2 && !tickGPS(3));
        // The map is a touch screen: a finger that slides takes it along, a tap zooms in where it is and out again, and none of it is a sign.
        Receiver device;
        const auto near=[](float a,float b,float most) { return std::abs(a-b)<most; };
        palm.grip=fsw::scene::PoseMatrix({}, {-.13f,-.25f,-.43f});
        const auto touch=[&](float x,float y,float z) {
            const auto to=receiverFrame(map);
            free.shape=Shape::Point;
            free.squeeze=false;
            free.tip=fsw::scene::TransformPoint({x,y,z},to);
            for (auto& joint:free.joints) joint=free.tip;
            map.time+=1/60.;
            map.buttons=0;
            return device.update(map,true);
        };
        for (int i=0;i<20;++i) CHECK(!touch(.05f,.02f,.2f) && !device.touched);
        for (int i=1;i<=19;++i) CHECK(touch(.05f,.02f,.2f-.01f*i)==(i>11) && device.touched==(i==19));
        for (int i=1;i<=30;++i) CHECK(touch(.05f-.002f*i,.02f+.001f*i,i>15 ? -.05f : .02f) && device.touched && !map.buttons);
        CHECK(near(device.drag.x,-.048f,.003f) && near(device.drag.y,.024f,.002f) && !device.zoom);
        for (int i=0;i<=5;++i) CHECK(touch(-.01f,.05f,-.05f+.02f*i) && device.touched==(i<4) && !device.zoom);
        device.drag={};
        for (int turn=0;turn<2;++turn) {
            for (int i=0;i<40;++i) CHECK(touch(.06f,-.03f,.05f) && !device.touched && device.drag.x==0);
            for (int i=0;i<=20;++i) CHECK(touch(.06f+.0004f*i+.0015f*float(i%2),-.03f-.0015f*float(i%3),std::max(0.f,.03f-.01f*i)) && device.touched==(i>1));  // (it trembles)
            for (int i=1;i<=5;++i) CHECK(touch(.06f,-.03f,.012f*i) && device.zoom==((i>2)!=(turn>0)) && (map.buttons==kL1)==device.zoom);
            CHECK(turn ? device.drag.x==0 : near(device.drag.x,-.06f,.004f) && near(device.drag.y,.03f,.003f));
            device.drag={};
        }
        for (int i=0;i<40;++i) CHECK(touch(.06f,-.03f,std::max(0.f,.06f-.01f*i)));  // (a finger that rests on it is no tap)
        CHECK(device.touched);
        for (int i=1;i<=6;++i) CHECK(touch(.06f,-.03f,.012f*i) && !device.zoom && device.drag.x==0);
        // Its keys: a poke from the front presses once, however long the finger stays or where it slides from there.
        for (const auto& key:Receiver::parts) if (key.key) for (int turn=0;turn<2;++turn) {
            for (int i=0;i<40;++i) CHECK(touch(key.x,key.y,.08f) && !map.buttons);
            int presses=0;
            for (int i=0;i<=14;++i) {
                CHECK(touch(key.x,key.y,std::max(0.f,.08f-.01f*i)) && (!map.buttons || (i>=8 && map.buttons==key.key)));
                presses+=map.buttons!=0;
            }
            CHECK(presses==1);
            for (int i=0;i<30;++i) {
                touch(key.x-.004f*i*(key.x>0 ? 1 : -1),key.y+.001f*i,.003f);
                CHECK(!map.buttons);
            }
            CHECK(touch(key.x,key.y,.06f));
        }
        // A hand that rests where the thing is lifted to presses nothing and doesn't move the map, then or later.
        for (const auto& key:Receiver::parts) for (bool screen:{false,true}) {
            device={};
            const Vec3 hip{-.22f,-.68f,-.06f}, up{-.13f,-.25f,-.43f};
            palm.grip=fsw::scene::PoseMatrix({}, up);
            const auto rests=fsw::scene::TransformPoint(screen ? Vec3{key.x,key.y+.33f,0} : Vec3{key.x,key.y,0},receiverFrame(map));
            for (int i=0;i<240;++i) {
                const float t=std::min(1.f,i/50.f);
                palm.grip=fsw::scene::PoseMatrix({}, hip+(up-hip)*(t*t*(3-2*t)));
                free.tip=rests+Vec3{.006f*std::sin(.21f*i),.005f*std::sin(.13f*i),.008f*std::sin(.17f*i)};
                map.time+=1/60.;
                map.buttons=0;
                device.update(map,true);
                CHECK(!map.buttons && device.drag.x==0 && !device.touched);
            }
        }
    }
    gpsHand=0;
    Pointer ray;
    ray.begin({0,0,0});
    for (int i=1;i<=24;++i) ray.segment({0,-.01f*i*i,-float(i)});
    ray.segment({0,-6,-25});
    CHECK(ray.count==26 && ray.path[25].z==-25);
    ray.begin({1,2,3});
    CHECK(ray.count==1 && ray.path[0].x==1);
    Joints j;
    Fingers fingers;
    Shape expected[]{Shape::Fist,Shape::Blade,Shape::Point,Shape::Pinch,Shape::Point,Shape::V};
    for (int i=0;i<6;++i) {
        fingers={};
        for (int k=0;k<26;++k) j.p[k]=poses[i][k],j.tracked[k]=true;
        CHECK(fingers.read(j,right));
        if (right.shape!=expected[i]) std::fprintf(stderr,"pose %d = %d\n",i,int(right.shape));
        CHECK(right.shape==expected[i]);
    }
    for (int k=0;k<26;++k) j.p[k]=poses[4][k];
    j.p[5]=j.p[8]+Vec3{.017f,0,0};
    CHECK(fingers.read(j,right) && right.pointing && right.squeeze);
    j.p[5]=j.p[8]+Vec3{.04f,0,0};
    CHECK(fingers.read(j,right) && right.pointing && !right.squeeze);
    j.tracked[9]=false;
    CHECK(!fingers.read(j,right));
    j.tracked[9]=true;
    j.p[9].x=NAN;
    CHECK(!fingers.read(j,right));
    return 0;
}
