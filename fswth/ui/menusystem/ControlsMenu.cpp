#include "fswth/ui/menusystem/ControlsMenu.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

#include "fswth/input/InputSysBindings.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/prompts.h"
#include "fswth/ui/menusystem/PageDrawing.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"
#include "platform/key_names.h"
#include "platform/label_routes.h"
#include "platform/pad_diagram.h"
#include "platform/prompt_cells.h"
#include "platform/touch_input.h"

namespace fswth::controls_menu {

using namespace page_drawing;
using namespace fsw::input;
using fsw::keys::kNoKey;
using Point = fsw::prompts::Point;

namespace {

std::u16string GetLabel(int command) {
    return Get((std::string("ui.port.command.") + bindings::GetInfo(command).name).c_str());
}

bool Query(CUIInputSystem::TEvents event) {
    return CUIInputSystem::Get().QueryAndClearEvent(event);
}

int GetStep(CUIInputSystem::TEvents less, CUIInputSystem::TEvents more) {
    return Query(more) - Query(less);
}

// ---- What the buttons do

constexpr struct {
    const char *name;
    bindings::Situation situation;
    const char *stick;  // what the left one does
    mission_touch::Mode touch;
} SITUATIONS[] = {
    {"team", bindings::TEAM, "move_cursor", mission_touch::Mode::TEAM}, {"movement", bindings::MOVEMENT, "aim", mission_touch::Mode::MOVE},
    {"target", bindings::TARGET, "aim", mission_touch::Mode::SECTOR}, {"grenade", bindings::GRENADE, "aim", mission_touch::Mode::GRENADE},
    {"precision", bindings::PRECISION, "aim", mission_touch::Mode::PRECISION}, {"radial", bindings::RADIAL, "choose", mission_touch::Mode::CHOICE},
    {"radar", bindings::RADAR, "choose", mission_touch::Mode::RADAR}, {"vehicle", bindings::VEHICLE, "move_cursor", mission_touch::Mode::VEHICLE},
    {"vehiclecursor", bindings::VEHICLE_CURSOR, "aim", mission_touch::Mode::VEHICLE_MOVE},
};
int g_Situation;

struct Button {
    PadPrompt button;
    std::u16string label;
};

std::vector<Button> GetButtons() {
    static constexpr struct { char16_t code; PadPrompt button; } BUTTONS[] = {
        {u'L', PadPrompt::LT}, {u'1', PadPrompt::LB}, {u'(', PadPrompt::Back}, {u'l', PadPrompt::LSPress}, {u'R', PadPrompt::RT},
        {u'0', PadPrompt::RB}, {u')', PadPrompt::Start}, {u'Y', PadPrompt::North}, {u'X', PadPrompt::West}, {u'B', PadPrompt::East},
        {u'A', PadPrompt::South}};
    const auto &situation = SITUATIONS[g_Situation];
    const auto Counts = [&](int command) { return (bindings::GetInfo(command).situations >> situation.situation & 1) != 0; };
    std::vector<Button> buttons;
    for (const auto &button : BUTTONS) {
        std::u16string label;
        for (int i = 0; i < bindings::COMMAND_COUNT; i++)
            if (bindings::GetInfo(i).pad == button.code && Counts(i) && i != bindings::LEAVE)
                label += (label.empty() ? u"" : u" / ") + GetLabel(i);
        if (!label.empty())
            buttons.push_back({button.button, label});
    }
    if (Counts(bindings::SOLDIER_LEFT))
        buttons.push_back({PadPrompt::DpadUp, Get(situation.situation == bindings::RADIAL ? "ui.port.command.choose" : "ui.port.command.soldiers")});
    buttons.push_back({PadPrompt::LS, Get((std::string("ui.port.command.") + situation.stick).c_str())});
    if (situation.situation != bindings::RADAR && situation.situation != bindings::RADIAL)
        buttons.push_back({PadPrompt::RS, Get("ui.port.command.camera")});
    return buttons;
}

void DrawController() {
    constexpr float MIDDLE_X = 320.0f, MIDDLE_Y = 240.0f, WIDTH = 236.0f, HEIGHT = 176.0f, SIDE = 136.0f, EDGE = 42.0f;
    const auto &picture = fsw::prompts::padDiagram(prompts::GetPadFamily(), prompts::IsDualSense());
    const float scale = std::min(WIDTH / picture.w, HEIGHT / picture.h);
    const bool bVita = picture.picture == fsw::prompts::PadPicture::Vita;
    Picture(prompts::GetControllerPicture(picture.picture), MIDDLE_X, MIDDLE_Y, picture.w * scale, picture.h * scale,
            bVita ? WHITE : 0xffa8a8a0);
    const std::vector<Button> buttons = GetButtons();
    const size_t count = buttons.size();
    const ButtonMap &map = prompts::GetButtonMap(local_players::Current());
    std::vector<Point> anchors, targets;
    std::vector<PadPrompt> physical;
    size_t left = 0;
    for (size_t i = 0; i < count; i++) {
        physical.push_back(fsw::prompts::boundPrompt(map, buttons[i].button));
        // The D-pad's own middle; a direction of it only has its cell in the atlas
        PadPrompt place = physical[i];
        // The Vita's shoulders are the triggers here, and the icons on its screen the teams' buttons: the picture's places are
        // named after the first game's
        if (bVita)
            switch (place) {
            case PadPrompt::LT: place = PadPrompt::LB; break;
            case PadPrompt::RT: place = PadPrompt::RB; break;
            case PadPrompt::LB: place = PadPrompt::LT; break;
            case PadPrompt::RB: place = PadPrompt::RT; break;
            default: break;
            }
        const auto at = picture.buttons[buttons[i].button == PadPrompt::DpadUp ? 14 : static_cast<int>(place)];
        targets.push_back({MIDDLE_X + (at.x - picture.x - picture.w * 0.5f) * scale, MIDDLE_Y + (at.y - picture.y - picture.h * 0.5f) * scale});
        left += targets.back().x < MIDDLE_X;
    }
    // Each label on its button's side
    for (size_t i = 0; i < count; i++) {
        const bool bLeft = i < left;
        const float rows = static_cast<float>(bLeft ? left : count - left), row = static_cast<float>(bLeft ? i : i - left);
        anchors.push_back({bLeft ? MIDDLE_X - SIDE : MIDDLE_X + SIDE, MIDDLE_Y + (row - (rows - 1.0f) * 0.5f) * 27.0f});
    }
    static std::vector<Point> lastAnchors, lastTargets;
    static fsw::prompts::LabelRoutes routes;
    const auto Same = [](const std::vector<Point> &a, const std::vector<Point> &b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](Point p, Point q) { return p.x == q.x && p.y == q.y; });
    };
    if (!Same(anchors, lastAnchors) || !Same(targets, lastTargets)) {
        lastAnchors = anchors;
        lastTargets = targets;
        routes = fsw::prompts::routeLabels(anchors, targets, 640.0f);
    }
    // The size of the button's picture; 0: it is at the label
    const auto GetSize = [&](size_t i) {
        if (!bVita && (physical[i] == PadPrompt::LSPress || physical[i] == PadPrompt::RSPress))
            return 0.0f;
        const bool bSmall = !bVita && (physical[i] == PadPrompt::Start || physical[i] == PadPrompt::Back);
        return routes.side[i] * (bSmall ? 0.8f : 1.0f);
    };
    for (const float thickness : {3.0f, 1.3f})
        for (size_t i = 0; i < count; i++) {
            const Point a = anchors[i];
            Point b = routes.bend[i], c = targets[routes.order[i]];
            // The line ends at the picture's edge, not under its letter; the bend of a straight one is at the picture's middle
            const float radius = GetSize(routes.order[i]) * 0.5f;
            const auto Shorten = [&](Point from, Point to) {
                const float x = to.x - c.x, y = to.y - c.y, dx = from.x - to.x, dy = from.y - to.y, length = std::hypot(dx, dy);
                if (length <= 0.0f)
                    return to;
                // from `to` back to where the way leaves the circle around the middle
                const float along = (x * dx + y * dy) / length, rest = along * along - x * x - y * y + radius * radius;
                const float back = rest > 0.0f ? std::clamp(std::sqrt(rest) - along, 0.0f, length) : 0.0f;
                return Point{to.x + dx / length * back, to.y + dy / length * back};
            };
            if (std::hypot(b.x - c.x, b.y - c.y) <= radius)
                b = c = Shorten(a, b);
            else
                c = Shorten(b, c);
            const uint32_t color = thickness > 2.0f ? 0xa0000000 : HEADING;
            Line(a.x, a.y, b.x, b.y, thickness, color);
            Line(b.x, b.y, c.x, c.y, thickness, color);
        }
    for (size_t i = 0; i < count; i++) {
        const size_t at = routes.order[i];
        const bool bLeft = i < left, bClick = physical[at] == PadPrompt::LSPress || physical[at] == PadPrompt::RSPress;
        float x = anchors[i].x;
        // A click of a stick has its picture at the label, the stick itself is on the controller
        if (bClick)
            Picture(prompts::GetPadPicture(physical[at]).texture, x, anchors[i].y, 24.0f, 24.0f);
        x += (bLeft ? -1.0f : 1.0f) * (bClick ? 14.0f : 5.0f);
        Text(buttons[at].label, x, anchors[i].y, (bLeft ? x : 640.0f - x) - EDGE, bLeft ? Side::RIGHT : Side::LEFT, WHITE);
    }
    for (size_t i = 0; i < count; i++) {
        const float size = GetSize(i);
        if (!size)
            continue;
        const auto button = buttons[i].button == PadPrompt::DpadUp ? prompts::GetPicture(u'd') : prompts::GetPadPicture(physical[i]);
        // The letters are holes in the picture: dark on every controller, whatever lies under them
        const float half = size * 0.28f;
        if (buttons[i].button != PadPrompt::DpadUp)
            Line(targets[i].x - half, targets[i].y, targets[i].x + half, targets[i].y, size * 0.36f, 0xff101010);
        Picture(button.texture, targets[i].x, targets[i].y, size, size);
    }
}

// A key where a picture of it fits, or its name on one; returns its width. Around (x, y), or from x to the right
bool HasOwnPicture(int key) {
    // Words are too small on a picture's square
    const bool bNamed = (key >= SDL_SCANCODE_KP_DIVIDE && key <= SDL_SCANCODE_KP_PERIOD) || (key >= SDL_SCANCODE_LCTRL && key <= SDL_SCANCODE_RGUI) ||
            (key >= SDL_SCANCODE_RETURN && key <= SDL_SCANCODE_SPACE) || key == SDL_SCANCODE_CAPSLOCK ||
            (key >= SDL_SCANCODE_PRINTSCREEN && key <= SDL_SCANCODE_PAGEDOWN);
    return !bNamed && fsw::keys::atlasCell(key) >= 0;
}

std::u16string GetKeyName(int key) {
    const std::string label = fsw::keys::keyLabel(key);
    return std::u16string(label.begin(), label.end());
}

float GetKeyWidth(int key, float size) {
    return HasOwnPicture(key) ? size : std::max(GetTextWidth(GetKeyName(key), 0.72f) + 8.0f, size * 0.8f);
}

void DrawKey(int key, float x, float y, float size, uint32_t color) {  // x: the middle
    if (HasOwnPicture(key))
        return Picture(prompts::GetKeyPicture(key).texture, x, y, size, size, color);
    const float width = GetKeyWidth(key, size) - 2.0f, height = size * 0.72f;
    Fill(x - width * 0.5f + 1.0f, y - height * 0.5f, width - 2.0f, height, color);
    Fill(x - width * 0.5f, y - height * 0.5f + 1.0f, width, height - 2.0f, color);
    Text(GetKeyName(key), x, y, width - 4.0f, Side::CENTRE, 0xff181410, 0.72f);
}

void DrawKeyboard() {
    struct Row {
        std::u16string label;
        std::vector<int> keys;
        std::vector<ZeroTexGroup *> pictures;
    };
    std::vector<Row> rows;
    const auto &situation = SITUATIONS[g_Situation];
    const bool bAims = situation.situation != bindings::TEAM && situation.situation != bindings::VEHICLE;
    ZeroTexGroup *const pMouse = prompts::GetPicture(prompts::GetCode("mouse")).texture,
                       *const pWheel = prompts::GetPicture(prompts::GetCode("wheel")).texture;
    rows.push_back({Get(situation.situation == bindings::RADIAL || situation.situation == bindings::RADAR ? "ui.port.command.choose" :
                    bAims ? "ui.port.command.aim" : "ui.port.command.camera"), {}, {pMouse}});
    for (int i = 0; i < bindings::COMMAND_COUNT; i++) {
        if (!(bindings::GetInfo(i).situations >> situation.situation & 1))
            continue;
        Row row{GetLabel(i), {}, {}};
        for (const int key : bindings::Get().keys[static_cast<size_t>(i)])
            if (key != kNoKey)
                row.keys.push_back(key);
        if (i == bindings::ZOOM)
            row.pictures.push_back(pWheel);
        // Two commands of one meaning are one line: cancel and leave
        const auto same = std::find_if(rows.begin(), rows.end(), [&](const Row &r) { return r.label == row.label; });
        if (same != rows.end())
            same->keys.insert(same->keys.end(), row.keys.begin(), row.keys.end());
        else
            rows.push_back(std::move(row));
    }
    const size_t half = std::max<size_t>((rows.size() + 1) / 2, 6);
    const float pitch = std::min(23.0f, 236.0f / static_cast<float>(half));
    for (size_t i = 0; i < rows.size(); i++) {
        const Row &row = rows[i];
        const float x = i < half ? 196.0f : 476.0f, y = 126.0f + (static_cast<float>(i % half) + 0.5f) * pitch;
        Text(row.label, x, y, 150.0f, Side::RIGHT, WHITE);
        float at = x + 8.0f;
        const float size = std::min(pitch + 3.0f, 24.0f);
        for (ZeroTexGroup *pPicture : row.pictures) {
            Picture(pPicture, at + size * 0.5f, y, size, size);
            at += size + 2.0f;
        }
        for (const int key : row.keys) {
            const float width = GetKeyWidth(key, size);
            DrawKey(key, at + width * 0.5f, y, size, WHITE);
            at += width + 2.0f;
        }
        if (row.keys.empty() && row.pictures.empty())
            Text(u"-", at, y, 20.0f, Side::LEFT, WARNING);
    }
}

// The buttons on the touch screen in the situation, and what a finger beside them does
void DrawTouch() {
    const auto &situation = SITUATIONS[g_Situation];
    mission_touch::Context context;
    context.screen = mission_touch::Screen::HUD;
    context.mode = situation.touch;
    context.width = 1600;
    context.height = 900;
    mission_touch::Controls controls;
    controls.Update(context, {}, 0.0f);
    struct Row {
        std::u16string label;
        ZeroTexGroup *pPicture;
    };
    std::vector<Row> rows;
    if (situation.situation != bindings::RADIAL)
        for (const mission_touch::Button &button : controls.GetButtons()) {
            if (!button.shown)
                continue;
            std::u16string label;
            if (button.kind == mission_touch::Button::MOVE)
                label = Get("ui.port.command.move_cursor");
            for (const Button &pad : GetButtons())
                if (button.bit && fsw::prompts::promptOf(button.bit) == pad.button)
                    label = pad.label;
            if (!label.empty() && std::none_of(rows.begin(), rows.end(), [&](const Row &row) { return row.label == label; }))
                rows.push_back({label, prompts::GetTouchPicture(button.icon, true)});
        }
    if (situation.situation == bindings::TEAM || situation.situation == bindings::VEHICLE)
        rows.push_back({Get("ui.port.command.camera"), mission_touch::GetFinger()});
    else
        rows.push_back({Get((std::string("ui.port.command.") + situation.stick).c_str()), mission_touch::GetFinger()});
    const size_t half = std::max<size_t>((rows.size() + 1) / 2, 5);
    const float pitch = std::min(40.0f, 236.0f / static_cast<float>(half));
    for (size_t i = 0; i < rows.size(); i++) {
        const float x = i < half ? 64.0f : 340.0f, y = 128.0f + (static_cast<float>(i % half) + 0.5f) * pitch;
        Picture(rows[i].pPicture, x, y, 28.0f, 28.0f, HEADING);
        Text(rows[i].label, x + 22.0f, y, 210.0f, Side::LEFT, WHITE);
    }
}

// "< TEAM >"
constexpr float SELECT_Y = 104.0f, SELECT_WIDTH = 130.0f;

void RenderLayout(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    Fill(32.0f, 90.0f, 576.0f, 280.0f, SHADE);
    Text(Get((std::string("ui.port.situation.") + SITUATIONS[g_Situation].name).c_str()), 320.0f, SELECT_Y, SELECT_WIDTH * 2.0f - 30.0f, Side::CENTRE, HEADING);
    const bool bKeyboard = prompts::IsKeyboard();
    for (const float side : {-1.0f, 1.0f})
        for (float i = 0.0f; i < 7.0f; i += 1.0f)  // an arrow
            Fill(320.0f + side * (SELECT_WIDTH + 7.0f - i) - 0.5f, SELECT_Y - i, 1.0f, i * 2.0f + 1.0f, WHITE);
    if (prompts::IsTouch())
        DrawTouch();
    else if (bKeyboard)
        DrawKeyboard();
    else
        DrawController();
}

void UpdateLayout(unsigned int, CUIControl *, bool, unsigned int) {
    CUIInputSystem &input = CUIInputSystem::Get();
    int step = GetStep(CUIInputSystem::eLeft, CUIInputSystem::eRight);
    if (Query(CUIInputSystem::eMouseClick) && std::abs(static_cast<float>(input._mousepos.y) - SELECT_Y) < 14.0f)
        step = input._mousepos.x < 320 ? -1 : 1;
    const int count = static_cast<int>(std::size(SITUATIONS));
    g_Situation = (g_Situation + step + count) % count;
}

// ---- Other keys and buttons

enum : int { HEADING_ROW = -1, SETTING = 1000, CAMERA_SPEED = SETTING, INVERT_Y, RESET };

struct Row {
    const char *label;  // of a heading or setting
    int id;             // a command, a button's place in ButtonMap, or one of those above
};

constexpr Row KEY_ROWS[] = {
    {"ui.port.bind.mouse", HEADING_ROW}, {"ui.port.controls.lookspeed", CAMERA_SPEED}, {"ui.port.controls.inverttilt", INVERT_Y},
    {"ui.port.situation.team", HEADING_ROW}, {nullptr, bindings::FIRE_MENU}, {nullptr, bindings::MOVE_CURSOR},
    {nullptr, bindings::COVER_MENU}, {nullptr, bindings::RELOAD_MENU}, {nullptr, bindings::SWITCH_TEAMS},
    {nullptr, bindings::SOLDIER_UP}, {nullptr, bindings::SOLDIER_DOWN}, {nullptr, bindings::SOLDIER_LEFT},
    {nullptr, bindings::SOLDIER_RIGHT}, {nullptr, bindings::TEAM1}, {nullptr, bindings::TEAM2},
    {"ui.port.bind.cursors", HEADING_ROW}, {nullptr, bindings::CONFIRM}, {nullptr, bindings::CANCEL}, {nullptr, bindings::LEAVE},
    {nullptr, bindings::ORDER_TYPE}, {nullptr, bindings::HOT_MOVE}, {nullptr, bindings::GRENADE_AXIS},
    {"ui.port.bind.weapons", HEADING_ROW}, {nullptr, bindings::AIM}, {nullptr, bindings::FRAG}, {nullptr, bindings::SMOKE},
    {"ui.port.bind.orders", HEADING_ROW}, {nullptr, bindings::INTERACT}, {nullptr, bindings::TAKE_COVER},
    {nullptr, bindings::SET_FALLBACK}, {nullptr, bindings::FALLBACK},
    {"ui.port.situation.vehicle", HEADING_ROW}, {nullptr, bindings::STOP_VEHICLE},
    {"ui.port.bind.view", HEADING_ROW}, {nullptr, bindings::ZOOM}, {nullptr, bindings::REPORTS}, {nullptr, bindings::PAUSE},
    {"ui.port.bind.reset", RESET},
};

// ButtonMap: Cross Circle Square Triangle L1 R1 L2 R2 L3 R3 Start Select
constexpr Row BUTTON_ROWS[] = {
    {"ui.port.command.confirm", 0}, {"ui.port.command.cancel", 1}, {"ui.port.command.fire_menu", 2},
    {"ui.port.command.switch_teams", 3}, {"ui.port.command.team1", 5}, {"ui.port.command.team2", 4}, {"ui.port.command.zoom", 6},
    {"ui.port.command.precision_aim", 7}, {"ui.port.command.order_type", 8}, {"ui.port.command.rightstick", 9},
    {"ui.port.command.pause", 10}, {"ui.port.command.reports", 11}, {"ui.port.bind.reset", RESET},
};

constexpr float LABEL_X = 62.0f, CELL_X = 306.0f, CELL_WIDTH = 132.0f, GAP = 6.0f, ROWS_Y = 96.0f, PITCH = 20.0f, ICON = 21.0f;
constexpr int VISIBLE = 12;
constexpr unsigned int LONGEST_WAIT = 10000;

struct Page {
    const Row *pRows;
    int count;
    int columns;  // cells of a command
    int row, column = 0, first = 0;
    std::u16string line, more;
    bool bWarning = false;
    std::vector<int> warned;  // the commands a message is about
};
Page g_Keys{KEY_ROWS, static_cast<int>(std::size(KEY_ROWS)), bindings::SLOTS, 1};
Page g_Buttons{BUTTON_ROWS, static_cast<int>(std::size(BUTTON_ROWS)), 1, 0};

Page *g_pWaiting;
unsigned int g_Waited;
KbmState g_Before;            // held when the wait began
uint16_t g_ButtonsBefore;
uint16_t g_Held[local_players::kMax];

bool IsKeys(const Page &page) {
    return &page == &g_Keys;
}

bool IsBound(const Page &page, int row) {
    return page.pRows[row].id >= 0 && page.pRows[row].id < SETTING;
}

std::u16string GetRowLabel(const Row &row) {
    return row.label ? Get(row.label) : GetLabel(row.id);
}

// In a text: the key's picture
std::u16string InText(wchar code) {
    return {u'{', static_cast<char16_t>(code), u'}'};
}

std::u16string KeyInText(int key) {
    return InText(prompts::GetCode("=" + fsw::keys::keyName(key)));
}

std::u16string ButtonInText(uint16_t bit) {
    const auto button = fsw::prompts::promptOf(bit);
    return button ? InText(prompts::GetButtonCode(*button)) : std::u16string();
}

void Say(Page &page, std::u16string line = {}, std::u16string more = {}, std::vector<int> warned = {}) {
    page.line = std::move(line);
    page.more = std::move(more);
    page.bWarning = !warned.empty();
    page.warned = std::move(warned);
}

void Show(Page &page) {
    // A group's first entry brings its heading along
    const int top = page.row > 0 && page.pRows[page.row - 1].id == HEADING_ROW ? page.row - 1 : page.row;
    page.first = std::clamp(std::clamp(page.first, page.row - VISIBLE + 1, top), 0, std::max(page.count - VISIBLE, 0));
}

void Select(Page &page, int row, int column) {
    if (row == page.row && column == page.column)
        return;
    page.row = row;
    page.column = column;
    Say(page);
    Show(page);
}

void Move(Page &page, int step) {
    int row = page.row;
    do
        row = (row + step + page.count) % page.count;
    while (page.pRows[row].id == HEADING_ROW);
    Select(page, row, page.column);
}

void Change(int setting, int step) {
    mission_mouse::Settings &mouse = mission_mouse::g_Settings;
    if (setting == CAMERA_SPEED)
        mouse.camera = std::clamp(mouse.camera + step * 8, 0, 254);
    else if (setting == INVERT_Y)
        mouse.invertY = (mouse.invertY + 1 + step + 3) % 3 - 1;
}

std::u16string GetValue(int setting) {
    const mission_mouse::Settings &mouse = mission_mouse::g_Settings;
    if (setting == CAMERA_SPEED) {
        const std::string number = std::to_string((mouse.camera * 100 + 96) / 192) + " %";
        return std::u16string(number.begin(), number.end());
    }
    return Get(mouse.invertY < 0 ? "ui.port.bind.ascontroller" : mouse.invertY ? "ui.port.bind.yes" : "ui.port.bind.no");
}

void Reset(Page &page) {
    if (IsKeys(page)) {
        bindings::Get() = bindings::Bindings::Defaults();
        mission_mouse::g_Settings = {};
    } else {
        prompts::GetButtonMap(local_players::Current()) = {};
    }
    Say(page, Get("ui.port.bind.restored"));
}

// Commands that are left without a key say so
std::u16string GetLost(const std::vector<int> &commands) {
    for (const int command : commands)
        if (bindings::GetKey(command) == kNoKey)
            return Get("ui.port.bind.nokey", GetLabel(command));
    return {};
}

void Clear(Page &page) {
    if (!IsKeys(page) || !IsBound(page, page.row))
        return;
    const int command = page.pRows[page.row].id;
    bindings::Get().keys[static_cast<size_t>(command)][static_cast<size_t>(page.column)] = kNoKey;
    const std::u16string lost = GetLost({command});
    Say(page, lost, {}, lost.empty() ? std::vector<int>() : std::vector<int>{command});
}

void Wait(Page &page) {
    g_pWaiting = &page;
    g_Waited = 0;
    g_Before = frame::GetKeys();
    g_ButtonsBefore = frame::GetPad(local_players::Current()).buttons;
    Say(page, Get(IsKeys(page) ? "ui.port.bind.presskey" : "ui.port.bind.pressbutton", GetRowLabel(page.pRows[page.row])));
}

// The key that went down since the wait began
int GetNewKey() {
    const KbmState &now = frame::GetKeys();
    for (int key = 0; key < fsw::keys::kMouseBase; key++) {
        if (now.key(key) && !g_Before.key(key))
            return key;
        if (!now.key(key))
            g_Before.setKey(key, false);
    }
    const uint32_t buttons = now.mouseButtons & ~g_Before.mouseButtons;
    g_Before.mouseButtons &= now.mouseButtons;
    for (int button = 1; button < fsw::keys::kWheelUp - fsw::keys::kMouseBase; button++)
        if (buttons >> button & 1)
            return fsw::keys::kMouseBase + button;
    return kNoKey;
}

void BindKey(Page &page, int key) {
    const int command = page.pRows[page.row].id;
    const std::vector<int> moved = bindings::Get().Bind(command, page.column, key);
    if (moved.empty())
        return Say(page, GetLabel(command) + u": " + KeyInText(key));
    Say(page, Get("ui.port.bind.taken", KeyInText(key), GetLabel(moved.front())), GetLost(moved), moved);
}

void BindButton(Page &page, uint16_t bit) {
    const int id = page.pRows[page.row].id;
    ButtonMap &map = prompts::GetButtonMap(local_players::Current());
    const int moved = map.bind(id, bit);
    if (moved < 0)
        return Say(page, GetRowLabel(page.pRows[page.row]) + u": " + ButtonInText(bit));
    const Row &other = *std::find_if(std::begin(BUTTON_ROWS), std::end(BUTTON_ROWS), [&](const Row &row) { return row.id == moved; });
    Say(page, Get("ui.port.bind.taken", ButtonInText(bit), GetRowLabel(other)),
            Get("ui.port.bind.now", GetRowLabel(other), ButtonInText(map.source[static_cast<size_t>(moved)])), {moved});
}

void UpdateWait(Page &page, unsigned int dt) {
    const int key = GetNewKey();
    const uint16_t now = frame::GetPad(local_players::Current()).buttons;
    const uint16_t pressed = static_cast<uint16_t>(now & ~g_ButtonsBefore);
    g_ButtonsBefore &= now;
    g_Waited += dt;
    // ESC always leaves; the menus' own way out has to stay
    const bool bPause = IsKeys(page) && page.pRows[page.row].id == bindings::PAUSE;
    if (g_Waited > LONGEST_WAIT || (key == SDL_SCANCODE_ESCAPE && !bPause) || (IsKeys(page) ? pressed != 0 : key != kNoKey)) {
        g_pWaiting = nullptr;
        Say(page);
    } else if (IsKeys(page) && key != kNoKey) {
        g_pWaiting = nullptr;
        BindKey(page, key);
    } else if (!IsKeys(page) && pressed) {
        // The buttons are read after the map: back to the one that was pressed
        const ButtonMap &map = prompts::GetButtonMap(local_players::Current());
        for (size_t i = 0; i < std::size(ButtonMap::kBits); i++)
            if (pressed & ButtonMap::kBits[i]) {
                g_pWaiting = nullptr;
                return BindButton(page, map.source[i]);
            }
    }
}

bool FindCell(const Page &page, float x, float y, int &row, int &column) {
    if (y < ROWS_Y || y >= ROWS_Y + PITCH * VISIBLE || x < LABEL_X || x >= CELL_X + CELL_WIDTH * 2.0f + GAP)
        return false;
    row = page.first + static_cast<int>((y - ROWS_Y) / PITCH);
    if (row >= page.count || page.pRows[row].id == HEADING_ROW)
        return false;
    column = x < CELL_X || !IsBound(page, row) ? page.column : std::clamp(static_cast<int>((x - CELL_X) / (CELL_WIDTH + GAP)), 0, page.columns - 1);
    return true;
}

void Accept(Page &page, int step) {
    const int id = page.pRows[page.row].id;
    if (IsBound(page, page.row))
        Wait(page);
    else if (id == RESET)
        Reset(page);
    else
        Change(id, step);
}

void UpdatePage(Page &page, unsigned int dt, unsigned int times) {
    if (times == 0) {
        g_pWaiting = nullptr;
        Say(page);
    }
    if (g_pWaiting)
        return UpdateWait(page, dt);
    CUIInputSystem &input = CUIInputSystem::Get();
    const bool bClick = Query(CUIInputSystem::eMouseClick), bMoved = Query(CUIInputSystem::eMouseMove);
    const auto x = static_cast<float>(input._mousepos.x), y = static_cast<float>(input._mousepos.y);
    int row, column;
    if ((bClick || bMoved) && FindCell(page, x, y, row, column)) {
        Select(page, row, column);
        if (bClick)
            return Accept(page, x < CELL_X + CELL_WIDTH ? -1 : 1);
    }
    if (const int step = GetStep(CUIInputSystem::eUp, CUIInputSystem::eDown))
        Move(page, step);
    if (const int step = GetStep(CUIInputSystem::eLeft, CUIInputSystem::eRight)) {
        if (IsBound(page, page.row))
            Select(page, page.row, (page.column + step + page.columns) % page.columns);
        else
            Change(page.pRows[page.row].id, step);
    }
    if (Query(CUIInputSystem::eAction) || Query(CUIInputSystem::eStart))
        Accept(page, 1);
    else if (Query(CUIInputSystem::eDelete))
        Clear(page);
}

void RenderPage(const Page &page) {
    Fill(LABEL_X - 10.0f, ROWS_Y - 6.0f, CELL_X + CELL_WIDTH * 2.0f + GAP - LABEL_X + 24.0f, PITCH * VISIBLE + 50.0f, SHADE);
    const ButtonMap &map = prompts::GetButtonMap(local_players::Current());
    for (int i = 0; i < VISIBLE && page.first + i < page.count; i++) {
        const int index = page.first + i;
        const Row &row = page.pRows[index];
        const float top = ROWS_Y + static_cast<float>(i) * PITCH, middle = top + PITCH * 0.5f;
        const std::u16string label = GetRowLabel(row);
        if (row.id == HEADING_ROW) {
            Text(label, LABEL_X, middle, 230.0f, Side::LEFT, HEADING);
            const float after = LABEL_X + std::min(GetTextWidth(label), 230.0f) + 8.0f;
            Fill(after, middle, CELL_X + CELL_WIDTH * 2.0f + GAP - after, 1.0f, 0x60d8c890);
            continue;
        }
        const bool bChosen = index == page.row;
        const bool bWarned = std::find(page.warned.begin(), page.warned.end(), row.id) != page.warned.end();
        const uint32_t ink = bWarned ? WARNING : bChosen ? WHITE : 0xc8ffffff;
        if (bChosen)
            Fill(LABEL_X - 4.0f, top + 1.0f, CELL_X - LABEL_X, PITCH - 2.0f, 0x30ffffff);
        Text(label, LABEL_X + 6.0f, middle, CELL_X - LABEL_X - 14.0f, Side::LEFT, ink);
        if (row.id == RESET)
            continue;
        if (!IsBound(page, index)) {
            const float width = CELL_WIDTH * 2.0f + GAP;
            Fill(CELL_X, top + 1.0f, width, PITCH - 2.0f, bChosen ? 0x50ffffff : CELL);
            Text(GetValue(row.id), CELL_X + width * 0.5f, middle, width - 30.0f, Side::CENTRE, ink);
            for (const float side : {-1.0f, 1.0f})
                for (float n = 0.0f; n < 5.0f; n += 1.0f)
                    Fill(CELL_X + width * 0.5f + side * (width * 0.5f - 6.0f - n) - 0.5f, middle - n, 1.0f, n * 2.0f + 1.0f, ink);
            continue;
        }
        for (int column = 0; column < page.columns; column++) {
            const float x = CELL_X + static_cast<float>(column) * (CELL_WIDTH + GAP), centre = x + CELL_WIDTH * 0.5f;
            const bool bCell = bChosen && column == page.column;
            Fill(x, top + 1.0f, CELL_WIDTH, PITCH - 2.0f, bCell ? 0xff302c26 : CELL);
            if (bCell)
                Frame(x, top + 1.0f, CELL_WIDTH, PITCH - 2.0f, WHITE);
            if (bCell && g_pWaiting) {
                Text(u"...", centre, middle, CELL_WIDTH, Side::CENTRE, g_Waited / 400 % 2 ? HEADING : WHITE);
            } else if (!IsKeys(page)) {
                if (const auto button = fsw::prompts::promptOf(map.source[static_cast<size_t>(row.id)]))
                    Picture(prompts::GetPadPicture(*button).texture, centre, middle, ICON, ICON);
            } else if (const int key = bindings::Get().keys[static_cast<size_t>(row.id)][static_cast<size_t>(column)]; key != kNoKey) {
                // A file written by hand can have a key twice
                if (!bindings::Get().GetConflicts(row.id, key).empty())
                    Frame(x, top + 1.0f, CELL_WIDTH, PITCH - 2.0f, WARNING);
                DrawKey(key, centre, middle, ICON, bCell ? WHITE : 0xffe4e0d4);
            }
        }
    }
    if (page.count > VISIBLE) {
        const float x = CELL_X + CELL_WIDTH * 2.0f + GAP + 5.0f, height = PITCH * VISIBLE;
        Fill(x, ROWS_Y, 3.0f, height, 0x40ffffff);
        Fill(x, ROWS_Y + height * static_cast<float>(page.first) / static_cast<float>(page.count), 3.0f,
                height * static_cast<float>(VISIBLE) / static_cast<float>(page.count), WHITE);
    }
    const float below = ROWS_Y + PITCH * VISIBLE;
    Text(page.line, 320.0f, below + 13.0f, 500.0f, Side::CENTRE, page.bWarning ? WARNING : WHITE);
    Text(page.more, 320.0f, below + 31.0f, 500.0f, Side::CENTRE, page.bWarning ? WARNING : WHITE);
}

void UpdateKeys(unsigned int dt, CUIControl *, bool, unsigned int times) {
    UpdatePage(g_Keys, dt, times);
}
void UpdateButtons(unsigned int dt, CUIControl *, bool, unsigned int times) {
    UpdatePage(g_Buttons, dt, times);
}
void RenderKeys(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    RenderPage(g_Keys);
}
void RenderButtons(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    RenderPage(g_Buttons);
}

// ---- CONTROLLER OPTIONS

using port_menus::MakeCheckBox;
using port_menus::MakeEntry;
using port_menus::MakeSelector;

CUIControllerSettings &GetSettings() {
    return CUIControllerSettings::Get();
}

bool Chosen(bool bSelected) {
    return bSelected && (Query(CUIInputSystem::eAction) || Query(CUIInputSystem::eStart));
}

int ChosenStep(bool bSelected) {
    return bSelected ? GetStep(CUIInputSystem::eLeft, CUIInputSystem::eRight) : 0;
}

const wchar *Percent(int value) {
    static std::u16string text;
    const std::string number = std::to_string(value) + " %";
    text.assign(number.begin(), number.end());
    return text.c_str();
}

bool IsRumbling(unsigned int, CUIControl *) {
    return GetSettings().GetRumble();
}
void UpdateRumble(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (Chosen(bSelected))
        GetSettings().SetRumble(!GetSettings().GetRumble());
}
const wchar *TeamsText(CRC) {
    return LocationGetString(GetSettings().GetToggleAB() ? "ui.general.options.controlleroptions.toggleab"
                                                         : "ui.general.options.controlleroptions.selectcentered");
}
void UpdateTeams(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (ChosenStep(bSelected))
        GetSettings().SetToggleAB(!GetSettings().GetToggleAB());
}
bool IsTiltInverted(unsigned int, CUIControl *) {
    return GetSettings().GetInvertCameraVertical();
}
void UpdateTilt(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (Chosen(bSelected))
        GetSettings().SetInvertCameraVertical(!GetSettings().GetInvertCameraVertical());
}
bool IsPanInverted(unsigned int, CUIControl *) {
    return GetSettings().GetInvertCameraHorizontal();
}
void UpdatePan(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (Chosen(bSelected))
        GetSettings().SetInvertCameraHorizonatal(!GetSettings().GetInvertCameraHorizontal());
}
const wchar *SpeedText(CRC) {
    return Percent(GetSettings()._lookSpeed);
}
void UpdateSpeed(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    int &speed = GetSettings()._lookSpeed;
    speed = std::clamp(speed + ChosenStep(bSelected) * 25, 25, 300);
}
const wchar *DeadZoneText(CRC) {
    return Percent(GetSettings()._deadZone);
}
void UpdateDeadZone(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    int &zone = GetSettings()._deadZone;
    zone = std::clamp(zone + ChosenStep(bSelected) * 5, 10, 75);
}
bool HasTouchHints(unsigned int, CUIControl *) {
    return mission_touch::g_bHints;
}
void UpdateTouchHints(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    if (Chosen(bSelected))
        mission_touch::g_bHints = !mission_touch::g_bHints;
}
constexpr const char *STYLES[] = {"auto", "xbox", "playstation", "nintendo", "steamdeck"};
const wchar *StyleText(CRC) {
    static std::u16string text;
    text = Get(("ui.port.style." + prompts::GetStyle()).c_str());
    return text.c_str();
}
void UpdateStyle(unsigned int, CUIControl *, bool bSelected, unsigned int) {
    const int step = ChosenStep(bSelected), count = static_cast<int>(std::size(STYLES));
    if (!step)
        return;
    const auto at = std::find(std::begin(STYLES), std::end(STYLES), prompts::GetStyle());
    const int index = at == std::end(STYLES) ? 0 : static_cast<int>(at - std::begin(STYLES));
    prompts::SetStyle(STYLES[(index + step + count) % count]);
}

void RenderPanel(CUIControl *, ZeroMatrix &, ZeroCamera *, float) {
    Fill(32.0f, 90.0f, 576.0f, 264.0f, SHADE);
}

void AddOptions() {
    CUIMenu *const pMenu = port_menus::MakePage(CRC("ControllerOptionsPortUI"), CRC("ui.general.options.controlleroptions.heading"), false);
    if (!pMenu)
        return;
    auto *const pPanel = new CUIControl;
    pPanel->SetVisibleFlag(1);
    pPanel->SetRenderCallback(RenderPanel);
    pMenu->GetChild(0)->AddChild(pPanel);
    CUIMenuItemList *const pList = pMenu->GetMenuItemList();
    const bool bTouch = fsw::touch::enabled();
    pList->SetChildOffset(bTouch ? 23.0f : 25.0f);
    port_menus::Place(pList, 353.0f, 105.0f);
    // The first three lead to pages: CStateUpdateXbox::ControllerOptionsUpdate
    pList->AddChild(MakeEntry(CRC("CONTROLLERSETUP"), CRC("ui.port.controls.layout")));
    pList->AddChild(MakeEntry(CRC("KEYMAPPING"), CRC("ui.port.controls.keys")));
    pList->AddChild(MakeEntry(CRC("BUTTONMAPPING"), CRC("ui.port.controls.buttons")));
    pList->AddChild(MakeCheckBox(CRC("Vibration"), CRC("ui.general.options.controlleroptions.vibrate"), IsRumbling, UpdateRumble));
    pList->AddChild(MakeSelector(CRC("Teams"), CRC("ui.general.options.controlleroptions.cts"), TeamsText, UpdateTeams));
    pList->AddChild(MakeCheckBox(CRC("InvertTilt"), CRC("ui.port.controls.inverttilt"), IsTiltInverted, UpdateTilt));
    pList->AddChild(MakeCheckBox(CRC("InvertPan"), CRC("ui.port.controls.invertpan"), IsPanInverted, UpdatePan));
    pList->AddChild(MakeSelector(CRC("LookSpeed"), CRC("ui.port.controls.lookspeed"), SpeedText, UpdateSpeed));
    pList->AddChild(MakeSelector(CRC("DeadZone"), CRC("ui.port.controls.deadzone"), DeadZoneText, UpdateDeadZone));
    pList->AddChild(MakeSelector(CRC("Style"), CRC("ui.port.controls.style"), StyleText, UpdateStyle));
    if (bTouch)
        pList->AddChild(MakeCheckBox(CRC("TouchHints"), CRC("ui.port.controls.touchhints"), HasTouchHints, UpdateTouchHints));
    pList->SetSelectedItem(0);
    FindMenu(CRC("ControllerOptionsUI"))->SetNameCRC(CRC("ControllerOptionsXboxUI"));
    pMenu->SetNameCRC(CRC("ControllerOptionsUI"));
    CUIMenuManager::Get().AddMenu(pMenu);
}

void AddDrawnPage(const char *name, const char *heading, void (*pUpdate)(unsigned int, CUIControl *, bool, unsigned int),
        void (*pRender)(CUIControl *, ZeroMatrix &, ZeroCamera *, float)) {
    CUIMenu *const pMenu = port_menus::MakePage(CRC(name), CRC(heading), false);
    if (!pMenu)
        return;
    port_menus::Drop(pMenu, pMenu->GetMenuItemList());
    auto *const pPage = new CUIControl;
    pPage->SetNameCRC(CRC("page"));
    pPage->SetVisibleFlag(1);
    pPage->SetUpdateCallback(pUpdate);
    pPage->SetRenderCallback(pRender);
    pMenu->AddChild(pPage);
    CUIMenuManager::Get().AddMenu(pMenu);
}

}  // namespace

void AddMenus() {
    CUIMenu *const pLayout = FindMenu(CRC("ControllerSetUpUI"));
    if (!pLayout || !FindMenu(CRC("ControllerOptionsUI")) || FindMenu(CRC("KeyMappingUI")))
        return;
    pLayout->SetNameCRC(CRC("ControllerSetUpXboxUI"));
    AddDrawnPage("ControllerSetUpUI", "ui.port.controls.layout", UpdateLayout, RenderLayout);
    AddDrawnPage("KeyMappingUI", "ui.port.controls.keys", UpdateKeys, RenderKeys);
    AddDrawnPage("ButtonMappingUI", "ui.port.controls.buttons", UpdateButtons, RenderButtons);
    AddOptions();
}

void RestoreDefaults() {
    prompts::SetStyle("auto");
    mission_touch::g_bHints = true;
}

bool IsWaiting() {
    return g_pWaiting != nullptr;
}

void Filter(int player, PadState &pad) {
    uint16_t &held = g_Held[player];
    held = static_cast<uint16_t>(g_pWaiting ? pad.buttons : held & pad.buttons);
    if (!held)
        return;
    pad.buttons = static_cast<uint16_t>(pad.buttons & ~held);
    SetPressuresFromButtons(pad);
}

}  // namespace fswth::controls_menu
