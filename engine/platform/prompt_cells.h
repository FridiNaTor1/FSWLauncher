#pragma once
// Where a button's or key's picture lies in the prompt atlases (prompt_atlas.h), and which picture a mapped controller
// shows. Shared by both games.
#include <optional>
#include <string_view>

#include "platform/controller_family.h"
#include "platform/input_frame.h"

namespace fsw::prompts {

inline constexpr int kGlyph = 112;  // a picture's sides in every atlas

struct Place {
    input::ControllerFamily atlas;
    int x, y;
};

// Kenney's atlases: 7 cells of 144 x 144 in a row from (16, 16), the picture at the cell's top left. The keyboard's
// cells are key_names.h atlasCell, the controllers' PadPrompt.
constexpr Place cellPlace(input::ControllerFamily family, int cell) {
    return {family, 16 + 144 * (cell % 7), 16 + 144 * (cell / 7)};
}

// The Vita atlas (prompts_vita.png): 128-pixel cells, 4 a row, the picture at (8, 8): 0 L, 1 R, 2 Select, 3 Start,
// 4 the rear touchpad.
inline constexpr int kVitaRear = 4;
constexpr Place vitaPlace(int cell) {
    return {input::ControllerFamily::Vita, 8 + 128 * (cell % 4), 8 + 128 * (cell / 4)};
}

// A controller's button. The Vita has its face buttons, D-pad and sticks from the PlayStation atlas (the same ones);
// nothing for those it does not have (LT, RT and the sticks' clicks: the game's own touch places).
constexpr std::optional<Place> padPlace(input::ControllerFamily family, input::PadPrompt button) {
    using input::PadPrompt;
    if (family != input::ControllerFamily::Vita) return cellPlace(family, int(button));
    switch (button) {
    case PadPrompt::LB: return vitaPlace(0);
    case PadPrompt::RB: return vitaPlace(1);
    case PadPrompt::Back: return vitaPlace(2);
    case PadPrompt::Start: return vitaPlace(3);
    case PadPrompt::LT: case PadPrompt::RT: case PadPrompt::LSPress: case PadPrompt::RSPress: return std::nullopt;
    default: return cellPlace(input::ControllerFamily::PlayStation, int(button));
    }
}

struct ButtonPrompt {
    input::PadPrompt prompt;
    uint16_t bit;
};
inline constexpr ButtonPrompt kButtonPrompts[] = {
    {input::PadPrompt::South, input::kCross}, {input::PadPrompt::East, input::kCircle},
    {input::PadPrompt::West, input::kSquare}, {input::PadPrompt::North, input::kTriangle},
    {input::PadPrompt::LB, input::kL1}, {input::PadPrompt::RB, input::kR1}, {input::PadPrompt::LT, input::kL2},
    {input::PadPrompt::RT, input::kR2}, {input::PadPrompt::Back, input::kSelect},
    {input::PadPrompt::Start, input::kStart}, {input::PadPrompt::LSPress, input::kL3},
    {input::PadPrompt::RSPress, input::kR3}};

constexpr std::optional<input::PadPrompt> promptOf(uint16_t bit) {
    for (const ButtonPrompt& p : kButtonPrompts)
        if (p.bit == bit) return p.prompt;
    return std::nullopt;
}

// The button the player presses for `button` on a mapped controller
constexpr input::PadPrompt boundPrompt(const input::ButtonMap& map, input::PadPrompt button) {
    for (const ButtonPrompt& p : kButtonPrompts)
        if (p.prompt == button)
            for (int i = 0; i < input::ButtonMap::kCount; ++i)
                if (input::ButtonMap::kBits[i] == p.bit) return promptOf(map.source[i]).value_or(button);
    return button;
}

// A settings file's prompt style; nothing: the controller in use decides
inline std::optional<input::ControllerFamily> styleFamily(std::string_view style) {
    using Family = input::ControllerFamily;
    if (style == "xbox") return Family::Xbox;
    if (style == "playstation" || style == "ps4" || style == "ps5") return Family::PlayStation;
    if (style == "nintendo") return Family::Nintendo;
    if (style == "steamdeck") return Family::SteamDeck;
    if (style == "steamcontroller") return Family::SteamController;
    if (style == "steamcontroller2026") return Family::SteamController2026;
    if (style == "vita") return Family::Vita;
    return std::nullopt;
}

}  // namespace fsw::prompts
