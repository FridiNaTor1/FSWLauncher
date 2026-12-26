#include "fswth/runtime/picture.h"

#include <algorithm>

#include "engine/dev_switch.h"
#include "engine/platform/log.h"

namespace fswth::picture {

#ifdef __vita__
Options g_Options = {.occlusion = true, .leaveOut = true, .shortBloom = true, .curve = true, .onePass = true, .knownDraws = true,
        .shortEnd = true, .beside = true, .ahead = true, .askAhead = true, .twoLists = true, .bothSides = true, .skyMirror = false, .standing = true, .smokeShape = true, .shortPrograms = true, .solidDecals = true, .skipCovered = true, .coveredWalls = true, .evenLight = true, .clearFog = true, .overlap = true};
#else
Options g_Options = {};
#endif

float g_fStep;

void Turn(const Switch &which, bool bOn) {
#ifndef __vita__
    if (bOn && which.option == &Options::onePass && !fsw::DevSwitches()) {
        fsw::log::print("picture: %s is unfinished on this platform and stays off", which.name);
        return;
    }
#endif
    g_Options.*which.option = bOn;
}

bool Set(std::string_view list) {
    while (!list.empty()) {
        const std::string_view one = list.substr(0, list.find(','));
        list.remove_prefix(std::min(one.size() + 1, list.size()));
        const auto *row = std::ranges::find_if(SWITCHES, [&](const Switch &s) { return one.substr(0, one.find('=')) == s.name; });
        if (row == std::end(SWITCHES) || !(one.ends_with("=0") || one.ends_with("=1")))
            return false;
        Turn(*row, one.back() == '1');
    }
    return true;
}

}  // namespace fswth::picture
