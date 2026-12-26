// The opening scene of a mission (0..11): it has to end and to give the camera back to the player.
//   th_opening_tests [N]
#include <cstdio>
#include <cstdlib>

#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/tests/driver.h"

using namespace fswth;
using namespace fswth::driver;

int main(int argc, char **argv) {
    const int mission = argc > 1 ? std::atoi(argv[1]) : 0;
    Install();
    const std::filesystem::path user = NewUserFolder();
    if (!Start(user) || !ChooseMission(mission) || !Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A)) {
        std::printf("mission %d does not begin, state %d\n", mission, State());
        End(1, user);
    }
    std::printf("mission %d, level %08x\n", mission, CSettings::Get()._currentLevel.crc);
    int camera = -1, since = 0;
    bool bFilm = false;
    // Over: ten seconds with neither a film nor another camera than the player's
    for (int i = 0; i < 30 * 240 && since < 30 * 10; i++) {
        Frame();
        const int viewed = static_cast<int>(g_CameraManager->GetViewedCameraID());
        const bool bNow = CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE);
        if (viewed != camera || bNow != bFilm)
            std::printf("  %7.2f camera %d%s, state %d\n", ZeroTime::GetSimTime().GetTimeMs() / 1000.0, viewed, bNow ? ", film" : "", State());
        camera = viewed;
        bFilm = bNow;
        const bool bOwn = viewed == CAMERA_ID_MAIN || viewed == CAMERA_ID_WINDOW || viewed == CAMERA_ID_VEHICLE;
        since = bNow || !bOwn ? 0 : since + 1;
    }
    const bool bOver = since >= 30 * 10;
    std::printf("  %s\n", bOver ? "over" : "NOT over");
    End(!bOver, user);
}
