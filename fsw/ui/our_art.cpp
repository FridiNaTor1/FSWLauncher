#include "ui/our_art.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "game/pc_options.h"
#include "ui/map_pictures.h"

#include "bolt/mmifile.h"
#include "import/pc/pak.h"
#include "main/level.h"
#include "platform/iso9660.h"
#include "platform/vita_formats.h"
#include "render/display_list.h"

#include "our_art_browser_lock.h"
#include "our_art_trade_available.h"
#include "our_art_friend_online.h"
#include "our_art_friend_request_received.h"
#include "our_art_friend_request_sent.h"
#include "our_art_game_invite_received.h"
#include "our_art_controller.h"
#include "our_art_pad_xbox.h"
#include "our_art_pad_nintendo.h"
#include "our_art_pad_steamdeck.h"
#include "our_art_pad_steamcontroller.h"
#include "our_art_pad_ps4.h"
#include "our_art_pad_ps5.h"
#include "our_art_pad_steamcontroller2026.h"
#include "our_art_controller_vita.h"
#include "our_art_browser_voice.h"
#include "our_art_browser_voice_off.h"
#include "our_art_edit_cursor.h"
#include "our_art_edit_grid.h"
#include "our_art_option_box.h"
#include "our_art_option_box_focus.h"
#include "our_art_option_button.h"
#include "our_art_option_button_focus.h"
#include "our_art_option_checked.h"
#include "our_art_option_checked_focus.h"
#include "our_art_option_cursor.h"
#include "our_art_option_cursor_focus.h"
#include "our_art_option_selector.h"
#include "our_art_option_selector_focus.h"
#include "our_art_option_track.h"
#include "our_art_option_track_focus.h"
#include "our_art_vita_touch_front.h"
#include "our_art_vita_touch_icons.h"
#include "our_art_vita_touch_rear.h"
#include "our_art_list_window.h"
#include "our_art_list_window_focus.h"
#include "our_art_list_row.h"
#include "our_art_list_row_focus.h"
#include "our_art_list_arrow_up.h"
#include "our_art_list_arrow_down.h"
#include "our_art_panel_frame.h"
#include "our_art_video_border.h"
#include "our_art_edit_box.h"
#include "our_art_password.h"
#include "our_art_password_focus.h"
#include "our_art_busy_box.h"
#include "our_art_hud_back_tl.h"
#include "our_art_hud_back_ar.h"
#include "our_art_hud_back_g.h"
#include "our_art_hud_back_r.h"
#include "our_art_hud_frame_tl.h"
#include "our_art_hud_frame_ar.h"
#include "our_art_hud_frame_g.h"
#include "our_art_hud_frame_r.h"
#include "our_art_main_menu_logo.h"
#include "our_art_touch_icons.h"
#ifdef __vita__
#include "our_art_discord_qr_vita.h"
#else
#include "our_art_discord_qr.h"
#endif
#include "our_art_shell_button.h"
#include "our_art_shell_button_focus.h"
#include "our_art_shell_selector.h"
#include "our_art_shell_selector_focus.h"
#include "our_art_slider.h"
#include "our_art_slider_focus.h"
#include "our_art_slider_cursor.h"
#include "our_art_slider_cursor_focus.h"
#include "our_art_timeline_bar.h"
#include "our_art_timeline_bar_focus.h"
#include "our_art_timeline_cursor.h"
#include "our_art_timeline_cursor_focus.h"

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
struct Entry {
    const char* name;
    const unsigned char* png;
    int size;
};
#define ART(name, symbol) {name, symbol, int(sizeof symbol)}
const Entry kArt[int(OurArt::Count)] = {
    ART("option-button", our_art_option_button), ART("option-button-focus", our_art_option_button_focus),
    ART("option-selector", our_art_option_selector), ART("option-selector-focus", our_art_option_selector_focus),
    ART("option-track", our_art_option_track), ART("option-track-focus", our_art_option_track_focus),
    ART("option-cursor", our_art_option_cursor), ART("option-cursor-focus", our_art_option_cursor_focus),
    ART("option-box", our_art_option_box), ART("option-box-focus", our_art_option_box_focus),
    ART("option-checked", our_art_option_checked), ART("option-checked-focus", our_art_option_checked_focus),
    ART("edit-grid", our_art_edit_grid), ART("edit-cursor", our_art_edit_cursor),
    ART("browser-voice", our_art_browser_voice), ART("browser-voice-off", our_art_browser_voice_off),
    ART("browser-lock", our_art_browser_lock),
    ART("trade-available", our_art_trade_available),
    ART("friend-online", our_art_friend_online),
    ART("friend-request-received", our_art_friend_request_received),
    ART("friend-request-sent", our_art_friend_request_sent),
    ART("game-invite-received", our_art_game_invite_received),
    ART("vita-touch-rear", our_art_vita_touch_rear),
    ART("vita-touch-front", our_art_vita_touch_front),
    ART("vita-touch-icons", our_art_vita_touch_icons),
    ART("controller", our_art_controller), ART("controller-vita", our_art_controller_vita),
    ART("pad-xbox", our_art_pad_xbox),
    ART("pad-nintendo", our_art_pad_nintendo),
    ART("pad-steamdeck", our_art_pad_steamdeck),
    ART("pad-steamcontroller", our_art_pad_steamcontroller),
    ART("pad-ps4", our_art_pad_ps4),
    ART("pad-ps5", our_art_pad_ps5),
    ART("pad-steamcontroller2026", our_art_pad_steamcontroller2026),
    ART("list-window", our_art_list_window), ART("list-window-focus", our_art_list_window_focus),
    ART("list-row", our_art_list_row), ART("list-row-focus", our_art_list_row_focus),
    ART("list-arrow-up", our_art_list_arrow_up), ART("list-arrow-down", our_art_list_arrow_down),
    ART("shell-button", our_art_shell_button),
    ART("shell-button-focus", our_art_shell_button_focus),
    ART("shell-selector", our_art_shell_selector),
    ART("shell-selector-focus", our_art_shell_selector_focus),
    ART("slider", our_art_slider),
    ART("slider-focus", our_art_slider_focus),
    ART("slider-cursor", our_art_slider_cursor),
    ART("slider-cursor-focus", our_art_slider_cursor_focus),
    ART("timeline-bar", our_art_timeline_bar),
    ART("timeline-bar-focus", our_art_timeline_bar_focus),
    ART("timeline-cursor", our_art_timeline_cursor),
    ART("timeline-cursor-focus", our_art_timeline_cursor_focus),
    ART("panel-frame", our_art_panel_frame), ART("video-border", our_art_video_border),
    ART("edit-box", our_art_edit_box), ART("password", our_art_password), ART("password-focus", our_art_password_focus),
    ART("busy-box", our_art_busy_box),
    ART("hud-back-tl", our_art_hud_back_tl),
    ART("hud-back-ar", our_art_hud_back_ar),
    ART("hud-back-g", our_art_hud_back_g),
    ART("hud-back-r", our_art_hud_back_r),
    ART("hud-frame-tl", our_art_hud_frame_tl),
    ART("hud-frame-ar", our_art_hud_frame_ar),
    ART("hud-frame-g", our_art_hud_frame_g),
    ART("hud-frame-r", our_art_hud_frame_r),
    ART("main-menu-logo", our_art_main_menu_logo),
    ART("touch-icons", our_art_touch_icons),
#ifdef __vita__
    {"discord-qr", our_art_discord_qr_vita, int(sizeof our_art_discord_qr_vita)},
#else
    ART("discord-qr", our_art_discord_qr),
#endif
};
#undef ART

// The remade pictures are drawn much larger than they show at 640 x 480: they get the whole mip chain (averaged
// with premultiplied alpha, so transparent edges keep their colour) and trilinear filtering by the screen-space
// UV derivatives. The Vita keeps only the levels of at most kMaxRemadeSize texels a side (its 544-line screen).
#ifdef __vita__
constexpr int kMaxRemadeSize = 512;
#else
constexpr int kMaxRemadeSize = 1 << 16;
#endif

std::vector<uint32_t> HalfLevel(const std::vector<uint32_t>& src, int w, int h, int nw, int nh) {
    std::vector<uint32_t> out(size_t(nw) * size_t(nh));
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) {
            float acc[4] = {0, 0, 0, 0};
            int n = 0;
            for (int dy = 0; dy < 2; ++dy)
                for (int dx = 0; dx < 2; ++dx) {
                    const int sx = std::min(w - 1, 2 * x + dx), sy = std::min(h - 1, 2 * y + dy);
                    const uint32_t p = src[size_t(sy) * size_t(w) + size_t(sx)];
                    const float a = float(p >> 24);
                    acc[0] += float(p & 0xff) * a;
                    acc[1] += float(p >> 8 & 0xff) * a;
                    acc[2] += float(p >> 16 & 0xff) * a;
                    acc[3] += a;
                    ++n;
                }
            uint32_t v = 0;
            if (acc[3] > 0)
                for (int c = 0; c < 3; ++c) v |= uint32_t(std::min(255.f, acc[c] / acc[3] + .5f)) << (8 * c);
            out[size_t(y) * size_t(nw) + size_t(x)] = v | uint32_t(acc[3] / float(n) + .5f) << 24;
        }
    return out;
}

struct Surface : XBSurfaceRef {
    Surface(const unsigned char* png, int length, bool mipmapped = false) {
        int w = 0, h = 0, channels = 0;
        unsigned char* bytes = stbi_load_from_memory(png, length, &w, &h, &channels, 4);
        if (!bytes) return;
        std::vector<std::vector<uint32_t>> levels(1);
        auto& pixels = levels.front();
        pixels.reserve(size_t(w) * size_t(h));
        // PNG alpha 255 -> the menus' opaque 0x80 (the Modulate blend reads 0x80 as 1.0)
        for (size_t i = 0; i < size_t(w) * size_t(h) * 4; i += 4)
            pixels.push_back(bytes[i] | uint32_t(bytes[i + 1]) << 8 | uint32_t(bytes[i + 2]) << 16 |
                             uint32_t((bytes[i + 3] + 1) >> 1) << 24);
        stbi_image_free(bytes);
        if (mipmapped) {
            // the chain down to 1 x 1; the levels above kMaxRemadeSize are dropped once their half exists
            int lw = w, lh = h;
            while (lw > 1 || lh > 1) {
                const int nw = std::max(1, lw / 2), nh = std::max(1, lh / 2);
                levels.push_back(HalfLevel(levels.back(), lw, lh, nw, nh));
                lw = nw, lh = nh;
            }
            while (levels.size() > 1 && std::max(w, h) > kMaxRemadeSize) {
                levels.erase(levels.begin());
                w = std::max(1, w / 2), h = std::max(1, h / 2);
            }
            material.sampler.mipmap = material.sampler.mipLinear = levels.size() > 1;
            material.lod.mipmap = levels.size() > 1;
            material.lod.nearestLevel = false;
            material.lod.gradients = true;
            material.lod.maxLevel = float(levels.size() - 1);
        }
        material.texture = fsw::render::Textures().create(w, h, std::move(levels));
        width = w;
        height = h;
        material.texWidth = w;
        material.texHeight = h;
        material.texAlpha = true;
    }
    ~Surface() {
        if (material.texture) fsw::render::Textures().destroy(material.texture);
    }
};

// The install's own replacement (port/ui/<name>.png, a plain file or a logical file of the packages).
std::vector<unsigned char> InstallCopy(const char* name, const char* extension = ".png", unsigned long long limit = 16u << 20) {
    std::vector<unsigned char> bytes;
    fsw::iso::ImageFile file;
    if (MMI::GetBOLTPath().empty() ||
        !file.open(MMI::GetBOLTPath() / "port" / "ui" / (std::string(name) + extension)) || !file.size() ||
        file.size() > limit)
        return bytes;
    bytes.resize(size_t(file.size()));
    if (!file.read(0, bytes.data(), bytes.size())) bytes.clear();
    return bytes;
}
}  // namespace

const char* OurArtName(OurArt art) {
    return int(art) >= 0 && art < OurArt::Count ? kArt[int(art)].name : "";
}

namespace {
bool gReplaced[int(OurArt::Count)];

Surface* Cached(OurArt art) {
    // The store outlives the cached surfaces (constructed first, destroyed last). Once only: on the Vita every
    // Textures() call on the game thread waits for the recorder (render::acquireStores), and the touch icons look
    // their atlas up every mission frame (5.5 ms per frame in the Chapter 4 gate).
    static const bool storeFirst = (fsw::render::Textures(), true);
    (void)storeFirst;
    static std::unique_ptr<Surface> cache[int(OurArt::Count)];
    auto& s = cache[int(art)];
    if (!s) {
        const Entry& e = kArt[int(art)];
        const auto own = InstallCopy(e.name);
        const bool remade = art >= OurArt::ListWindow;
        if (!own.empty()) s = std::make_unique<Surface>(own.data(), int(own.size()), remade);
        gReplaced[int(art)] = s && s->material.texture;
        if (!gReplaced[int(art)]) s = std::make_unique<Surface>(e.png, e.size, remade);
        s->name = e.name;
    }
    return s.get();
}
}  // namespace

const XBSurfaceRef* OurArtSurface(OurArt art) {
    if (int(art) < 0 || art >= OurArt::Count) return nullptr;
    Surface* s = Cached(art);
    return s->material.texture ? s : nullptr;
}

const XBSurfaceRef* OurArtReplacement(OurArt art) {
    if (int(art) < 0 || art >= OurArt::Count) return nullptr;
    Surface* s = Cached(art);
    return gReplaced[int(art)] ? s : nullptr;
}

namespace {
// The original surfaces each remade picture stands in for, with the original's size (texels) as the logical size
// where an install lacks it. The names are the PS2 / Xbox shell's; PC names are listed where the PC has its own.
struct Remade {
    const char* surface;
    OurArt art;
    int width, height;
    float sliceUV = 0, sliceSize = 0;  // a nine-part frame (XBSurfaceRef::sliceUV)
};
const Remade kRemade[] = {
    {"SHELL_LISTBOX", OurArt::ListWindow, 256, 128},
    {"SHELL_LISTBOX_GLOW", OurArt::ListWindowFocus, 256, 128},
    {"SHELL_LISTBOX_ITEM", OurArt::ListRow, 64, 16},
    {"SHELL_LISTBOX_ITEM_SELECTED", OurArt::ListRowFocus, 64, 16},
    {"SHELL_LIST_UPARROW", OurArt::ListArrowUp, 32, 32},
    {"SHELL_LIST_DOWNARROW", OurArt::ListArrowDown, 32, 32},
    {"SHELL_PC_LISTBOX_ARROW_UP", OurArt::ListArrowUp, 64, 64},
    {"SHELL_PC_LISTBOX_ARROW_DOWN", OurArt::ListArrowDown, 64, 64},
    {"SHELL_Launch_Button", OurArt::ShellButton, 256, 32},
    {"SHELL_Launch_Button_Selected", OurArt::ShellButtonFocus, 256, 32},
    {"SHELL_PC_Launch_Button", OurArt::ShellButton, 256, 32},
    {"SHELL_PC_Launch_Button_Selected", OurArt::ShellButtonFocus, 256, 32},
    {"SHELL_Selector_Button", OurArt::ShellSelector, 256, 32},
    {"SHELL_Selector_Button_Selected", OurArt::ShellSelectorFocus, 256, 32},
    {"SHELL_PC_Selector_Button", OurArt::ShellSelector, 256, 32},
    {"SHELL_PC_Selector_Button_Selected", OurArt::ShellSelectorFocus, 256, 32},
    {"slider_noselect", OurArt::Slider, 256, 32},
    {"slider_select", OurArt::SliderFocus, 256, 32},
    {"SHELL_PC_SLIDER_NOSELECT", OurArt::Slider, 256, 32},
    {"SHELL_PC_SLIDER_SELECT", OurArt::SliderFocus, 256, 32},
    {"slider_cursor_noselect", OurArt::SliderCursor, 8, 32},
    {"slider_cursor_select", OurArt::SliderCursorFocus, 8, 32},
    {"SHELL_PC_SLIDER_CURSOR_NOSELECT", OurArt::SliderCursor, 16, 32},
    {"SHELL_PC_SLIDER_CURSOR_SELECT", OurArt::SliderCursorFocus, 16, 32},
    {"timeline_noselect", OurArt::TimelineBar, 256, 32},
    {"timeline_select", OurArt::TimelineBarFocus, 256, 32},
    {"timeline_cursor_noselect", OurArt::TimelineCursor, 8, 32},
    {"timeline_cursor_select", OurArt::TimelineCursorFocus, 8, 32},
    // frames (ui_remake.py band_frame): the band of 6 / 4 of the original's 256 texels, a quarter of the texture
    {"SHELL_DEPLOY_HIGHLIGHT", OurArt::PanelFrame, 256, 256, .25f, 6.f / 256},
    {"SHELL_VIDEO_BORDER", OurArt::VideoBorder, 256, 256, .25f, 4.f / 256},
    {"SHELL_EDIT_BOX", OurArt::EditBox, 128, 16},
    {"SHELL_Password", OurArt::Password, 32, 32},
    {"SHELL_Password_Select", OurArt::PasswordFocus, 32, 32},
    {"SHELL_popup_animgfx", OurArt::BusyBox, 16, 16},
    // the HUD squad guide's panels and frames (CHUDDPad)
    {"_HUD_DPAD_ICON_TL_BACK", OurArt::HudBackTL, 32, 32},
    {"_HUD_DPAD_ICON_AR_BACK", OurArt::HudBackAR, 32, 32},
    {"_HUD_DPAD_ICON_G_BACK", OurArt::HudBackG, 32, 32},
    {"_HUD_DPAD_ICON_R_BACK", OurArt::HudBackR, 32, 32},
    {"_HUD_DPAD_ICON_TL", OurArt::HudFrameTL, 32, 32},
    {"_HUD_DPAD_ICON_AR", OurArt::HudFrameAR, 32, 32},
    {"_HUD_DPAD_ICON_G", OurArt::HudFrameG, 32, 32},
    {"_HUD_DPAD_ICON_R", OurArt::HudFrameR, 32, 32},
    // the main menu's game logo (owner 2026-12-15): the launcher's high-resolution logo, laid out like the
    // original's (tools/brand/render.py main_menu_logo)
    {"SHELL_MM_Logo", OurArt::MainMenuLogo, 256, 256},
    // the PC's own list and check box pictures: the same as the other installs'
    {"SHELL_PC_LISTBOX", OurArt::ListWindowFocus, 256, 256},
    {"SHELL_PC_LISTBOX_ITEM", OurArt::ListRow, 256, 32},
    {"SHELL_PC_LISTBOX_ITEM_SELECTED", OurArt::ListRowFocus, 256, 32},
    {"SHELL_PC_CheckBox", OurArt::OptionBox, 64, 64},
    {"SHELL_PC_CheckBox_Selected", OurArt::OptionBoxFocus, 64, 64},
    {"SHELL_PC_CheckedBox", OurArt::OptionChecked, 64, 64},
    {"SHELL_PC_CheckedBox_Selected", OurArt::OptionCheckedFocus, 64, 64},
};

// the surface name without its extension, compared without case
bool SameStem(const char* name, const char* stem) {
    size_t i = 0;
    for (; name[i] && stem[i]; ++i)
        if (std::tolower(uint8_t(name[i])) != std::tolower(uint8_t(stem[i]))) return false;
    return !stem[i] && (!name[i] || name[i] == '.');
}
}  // namespace

OurArt RemadeArt(const char* surfaceName) {
    if (!surfaceName) return OurArt::Count;
    for (const Remade& r : kRemade)
        if (SameStem(surfaceName, r.surface)) return r.art;
    return OurArt::Count;
}

const XBSurfaceRef* RemadeSurface(OurArt art, const XBSurfaceRef* original) {
    const XBSurfaceRef* ours = OurArtSurface(art);
    if (!ours) return nullptr;
    int w = 0, h = 0;
    float sliceUV = 0, sliceSize = 0;
    for (const Remade& r : kRemade)
        if (r.art == art) {  // the first (PS2 / Xbox) name's size
            w = r.width, h = r.height, sliceUV = r.sliceUV, sliceSize = r.sliceSize;
            break;
        }
    if (original && original->width > 0 && original->height > 0) w = original->width, h = original->height;
    if (!w || !h) return ours;
    // one copy per logical size (the texture is shared; the store outlives these, see Cached)
    static std::map<std::tuple<int, int, int>, std::unique_ptr<XBSurfaceRef>> sized;
    auto& s = sized[{int(art), w, h}];
    if (!s) {
        s = std::make_unique<XBSurfaceRef>(*ours);
        s->width = w;
        s->height = h;
        if (!OurArtReplacement(art)) s->sliceUV = sliceUV, s->sliceSize = sliceSize;  // a port/ui picture: whole
    }
    return s.get();
}

bool OriginalMenuArt() { return fsw::game::Options().originalMenuArt; }

std::vector<unsigned char> InstallMapPicture(const char* name) {
    const std::string stem = std::string("map-") + name;
    for (const char* extension : {".png", ".jpg"})
        if (auto bytes = InstallCopy(stem.c_str(), extension, 64u << 20); !bytes.empty()) return bytes;
    return {};
}

namespace {
struct WideSurface : XBSurfaceRef {
    fsw::render::TextureId of = 0;  // the surface it stands in for
    uint64_t version = 0;
    int picture = -1, lines = 0, waited = 0;
    float screen = 0, extent = 0, light = 1;
    ~WideSurface() { Drop(); }
    void Drop() {
        if (material.texture) fsw::render::Textures().destroy(std::exchange(material.texture, 0));
    }
};
std::vector<std::unique_ptr<WideSurface>>& WideSurfaces() {
    static const bool storeFirst = (fsw::render::Textures(), true);
    (void)storeFirst;
    static std::vector<std::unique_ptr<WideSurface>> all;
    return all;
}
WideSurface* FindWide(const XBSurfaceRef* original, const char* name) {
    if (!original || !original->material.texture || !fsw::maps::HavePack() || OriginalMenuArt()) return nullptr;
    if (!SameStem(name, "SHELL_BACKGROUND") && !SameStem(name, "SHELL_MapZoomStart") && !SameStem(name, "SHELL_MapZoomStartTraining"))
        return nullptr;
    const auto* image = fsw::render::Textures().get(original->material.texture);
    if (!image) return nullptr;
    auto& all = WideSurfaces();
    for (auto& s : all)
        if (s->of == original->material.texture && s->version == image->version) return s->picture < 0 ? nullptr : s.get();
    std::erase_if(all, [](const auto& s) {  // of menus that are gone
        const auto* now = fsw::render::Textures().get(s->of);
        return !now || now->version != s->version;
    });
    auto s = std::make_unique<WideSurface>();
    s->of = original->material.texture, s->version = image->version;
#ifdef __vita__
    // its texels are the GPU's own blocks by now, or gone there: decoded once more for the look
    fsw::render::TextureImage decoded;
    if (const auto* p = image->prepared.get(); p && image->width >= 64) {
        fsw::vita::Texture info;
        info.width = unsigned(image->width), info.height = unsigned(image->height), info.levels = unsigned(image->levels.size());
        info.bits = p->bits, info.swizzled = p->swizzled, info.minAlpha = 1;
        std::vector<uint8_t> rows;
        if (p->swizzled && info.bytes() == p->bytes.size()) rows = p->bytes, fsw::vita::linearize(info, rows);
        fsw::pc::decodePrepared({p->format, p->bits, p->offset, info.width, info.height, info.levels, rows.empty() ? p->bytes : rows}, decoded);
    }
    if (decoded.levels.empty() && image->width >= 64) CachedPcTexels(s->of, decoded);
    if (!decoded.levels.empty()) image = &decoded;
#endif
    s->picture = fsw::maps::Find(fsw::maps::kScreenSlot, *image);
    s->light = fsw::maps::Light(s->picture, *image);
    all.push_back(std::move(s));
    return all.back()->picture < 0 ? nullptr : all.back().get();
}
}  // namespace

bool HasWidePicture(const XBSurfaceRef* original, const char* name) { return FindWide(original, name) != nullptr; }

const XBSurfaceRef* WidePicture(const XBSurfaceRef* original, const char* name, float* extent) {
    WideSurface* s = FindWide(original, name);
    if (!s) return nullptr;
    const float screen = fsw::maps::OutputExtent();
    const int lines = fsw::maps::OutputLines();
    const bool fits = s->screen == screen && s->lines == lines;
    if (fits) s->waited = 0;
    // while the window is being resized the picture stays; it is made anew when the size has settled
    if (!s->material.texture || (!fits && ++s->waited > 20)) {
        s->Drop();
        s->waited = 0;
        s->screen = screen, s->lines = lines;
        auto built = fsw::maps::FromFile(InstallMapPicture(fsw::maps::Name(s->picture)), screen, true);
        if (built.image.levels.empty()) built = fsw::maps::Build(s->picture, screen, lines, s->light);
        if (built.image.levels.empty()) return s->picture = -1, nullptr;
        const int w = built.image.width, h = built.image.height;
        s->material = original->material;
        s->material.lod.maxLevel = float(built.image.levels.size() - 1);
        s->extent = built.extent;
        s->material.texture = fsw::maps::Create(std::move(built));
        if (!s->material.texture) return s->picture = -1, nullptr;
        s->material.texWidth = w, s->material.texHeight = h;
        s->material.sampler.mipmap = s->material.sampler.mipLinear = true;
        s->material.lod.mipmap = s->material.lod.gradients = true;
        s->material.lod.nearestLevel = false;
        s->width = original->width, s->height = original->height;
    }
    *extent = s->extent;
    return s;
}

void ReleaseWidePictures() { WideSurfaces().clear(); }

}  // namespace ui
