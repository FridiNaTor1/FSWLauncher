// The game's camera follows the head of a headset's player: by the stick of a pad, through the game's own code for that.
#include "platform/xr_look.h"
#include "platform/xr_input.h"
#include "game/camera.h"
#include "game/input_map.h"
#include "game/movement_cursor.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "main/settings.h"
#include "platform/input_frame.h"
#include "script/script_manager.h"
#include "zero/input.h"
#include <cstdio>
#include <random>

using namespace fsw;
using scene::Vec3;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#c); return 1; } } while (0)

namespace {
constexpr float deg=57.29578f;
float wrap(float a) { return std::remainder(a,6.2831853f); }
// The camera behind the team with a real level's camera.ini, and its picture as CCameraPhysics turns it. What the stick does reaches it the whole way of a
// pad's input: the pad's library, Input, the input map with the player's options, the HUD's message.
struct Behind : game::CInputCaptor {
    game::CMainCamera camera;
    game::CCamAngControl heading, pitch;
    float aside=.12f, above=.2f;  // (the wall beside it, its height over the men)
    float rightX=0;
    xr::LookStick stick;
    explicit Behind(int view=0) {
        camera.state=1;
        camera.view=view;
        camera.azimuthAccel={130,20};
        camera.azimuthResist={40,15};
        camera.targInclinSpeed=1.5f;
        game::CMovementCursor::Get()->Reset();
        game::CameraInput()={};
        game::CInputMapManager::Get()->SetCapture(5,this);
        settle();
    }
    ~Behind() override { game::CInputMapManager::Get()->SetCapture(5,nullptr); }
    void settle() {
        camera.inclination=camera.defaultInclination[size_t(camera.view)];
        heading.target=wrap(camera.azimuth+aside), pitch.target=camera.inclination+above;
        heading.Hold(), pitch.Hold();
    }
    // (CHUDCmd::OnAxisMove, BaseHandleAxes)
    int OnAxisMove(const game::MAxisMove& m) override {
        if (m.axis==2) rightX=m.value;
        if (m.axis!=3) return 3;
        float sx=rightX;
        game::SquareUpInput(rightX,m.value,&sx);
        camera.HandleAxes(sx,m.value,m.dt);
        return 3;
    }
    static void pad(uint8_t x, uint8_t y, float dt) {
        input::PadState state;
        state.connected=true;
        state.rx=x, state.ry=y;
        auto& port=MMI::sPs2pads[0];
        port.ready=true, port.curId=7, port.type=4;
        input::BuildPs2PadData(state,port.data);
        MMI::VSyncInterrupt();
        Input::Update();
        game::CInputMapManager::Get()->Update(dt);
    }
    // One tick: the pad, then the camera's own steps
    void tick(float to, float up, float dt=1.f/60) {
        const auto& flags=game::CameraInput().camFlags;
        const auto options=game::CInputMapManager::CameraSettings();
        const size_t view=size_t(camera.view);
        const xr::LookStick::Camera now{camera.azimuth,camera.azimuthVel,camera.inclination,heading.value,pitch.value,camera.azimuthAccel[view],
            camera.azimuthResist[view],camera.defaultInclination[view],camera.minInclination,camera.maxInclination,camera.targInclinSpeed,
            bool(camera.flags&8u),options.horizontal!=bool(flags&8u),options.vertical!=bool(flags&2u)};
        stick.update(now,to,up,dt);
        pad(xr::stick(stick.x),xr::stick(-stick.y),dt);
        for (int i=0;i<2;++i) {
            camera.UpdateAngularMotion(dt/2);
            heading.target=wrap(camera.azimuth+aside), pitch.target=camera.inclination+above;
            heading.Update(dt/2), pitch.Update(dt/2);
        }
    }
    float off(float to) const { return std::abs(wrap(to-heading.value))*deg; }
};
}

int main() {
    MMI::SetVSyncHook([] { return false; });
    MMI::ResetControllers();
    Input::ResetState();
    CHECK(MMI::InitInput());
    // A pad's own directions, with the options as they are at first: up on the stick looks up, right turns to the right.
    {
        Behind b;
        for (int i=0;i<30;++i) Behind::pad(128,0,1.f/60);
        CHECK(b.camera.inclination>b.camera.defaultInclination[0]+.3f);
        for (int i=0;i<30;++i) Behind::pad(255,128,1.f/60);
        CHECK(b.camera.stick>.5f && std::abs(b.camera.inclination-b.camera.defaultInclination[0])<1e-3f);
        Behind::pad(128,128,1.f/60);
    }
    // To every side, with the team's and one man's view, its options and the zoom: there in the time such a camera needs, and it stays there.
    for (const int view:{0,1}) for (const unsigned inverted:{0u,1u,2u,3u}) for (const bool zoom:{false,true}) for (const float turn:{-2.9f,-1.57f,-.6f,.2f,.9f,1.57f,3.f}) {
        Behind b(view);
        CSettings::Get()->cameraH=inverted&1, CSettings::Get()->cameraV=inverted>>1&1;
        if (zoom) b.camera.flags|=8;
        const float from=b.heading.value, to=wrap(from+turn), up=!zoom ? 0 : turn<0 ? .35f : -.25f;
        const float speed=b.camera.azimuthAccel[size_t(view)]/b.camera.azimuthResist[size_t(view)]*xr::Thumb::reach*(zoom ? .5f : 1);
        int there=0;
        float past=0;
        for (int i=0;i<600;++i) {
            b.tick(to,up);
            if (!there && b.off(to)<4) there=i;
            const float beyond=wrap(b.heading.value-to)*(turn>0 ? 1 : -1);
            past=std::max(past,beyond);
        }
        const float most=std::abs(turn)/speed+.75f;
        if (there>most*60 || past*deg>4 || b.off(to)>1.5f) {
            std::fprintf(stderr,"view %d options %u zoom %d turn %.2f: there after %.2f s (%.2f), %.1f past it, %.2f off in the end\n",
                         view,inverted,zoom,turn,there/60.f,most,past*deg,b.off(to));
            return 1;
        }
        if (zoom) CHECK(std::abs(b.pitch.value-up)*deg<1);
    }
    CSettings::Get()->cameraH=CSettings::Get()->cameraV=0;
    // A head that is never still: the camera stays within a few degrees, and at rest the stick doesn't tremble.
    {
        Behind b;
        std::mt19937 random(3);
        std::normal_distribution<float> noise(0,.004f);
        float look=b.heading.value;
        int pushed=0;
        for (int i=0;i<3600;++i) {
            b.tick(wrap(look+noise(random)+.012f*std::sin(i*.03f)),0);
            CHECK(b.off(look)<4);
            pushed+=b.stick.x!=0;
        }
        CHECK(pushed<200);
        // Looking about, as over a street
        float worst=0;
        for (int i=0;i<3600;++i) {
            const float at=wrap(look+.9f*std::sin(i*.02f));
            b.tick(at,0);
            if (i>60) worst=std::max(worst,b.off(at));
        }
        CHECK(worst<12);
    }
    // Up and down without the zoom: as far as the original's camera goes, and back to its own height
    {
        Behind b;
        for (int i=0;i<240;++i) b.tick(b.heading.value,.45f);
        CHECK(std::abs(b.pitch.value-.45f)<.03f);
        for (int i=0;i<240;++i) b.tick(b.heading.value,-.4f);
        CHECK(std::abs(b.pitch.value+.4f)<.03f);
        for (int i=0;i<240;++i) b.tick(b.heading.value,1.3f);
        const float high=b.camera.defaultInclination[0]+xr::Thumb::reach*(b.camera.maxInclination-b.camera.defaultInclination[0]);
        CHECK(std::abs(b.camera.inclination-high)<.01f);
        for (int i=0;i<240;++i) b.tick(b.heading.value,0);
        CHECK(std::abs(b.camera.inclination-b.camera.defaultInclination[0])<1e-3f && b.stick.y==0);
    }
    // Up while it turns: the push for the one doesn't bend the other.
    {
        Behind b;
        const float to=wrap(b.heading.value+1.2f);
        for (int i=0;i<240;++i) b.tick(to,.4f);
        CHECK(b.off(to)<1.5f && std::abs(b.pitch.value-.4f)<.03f);
    }
    // Lesson 1's friend on the roof, 35 degrees up, by the binoculars. The game's camera reaches 28 of them and has to come within 8 of him. He is searched for with
    // a head that is never still, by one who lifts them first or later, takes them down and lifts them again. Then he has him in their picture, not quite in
    // the middle, for .6 s: seen, though the camera may still be on its way from the other side.
    {
        std::mt19937 random(11);
        const auto some=[&](float low, float high) { return std::uniform_real_distribution<float>(low,high)(random); };
        std::normal_distribution<float> noise(0,.004f);
        const auto ahead=[](float yaw, float up) { return Vec3{std::cos(up)*std::cos(yaw),std::sin(up),std::cos(up)*std::sin(yaw)}; };
        const Vec3 man=ahead(1.1f,.61f)*25;
        float longest=0, all=0;
        int early=0, tries=0;
        for (int n=0;n<400;++n) {
            Behind b;
            b.camera.maxInclination=.54f, b.above=-.05f;
            b.settle();
            xr::Found found;
            float yaw=some(-3.1f,3.1f), up=some(-.8f,.7f), after=0;
            bool seen=false, eyes=false;
            const auto look=[&](float toYaw, float toUp, float quick, float stays, bool glasses) {
                const float fromYaw=yaw, fromUp=up, way=wrap(toYaw-yaw);
                for (float t=0;t<quick+stays && !seen;t+=1.f/60) {
                    const float k=std::min(1.f,t/quick), e=k*k*(3-2*k);
                    yaw=wrap(fromYaw+way*e), up=fromUp+(toUp-fromUp)*e;
                    // (lifted or taken down on the way)
                    if (k>.5f) eyes=glasses;
                    const Vec3 to=ahead(yaw+noise(random)+.01f*std::sin(t*5),up+noise(random)+.01f*std::cos(t*4));
                    const Vec3 way=found.update({&man,1},{},to,eyes,1.f/60) ? Normalize(man) : to;
                    b.camera.flags=eyes || found.lent ? b.camera.flags|8u : b.camera.flags&~8u;
                    b.tick(std::atan2(way.z,way.x),std::asin(way.y));
                    seen=eyes || found.lent ? Dot(ahead(b.heading.value,b.pitch.value),Normalize(man))>=.99f : false;
                    after+=1.f/60;
                }
            };
            for (int leg=n%5;leg>0;--leg) look(some(-3.1f,3.1f),some(-.6f,.9f),some(.3f,1.2f),some(.2f,1),some(0,1)<.6f);
            if (seen) { ++early; continue; }
            look(1.1f+some(-.10f,.10f),.61f+some(-.09f,.09f),some(.3f,1),.6f,true);
            after=0;
            look(some(-3.1f,3.1f),some(-.8f,.2f),some(.3f,1),4,false);
            if (!seen) std::fprintf(stderr,"try %d: he isn't seen, %.1f and %.1f degrees off\n",n,b.off(1.1f),(b.pitch.value-.61f)*deg);
            CHECK(seen);
            ++tries, all+=after, longest=std::max(longest,after);
        }
        std::printf("the man on the roof: %d of %d searches, %.2f s after them, %.2f s at the most, %d on the way\n",tries,tries,all/tries,longest,early);
        // Who has never had him in the picture hasn't seen him.
        Behind b;
        b.camera.maxInclination=.54f, b.above=-.05f;
        b.settle();
        b.camera.flags|=8u;
        xr::Found found;
        for (int i=0;i<1200;++i) {
            const Vec3 to=ahead(1.1f+.5f*std::sin(i*.01f+2),-.1f+.3f*std::cos(i*.013f));
            const Vec3 way=found.update({&man,1},{},to,true,1.f/60) ? Normalize(man) : to;
            b.tick(std::atan2(way.z,way.x),std::asin(way.y));
            CHECK(Dot(ahead(b.heading.value,b.pitch.value),Normalize(man))<.99f);
        }
    }
    // Lesson 1's four directions: he looks some twenty degrees beside them, and elsewhere for a moment while the team turns. The camera stays there.
    {
        const Vec3 west{-1e9f,0,0};
        const auto ahead=[](float yaw) { return Vec3{std::cos(yaw),0,std::sin(yaw)}; };
        xr::Found found;
        CHECK(!found.update({&west,1},{},ahead(3.14159f-.6f),false,1.f/60));
        for (int i=0;i<600;++i) CHECK(found.update({&west,1},{},ahead(3.14159f-.38f+.1f*std::sin(i*.05f)),false,1.f/60) && found.at.x==west.x);
        for (int i=0;i<100;++i) CHECK(found.update({&west,1},{},ahead(1),false,1.f/60));
        for (int i=0;i<60;++i) found.update({&west,1},{},ahead(1),false,1.f/60);
        CHECK(!found.on);
        // (the next direction is another one at once)
        CHECK(found.update({&west,1},{},ahead(3.1f),false,1.f/60));
        const Vec3 south{0,0,1e9f};
        CHECK(!found.update({&south,1},{},ahead(3.1f),false,1.f/60) && !found.update({},{},ahead(3.1f),false,1.f/60));
    }
    std::puts("the camera follows the look");
    return 0;
}
