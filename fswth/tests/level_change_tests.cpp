// Missions one after another in one program. Nothing that is kept from picture to picture may outlive its level, whose memory the
// next one gets: draws that are known, what stands still, the water's mirror, the walls that hide something. Every picture is
// drawn as ever besides, and compared with what was kept (driver.h, PICTURE_WAYS). [MISSION,...] [FRAMES of each]
#include <cstdio>
#include <cstdlib>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include "engine/platform/heap_use.h"
#include "fswth/libraries/graphic/graphicxb/XBCamera.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/sky/SkyDome.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/tests/driver.h"
#include "fswth/tests/heap_places.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

using namespace fswth;
using namespace fswth::driver;

// A draw without a shader and the sky leave the lights of their pass as they are: what follows has its own (XBVideo::SetFixedPipeline,
// SkyDome::Submit)
static int LightsEnded(bool &bSky) {
    XBVideo *video = XBVideo::GetVideo();
    int ended = 0;
    const auto look = [&](const char *what, auto &&draw) {
        video->SetGfxMode(GFXMODE_SHADOWVOLUME);
        video->SetGfxMode(GFXMODE_NORMAL);
        const uint32_t lights = video->_MaskLights;
        draw();
        if (lights && video->_MaskLights == lights)
            return;
        std::printf("%s ends the lights: %u, %u\n", what, lights, video->_MaskLights);
        ended++;
    };
    look("a draw without a shader", [&] { video->SetShader(nullptr); });
    if (skyInfo.skyFlags & 1) {
        XBCamera camera(640, 480, 0.25f, 1000.0f, 1.0f, 1.0f);
        ZeroCamera *before = video->SetCamera(&camera);
        look("the sky", [&] { SkyDome::Submit(&camera, false); });
        video->SetCamera(before);
        bSky = true;
    }
    return ended;
}

// From the Play menu, with a mission chosen. No room for the level: a page says so, the way on leads back to that menu, and the
// mission can be begun again
static bool ComesBackWithoutMemory() {
    if (!Reach(NETSTATE_LEVELLOADING, gamepad::A))
        return false;
    if (!heap_places::Refuse(size_t{4} << 20))
        return Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A);
    if (!Reach(NETSTATE_DOWNLOADEDLEVELCORRUPT, -1) || !heap_places::HasRefused() || GetLevelFailure() != LevelFailure::MEMORY)
        return false;
    static std::string s_Shown;
    for (int i = 0; i < 40; i++)
        Frame();
    CUIFont::s_pWatcher = [](const CUIFont &, const wchar *str, int len, float, float, int, int, int, int) {
        for (int i = 0; i < len; i++)
            s_Shown += str[i] < 0x80 ? static_cast<char>(str[i]) : '?';
    };
    Frame();
    CUIFont::s_pWatcher = nullptr;
    const bool bSaid = s_Shown.find("not enough memory") != std::string::npos;
    std::printf("no memory for a level: %s\n", bSaid ? "it is said" : s_Shown.c_str());
    return bSaid && Reach(NETSTATE_PLAYMENU, gamepad::A) && Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A) && GetLevelFailure() == LevelFailure::NONE;
}

int main(int argc, char **argv) {
    Install();
    const std::filesystem::path user = NewUserFolder();
    std::istringstream missions(argc > 1 ? argv[1] : "1,8,1,8");
    const int frames = argc > 2 ? std::atoi(argv[2]) : 150;
    int failures = !Start(user);
    bool bSky = false;
    for (std::string word; !failures && std::getline(missions, word, ',');) {
        const uint64_t begun = StandingScene::Get().GetTakenOver();
        static bool s_bFailed = false;
        if (!ChooseMission(std::atoi(word.c_str())) || !(std::exchange(s_bFailed, true) ? Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A) : ComesBackWithoutMemory())) {
            std::printf("mission %s doesn't begin\n", word.c_str());
            failures++;
            break;
        }
        const uint64_t known = XBKnownDraws::Get().GetTaken(), stood = StandingScene::Get().GetChecked();
        // What can stand does so before a level's first picture, wherever it is (CSceneManager::StandAll): as the camera turns, only a
        // few things that moved a moment ago are new. (A mission without a film has begun before it is drawn.)
        // One that is loaded before the loading bar has shown five pictures has some without, as the device still lets go of the last
        // level's draws; what they show takes a little longer.
        const CSceneManager &scene = CSceneManager::Get();
        for (int i = 0; i < 3 || (i < 40 && scene._nWithout); i++)
            Frame();
        const uint64_t before = StandingScene::Get().GetTakenOver() - begun;
        for (int i = 0; i < frames; i++) {
            g_Pad.rightX = i % 100 < 25 ? 20000 : 0;  // the camera turns, and stands
            Frame();
        }
        g_Pad.rightX = 0;
        const uint64_t drawn = XBKnownDraws::Get().GetTaken() - known, things = StandingScene::Get().GetChecked() - stood;
        std::printf("mission %s, level %08x: %llu known draws, %llu things that stand\n", word.c_str(), CSettings::Get()._currentLevel.crc,
                static_cast<unsigned long long>(drawn), static_cast<unsigned long long>(things));
        failures += !drawn || (picture::g_Options.standing && !things);
        const uint64_t late = StandingScene::Get().GetTakenOver() - begun - before;
        std::printf("%llu things stood when it began, %llu began to later\n", static_cast<unsigned long long>(before),
                static_cast<unsigned long long>(late));
        failures += picture::g_Options.standing && (before < 100 || late * 20 > before);
        failures += LightsEnded(bSky);
        // Two columns: resume, save replay | quit in the second, below load; then yes
        CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_PAUSE_MENU;
        Press(-1, 60);
        Press(RIGHT);
        Press(DOWN);
        Press(gamepad::A);
        for (int button : {DOWN, RIGHT})
            if (Selected() == 0)
                Press(button);
        Press(gamepad::A);
        if (!Reach(NETSTATE_MAINMENU, gamepad::A)) {
            std::printf("no way back from mission %s\n", word.c_str());
            failures++;
        }
        // A level gives its memory back: what stays after the first one is there once
        static const size_t s_First = fsw::HeapInUse();
        const size_t heap = fsw::HeapInUse();
        std::printf("%zu KiB of the heap in use after it\n", heap / 1024);
        failures += heap > s_First + (size_t{16} << 20);
        // The original's textures lay in the level's file and went with it, whoever still held one. Some are made once for the whole
        // program, such as the buttons' pictures; a mission that has been played before leaves nothing more behind
        static std::set<std::string> s_Played;
        static uint32_t s_nTextures = 0;
        const uint32_t textures = XBSurface::GetMemoryUsed();
        const bool bAgain = !s_Played.insert(word).second;
        std::printf("%u bytes of textures in use after it, %+d%s\n", textures, static_cast<int>(textures - s_nTextures), bAgain ? ", again" : "");
        failures += bAgain && textures != s_nTextures;
        s_nTextures = textures;
    }
    if (!failures && !bSky) {
        std::printf("no level with a sky of its own\n");
        failures++;
    }
    End(failures, user);
}
