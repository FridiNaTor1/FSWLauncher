// See assets.h.
#include "assets.h"

#include <algorithm>

#include <glad/glad.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h>

#include "embedded_font_body.h"
#include "embedded_font_body_bold.h"
#include "embedded_font_mono.h"
#include "embedded_font_stencil.h"
#include "embedded_logo_fsw.h"
#include "embedded_logo_tenhammers.h"
#include "embedded_logo_warriorspy.h"
#include "embedded_icon_16.h"
#include "embedded_icon_32.h"
#include "embedded_icon_48.h"
#include "embedded_icon_64.h"
#include "embedded_icon_128.h"
#include "embedded_icon_256.h"
#include "embedded_notices.h"
#include "embedded_prompts_nintendo.h"
#include "embedded_prompts_playstation.h"
#include "embedded_prompts_steamcontroller.h"
#include "embedded_prompts_steamcontroller2026.h"
#include "embedded_prompts_steamdeck.h"
#include "embedded_prompts_xbox.h"

namespace fsw::ui {
Blob asset(Asset id) {
    switch (id) {
    case Asset::FontBody: return { fsw_font_body, sizeof(fsw_font_body) };
    case Asset::FontBodyBold: return { fsw_font_body_bold, sizeof(fsw_font_body_bold) };
    case Asset::FontStencil: return { fsw_font_stencil, sizeof(fsw_font_stencil) };
    case Asset::FontMono: return { fsw_font_mono, sizeof(fsw_font_mono) };
    case Asset::LogoFsw: return { fsw_logo_fsw, sizeof(fsw_logo_fsw) };
    case Asset::LogoTenHammers: return { fsw_logo_tenhammers, sizeof(fsw_logo_tenhammers) };
    case Asset::LogoWarriorSpy: return { fsw_logo_warriorspy, sizeof(fsw_logo_warriorspy) };
    case Asset::Icon16: return { fsw_icon_16, sizeof(fsw_icon_16) };
    case Asset::Icon32: return { fsw_icon_32, sizeof(fsw_icon_32) };
    case Asset::Icon48: return { fsw_icon_48, sizeof(fsw_icon_48) };
    case Asset::Icon64: return { fsw_icon_64, sizeof(fsw_icon_64) };
    case Asset::Icon128: return { fsw_icon_128, sizeof(fsw_icon_128) };
    case Asset::Icon256: return { fsw_icon_256, sizeof(fsw_icon_256) };
    case Asset::PromptsXbox: return { fsw_prompts_xbox, sizeof(fsw_prompts_xbox) };
    case Asset::PromptsPlayStation: return { fsw_prompts_playstation, sizeof(fsw_prompts_playstation) };
    case Asset::PromptsNintendo: return { fsw_prompts_nintendo, sizeof(fsw_prompts_nintendo) };
    case Asset::PromptsSteamDeck: return { fsw_prompts_steamdeck, sizeof(fsw_prompts_steamdeck) };
    case Asset::PromptsSteamController: return {fsw_prompts_steamcontroller, sizeof fsw_prompts_steamcontroller};
    case Asset::PromptsSteamController2026: return {fsw_prompts_steamcontroller2026, sizeof fsw_prompts_steamcontroller2026};
    case Asset::Notices: return { fsw_notices, sizeof(fsw_notices) };
    }
    return { nullptr, 0 };
}

Texture loadTexture(Asset id) {
    Texture t;
    const Blob b = asset(id);
    int channels = 0;
    unsigned char* rgba = stbi_load_from_memory(b.data, int(b.size), &t.width, &t.height, &channels, 4);
    if (!rgba) return {};
    int x0 = t.width, y0 = t.height, x1 = -1, y1 = -1;
    for (int y = 0; y < t.height; ++y)
        for (int x = 0; x < t.width; ++x)
            if (rgba[(size_t(y) * t.width + x) * 4 + 3] > 16) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    if (x1 >= x0 && y1 >= y0) {
        t.u0 = float(x0) / t.width, t.v0 = float(y0) / t.height;
        t.u1 = float(x1 + 1) / t.width, t.v1 = float(y1 + 1) / t.height;
    }
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t.width, t.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    stbi_image_free(rgba);
    return t;
}

std::vector<Pixels> windowIcons() {
    std::vector<Pixels> out;
    for (Asset id : { Asset::Icon16, Asset::Icon32, Asset::Icon48, Asset::Icon64, Asset::Icon128, Asset::Icon256 }) {
        const Blob b = asset(id);
        Pixels p;
        int channels = 0;
        unsigned char* rgba = stbi_load_from_memory(b.data, int(b.size), &p.width, &p.height, &channels, 4);
        if (!rgba) continue;
        p.rgba.assign(rgba, rgba + size_t(p.width) * p.height * 4);
        stbi_image_free(rgba);
        out.push_back(std::move(p));
    }
    return out;
}
}  // namespace fsw::ui
