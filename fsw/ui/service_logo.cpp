#include "ui/ui_menu.h"
#include "render/draw2d.h"
#include "warriorspy_logo.h"
#include "main/level.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif


namespace ui {
namespace {
struct MenuTexture : XBSurfaceRef {
    MenuTexture(const unsigned char* png, int length) {
        int w, h, channels;
        auto* bytes = stbi_load_from_memory(png, length, &w, &h, &channels, 4);
        if (!bytes) return;
        std::vector<std::vector<uint32_t>> levels(1);
        auto& pixels = levels.front();
        pixels.reserve(size_t(w) * h);
        for (int i = 0; i < w * h * 4; i += 4)
            pixels.push_back(bytes[i] | uint32_t(bytes[i+1]) << 8 | uint32_t(bytes[i+2]) << 16 |
                             uint32_t(bytes[i+3]) << 24);
        stbi_image_free(bytes);
        material.texture = fsw::render::Textures().create(w, h, std::move(levels));
        width = w;
        height = h;
        material.texWidth = w;
        material.texHeight = h;
        material.texAlpha = true;
    }
    ~MenuTexture() {
        if (material.texture) fsw::render::Textures().destroy(material.texture);
    }
};

struct Logo final : CUIControl {
    Logo() : CUIControl(0) {}
    std::shared_ptr<MenuTexture> texture = std::make_shared<MenuTexture>(warriorspy_logo, sizeof warriorspy_logo);
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<Logo>(*this); }
    void Render() override {
        const auto& m = texture->material;
        if (!m.texture || HiddenOrBlinkOff()) return;
        const float scale = std::min(width / m.texWidth, height / m.texHeight);
        const float w = scale * m.texWidth, h = scale * m.texHeight;
        const float x = pos.x + (width - w) / 2, y = pos.y + (height - h) / 2;
        const QuadCorner quad[] = {{x,y,0,0}, {x,y+h,0,1}, {x+w,y+h,1,1}, {x+w,y,1,0}};
        DrawQuad(&m, quad, 0xffffffff);
    }
};
}
std::unique_ptr<CUIControl> ServiceLogo() { return std::make_unique<Logo>(); }
}
