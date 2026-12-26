#pragma once
// Cheaper ways to the same picture, each with a switch of its own: in fswth.ini under [picture], or --picture for tests.
// On where they have been measured as faster, on the PS Vita. Nothing of it reaches the game.
#include <string_view>

namespace fswth::picture {

struct Options {
    bool occlusion;   // what stands behind walls isn't drawn (managers/occlusion.h)
    bool leaveOut;    // a step too late for a picture draws nothing (display::HasPicture)
    bool shortBloom;  // the shine's blur in two passes, not in 24
    bool curve;       // the display's curve is worked out for each pixel, not looked up
    bool onePass;     // what is lit is drawn once and not in five passes (CSceneManager::RenderWhole). Only from the start on. Made for
                      // the PS Vita's programs and unfinished everywhere else: blotches on helmets, walls too dark. So a published
                      // program has it there alone, and on other platforms the tests use it to go the console's way
    bool knownDraws;  // a draw is made once and kept for the pictures after it (XBKnownDraws)
    bool shortEnd;    // the interface is drawn where the shine comes over the scene, and the display's curve in the same place after it
                      // (XBVideo::TurnPicture); nothing is copied that nobody reads. On the whole screen, without anti-aliasing
    bool beside;      // another core helps the game's thread: with what the step doesn't wait for (the poses of what moves for the eye
                      // alone, the walls of `occlusion`), and with pieces of the physics that share nothing (runtime/beside.h)
    bool ahead;       // the second core works out parts of the picture ahead of the game's thread, which records it (runtime/ahead.h).
                      // The picture's list is the same, byte for byte
    bool askAhead;    // that core asks what the level's walls hide while the step still runs (StandingScene::AskAhead), and what was
                      // seen in the last picture only once in four. With beside and ahead
    bool twoLists;    // two cores draw the picture: the second one the things in it, the game's thread what draws itself, and the
                      // interface (XBTwoLists). With one_pass; not where pictures are made between two steps
    bool bothSides;   // a shadow volume without a hole counts its back and front sides in one draw, not in two
    bool skyMirror;   // water mirrors the sky alone, not the scene, which would be drawn a second time for it. As in the original's
                      // houseboats with several players
    bool standing;    // what stands still isn't gone through again for each picture (managers/StandingScene.h). With one_pass and
                      // known_draws
    bool smokeShape;  // of smoke, dust and fire only the part of the square is drawn in which the texture shows anything
                      // (CParticleStandardTextureRenderer). From the next level on; not where pictures are made between two steps
    bool shortPrograms;  // a pixel's program without what changes nothing: tests of its alpha, flashes behind the horizon that
                      // aren't there. And where only the sky's glow is wanted, only that
    bool solidDecals;  // a decal that hides all it lies on is drawn before the shine and the other decals, and what lies under it is
                      // left out (CSceneManager::RenderSolidDecals). With standing, from the next level on
    bool skipCovered;  // under the black borders of a film scene nothing of the world is drawn (XBVideo::CoverLines). In one
                      // window, on a display that is at least as wide as 4:3
    bool coveredWalls;  // where such a decal hides a wall, nothing is worked out of that but how bright its light is
                        // (CSceneManager::RenderCovered). Only with solidDecals
    bool evenLight;   // walls without a normal map are lit by the sun at their corners, where the triangles are flat
                      // (XBRenderCookie::IsEven), and not at each pixel
    bool clearFog;    // what lies wholly before a fog that begins at a distance has a program without fog (StandingScene::FindClear)
    bool overlap;     // the next step begins while the second core still records this one's picture (MissionHandler::FinishPicture).
                      // With two_lists, where steps can be late
};
extern Options g_Options;
// The game seconds of the picture that is drawn: of several steps when those before it had none
extern float g_fStep;

struct Switch {
    const char *name;
    bool Options::*option;
};
inline constexpr Switch SWITCHES[] = {{"occlusion", &Options::occlusion}, {"leave_out", &Options::leaveOut},
        {"short_bloom", &Options::shortBloom}, {"curve", &Options::curve}, {"one_pass", &Options::onePass},
        {"known_draws", &Options::knownDraws}, {"short_end", &Options::shortEnd}, {"beside", &Options::beside}, {"ahead", &Options::ahead},
        {"ask_ahead", &Options::askAhead}, {"two_lists", &Options::twoLists},
        {"both_sides", &Options::bothSides}, {"sky_mirror", &Options::skyMirror}, {"standing", &Options::standing},
        {"smoke_shape", &Options::smokeShape}, {"short_programs", &Options::shortPrograms},
        {"solid_decals", &Options::solidDecals}, {"skip_covered", &Options::skipCovered},
        {"covered_walls", &Options::coveredWalls},
        {"even_light", &Options::evenLight}, {"clear_fog", &Options::clearFog}, {"overlap", &Options::overlap}};
// What is unfinished on this platform (onePass) stays off in a published program, with a line in the log
void Turn(const Switch &which, bool bOn);
// "NAME=0" or "NAME=1", several with commas in between. False: something else is among them
bool Set(std::string_view list);

}  // namespace fswth::picture
