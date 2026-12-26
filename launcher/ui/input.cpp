// See input.h.
#include "input.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cmath>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "assets.h"
#include "embedded_gamecontrollerdb.h"
#include "platform.h"
#include "platform/steam_gamepad.h"
#include "theme.h"

namespace fsw::ui {
namespace {
GLFWkeyfun g_prevKey = nullptr;
GLFWcursorposfun g_prevCursor = nullptr;
GLFWmousebuttonfun g_prevMouse = nullptr;
GLFWscrollfun g_prevScroll = nullptr;
double g_lastCursorX = -1, g_lastCursorY = -1;

void onKey(GLFWwindow* w, int key, int scancode, int action, int mods) {
    // (a phone's Back is no keyboard)
    if (action != GLFW_RELEASE && !(platform::phone && key == GLFW_KEY_ESCAPE)) Input::instance().noteKeyboard();
    if (g_prevKey) g_prevKey(w, key, scancode, action, mods);
}
void onCursor(GLFWwindow* w, double x, double y) {
    // (some compositors send a motion event when the window appears or a key is pressed: count real moves only)
    if (g_lastCursorX >= 0 && (std::fabs(x - g_lastCursorX) > 2 || std::fabs(y - g_lastCursorY) > 2)) Input::instance().noteMouse();
    g_lastCursorX = x, g_lastCursorY = y;
    if (g_prevCursor) g_prevCursor(w, x, y);
}
void onMouse(GLFWwindow* w, int button, int action, int mods) {
    Input::instance().noteMouse();
    if (g_prevMouse) g_prevMouse(w, button, action, mods);
}
void onScroll(GLFWwindow* w, double x, double y) {
    Input::instance().noteMouse();
    if (g_prevScroll) g_prevScroll(w, x, y);
}

constexpr float kStickPress = 0.5f, kStickRelease = 0.35f, kDeadZone = 0.2f;
constexpr double kRepeatDelay = 0.40, kRepeatRate = 0.08;

Texture g_atlas[static_cast<int>(Family::Vita) + 1];

uint16_t guidId(std::string_view guid, size_t offset) {
    unsigned low = 0, high = 0;
    const auto* start = guid.data() + offset;
    const auto a = std::from_chars(start, start + 2, low, 16);
    const auto b = std::from_chars(start + 2, start + 4, high, 16);
    return a.ptr == start + 2 && b.ptr == start + 4 ? uint16_t(low | high << 8) : 0;
}

Family joystickFamily(int jid, std::string_view name) {
    const auto* raw = glfwGetJoystickGUID(jid);
    const std::string_view guid = raw ? raw : "";
    const bool hasIds = guid.size() == 32 && guid.substr(12, 4) == "0000" && guid.substr(20, 4) == "0000";
    const uint16_t vendor = hasIds ? guidId(guid, 8) : 0;
    const uint16_t product = hasIds ? guidId(guid, 16) : 0;
    const auto* deck = std::getenv("SteamDeck");
    if (const auto* joystick = glfwGetJoystickName(jid)) name = joystick;
#if defined(__linux__) && !defined(__ANDROID__)
    if (input::isSteamVirtual(vendor, product))
        if (auto family = input::readSteamGamepadFamily(name)) return *family;
#endif
    return input::controllerFamily(vendor, product, name, deck && std::string_view(deck) == "1");
}

bool newInput(const GLFWgamepadstate& before, const GLFWgamepadstate& after) {
    for (int button = 0; button <= GLFW_GAMEPAD_BUTTON_LAST; ++button)
        if (after.buttons[button] && !before.buttons[button]) return true;
    for (int axis = 0; axis <= GLFW_GAMEPAD_AXIS_LAST; ++axis) {
        if (after.axes[axis] > kStickPress && before.axes[axis] <= kStickPress) return true;
        if (axis < GLFW_GAMEPAD_AXIS_LEFT_TRIGGER && after.axes[axis] < -kStickPress && before.axes[axis] >= -kStickPress)
            return true;
    }
    return false;
}
}  // namespace

const char* familyLabel(Family family) {
    switch (family) {
    case Family::Keyboard: return "KEYBOARD";
    case Family::Xbox: return "XBOX";
    case Family::PlayStation: return "PLAYSTATION";
    case Family::Nintendo: return "NINTENDO";
    case Family::SteamDeck: return "STEAM DECK";
    case Family::SteamController: return "STEAM CONTROLLER";
    case Family::SteamController2026: return "STEAM CONTROLLER";
    case Family::Vita: return "PS VITA";
    }
    return "GAME";
}

Input& Input::instance() {
    static Input input;
    return input;
}

void Input::attach(GLFWwindow* window) {
    const std::string mappings(reinterpret_cast<const char*>(fsw_gamecontrollerdb), sizeof fsw_gamecontrollerdb);
    glfwUpdateGamepadMappings(mappings.c_str());
    g_prevKey = glfwSetKeyCallback(window, onKey);
    g_prevCursor = glfwSetCursorPosCallback(window, onCursor);
    g_prevMouse = glfwSetMouseButtonCallback(window, onMouse);
    g_prevScroll = glfwSetScrollCallback(window, onScroll);
}

Family Input::family() const {
    if (m_device == Device::Keyboard) return Family::Keyboard;
    switch (m_promptStyle) {
    case 1: return Family::Xbox;
    case 2: return Family::PlayStation;
    case 3: return Family::Nintendo;
    case 4: return Family::SteamDeck;
    default: break;
    }
    return m_padFamily;
}

PadEdges Input::update(int promptStyle) {
    m_promptStyle = promptStyle;
    PadEdges edges;
    ImGuiIO& io = ImGui::GetIO();
    int active = -1, first = -1;
    const int previous = m_jid;
    const auto previousState = previous >= 0 ? m_previous[previous] : GLFWgamepadstate{};
    for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid) {
        GLFWgamepadstate state{};
        if (!glfwGetGamepadState(jid, &state)) {
            m_previous[jid] = {};
            if (m_jid == jid) m_jid = -1;
            continue;
        }
        if (first < 0) first = jid;
        if (newInput(m_previous[jid], state)) active = jid;
        m_previous[jid] = state;
    }
    if (active >= 0) {
        m_jid = active;
        if (!m_forced) m_device = Device::Pad;
    } else if (m_jid < 0) {
        m_jid = first;
    }
    if (m_jid != previous) {
        std::fill(std::begin(m_prevStick), std::end(m_prevStick), false);
        std::fill(std::begin(m_repeatAt), std::end(m_repeatAt), 0.0);
    }
    if (m_jid < 0) {
        if (!m_forced && m_device == Device::Pad) m_device = Device::Keyboard;
        m_padName.clear();
        io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    } else if (!m_forced) {
        const char* name = glfwGetGamepadName(m_jid);
        m_padName = name ? name : "Gamepad";
        if (m_jid != previous || active >= 0) m_padFamily = joystickFamily(m_jid, m_padName);
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    }
    GLFWgamepadstate state = m_jid >= 0 ? m_previous[m_jid] : GLFWgamepadstate{};
    for (int b = 0; b <= GLFW_GAMEPAD_BUTTON_LAST; ++b) {
        if (!state.buttons[b]) m_latched[b] = false;
        else if (m_latched[b]) state.buttons[b] = GLFW_RELEASE;
    }
    const bool nintendo = family() == Family::Nintendo;
    auto down = [&](int b) { return state.buttons[b] == GLFW_PRESS; };
    auto edge = [&](int b) { return down(b) && (m_jid != previous || !previousState.buttons[b]); };
    // confirm / cancel: positional, swapped for Nintendo's layout (A east, B south)
    const int confirm = nintendo ? GLFW_GAMEPAD_BUTTON_B : GLFW_GAMEPAD_BUTTON_A;
    const int cancel = nintendo ? GLFW_GAMEPAD_BUTTON_A : GLFW_GAMEPAD_BUTTON_B;
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, down(confirm));
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, down(cancel));
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, down(GLFW_GAMEPAD_BUTTON_DPAD_UP));
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, down(GLFW_GAMEPAD_BUTTON_DPAD_DOWN));
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, down(GLFW_GAMEPAD_BUTTON_DPAD_LEFT));
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, down(GLFW_GAMEPAD_BUTTON_DPAD_RIGHT));
    // left stick as a D-pad with hysteresis and typematic repeat (ImGui's own stick navigation is analog and slow)
    const double now = glfwGetTime();
    const float lx = state.axes[GLFW_GAMEPAD_AXIS_LEFT_X], ly = state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
    const float dirs[4] = { -ly, ly, -lx, lx };  // up, down, left, right
    const ImGuiKey keys[4] = { ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight };
    const int dpadButtons[4] = { GLFW_GAMEPAD_BUTTON_DPAD_UP, GLFW_GAMEPAD_BUTTON_DPAD_DOWN, GLFW_GAMEPAD_BUTTON_DPAD_LEFT,
                                 GLFW_GAMEPAD_BUTTON_DPAD_RIGHT };
    for (int i = 0; i < 4; ++i) {
        const bool held = m_prevStick[i] ? dirs[i] > kStickRelease : dirs[i] > kStickPress;
        if (held && !m_prevStick[i]) {
            io.AddKeyEvent(keys[i], true);
            m_repeatAt[i] = now + kRepeatDelay;
        } else if (held && now >= m_repeatAt[i]) {
            io.AddKeyEvent(keys[i], false);  // a release and a press: one more step
            io.AddKeyEvent(keys[i], true);
            m_repeatAt[i] = now + kRepeatRate;
        } else if (!held && m_prevStick[i] && !down(dpadButtons[i])) {
            io.AddKeyEvent(keys[i], false);
        }
        m_prevStick[i] = held;
    }
    // right stick scrolls the window under focus
    const float ry = state.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y];
    io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickDown, ry > kDeadZone, ry > kDeadZone ? ry : 0.0f);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickUp, ry < -kDeadZone, ry < -kDeadZone ? -ry : 0.0f);
    if (std::fabs(ry) > kDeadZone) io.AddMouseWheelEvent(0, -ry * 0.25f);

    edges.back = edge(cancel);
    edges.start = edge(GLFW_GAMEPAD_BUTTON_START);
    edges.lb = edge(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER);
    edges.rb = edge(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
    edges.west = edge(GLFW_GAMEPAD_BUTTON_X);
    edges.north = edge(GLFW_GAMEPAD_BUTTON_Y);
    return edges;
}

void Input::resync() {
    for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid) {
        GLFWgamepadstate state{};
        m_previous[jid] = glfwGetGamepadState(jid, &state) ? state : GLFWgamepadstate{};
    }
    m_latched.fill(false);
    for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid)
        for (int b = 0; b <= GLFW_GAMEPAD_BUTTON_LAST; ++b)
            if (m_previous[jid].buttons[b]) m_latched[b] = true;
    // a held stick counts as already pressed (no step until it is released and pushed again)
    if (m_jid >= 0) {
        const auto& st = m_previous[m_jid];
        const float lx = st.axes[GLFW_GAMEPAD_AXIS_LEFT_X], ly = st.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
        const float dirs[4] = { -ly, ly, -lx, lx };
        for (int i = 0; i < 4; ++i) m_prevStick[i] = dirs[i] > kStickRelease, m_repeatAt[i] = 1e300;
    }
    ImGuiIO& io = ImGui::GetIO();
    for (ImGuiKey key : { ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadDpadUp,
                          ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight })
        io.AddKeyEvent(key, false);
}

// ---------------------------------------------------------------- prompts
void loadPromptAtlases() {
    g_atlas[int(Family::Xbox)] = loadTexture(Asset::PromptsXbox);
    g_atlas[int(Family::PlayStation)] = loadTexture(Asset::PromptsPlayStation);
    g_atlas[int(Family::Nintendo)] = loadTexture(Asset::PromptsNintendo);
    g_atlas[int(Family::SteamDeck)] = loadTexture(Asset::PromptsSteamDeck);
    g_atlas[int(Family::SteamController)] = loadTexture(Asset::PromptsSteamController);
    g_atlas[int(Family::SteamController2026)] = loadTexture(Asset::PromptsSteamController2026);
}

namespace {
const char* keyText(int key) {
    switch (key) {
    case GLFW_KEY_ENTER: return "ENTER";
    case GLFW_KEY_ESCAPE: return "ESC";
    case GLFW_KEY_TAB: return "TAB";
    case GLFW_KEY_SPACE: return "SPACE";
    case GLFW_KEY_PAGE_UP: return "PGUP";
    case GLFW_KEY_PAGE_DOWN: return "PGDN";
    case GLFW_KEY_F5: return "F5";
    case GLFW_KEY_DELETE: return "DEL";
    case GLFW_KEY_UP: return "UP";
    case GLFW_KEY_DOWN: return "DOWN";
    default: return "?";
    }
}
// A keycap: mono text in a bracketed box. Returns its width.
float keyCap(ImDrawList* dl, ImVec2 pos, float height, const char* text, bool draw) {
    ImGui::PushFont(fonts().monoSmall);
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float w = std::max(size.x + px(12), height);
    if (draw) {
        const ImVec2 b{ pos.x + w, pos.y + height };
        dl->AddRectFilled(pos, b, u32(color::raised));
        dl->AddRect(pos, b, u32(color::borderStrong));
        dl->AddText({ pos.x + (w - size.x) * 0.5f, pos.y + (height - size.y) * 0.5f }, u32(color::text), text);
    }
    ImGui::PopFont();
    return w;
}
float padIcon(ImDrawList* dl, ImVec2 pos, float size, Family family, Button button, bool draw) {
    const Texture& t = g_atlas[int(family)];
    if (!t.id || button == Button::None) return 0;
    const int cell = int(button);
    const float x = float(16 + 144 * (cell % 7)), y = float(16 + 144 * (cell / 7));
    if (draw)
        dl->AddImage(reinterpret_cast<ImTextureID>(static_cast<intptr_t>(t.id)), pos, { pos.x + size, pos.y + size },
                     { x / float(t.width), y / float(t.height) }, { (x + 112) / float(t.width), (y + 112) / float(t.height) });
    return size;
}
}  // namespace

float drawHints(ImDrawList* dl, float right, float centerY, const std::vector<Hint>& hints) {
    const Input& in = Input::instance();
    if (in.lastDevice() == Device::Mouse) return 0;
    const Family family = in.family();
    const bool keyboard = family == Family::Keyboard;
    const float icon = px(26), gap = px(6), between = px(22);
    float x = right;
    ImGui::PushFont(fonts().monoSmall);
    for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
        if (keyboard ? it->key == 0 : it->button == Button::None) continue;
        const ImVec2 label = ImGui::CalcTextSize(it->label);
        x -= label.x;
        dl->AddText({ x, centerY - label.y * 0.5f }, u32(color::text2), it->label);
        x -= gap;
        // confirm / back follow the family's layout (Nintendo: A east, B south)
        Button b = it->button;
        if (family == Family::Nintendo && (b == Button::South || b == Button::East)) b = b == Button::South ? Button::East : Button::South;
        const float w = keyboard ? keyCap(dl, {}, icon * 0.8f, keyText(it->key), false) : padIcon(dl, {}, icon, family, b, false);
        x -= w;
        if (keyboard) keyCap(dl, { x, centerY - icon * 0.4f }, icon * 0.8f, keyText(it->key), true);
        else padIcon(dl, { x, centerY - icon * 0.5f }, icon, family, b, true);
        x -= between;
    }
    ImGui::PopFont();
    return right - x;
}
}  // namespace fsw::ui
