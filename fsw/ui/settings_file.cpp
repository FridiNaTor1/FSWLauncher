#include "ui/settings_file.h"

#include "game/kbm_bindings.h"
#include "game/pc_options.h"
#include "platform/settings_ini.h"
#include "platform/xr_preferences.h"
#include "ui/audio_menu.h"
#include "ui/display_menu.h"

namespace ui {

void WriteSettings(fsw::ini::Document& doc, const std::string& windowMode) {
    namespace keys = fsw::game::kbm;
    const auto& video = DisplayOptions();
    doc.set("display", "width", std::to_string(video.width));
    doc.set("display", "height", std::to_string(video.height));
    doc.set("display", "window_mode", windowMode);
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
    doc.set("display", "colours", ToneName(video.tone));
    doc.set("display", "ps2_picture", std::to_string(video.ps2Picture));
    doc.set("display", "sharp_fonts", std::to_string(video.sharpFonts));
    doc.set("display", "anti_aliasing", std::to_string(video.aa));
    doc.set("display", "anisotropy", std::to_string(video.anisotropy));
    doc.set("display", "texture_filter", std::to_string(video.filter));
    AudioOptions().save(doc);
    fsw::xr::preferences.save(doc);
    fsw::game::WriteOptions(fsw::game::SavedOptions(), doc);
    keys::WriteBindings(keys::PlayerBindings(0), doc);
    for (int player = 0; player < 2; ++player) keys::WriteButtonMap(keys::PlayerButtonMap(player), doc, player);
}

static fsw::ini::Unread sUnread;

void SettingsUnread(const std::string& windowMode) { WriteSettings(sUnread.emplace(), windowMode); }

bool SaveSettings(const std::filesystem::path& file, const std::string& windowMode) {
    const auto fill = [&](fsw::ini::Document& doc) { WriteSettings(doc, windowMode); };
    return !file.empty() && fsw::ini::save(file, sUnread, fill, "Full Spectrum Warrior settings.");
}

}  // namespace ui
