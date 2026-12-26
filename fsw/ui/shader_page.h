#pragma once
// What the game shows before its first picture while this device's driver compiles its shaders (vk_gs.h pipelinesReady):
// a line of text in the player's language and a bar. Only on the first start and after what changes them (an update, another
// driver or graphics card, other anti-aliasing); nothing of the game is loaded yet.
#include <cstdint>

namespace ui {

class ShaderPage {
public:
    ShaderPage(int language, int pictureHeight);  // a TLanguage; the output's lines, for sharp letters
    ~ShaderPage();
    ShaderPage(const ShaderPage&) = delete;
    ShaderPage& operator=(const ShaderPage&) = delete;
    void Draw(float done);  // 0..1: the display's next picture

private:
    uint32_t m_text = 0;              // a texture
    float m_width = 0, m_height = 0;  // its size in the 640 x 448 picture
};

}  // namespace ui
