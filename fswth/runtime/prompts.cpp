#include "fswth/runtime/prompts.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <vector>

#include "engine/once.h"
#include "fswth/input/InputSysBindings.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/menu/controls/SharpFont.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "platform/pad.h"
#include "platform/prompt_atlas.h"
#include "platform/prompt_cells.h"
#include "th_controller_vita.h"
#include "th_pad_nintendo.h"
#include "th_pad_ps4.h"
#include "th_pad_ps5.h"
#include "th_pad_steamcontroller.h"
#include "th_pad_steamcontroller2026.h"
#include "th_pad_steamdeck.h"
#include "th_pad_xbox.h"
#include "th_touch_icons.h"
#include "th_touch_icons_own.h"
#include "th_vita_touch_icons.h"

namespace fswth::prompts {

using fsw::input::PadPrompt;

// Codes in the texts, besides the console's letters: Unicode's private ones
enum : wchar { FIRST_COMMAND = 0xe000, FIRST_EXTRA = 0xe080, FIRST_BUTTON = 0xe0a0, FIRST_KEY = 0xe100 };
enum Extra : wchar { MOUSE_MOVE = FIRST_EXTRA, MOUSE_WHEEL, ARROWS, LEFT_CLICK, RIGHT_CLICK, DPAD };
static constexpr struct {
    const char *name;
    Extra code;
    int cell;    // the keyboard atlas'
    char16_t pad;
} EXTRAS[] = {
    {"mouse", MOUSE_MOVE, 55, u'<'}, {"wheel", MOUSE_WHEEL, 51, u'>'}, {"arrows", ARROWS, 56, u'<'},
    {"left_click", LEFT_CLICK, 5, u'l'}, {"right_click", RIGHT_CLICK, 49, u'r'}, {"dpad", DPAD, 56, u'd'},
};
static constexpr int DPAD_CELL = 18;  // without a direction, behind PadPrompt's in the controllers' atlases

// What is in use before anything was pressed (and with a recorded input)
#ifdef __vita__
static constexpr Family FIRST = Family::Vita;
#else
static constexpr Family FIRST = Family::Keyboard;
#endif
static bool g_bKeyboard = FIRST == Family::Keyboard;
static std::optional<Family> g_Style;
static std::string g_StyleName = "auto";
static Family g_LastPad = g_bKeyboard ? Family::Xbox : FIRST;
static bool g_bDualSense;
static fsw::input::ButtonMap g_ButtonMaps[local_players::kMax];
static int g_Menus;

static bool IsUsed(const fsw::input::PadState &pad) {
    const auto off = [](uint8_t axis) { return axis < 0x40 || axis > 0xc0; };
    return pad.buttons || off(pad.lx) || off(pad.ly) || off(pad.rx) || off(pad.ry);
}

void SetInput(const fsw::input::InputFrame &input, bool bLive) {
    if (bLive) {
        const Family family = fsw::pad::lastInputFamily();
        g_bKeyboard = family == Family::Keyboard;
        if (!g_bKeyboard)
            g_LastPad = family;
        g_bDualSense = fsw::pad::activeDualSense();
        return;
    }
    static fsw::input::KbmState last;
    const fsw::input::KbmState &keys = input.kbm;
    if (IsUsed(input.pad[0]))
        g_bKeyboard = false;
    else if (std::memcmp(keys.keys, last.keys, sizeof keys.keys) || keys.mouseX != last.mouseX || keys.mouseY != last.mouseY ||
            keys.mouseButtons != last.mouseButtons || keys.wheel != last.wheel)
        g_bKeyboard = true;
    last = keys;
}

void SetStyle(std::string_view style) {
    g_StyleName = style;
    g_Style = fsw::prompts::styleFamily(style);
    if (!g_Style)
        g_StyleName = "auto";
}

const std::string &GetStyle() {
    return g_StyleName;
}

// FSWTH_PROMPTS=keyboard, xbox, ps5 ...: as if that were in use
static std::optional<Family> GetForced() {
    static const std::optional<Family> forced = []() -> std::optional<Family> {
        const char *text = std::getenv("FSWTH_PROMPTS");
        if (!text)
            return std::nullopt;
        return !std::strcmp(text, "keyboard") ? Family::Keyboard : fsw::prompts::styleFamily(text);
    }();
    return forced;
}

static int GetPlayer() {
    return g_Menus && mission_shells::IsOpen() ? mission_shells::GetOwner() : local_players::Current();
}

Family GetFamily() {
    if (AsOriginal())
        return Family::Xbox;
    if (const auto forced = GetForced())
        return *forced;
    if (mission_touch::IsActive())
        return GetPadFamily();
    const std::vector<player_devices::Device> &devices = player_devices::Get();
    if (const auto player = static_cast<size_t>(GetPlayer()); player < devices.size()) {
        if (devices[player].keyboard)
            return Family::Keyboard;
        return g_Style.value_or(fsw::pad::controllerFamily(devices[player].controller));
    }
    return g_bKeyboard ? Family::Keyboard : GetPadFamily();
}

bool IsKeyboard() {
    return GetFamily() == Family::Keyboard;
}

bool IsTouch() {
    return mission_touch::IsActive() && !AsOriginal() && !GetForced();
}

Family GetPadFamily() {
    if (const auto forced = GetForced(); forced && *forced != Family::Keyboard)
        return *forced;
    return g_Style.value_or(g_LastPad);
}

bool IsDualSense() {
    return g_StyleName == "ps5" || (!g_Style && g_bDualSense);
}

fsw::input::ButtonMap &GetButtonMap(int player) {
    return g_ButtonMaps[player];
}

// A texture with smaller levels, which weigh the colours with their alpha, so they get no rim
static void MakeTexture(ZeroTexGroup &group, std::vector<uint8_t> pixels, int width, int height) {
    constexpr int LEVELS = 5;
    auto *pSurface = new XBSurface(CRC("prompt"), width, height, LEVELS, D3DFMT_A8R8G8B8);
    for (int level = 0; level < LEVELS; level++) {
        auto *out = static_cast<uint8_t *>(pSurface->Lock(static_cast<unsigned int>(level)));
        for (int i = 0; i < width * height; i++) {
            const uint8_t *in = &pixels[static_cast<size_t>(i * 4)];
            out[i * 4] = in[2];
            out[i * 4 + 1] = in[1];
            out[i * 4 + 2] = in[0];
            out[i * 4 + 3] = in[3];
        }
        pSurface->Unlock(static_cast<unsigned int>(level));
        std::vector<uint8_t> half(static_cast<size_t>(width / 2 * (height / 2) * 4));
        for (int y = 0; y < height / 2; y++)
            for (int x = 0; x < width / 2; x++) {
                int sum[4] = {};
                for (const int at : {y * 2 * width + x * 2, y * 2 * width + x * 2 + 1, (y * 2 + 1) * width + x * 2,
                             (y * 2 + 1) * width + x * 2 + 1}) {
                    const uint8_t *in = &pixels[static_cast<size_t>(at * 4)];
                    for (int c = 0; c < 3; c++)
                        sum[c] += in[c] * in[3];
                    sum[3] += in[3];
                }
                uint8_t *to = &half[static_cast<size_t>((y * (width / 2) + x) * 4)];
                for (int c = 0; c < 3; c++)
                    to[c] = static_cast<uint8_t>(sum[3] ? sum[c] / sum[3] : 255);
                to[3] = static_cast<uint8_t>(sum[3] / 4);
            }
        pixels = std::move(half);
        width /= 2;
        height /= 2;
    }
    group.Init(pSurface, nullptr, nullptr, nullptr);
}

// Each picture is a texture of its own: what draws the original's shows the whole of one
static ZeroTexGroup *GetTexture(const fsw::prompts::Place &place) {
    using fsw::prompts::kGlyph;
    auto &textures = fsw::Once([]() -> auto & {
        static std::map<std::pair<int, int>, ZeroTexGroup> s_Textures;
        return s_Textures;
    });
    const auto [it, bNew] = textures.try_emplace({static_cast<int>(place.atlas), place.y << 16 | place.x});
    if (!bNew)
        return it->second._pTextures[0] ? &it->second : nullptr;
    it->second.Init(nullptr, nullptr, nullptr, nullptr);
    struct Atlas {
        std::vector<uint8_t> pixels;
        int width = 0, height = 0;
    };
    static std::map<Family, Atlas> atlases;
    Atlas &atlas = atlases[place.atlas];
    if (atlas.pixels.empty() && !fsw::prompts::atlas(place.atlas, &atlas.pixels, &atlas.width, &atlas.height))
        return nullptr;
    if (place.x + kGlyph > atlas.width || place.y + kGlyph > atlas.height)
        return nullptr;
    std::vector<uint8_t> pixels(kGlyph * kGlyph * 4);
    for (int y = 0; y < kGlyph; y++)
        std::memcpy(&pixels[static_cast<size_t>(y * kGlyph * 4)],
                &atlas.pixels[static_cast<size_t>(((place.y + y) * atlas.width + place.x) * 4)], kGlyph * 4);
    MakeTexture(it->second, std::move(pixels), kGlyph, kGlyph);
    return &it->second;
}

void ReadPicture(ZeroTexGroup &group, const unsigned char *data, size_t size) {
    group.Init(nullptr, nullptr, nullptr, nullptr);
    std::vector<uint8_t> pixels;
    int width, height;
    if (fsw::prompts::decode(data, size, &pixels, &width, &height))
        MakeTexture(group, std::move(pixels), width, height);
}

ZeroTexGroup *GetControllerPicture(fsw::prompts::PadPicture picture) {
    static constexpr struct { const unsigned char *data; size_t size; } FILES[] = {
        {th_pad_xbox, sizeof th_pad_xbox}, {th_pad_nintendo, sizeof th_pad_nintendo}, {th_pad_steamdeck, sizeof th_pad_steamdeck},
        {th_pad_steamcontroller, sizeof th_pad_steamcontroller}, {th_pad_ps4, sizeof th_pad_ps4}, {th_pad_ps5, sizeof th_pad_ps5},
        {th_pad_steamcontroller2026, sizeof th_pad_steamcontroller2026}, {th_controller_vita, sizeof th_controller_vita}};
    static ZeroTexGroup groups[std::size(FILES)];
    static bool bRead[std::size(FILES)];
    const auto i = static_cast<size_t>(picture);
    if (!bRead[i]) {
        bRead[i] = true;
        ReadPicture(groups[i], FILES[i].data, FILES[i].size);
    }
    return groups[i]._pTextures[0] ? &groups[i] : nullptr;
}

ZeroTexGroup *GetTouchPicture(fsw::touch::Icon icon, bool bText) {
    using fsw::touch::kIconCell, fsw::touch::kIconColumns;
    struct Atlas {
        std::vector<uint8_t> pixels;
        int width = 0, height = 0;
    };
    static Atlas atlases[2];
    static std::map<int, ZeroTexGroup> textures;
    const int first = static_cast<int>(fsw::touch::Icon::Count), index = static_cast<int>(icon);
    const auto [it, bNew] = textures.try_emplace(index * 2 + bText);
    if (!bNew)
        return it->second._pTextures[0] ? &it->second : nullptr;
    it->second.Init(nullptr, nullptr, nullptr, nullptr);
    Atlas &atlas = atlases[index >= first];
    if (atlas.pixels.empty() && !(index >= first ? fsw::prompts::decode(th_touch_icons_own, sizeof th_touch_icons_own, &atlas.pixels, &atlas.width, &atlas.height)
                                                 : fsw::prompts::decode(th_touch_icons, sizeof th_touch_icons, &atlas.pixels, &atlas.width, &atlas.height)))
        return nullptr;
    const int cell = index % first, size = bText ? 128 : kIconCell, edge = (kIconCell - size) / 2;
    const int left = cell % kIconColumns * kIconCell + edge, top = cell / kIconColumns * kIconCell + edge;
    if (left + size > atlas.width || top + size > atlas.height)
        return nullptr;
    std::vector<uint8_t> pixels(static_cast<size_t>(size * size * 4));
    for (int y = 0; y < size; y++)
        std::memcpy(&pixels[static_cast<size_t>(y * size * 4)], &atlas.pixels[static_cast<size_t>(((top + y) * atlas.width + left) * 4)],
                static_cast<size_t>(size * 4));
    MakeTexture(it->second, std::move(pixels), size, size);
    return &it->second;
}

// tools/ui-art/th_vita_touch_icons.py has the cells
enum TouchCell { TOUCH_TEAM1, TOUCH_TEAM2, TOUCH_RIM, TOUCH_DISC, TOUCH_BUTTON1, TOUCH_BUTTON2, TOUCH_CELL_COUNT };
static ZeroTexGroup *GetTouchCell(int cell) {
    using fsw::prompts::kGlyph;
    static ZeroTexGroup groups[TOUCH_CELL_COUNT];
    static bool bRead;
    if (!bRead) {
        bRead = true;
        std::vector<uint8_t> atlas;
        int width = 0, height = 0;
        const bool bDecoded = fsw::prompts::decode(th_vita_touch_icons, sizeof th_vita_touch_icons, &atlas, &width, &height);
        for (int i = 0; i < TOUCH_CELL_COUNT; i++) {
            groups[i].Init(nullptr, nullptr, nullptr, nullptr);
            if (!bDecoded || height < kGlyph || width < (i + 1) * kGlyph)
                continue;
            std::vector<uint8_t> pixels(kGlyph * kGlyph * 4);
            for (int y = 0; y < kGlyph; y++)
                std::memcpy(&pixels[static_cast<size_t>(y * kGlyph * 4)], &atlas[static_cast<size_t>((y * width + i * kGlyph) * 4)],
                        kGlyph * 4);
            MakeTexture(groups[i], std::move(pixels), kGlyph, kGlyph);
        }
    }
    return groups[cell]._pTextures[0] ? &groups[cell] : nullptr;
}

std::array<ZeroTexGroup *, 3> GetTouchPictures(int team) {
    return {GetTouchCell(TOUCH_DISC), GetTouchCell(TOUCH_RIM), GetTouchCell(TOUCH_TEAM1 + team)};
}

static Picture GetCell(Family family, int cell) {
    return {GetTexture(fsw::prompts::cellPlace(family, cell)), {}};
}

Picture GetKeyPicture(int key) {
    if (key == fsw::keys::kNoKey)
        return {nullptr, u"-"};
    if (const int cell = fsw::keys::atlasCell(key); cell >= 0)
        return GetCell(Family::Keyboard, cell);
    std::u16string label = u"[";
    for (const char c : fsw::keys::keyLabel(key))
        label += static_cast<char16_t>(static_cast<unsigned char>(c));
    return {nullptr, label + u"]"};
}

Picture GetPadPicture(PadPrompt button) {
    const Family family = GetFamily() == Family::Keyboard ? GetPadFamily() : GetFamily();
    if (family == Family::Vita)  // runtime/touch_buttons.h
        switch (button) {
        case PadPrompt::LT: return {GetTexture(*fsw::prompts::padPlace(family, PadPrompt::LB)), {}};
        case PadPrompt::RT: return {GetTexture(*fsw::prompts::padPlace(family, PadPrompt::RB)), {}};
        case PadPrompt::RB: return {GetTouchCell(TOUCH_BUTTON1), {}};
        case PadPrompt::LB: return {GetTouchCell(TOUCH_BUTTON2), {}};
        case PadPrompt::LSPress: return {GetTexture(fsw::prompts::vitaPlace(fsw::prompts::kVitaRear)), {}};
        default: break;
        }
    const auto place = fsw::prompts::padPlace(family, button).value_or(
            fsw::prompts::cellPlace(Family::PlayStation, static_cast<int>(button)));
    return {GetTexture(place), {}};
}

static constexpr struct {
    char16_t code;
    PadPrompt button;
    int menuKey;     // in the menus (MenuKeyboard.cpp)
    int command;     // in a mission, -1: `menuKey` there too
} BUTTONS[] = {
    {u'A', PadPrompt::South, SDL_SCANCODE_RETURN, bindings::CONFIRM},
    {u'B', PadPrompt::East, SDL_SCANCODE_ESCAPE, bindings::CANCEL},
    {u'X', PadPrompt::West, SDL_SCANCODE_DELETE, bindings::FIRE_MENU},
    {u'Y', PadPrompt::North, SDL_SCANCODE_TAB, bindings::SWITCH_TEAMS},
    {u'L', PadPrompt::LT, SDL_SCANCODE_PAGEUP, bindings::ZOOM},
    {u'R', PadPrompt::RT, SDL_SCANCODE_PAGEDOWN, bindings::AIM},
    {u'0', PadPrompt::RB, SDL_SCANCODE_1, bindings::TEAM1},
    {u'1', PadPrompt::LB, SDL_SCANCODE_2, bindings::TEAM2},
    {u'(', PadPrompt::Back, SDL_SCANCODE_LCTRL, bindings::REPORTS},
    {u')', PadPrompt::Start, SDL_SCANCODE_RETURN, bindings::PAUSE},
    {u'4', PadPrompt::DpadLeft, SDL_SCANCODE_LEFT, bindings::SOLDIER_LEFT},
    {u'6', PadPrompt::DpadRight, SDL_SCANCODE_RIGHT, bindings::SOLDIER_RIGHT},
    {u'2', PadPrompt::DpadDown, SDL_SCANCODE_DOWN, bindings::SOLDIER_DOWN},
    {u'8', PadPrompt::DpadUp, SDL_SCANCODE_UP, bindings::SOLDIER_UP},
    {u'l', PadPrompt::LSPress, SDL_SCANCODE_RETURN, bindings::ORDER_TYPE},
    {u'r', PadPrompt::RSPress, SDL_SCANCODE_RETURN, -1},
};

static uint16_t GetPadBit(char16_t code) {
    switch (code) {
    case u'8': return fsw::input::kUp;
    case u'2': return fsw::input::kDown;
    case u'4': return fsw::input::kLeft;
    case u'6': return fsw::input::kRight;
    default: break;
    }
    for (const auto &button : BUTTONS)
        if (button.code == code)
            for (int i = 0; i < 16; i++)
                if (fsw::prompts::promptOf(static_cast<uint16_t>(1 << i)) == button.button)
                    return static_cast<uint16_t>(1 << i);
    return 0;
}

static Picture GetButton(char16_t code) {
    const bool bKeyboard = IsKeyboard();
    if (IsTouch()) {
        const uint16_t bit = GetPadBit(code);
        // In a menu the line with the button's picture takes the tap; the map to choose a team on has buttons
        if (g_Menus && !(bit && mission_touch::Get().HasButton(bit)))
            return {GetTouchPicture(code == u'B' ? fsw::touch::Icon::Back : fsw::touch::Icon::Finger, true), {}};
        // The soldiers' places on the HUD are the cross's
        for (const auto &button : BUTTONS)
            if (button.code == code && button.button >= PadPrompt::DpadUp && button.button <= PadPrompt::DpadRight)
                if (const auto place = fsw::prompts::padPlace(Family::Xbox, button.button))
                    return {GetTexture(*place), {}};
        return {bit ? mission_touch::GetPicture(bit) : mission_touch::GetFinger(), {}};
    }
    if (bKeyboard && (code == u'<' || code == u'>'))
        return GetCell(Family::Keyboard, g_Menus && code == u'<' ? 56 : 55);
    if (code == u'<' || code == u'>')
        return GetPadPicture(code == u'<' ? PadPrompt::LS : PadPrompt::RS);
    if (code == u'd') {
        const Family family = GetFamily();
        return GetCell(family == Family::Vita ? Family::PlayStation : family, DPAD_CELL);
    }
    for (const auto &button : BUTTONS)
        if (button.code == code) {
            if (!bKeyboard)
                return GetPadPicture(fsw::prompts::boundPrompt(GetButtonMap(GetPlayer()), button.button));
            return GetKeyPicture(g_Menus || button.command < 0 ? button.menuKey : bindings::GetKey(button.command));
        }
    return {};
}

wchar GetButtonCode(PadPrompt button) {
    return static_cast<wchar>(FIRST_BUTTON + static_cast<int>(button));
}

Picture GetPicture(wchar code) {
    if (code >= FIRST_BUTTON && code < FIRST_KEY)
        return GetPadPicture(static_cast<PadPrompt>(code - FIRST_BUTTON));
    if (code >= FIRST_KEY && code < FIRST_KEY + fsw::keys::kKeyCount)
        return GetKeyPicture(static_cast<int>(code) - FIRST_KEY);
    for (const auto &extra : EXTRAS)
        if (extra.code == code)
            return IsKeyboard() ? GetCell(Family::Keyboard, extra.cell) : GetButton(extra.pad);
    if (code >= FIRST_COMMAND && code - FIRST_COMMAND < static_cast<int>(bindings::COMMAND_COUNT)) {
        const int command = static_cast<int>(code) - FIRST_COMMAND;
        if (command == bindings::MOVE_CURSOR && IsTouch())
            return {mission_touch::GetMove(), {}};
        return IsKeyboard() ? GetKeyPicture(bindings::GetKey(command)) : GetButton(bindings::GetInfo(command).pad);
    }
    return GetButton(code);
}

PadCode GetPadCode(const wchar *text) {
    if (text[0] != u'{' || !text[1] || text[2] != u'}')
        return {};
    const wchar code = text[1];
    if (code >= FIRST_COMMAND && code - FIRST_COMMAND < static_cast<int>(bindings::COMMAND_COUNT)) {
        const int command = static_cast<int>(code) - FIRST_COMMAND;
        return {GetPadBit(bindings::GetInfo(command).pad), command == bindings::MOVE_CURSOR};
    }
    return {GetPadBit(code), false};
}

wchar GetCode(std::string_view name) {
    if (name.size() > 1 && name.front() == '=') {
        const int key = fsw::keys::keyFromName(std::string(name.substr(1)));
        return key == fsw::keys::kNoKey ? wchar(0) : static_cast<wchar>(FIRST_KEY + key);
    }
    for (const auto &extra : EXTRAS)
        if (name == extra.name)
            return extra.code;
    const int command = bindings::FindCommand(name);
    return command < 0 ? wchar(0) : static_cast<wchar>(static_cast<int>(FIRST_COMMAND) + command);
}

// A key with its name on it, for the square places of the HUD
static ZeroTexGroup *GetNamedKey(const std::u16string &name) {
    static std::map<std::u16string, ZeroTexGroup> textures;
    const auto [it, bNew] = textures.try_emplace(name);
    if (!bNew)
        return &it->second;
    constexpr int SIZE = fsw::prompts::kGlyph, HEIGHT = 64, TOP = (SIZE - HEIGHT) / 2, CORNER = 10, MARGIN = 13;  // at the sides: the HUD's discs lie over them
    constexpr float LETTERS = 34.0f;  // capitals, in pixels
    const fsw::outline::Face &face = *sharp_font::FindFace(CRC("Console"));
    const auto advance = [&](char16_t c) {
        int units = 0;
        stbtt_GetGlyphHMetrics(&face.info, face.glyph(c), &units, nullptr);
        return static_cast<float>(units);
    };
    fsw::outline::Box capital;
    fsw::outline::GlyphBox(face, face.glyph(u'H'), capital);
    float units = 0.0f;
    for (const char16_t c : name)
        units += advance(c);
    const float scale = std::min(LETTERS / capital.y1, static_cast<float>(SIZE - 2 * MARGIN) / std::max(units, 1.0f));
    fsw::outline::Plane letters(SIZE, SIZE);
    float x = (static_cast<float>(SIZE) - units * scale) * 0.5f;
    for (const char16_t c : name) {
        fsw::outline::Rasterise(face, face.glyph(c), scale, scale, x, static_cast<float>(SIZE) * 0.5f + capital.y1 * scale * 0.5f, letters,
                0, 0, SIZE, SIZE);
        x += advance(c) * scale;
    }
    std::vector<uint8_t> pixels(SIZE * SIZE * 4);
    for (int row = 0; row < SIZE; row++)
        for (int column = 0; column < SIZE; column++) {
            const auto beyond = [](int at, int size) { return static_cast<float>(std::max({CORNER - at, at - (size - 1 - CORNER), 0})); };
            const float cover = std::clamp(static_cast<float>(CORNER) + 0.5f - std::hypot(beyond(column, SIZE), beyond(row - TOP, HEIGHT)), 0.0f, 1.0f);
            const float ink = letters.at(column, row);
            uint8_t *to = &pixels[static_cast<size_t>((row * SIZE + column) * 4)];
            for (int c = 0; c < 3; c++)
                to[c] = static_cast<uint8_t>(std::lround(255.0f - ink * 235.0f));
            to[3] = static_cast<uint8_t>(std::lround(cover * 255.0f));
        }
    MakeTexture(it->second, std::move(pixels), SIZE, SIZE);
    return &it->second;
}

struct HUDPicture {
    const char *texture;
    int code;
    ZeroTexGroup group;
};
static constexpr int Of(bindings::Command command) {
    return FIRST_COMMAND + static_cast<int>(command);
}
static HUDPicture g_HUDPictures[] = {
    {"HUD_AButton", Of(bindings::INTERACT), {}}, {"HUD_HOLDAButton", Of(bindings::INTERACT), {}},
    {"SHL_LEGEND_B", Of(bindings::CANCEL), {}}, {"SHL_LEGEND_Y", Of(bindings::SWITCH_TEAMS), {}},
    {"HUD_BUTTONWHITE", Of(bindings::TEAM2), {}}, {"HUD_BUTTONBLACK", Of(bindings::TEAM1), {}},
    // beside the texts of the lessons
    {"HUD_LeftStick", Of(bindings::MOVE_CURSOR), {}}, {"HUD_LeftStick_press", Of(bindings::ORDER_TYPE), {}},
    {"HUD_RightStick", MOUSE_MOVE, {}}, {"HUD_backbutton", Of(bindings::REPORTS), {}},
    {"HUD_DPADUp", Of(bindings::SOLDIER_UP), {}}, {"HUD_DPADLeft", Of(bindings::SOLDIER_LEFT), {}},
    {"HUD_DPADRight", Of(bindings::SOLDIER_RIGHT), {}},
};

ZeroTexGroup *GetHUDPicture(CRC texture) {
    if (AsOriginal())
        return nullptr;
    for (HUDPicture &picture : g_HUDPictures)
        if (CRC(picture.texture) == texture) {
            UpdateHUDPictures();
            return &picture.group;
        }
    return nullptr;
}

void UpdateHUDPictures() {
    for (HUDPicture &picture : g_HUDPictures) {
        int code = picture.code;
        // With the mouse there are three things for the stick: the text says which
        if (code == Of(bindings::MOVE_CURSOR) && (IsKeyboard() || IsTouch()))
            if (const wchar *pText = CActivatePopup::GetText()) {
                const wchar codes[] = {static_cast<wchar>(Of(bindings::MOVE_CURSOR)), static_cast<wchar>(Of(bindings::CONFIRM)),
                        static_cast<wchar>(MOUSE_MOVE)};
                const std::u16string_view text = pText;
                if (const size_t at = text.find_first_of(std::u16string_view(codes, std::size(codes))); at != text.npos)
                    code = text[at];
            }
        if (code == MOUSE_MOVE && !IsKeyboard())
            code = u'>';
        Picture now = GetPicture(static_cast<wchar>(code));
        if (!now.texture && now.label.size() > 2)  // "[NAME]"
            now.texture = GetNamedKey(now.label.substr(1, now.label.size() - 2));
        picture.group.Init(now.texture ? now.texture->_pTextures[0] : nullptr, nullptr, nullptr, nullptr);
    }
}

InMenu::InMenu() {
    g_Menus++;
}

InMenu::~InMenu() {
    g_Menus--;
}

}  // namespace fswth::prompts
