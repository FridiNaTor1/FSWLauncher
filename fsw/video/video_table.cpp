// The front end's movie tables. See video_table.h.
#include "video/video_table.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace fsw {

const VideoEntry kVideoTable[kNumVideos] = {
    {"THQ.STREAM", "THQ.PSS", -1, 0, -1},
    {"PANDEMIC.STREAM", "PANDEMIC.PSS", -1, 0, -1},
    {"MMI.STREAM", "MMI_N.PSS", -1, 0, -1},
    {"ATTRACT1.STREAM", "ATTRACT1.PSS", -1, 0, -1},
    {"ATTRACT2.STREAM", "ATTRACT1.PSS", -1, 0, -1},
    {"ATTRACT3.STREAM", "ATTRACT1.PSS", -1, 0, -1},
    {"ATTRACT4.STREAM", "ATTRACT1.PSS", -1, 0, -1},
    {"FSWCONCEPT.STREAM", "", 14, 1, 15},
    {"FSW1.STREAM", "", 16, 1, -1},
    {"FSW2.STREAM", "", -1, 1, -1},
    {"FSW3.STREAM", "", -2, 1, -1},
    {"FSW4.STREAM", "", -3, 1, -1},
    {"FSW5.STREAM", "", -4, 1, -1},
    {"FSW6.STREAM", "", -5, 1, -1},
    {"TRAINING1.STREAM", "", 4, 1, 5},
    {"TRAINING2.STREAM", "", 6, 1, 7},
    {"TRAINING3.STREAM", "", 8, 1, 9},
    {"TRAINING4.STREAM", "", 10, 1, 11},
    {"TRAINING5.STREAM", "", 12, 1, 13},
    {"FSWINTRO.STREAM", "", 0, 1, 1},
    {"FSWOUTRO.STREAM", "", 2, 1, 3},
};

// The five panels after the first: v offsets 1/6 .. 5/6 (single-precision values of the table).
const float kIPUVideoOffsets[5] = {1.0f / 6.0f, 2.0f / 6.0f, 0.5f, 4.0f / 6.0f, 5.0f / 6.0f};

int FindVideo(const char* name) {
    if (!name) return -1;
    // strupr + strcmp, as the original
    std::string up(name);
    for (char& c : up) c = char(std::toupper(static_cast<unsigned char>(c)));
    for (int i = 0; i < kNumVideos; ++i)
        if (up == kVideoTable[i].name) return i;
    return -1;
}

std::string VideoPssPath(const VideoEntry& v, int settingsLanguage) {
    char path[128];
    std::snprintf(path, sizeof(path), "cdrom0:\\VIDEO\\%s;1", v.file);
    if (std::strcmp(v.file, "ATTRACT1.PSS") == 0) {
        char letter;
        switch (settingsLanguage) {
            case 3: letter = 'G'; break;
            case 4: letter = 'F'; break;
            case 5: letter = 'S'; break;
            case 6: letter = 'I'; break;
            default: letter = '1'; break;
        }
        path[std::strlen(path) - 7] = letter;  // the character before ".PSS;1"
    }
    return path;
}

int VideoStreamMember(const VideoEntry& v, bool usa) {
    return usa && v.panelReel() ? 18 : v.member;
}

// The six separate Binks are numbered in a different order from
// the PAL reel. Match each clip to its strip on the composite frame.
std::string SeparateMovieName(const VideoEntry& v) {
    constexpr const char* panels[] = {"FSW6", "FSW3", "FSW5", "FSW4", "FSW2"};
    if (v.type == 1 && v.member < 0 && v.member >= -5) return panels[~v.member];
    std::string name = v.name;
    return name.substr(0, name.find('.'));
}

float VideoPanelV0(const VideoEntry& v) { return v.member < 0 ? kIPUVideoOffsets[~v.member] : 0.0f; }

}  // namespace fsw
