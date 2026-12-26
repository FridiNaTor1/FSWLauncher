// A mission played from the main menu to its end by a pilot that has only a pad: it reads the state of the game, turns
// the camera, pushes the cursors and presses buttons. What it pressed is written as a route, which plays the same mission
// again: `fswth --input ROUTE`.
#include "fswth/tests/lessons.h"

using namespace fswth;
using namespace fswth::pilot;

int main(int argc, char **argv) {
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--seconds"))
            g_Seconds = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--route"))
            g_Route.file = std::fopen(argv[i + 1], "w");
        else if (!std::strcmp(argv[i], "--pictures"))
            g_Pictures = argv[i + 1];
        else if (!std::strcmp(argv[i], "--plan"))
            g_Plan = std::fopen(argv[i + 1], "w");
        else if (!std::strcmp(argv[i], "--trigger"))
            g_Trigger = argv[i + 1];
        else if (!std::strcmp(argv[i], "--unhurt"))
            g_bNoUSDamage = std::atoi(argv[i + 1]) != 0;
        else if (!std::strcmp(argv[i], "--from"))
            g_PictureFrom = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--to"))
            g_PictureTo = std::atoi(argv[i + 1]);
    }
    Install();
    g_User = NewUserFolder();
    if (g_Route.file)
        std::fputs("FSWROUTE 60\n", g_Route.file);
    if (!Start(g_User, g_Pictures.empty() ? g_Pictures : g_Pictures / "x", false))
        Finish(1, "no start");
    // from the title to the first mission
    for (int i = 0; i < 6000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++)
        Raw(i % 40 >= 3 ? 0 : i % 80 < 3 ? fsw::input::kCross : fsw::input::kStart);
    if (State() != NETSTATE_SINGLEPLAYERLOOP)
        Finish(1, "no mission");
    Tell("the mission begins at frame %u", frame::Count());
    for (;;)
        lessons::Next();
}
