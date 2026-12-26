#pragma once
// Hands that mean nothing by what they do: they hang, lie on the lap, talk, scratch, point here and there, drink, hold a rifle that isn't there
#include "platform/xr_actor.h"
#include <utility>
#include <vector>

namespace fsw::xr {
// The keys of both arms for so many seconds, and what they do from when on
inline std::vector<std::pair<float,const char*>> idleHands(performer::Chance& chance, float seconds, std::vector<performer::Key> (&arm)[2]) {
    namespace pf=performer;
    const auto pose=[&](float out, float up, float far, Vec3 fingers, Vec3 palm, float curl) {
        return pf::ArmPose{out+chance.about(8),up+chance.about(7),far*chance(.9f,1.08f),fingers+Vec3{chance.about(.15f),chance.about(.15f),chance.about(.15f)},
                           palm+Vec3{chance.about(.2f),chance.about(.2f),chance.about(.2f)},std::clamp(curl+chance.about(.15f),0.f,1.f),-1,chance(0,1)};
    };
    std::vector<std::pair<float,const char*>> names;
    const auto both=[&](const char* name, pf::ArmPose l, pf::ArmPose r, float go, float stay) {
        const float t=std::max(arm[0].back().at,arm[1].back().at);
        arm[0].push_back({t+go,l}), arm[1].push_back({t+go*chance(.8f,1.f),r});
        arm[0].push_back({t+go+stay,l}), arm[1].push_back({t+go+stay,r});
        names.push_back({t,name});
    };
    const auto hangs=[&] { return pose(12,-78,.93f,{0,-1,-.15f},{-1,0,0},.33f); };
    const auto lap=[&] { return pose(-8,-50,.62f,{-.3f,-.3f,-1},{0,-1,.1f},.25f); };
    arm[0]=arm[1]={{0,hangs()}};
    while (arm[1].back().at<seconds) {
        const float go=chance(.35f,1.1f), stay=chance(.2f,2.5f);
        switch (int(chance(0,19.99f))) {
        case 0: case 1: both("hang",hangs(),hangs(),go,2*stay); break;
        case 2: case 3: both("lap",lap(),lap(),go,2*stay); break;
        case 4: both("visor",hangs(),pose(-18,28,.42f,{-.5f,.8f,-.2f},{-.3f,0,1},.35f),go,stay); break;
        case 5: both("both at the visor",pose(-12,24,.45f,{-.4f,.9f,-.1f},{-.8f,0,.4f},.4f),pose(-12,24,.45f,{-.4f,.9f,-.1f},{-.8f,0,.4f},.4f),go,stay); break;
        case 6: both("folded",pose(-62,-32,.42f,{-1,.1f,-.1f},{0,-.2f,1},.35f),pose(-58,-26,.42f,{-1,.1f,-.1f},{0,-.2f,1},.35f),go,2*stay); break;
        case 7: both("hips",pose(62,-48,.55f,{-.6f,-.5f,-.4f},{-.7f,0,.6f},.3f),pose(62,-48,.55f,{-.6f,-.5f,-.4f},{-.7f,0,.6f},.3f),go,stay); break;
        case 8: case 9: case 10: {  // talks with his hands
            for (int i=0;i<4;++i)
                both("talks",pose(chance(-20,35),chance(-60,-15),chance(.45f,.75f),{chance(-.5f,.4f),chance(-.3f,.7f),-1},{chance(-1,.2f),chance(-.6f,.9f),chance(-.3f,.4f)},chance(.1f,.5f)),
                     pose(chance(-20,35),chance(-60,-15),chance(.45f,.75f),{chance(-.5f,.4f),chance(-.3f,.7f),-1},{chance(-1,.2f),chance(-.6f,.9f),chance(-.3f,.4f)},chance(.1f,.5f)),
                     chance(.25f,.6f),chance(0,.5f));
            break;
        }
        case 11: both("scratches",hangs(),pose(-14,58,.50f,{-.7f,.6f,.3f},{-.5f,-.5f,.7f},.5f),go,stay); break;
        case 12: {  // points at the ground here and there, as one who looks for a place
            for (int i=0;i<4;++i) {
                auto to=pf::straight(chance(-35,40),chance(-40,-7),chance(.6f,.95f),25,chance.in(.6f) ? .85f : .28f);
                if (to.curl>.5f) to.index=.05f;
                both("points",hangs(),to,chance(.3f,.8f),chance(.1f,.9f));
            }
            break;
        }
        case 13: both("at the wrist",pose(-48,-30,.60f,{-1,.2f,-.1f},{0,-.4f,.9f},.4f),pose(-52,-26,.62f,{-.5f,.1f,-.8f},{-.5f,-.6f,0},.7f),go,stay); break;
        case 14: both("at the belt",hangs(),pose(-30,-72,.72f,{-.2f,-.7f,-.6f},{-1,0,0},.5f),go,stay); break;
        case 15: both("rifle",pose(-32,-12,.78f,{-.3f,0,-1},{-.2f,.8f,-.3f},.6f),pose(-20,-24,.44f,{-.2f,.1f,-1},{-1,0,0},.6f),go,2*stay); break;
        case 16: both("drinks",hangs(),pose(-26,20,.42f,{-.8f,.4f,0},{0,.2f,1},.6f),go,stay); break;
        case 17: both("stretches",pf::straight(20,chance(60,95),.93f),pf::straight(20,chance(60,95),.93f),1.f,stay); both("ahead",pf::straight(5,5,.95f),pf::straight(5,5,.95f),1.f,.8f); break;
        case 18: both("wipes",pose(-10,-40,.6f,{-.2f,-.3f,-1},{0,-1,0},.2f),pose(20,-38,.62f,{-.2f,-.3f,-1},{0,-1,0},.2f),go,.1f);
                 both("wipes",pose(-10,-40,.6f,{-.2f,-.3f,-1},{0,-1,0},.2f),pose(-20,-38,.62f,{-.2f,-.3f,-1},{0,-1,0},.2f),.4f,.1f); break;
        default: both("shows something",hangs(),pf::straight(chance(-20,45),chance(-15,40),chance(.8f,.97f),chance(-20,60),chance(.05f,.4f)),go,chance(0,.45f)); break;
        }
    }
    return names;
}
}
