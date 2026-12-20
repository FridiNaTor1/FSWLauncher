#include "mmi/controller.h"
#include "ui/display_menu.h"
#include "ui/audio_menu.h"
#include "ui/shell.h"
#include "platform/window.h"
#include "options_page.h"

#include <algorithm>
#include <array>
#include <string>

#include "game/kbm_bindings.h"
#include "game/pc_options.h"
#include "imgui.h"
#include "platform/debug_overlay.h"
#include "platform/log.h"
#include "platform/settings_ini.h"

namespace fsw::options_page {
namespace {

namespace kbm = game::kbm;
using Family = input::ControllerFamily;
enum Tab { Graphics, Bindings, Controller, TabCount };

constexpr std::array<const char*, TabCount> kTabs = {"Graphics", "Keyboard & mouse", "Controller"};
constexpr int kVisibleRows = 8;
constexpr int kGraphicsRows = 6;
constexpr std::array<const char*, kGraphicsRows> kGraphicsLabels = {
    "Level fog", "Draw distance", "Shadows", "Character detail", "Bloom", "HUD aspect ratio"};
constexpr std::array<const char*, kGraphicsRows> kGraphicsHelp = {
    "Show distance fog. The fog of war stays active.",
    "Use the original PS2 view distance or the level's longer PC view distance.",
    "Choose distance-based or simplified soldier shadows, or turn them off.",
    "Use distance-based, lower-detail, or highest-detail soldier models.",
    "Show the full-screen glow.",
    "Choose the width of the fixed HUD panels. Markers above soldiers follow the scene."};
constexpr std::array<int, kGraphicsRows> kGraphicsChoices = {2, 2, 3, 3, 2, 4};

std::filesystem::path gFile;
bool gOpen = false;
int gTab = Graphics, gRow = 0, gSlot = 0, gFirstRow = 0;
bool gCapturing = false;
std::string gMessage;
uint16_t gPrevPad = 0;
int gDirection = 0, gRepeatMs = 0;
Family gFamily = Family::PlayStation;
Family gPadFamily = Family::PlayStation;

constexpr int kResetBindings = kbm::kCommandCount + int(std::size(kbm::kMouseOptions));

int rowCount() {
    if (gTab == Controller) return 0;
    return gTab == Graphics ? kGraphicsRows + 1 : kResetBindings + 1;
}

void SelectTab(int tab) {
    gTab = (tab + TabCount) % TabCount;
    gRow = gSlot = gFirstRow = 0;
    gCapturing = false;
    gMessage.clear();
}

void SelectRow(int row) {
    const int count = rowCount();
    if (!count) return;
    gRow = (row + count) % count;
    if (gRow < gFirstRow) gFirstRow = gRow;
    if (gRow >= gFirstRow + kVisibleRows) gFirstRow = gRow - kVisibleRows + 1;
}

int GraphicsValue(int row) {
    const auto& o = game::Options();
    switch (row) {
    case 0: return o.levelFog ? 0 : 1;
    case 1: return int(o.drawDistance);
    case 2: return int(o.shadows);
    case 3: return int(o.characterDetail);
    case 4: return o.bloom ? 0 : 1;
    case 5: return int(o.hudAspect);
    default: return 0;
    }
}

const char* GraphicsValueName(int row) {
    static constexpr const char* kNames[kGraphicsRows][4] = {
        {"On", "Off"}, {"PS2", "PC"}, {"High", "Low", "Off"}, {"High", "Low", "Highest"}, {"On", "Off"},
        {"4:3", "16:9", "16:10", "Match screen"}};
    return kNames[row][GraphicsValue(row)];
}

void StepGraphics(int row, int direction) {
    const int count = kGraphicsChoices[row];
    const int value = (GraphicsValue(row) + direction + count) % count;
    auto& o = game::Options();
    switch (row) {
    case 0: o.levelFog = value == 0; break;
    case 1: o.drawDistance = game::DrawDistance(value); break;
    case 2: o.shadows = game::ShadowDetail(value); break;
    case 3: o.characterDetail = game::CharacterDetail(value); break;
    case 4: o.bloom = value == 0; break;
    case 5: o.hudAspect = game::HudAspect(value); break;
    }
}

void FinishCapture(int key) {
    kbm::Bindings& bindings = kbm::PlayerBindings(0);
    const int moved = bindings.Bind(gRow, gSlot, key);
    const auto& command = kbm::Info(gRow);
    if (key == kbm::kNoKey) gMessage = std::string(command.label) + " binding cleared";
    else if (moved >= 0)
        gMessage = kbm::KeyLabel(key) + " reassigned from " + kbm::Info(moved).label + " to " + command.label;
    else gMessage = std::string(command.label) + " bound to " + kbm::KeyLabel(key);
    gCapturing = false;
}

void Activate() {
    if (gTab == Graphics) {
        if (gRow == kGraphicsRows) {
            game::Options() = game::PcOptions{};
            gMessage = "Graphics defaults restored";
        } else {
            StepGraphics(gRow, 1);
        }
    } else if (gTab == Bindings) {
        if (gRow == kResetBindings) {
            kbm::PlayerBindings(0).Reset();
            gMessage = "Keyboard and mouse defaults restored";
        } else if (gRow >= kbm::kCommandCount) {
            kbm::AdjustMouse(kbm::PlayerBindings(), gRow - kbm::kCommandCount, 1);
        } else {
            gCapturing = true;
            gMessage.clear();
        }
    }
}

void Horizontal(int direction) {
    if (gTab == Graphics && gRow < kGraphicsRows) StepGraphics(gRow, direction);
    if (gTab == Bindings && gRow >= kbm::kCommandCount && gRow < kResetBindings)
        kbm::AdjustMouse(kbm::PlayerBindings(), gRow - kbm::kCommandCount, direction);
    else if (gTab == Bindings) gSlot = (gSlot + direction + kbm::kSlots) % kbm::kSlots;
}

void Back() {
    if (gCapturing) gCapturing = false;
    else Close();
}

constexpr ImU32 kPanel = IM_COL32(24, 27, 20, 252);
constexpr ImU32 kPlate = IM_COL32(34, 39, 29, 255);
constexpr ImU32 kRow = IM_COL32(43, 49, 36, 255);
constexpr ImU32 kFocus = IM_COL32(61, 70, 44, 255);
constexpr ImU32 kRule = IM_COL32(82, 90, 64, 255);
constexpr ImU32 kText = IM_COL32(238, 236, 218, 255);
constexpr ImU32 kMuted = IM_COL32(183, 190, 159, 255);
constexpr ImU32 kAccent = IM_COL32(225, 205, 126, 255);
constexpr ImU32 kWarning = IM_COL32(244, 155, 135, 255);

struct Canvas {
    ImDrawList* draw;
    ImVec2 origin;
    float scale;

    ImVec2 at(float x, float y) const { return {origin.x + x * scale, origin.y + y * scale}; }

    void fill(float x, float y, float w, float h, ImU32 colour) const {
        draw->AddRectFilled(at(x, y), at(x + w, y + h), colour);
    }
    void outline(float x, float y, float w, float h, ImU32 colour) const {
        draw->AddRect(at(x, y), at(x + w, y + h), colour, 0.0f, 0, scale);
    }
    void text(float x, float y, float size, ImU32 colour, const char* label, float width = 0) const {
        ImFont* font = size >= 30.0f ? overlay::menuTitleFont() : overlay::menuFont();
        draw->AddText(font, size * scale, at(x, y), colour, label, nullptr, width * scale);
    }
    bool button(const char* id, float x, float y, float w, float h) const {
        ImGui::SetCursorScreenPos(at(x, y));
        return ImGui::InvisibleButton(id, {w * scale, h * scale});
    }
};

constexpr float kListX = 28, kListY = 156, kListWidth = 550, kRowHeight = 36;
constexpr float kSideX = 600, kSideWidth = 272;

void DrawTabs(const Canvas& c) {
    float x = 28;
    const float widths[] = {108, 200, 128};
    for (int i = 0; i < TabCount; ++i) {
        const float w = widths[i];
        ImGui::PushID(i);
        const bool clicked = c.button("tab", x, 82, w, 37);
        c.fill(x, 82, w, 37, i == gTab || ImGui::IsItemHovered() ? kFocus : kPlate);
        if (i == gTab) c.fill(x, 117, w, 2, kAccent);
        c.text(x + 14, 91, 18, i == gTab ? kAccent : kText, kTabs[i]);
        if (clicked) SelectTab(i);
        ImGui::PopID();
        x += w + 6;
    }
}

void DrawGraphics(const Canvas& c) {
    c.text(kListX + 12, 132, 16, kMuted, "OPTION");
    c.text(kListX + 315, 132, 16, kMuted, "VALUE");
    for (int row = 0; row < rowCount(); ++row) {
        ImGui::PushID(row);
        const float y = kListY + row * kRowHeight;
        const bool clicked = c.button("option", kListX, y, kListWidth, kRowHeight - 3);
        if (clicked) {
            SelectRow(row);
            Activate();
        }
        const bool active = gRow == row || ImGui::IsItemHovered();
        c.fill(kListX, y, kListWidth, kRowHeight - 3, active ? kFocus : kRow);
        if (gRow == row) c.fill(kListX, y, 3, kRowHeight - 3, kAccent);
        c.text(kListX + 12, y + 7, 18, kText, row < kGraphicsRows ? kGraphicsLabels[row] : "Restore defaults");
        if (row < kGraphicsRows) {
            c.text(kListX + 315, y + 7, 18, active ? kAccent : kText, GraphicsValueName(row));
            if (gRow == row) c.text(kListX + kListWidth - 37, y + 7, 18, kAccent, "< >");
        }
        ImGui::PopID();
    }
}

std::string ShortKey(int key) {
    if (key >= kbm::kMouseBase + 1 && key <= kbm::kMouseBase + 8) {
        static constexpr const char* names[] = {"LMB", "MMB", "RMB", "M4", "M5", "M6", "M7", "M8"};
        return names[key - kbm::kMouseBase - 1];
    }
    if (key == kbm::kWheelUp) return "Wheel up";
    if (key == kbm::kWheelDown) return "Wheel down";
    return kbm::KeyLabel(key);
}

void DrawBindings(const Canvas& c) {
    const auto& bindings = kbm::PlayerBindings(0);
    const auto conflicts = bindings.Conflicts();
    const char* headers[] = {"ACTION", "PRIMARY", "SECONDARY", "THIRD"};
    constexpr float keyX = kListX + 230, keyW = 104;
    c.text(kListX + 12, 132, 16, kMuted, headers[0]);
    for (int slot = 0; slot < kbm::kSlots; ++slot)
        c.text(keyX + slot * keyW + 8, 132, 16, kMuted, headers[slot + 1]);
    for (int row = gFirstRow; row < std::min(gFirstRow + kVisibleRows, rowCount()); ++row) {
        ImGui::PushID(row);
        const float y = kListY + (row - gFirstRow) * kRowHeight;
        c.fill(kListX, y, kListWidth, kRowHeight - 3, row == gRow ? kFocus : kRow);
        if (row == gRow) c.fill(kListX, y, 3, kRowHeight - 3, kAccent);
        if (row >= kbm::kCommandCount && row < kResetBindings) {
            const int i = row - kbm::kCommandCount;
            c.text(kListX + 12, y + 7, 18, kText, kbm::kMouseOptions[i]);
            const auto value = kbm::AdjustMouse(kbm::PlayerBindings(), i, 0);
            c.text(keyX + 8, y + 7, 18, kAccent, "<");
            c.text(keyX + keyW, y + 7, 18, kText, value.c_str());
            c.text(keyX + keyW * 2 + 8, y + 7, 18, kAccent, ">");
            if (c.button("mouse", keyX, y, keyW * 3, kRowHeight - 3) && !gCapturing) {
                SelectRow(row);
                Horizontal(ImGui::GetMousePos().x < ImGui::GetItemRectMin().x + ImGui::GetItemRectSize().x / 2 ? -1 : 1);
            }
        } else if (row == kResetBindings) {
            c.text(kListX + 12, y + 7, 18, kText, "Restore defaults");
            if (c.button("reset", kListX, y, kListWidth, kRowHeight - 3) && !gCapturing) {
                SelectRow(row);
                Activate();
            }
        } else {
            c.text(kListX + 12, y + 7, 18, kText, kbm::Info(row).label);
            for (int slot = 0; slot < kbm::kSlots; ++slot) {
                ImGui::PushID(slot);
                const float x = keyX + slot * keyW;
                if (c.button("key", x, y + 3, keyW - 5, 27) && !gCapturing) {
                    SelectRow(row);
                    gSlot = slot;
                    Activate();
                }
                const bool selected = gRow == row && gSlot == slot;
                const bool capturing = selected && gCapturing;
                const int key = bindings.keys[row][slot];
                const bool conflict = std::find(conflicts.begin(), conflicts.end(), key) != conflicts.end();
                const std::string label = capturing ? "Waiting" : ShortKey(key);
                c.fill(x, y + 3, keyW - 5, 27, ImGui::IsItemHovered() ? kFocus : kPanel);
                if (selected) c.outline(x, y + 3, keyW - 5, 27, kAccent);
                c.text(x + 8, y + 8, 16, conflict ? kWarning : capturing ? kAccent : kText, label.c_str());
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
    c.fill(kListX + kListWidth + 5, kListY, 2, kVisibleRows * kRowHeight - 3, kRule);
    const float trackRow = kVisibleRows * kRowHeight / float(rowCount());
    c.fill(kListX + kListWidth + 5, kListY + gFirstRow * trackRow, 2, trackRow * kVisibleRows - 3, kAccent);
}

const char* FaceName(bool south) {
    switch (gPadFamily) {
    case Family::PlayStation: case Family::Vita: return south ? "Cross" : "Circle";
    case Family::Nintendo: return south ? "B" : "A";
    default: return south ? "A" : "B";
    }
}

void DrawController(const Canvas& c) {
    const bool ps = gPadFamily == Family::PlayStation || gPadFamily == Family::Vita;
    const bool nintendo = gPadFamily == Family::Nintendo;
    const bool numberedShoulders = ps || gPadFamily == Family::SteamDeck || gPadFamily == Family::SteamController2026;
    const char* const controls[][2] = {{"Action", FaceName(true)}, {"Cancel", FaceName(false)},
        {"Switch teams", ps ? "Triangle" : nintendo ? "X" : "Y"},
        {"Target cursor", ps ? "Square" : nintendo ? "Y" : "X"},
        {"Select soldier", "D-pad"}, {"Move cursor", "Left stick"}, {"Camera", "Right stick"},
        {"GPS", numberedShoulders ? "R2" : nintendo ? "ZR" : "RT"},
        {"Report", numberedShoulders ? "L2" : nintendo ? "ZL" : "LT"},
        {"Zoom", numberedShoulders ? "L1" : nintendo ? "L" : "LB"}};
    for (int i = 0; i < int(std::size(controls)); ++i) {
        const float x = kListX + (i / 5) * 277, y = kListY + (i % 5) * kRowHeight;
        c.fill(x, y, 268, kRowHeight - 3, kRow);
        c.text(x + 12, y + 7, 18, kText, controls[i][0]);
        c.text(x + 161, y + 7, 17, kAccent, controls[i][1]);
    }
}

void DrawHelp(const Canvas& c) {
    const float y = kListY;
    c.fill(kSideX, y, kSideWidth, 285, kPlate);
    c.fill(kSideX, y, kSideWidth, 2, kRule);
    c.text(kSideX + 17, y + 15, 15, kMuted, "INPUT PROMPTS");
    c.text(kSideX + 17, y + 40, 23, kText, input::controllerFamilyName(gFamily));
    c.fill(kSideX + 17, y + 79, kSideWidth - 34, 1, kRule);
    if (gCapturing) {
        c.text(kSideX + 17, y + 96, 21, kAccent, "Press a new binding");
        c.text(kSideX + 17, y + 133, 18, kText, "Use a key, mouse button or wheel.", kSideWidth - 34);
        c.text(kSideX + 17, y + 199, 16, kMuted, "Delete clears  /  Esc cancels", kSideWidth - 34);
    } else if (gTab == Bindings && gRow >= kbm::kCommandCount && gRow < kResetBindings) {
        c.text(kSideX + 17, y + 96, 21, kAccent, "Mouse controls");
        c.text(kSideX + 17, y + 133, 18, kText, "Left / Right to adjust. Default sensitivity is 192.", kSideWidth - 34);
    } else if (gTab == Bindings) {
        c.text(kSideX + 17, y + 96, 21, kAccent, "Change a binding");
        c.text(kSideX + 17, y + 133, 18, kText, "Select a slot, then press the new key or mouse button.", kSideWidth - 34);
        c.text(kSideX + 17, y + 205, 16, kMuted, "Delete clears the selected slot.", kSideWidth - 34);
    } else if (gTab == Graphics && gRow < kGraphicsRows) {
        c.text(kSideX + 17, y + 96, 21, kAccent, kGraphicsLabels[gRow]);
        c.text(kSideX + 17, y + 133, 18, kText, kGraphicsHelp[gRow], kSideWidth - 34);
    } else if (gTab == Controller) {
        c.text(kSideX + 17, y + 96, 21, kAccent, input::controllerFamilyName(gPadFamily));
        c.text(kSideX + 17, y + 133, 18, kText, "These buttons describe the controller layout in use.", kSideWidth - 34);
    }
}

}  // namespace

void SetSettingsFile(const std::filesystem::path& file) { gFile = file; }
bool IsOpen() { return gOpen; }

void Open(int tab) {
    gOpen = true;
    SelectTab(std::clamp(tab, 0, int(TabCount) - 1));
    gDirection = gRepeatMs = 0;
}

void Close() {
    if (!gOpen) return;
    gOpen = gCapturing = false;
    Save();
}

bool Save() {
    if (gFile.empty()) return false;
    std::string text;
    ini::Document doc = ini::readFile(gFile, text) ? ini::parse(text) : ini::Document{};
    const auto& video = ui::DisplayOptions();
    doc.set("display", "width", std::to_string(video.width));
    doc.set("display", "height", std::to_string(video.height));
    doc.set("display", "window_mode", window::modeName(window::Mode(video.mode)));
    doc.set("display", "fps_limit", std::to_string(video.fps));
    doc.set("display", "vsync", video.vsync ? "1" : "0");
    doc.set("display", "smooth_motion", video.smooth ? "1" : "0");
    doc.set("display", "internal_height", std::to_string(video.internalHeight));
    doc.set("display", "aspect_ratio", std::to_string(video.aspect));
    doc.set("display", "dynamic_resolution", std::to_string(video.dynamic));
    doc.set("display", "target_fps", std::to_string(video.target));
    doc.set("display", "minimum_scale", std::to_string(video.minimum));
    doc.set("display", "render_scale", std::to_string(video.renderScale));
    doc.set("display", "fsr", std::to_string(video.fsr));
    doc.set("display", "brightness", std::to_string(video.brightness));
    doc.set("display", "colours", ui::ToneName(video.tone));
    doc.set("display", "ps2_picture", std::to_string(video.ps2Picture));
    doc.set("display", "sharp_fonts", std::to_string(video.sharpFonts));
    doc.set("display", "anti_aliasing", std::to_string(video.aa));
    doc.set("display", "anisotropy", std::to_string(video.anisotropy));
    doc.set("display", "texture_filter", std::to_string(video.filter));
    const auto& audio = ui::AudioOptions();
    auto saveAudio = [&](const char* name, int value) {
        if (value >= 0) doc.set("audio", name, std::to_string(value));
    };
    saveAudio("sound", audio.sound);
    saveAudio("music", audio.music);
    saveAudio("speech", audio.speech);
    saveAudio("sound_type", audio.soundType);
    saveAudio("subtitles", audio.subtitles);
    saveAudio("quality", audio.quality);
    saveAudio("mute", audio.mute);
    saveAudio("voice", audio.voice);
    doc.set("audio", "voice_key", audio.voiceKey);
    if (*ChosenLanguageCode()) doc.set("game", "language", ChosenLanguageCode());  // the Audio menu's Language
    game::WriteOptions(game::SavedOptions(), doc);
    kbm::WriteBindings(kbm::PlayerBindings(0), doc);
    for (int player = 0; player < 2; ++player) kbm::WriteButtonMap(kbm::PlayerButtonMap(player), doc, player);
    const bool ok = ini::writeFileAtomic(gFile, ini::serialize(doc, "Full Spectrum Warrior settings."));
    log::print("options: %s %s", ok ? "saved" : "cannot write", gFile.string().c_str());
    return ok;
}

bool HandleEvent(const SDL_Event& e) {
    if (!gOpen) return false;
    if (gCapturing) {
        switch (e.type) {
        case SDL_KEYDOWN:
            if (e.key.repeat) return true;
            if (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) Back();
            else if (e.key.keysym.scancode == SDL_SCANCODE_DELETE || e.key.keysym.scancode == SDL_SCANCODE_BACKSPACE)
                FinishCapture(kbm::kNoKey);
            else if (e.key.keysym.scancode != SDL_SCANCODE_UNKNOWN) FinishCapture(int(e.key.keysym.scancode));
            return true;
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button >= 1 && e.button.button <= 8) FinishCapture(kbm::kMouseBase + e.button.button);
            return true;
        case SDL_MOUSEWHEEL:
            if (e.wheel.y) FinishCapture(e.wheel.y > 0 ? kbm::kWheelUp : kbm::kWheelDown);
            return true;
        default: return false;
        }
    }
    if (e.type == SDL_MOUSEWHEEL && gTab == Bindings && e.wheel.y) {
        const int first = std::clamp(gFirstRow - e.wheel.y, 0, rowCount() - kVisibleRows);
        const int row = std::clamp(gRow, first, first + kVisibleRows - 1);
        SelectRow(row);
        gFirstRow = first;
        return true;
    }
    if (e.type != SDL_KEYDOWN) return false;
    switch (e.key.keysym.scancode) {
    case SDL_SCANCODE_ESCAPE: if (!e.key.repeat) Back(); break;
    case SDL_SCANCODE_TAB: if (!e.key.repeat) SelectTab(gTab + ((e.key.keysym.mod & KMOD_SHIFT) ? -1 : 1)); break;
    case SDL_SCANCODE_UP: SelectRow(gRow - 1); break;
    case SDL_SCANCODE_DOWN: SelectRow(gRow + 1); break;
    case SDL_SCANCODE_LEFT: Horizontal(-1); break;
    case SDL_SCANCODE_RIGHT: Horizontal(1); break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: if (!e.key.repeat && !(e.key.keysym.mod & KMOD_ALT)) Activate(); break;
    case SDL_SCANCODE_DELETE:
        if (!e.key.repeat && gTab == Bindings && gRow < kbm::kCommandCount) FinishCapture(kbm::kNoKey);
        break;
    default: return false;
    }
    return true;
}

void PadFrame(const input::PadState& pad, Family family) {
    using namespace input;
    gFamily = family;
    if (family != Family::Keyboard) gPadFamily = family;
    const uint16_t pressed = pad.buttons & ~gPrevPad;
    gPrevPad = pad.buttons;
    if (!gOpen) return;
    if (pressed & kCircle) { Back(); return; }
    if (gCapturing) return;
    if (pressed & kL1) SelectTab(gTab - 1);
    else if (pressed & kR1) SelectTab(gTab + 1);
    if (pressed & kCross) Activate();
    if (pressed & kLeft) Horizontal(-1);
    else if (pressed & kRight) Horizontal(1);
    const int direction = ((pad.buttons & kDown) || pad.ly >= 192) - ((pad.buttons & kUp) || pad.ly <= 64);
    // held: the first repeat after 400 ms, then every 80 ms (at any VBlank rate)
    if (direction != gDirection) {
        gDirection = direction;
        gRepeatMs = 400;
        if (direction) SelectRow(gRow + direction);
    } else if (direction && (gRepeatMs -= int(MMI::VBlankStepMs())) <= 0) {
        SelectRow(gRow + direction);
        gRepeatMs += 80;
    }
}

void Draw(int targetW, int targetH) {
    if (!gOpen || targetW <= 0 || targetH <= 0) return;
    constexpr float width = 900, height = 510;
    const float scale = std::min(float(targetW) * 0.92f / width, float(targetH) * 0.92f / height);
    Canvas c{nullptr, {(targetW - width * scale) / 2, (targetH - height * scale) / 2}, scale};
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({float(targetW), float(targetH)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("##pc-options", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav |
                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    c.draw = ImGui::GetWindowDrawList();
    c.draw->AddRectFilled({0, 0}, {float(targetW), float(targetH)}, IM_COL32(0, 0, 0, 180));
    c.fill(0, 0, width, height, kPanel);
    c.outline(0, 0, width, height, kRule);
    c.fill(0, 0, width, 4, kAccent);
    c.text(28, 22, 38, kText, "PC OPTIONS");
    DrawTabs(c);
    c.fill(28, 124, 844, 1, kRule);
    if (gTab == Graphics) DrawGraphics(c);
    else if (gTab == Bindings) DrawBindings(c);
    else DrawController(c);
    DrawHelp(c);
    c.fill(28, 451, 844, 1, kRule);
    c.text(28, 465, 17, kMuted, gFamily == Family::Keyboard ? "Tab   Switch page" :
             (gFamily == Family::PlayStation || gFamily == Family::SteamDeck || gFamily == Family::SteamController2026) ?
                 "L1 / R1   Switch page" :
             gFamily == Family::Nintendo ? "L / R   Switch page" : "LB / RB   Switch page");
    const std::string confirm = gFamily == Family::Keyboard ? "Enter   Select" : std::string(FaceName(true)) + "   Select";
    if (gTab != Controller) c.text(212, 465, 17, kMuted, confirm.c_str());
    if (!gMessage.empty()) c.text(390, 461, 16, kAccent, gMessage.c_str(), 338);
    const bool clicked = c.button("close", 758, 458, 114, 35);
    c.fill(758, 458, 114, 35, ImGui::IsItemHovered() ? kFocus : kPlate);
    c.outline(758, 458, 114, 35, kRule);
    c.text(772, 467, 16, kText, "Back");
    const char* back = gFamily == Family::Keyboard ? "Esc" : FaceName(false);
    c.text(815, 467, 16, kAccent, back);
    if (clicked) Back();
    ImGui::End();
    ImGui::PopStyleVar();
}

}  // namespace fsw::options_page
