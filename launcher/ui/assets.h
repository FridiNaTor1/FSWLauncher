#pragma once
// Files embedded into the launcher (cmake/launcher_ui.cmake writes them into generated headers, assets.cpp holds them).
#include <cstddef>
#include <vector>

namespace fsw::ui {
struct Blob {
    const unsigned char* data;
    size_t size;
};
enum class Asset {
    FontBody, FontBodyBold, FontStencil, FontMono,
    LogoFsw, LogoTenHammers, LogoWarriorSpy,
    Icon16, Icon32, Icon48, Icon64, Icon128, Icon256,  // the app icon (tools/brand), for the window
    PromptsXbox, PromptsPlayStation, PromptsNintendo, PromptsSteamDeck, PromptsSteamController, PromptsSteamController2026,
    Notices,  // THIRD_PARTY_NOTICES.md
};
Blob asset(Asset id);

// A GL texture made from an embedded PNG.
struct Texture {
    unsigned id = 0;
    int width = 0, height = 0;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;  // the part that is not transparent (alpha > 16)
};
Texture loadTexture(Asset id);

// The app icon in each embedded size as RGBA pixels (for glfwSetWindowIcon).
struct Pixels {
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};
std::vector<Pixels> windowIcons();
}  // namespace fsw::ui
