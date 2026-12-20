#include "platform/debug_overlay.h"

#include "imgui.h"
#include "embedded_AtkinsonHyperlegible_Regular.h"
#include "embedded_BlackOpsOne_Regular.h"
#include "platform/vk_display.h"

namespace fsw::overlay {
namespace {
bool sVisible = false;
bool sPage = false;  // a game page (the options page) uses the layer
bool sInited = false;
ImFont* sMenuFont = nullptr;
ImFont* sMenuTitleFont = nullptr;

ImGuiKey keyOf(SDL_Keycode k) {
    switch (k) {
    case SDLK_TAB: return ImGuiKey_Tab;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_UP: return ImGuiKey_UpArrow;
    case SDLK_DOWN: return ImGuiKey_DownArrow;
    case SDLK_PAGEUP: return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
    case SDLK_HOME: return ImGuiKey_Home;
    case SDLK_END: return ImGuiKey_End;
    case SDLK_BACKSPACE: return ImGuiKey_Backspace;
    case SDLK_RETURN: return ImGuiKey_Enter;
    case SDLK_ESCAPE: return ImGuiKey_Escape;
    default: return ImGuiKey_None;
    }
}
}  // namespace

void init() {
    if (sInited) return;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendRendererName = "fsw_vulkan";
    ImFontConfig cfg;
    cfg.SizePixels = 15.0f;
    io.Fonts->AddFontDefault(&cfg);
    ImFontConfig menuCfg;
    menuCfg.FontDataOwnedByAtlas = false;
    sMenuFont = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(fsw_AtkinsonHyperlegible_Regular),
                                              sizeof fsw_AtkinsonHyperlegible_Regular, 27.0f, &menuCfg);
    sMenuTitleFont = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(fsw_BlackOpsOne_Regular),
                                                   sizeof fsw_BlackOpsOne_Regular, 52.0f, &menuCfg);
    unsigned char* pixels = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    vk::setOverlayFont(pixels, w, h);
    ImGui::StyleColorsDark();
    ImGui::GetStyle().Colors[ImGuiCol_WindowBg].w = 0.85f;
    sInited = true;
}

ImFont* menuFont() { return sMenuFont ? sMenuFont : ImGui::GetFont(); }
ImFont* menuTitleFont() { return sMenuTitleFont ? sMenuTitleFont : menuFont(); }

void shutdown() {
    if (sInited) ImGui::DestroyContext();
    sInited = false;
    sMenuFont = sMenuTitleFont = nullptr;
}

void handleEvent(const SDL_Event& e, float scale) {
    if (!sInited || !(sVisible || sPage)) return;  // (ImGui queues events until the next frame)
    ImGuiIO& io = ImGui::GetIO();
    switch (e.type) {
    case SDL_MOUSEMOTION: io.AddMousePosEvent(float(e.motion.x) * scale, float(e.motion.y) * scale); break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (e.button.button >= 1 && e.button.button <= 3)
            io.AddMouseButtonEvent(e.button.button == 1 ? 0 : e.button.button == 3 ? 1 : 2, e.type == SDL_MOUSEBUTTONDOWN);
        break;
    case SDL_MOUSEWHEEL: io.AddMouseWheelEvent(float(e.wheel.x), float(e.wheel.y)); break;
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if (ImGuiKey k = keyOf(e.key.keysym.sym); k != ImGuiKey_None) io.AddKeyEvent(k, e.type == SDL_KEYDOWN);
        break;
    case SDL_TEXTINPUT: io.AddInputCharactersUTF8(e.text.text); break;
    default: break;
    }
}

bool visible() { return sVisible; }
void setVisible(bool on) { sVisible = on; }
bool pageActive() { return sPage; }
void setPageActive(bool on) { sPage = on; }

ImDrawData* build(float dt, int targetW, int targetH, void (*content)(void*), void* user) {
    if (!sInited || !(sVisible || sPage)) return nullptr;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(targetW), float(targetH));
    io.DisplayFramebufferScale = ImVec2(1, 1);
    io.DeltaTime = dt > 0 ? dt : 1.0f / 50.0f;
    ImGui::NewFrame();
    if (content) content(user);
    ImGui::Render();
    return ImGui::GetDrawData();
}
}  // namespace fsw::overlay
