#include "fswth/ui/video/film_prompts.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <string>

namespace fswth::film_prompts {
namespace {
struct Group {
    int drill;
    const char *buttons;  // one after the other; "<" with a direction, "+" held, "l" the stick pressed
    float from[4];        // seconds, when each one comes
    float until;          // all go
    const char *key = nullptr;  // the keyboard has one for all of it, by its command's name
};

// Read off the films, to a tenth of a second (notes/th/COPIES.md). Drill 4 shows none.
constexpr int PS2 = 100;  // drills that differ on the PS2
constexpr Group GROUPS[] = {
    {1, "X <* A", {2.6f, 3.1f, 6.6f}, 11.4f},
    {1, "X <* A+ <d", {23.2f, 24.2f, 26.7f, 26.7f}, 30.7f},
    {2, "B+ <d", {6.2f, 6.2f}, 10.1f, "take_cover"},
    {2, "B+ <l", {25.8f, 25.8f}, 29.6f, "set_fallback"},
    {2, "B+ <r", {49.3f, 49.3f}, 52.4f, "fallback"},
    {3, "<* A", {1.2f, 3.4f}, 7.2f},
    {3, "<* A+ <d", {30.8f, 31.5f, 32.6f}, 36.4f},
    {5, "<* A+ <r", {6.4f, 11.2f, 13.1f}, 18.2f},
    {5, "<* A+ <r", {27.0f, 30.3f, 32.0f}, 36.2f},
    {6, "<* A+ <l", {0.7f, 4.2f, 5.8f}, 10.1f},
    {6, "A", {28.0f}, 31.4f},
    {7, "<* 1", {9.8f, 12.9f}, 16.7f},
    {7, "<* A", {24.3f, 26.6f}, 30.4f},
    {7, "<* 1", {34.0f, 36.9f}, 40.2f},
    {7, "<* A+ <l", {52.9f, 55.3f, 56.9f}, 59.9f},
    {8, "<* <d A", {0.8f, 6.2f, 7.6f}, 10.9f},
    {8, "<* <d A+", {16.1f, 17.3f, 17.9f}, 21.2f},
    {9, "X+ <r <* A", {11.4f, 11.4f, 13.1f, 15.5f}, 21.1f},
    {10, "X+ <l <* A", {8.7f, 8.7f, 10.5f, 14.2f}, 18.3f},
    {11, "X+ <r <* A", {13.8f, 13.8f, 15.6f, 17.5f}, 21.6f},
    {12, "8 R+ A", {8.9f, 9.8f, 13.6f}, 17.8f},
    {13, "6", {10.2f}, 14.1f},
    {13, "2", {17.2f}, 21.1f},
    {13, "6", {28.6f}, 29.9f},
    {13, "8", {30.2f}, 32.7f},
    {13, "2", {33.4f}, 35.4f},
    {13, "<* 0", {35.8f, 38.6f}, 42.5f},
    {13, "4 0", {55.1f, 55.4f}, 56.0f},
    {13, "6 0", {56.1f, 56.4f}, 57.0f},
    {13, "8 0", {57.1f, 57.4f}, 58.0f},
    {13, "8 <* 0", {58.3f, 58.8f, 60.0f}, 64.0f},
    {13, "1", {88.2f}, 92.2f},
    {13, "1", {110.3f}, 114.2f},
    {13, "<* 1", {129.9f, 130.7f}, 134.6f},
    {14, "Y+ l", {8.9f, 10.4f}, 12.9f},
    {14, "<*", {13.2f}, 17.1f},
    {14, "A", {24.3f}, 28.3f},
    {14, "<* A <l", {39.6f, 44.7f, 46.2f}, 50.2f},
    {15, "<* 1", {32.2f, 35.1f}, 37.0f},
    {15, "<* 1", {68.6f, 72.8f}, 74.6f},
    {16, "<* A+ <l", {9.2f, 12.3f, 12.3f}, 15.9f},
    {17, "<* A+ <l", {12.2f, 15.4f, 15.4f}, 18.9f},
    {18, "<l", {21.0f}, 24.6f},
    {18, "A", {40.4f}, 43.9f},
    {18, "<* A+ <l", {45.2f, 47.2f, 47.2f}, 50.8f},
    {19, "8", {5.2f}, 9.0f},
    {19, "4", {11.3f}, 13.8f},
    {19, "8", {18.0f}, 21.9f},
    {19, "R+ A", {25.0f, 27.4f}, 30.9f},
    {19, "R+ A", {36.1f, 38.5f}, 41.9f},
    {19, "R+ A", {52.8f, 53.4f}, 56.5f},
    {19, "R+ A", {64.4f, 67.2f}, 70.7f},
    // the PS2's
    {PS2 + 19, "8", {5.2f}, 9.0f},
    {PS2 + 19, "4", {11.3f}, 13.8f},
    {PS2 + 19, "8", {18.0f}, 21.9f},
    {PS2 + 19, "R+ A", {25.1f, 28.0f}, 31.3f},
    {PS2 + 19, "R+ A", {35.1f, 38.0f}, 41.3f},
    {PS2 + 19, "R+ A", {52.8f, 53.4f}, 56.4f},
    {PS2 + 19, "R+ A", {64.7f, 67.5f}, 70.7f},
};
constexpr float FADE = 0.3f;  // the times are the middle of it

float Fade(const Group &group, int button, float seconds) {
    return std::clamp(std::min(seconds - group.from[button], group.until - seconds) / FADE + 0.5f, 0.0f, 1.0f);
}
int GetTimes(int drill, bool ps2) {
    return ps2 && drill == 19 ? PS2 + drill : drill;
}
const Group *Find(int drill, float seconds) {
    for (const Group &group : GROUPS)
        if (group.drill == drill && Fade(group, 0, seconds) > 0.0f)
            return &group;
    return nullptr;
}
}  // namespace

int FindDrill(std::string_view film) {
    film = film.substr(film.find_last_of("\\/") + 1);
    constexpr std::string_view NAME = "battledrill_";
    if (film.size() <= NAME.size() || !std::equal(NAME.begin(), NAME.end(), film.begin(), [](char a, char b) {
            return a == std::tolower(static_cast<unsigned char>(b)); }))
        return 0;
    const int drill = std::atoi(std::string(film.substr(NAME.size())).c_str());
    return drill >= 1 && drill <= 19 ? drill : 0;
}

std::vector<Prompt> Get(int drill, float seconds, bool ps2) {
    std::vector<Prompt> prompts;
    const Group *group = Find(GetTimes(drill, ps2), seconds);
    for (const char *p = group ? group->buttons : ""; *p; p++) {
        if (*p == ' ')
            continue;
        Prompt prompt{static_cast<char16_t>(*p), 0, false, Fade(*group, static_cast<int>(prompts.size()), seconds), static_cast<int>(prompts.size()), 0};
        if (*p == '<')
            prompt.direction = *++p;
        if (p[1] == '+')
            prompt.held = true, p++;
        prompts.push_back(prompt);
    }
    for (Prompt &prompt : prompts)
        prompt.places = static_cast<int>(prompts.size());
    std::erase_if(prompts, [](const Prompt &prompt) { return prompt.alpha <= 0.0f; });
    return prompts;
}

const char *GetKey(int drill, float seconds, bool ps2) {
    const Group *group = Find(GetTimes(drill, ps2), seconds);
    return group ? group->key : nullptr;
}

float GetAlpha(int drill, float seconds, bool ps2) {
    float alpha = 0.0f;
    for (const Group &group : GROUPS)
        if (group.drill == GetTimes(drill, ps2))
            alpha = std::max(alpha, std::clamp(std::min(seconds - group.from[0], group.until - seconds) / FADE + 1.75f, 0.0f, 1.0f));
    return alpha;
}

}  // namespace fswth::film_prompts
