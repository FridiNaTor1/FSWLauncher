#include "platform/prompt_atlas.h"

#include "embedded_prompts_playstation.h"
#include "embedded_prompts_vita.h"
#ifndef __vita__
#include "embedded_prompts_keyboard.h"
#include "embedded_prompts_nintendo.h"
#include "embedded_prompts_steamcontroller.h"
#include "embedded_prompts_steamcontroller2026.h"
#include "embedded_prompts_steamdeck.h"
#include "embedded_prompts_xbox.h"
#endif

// (static: the launcher has its own stb_image implementation)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

namespace fsw::prompts {
bool atlas(input::ControllerFamily family, std::vector<uint8_t>* rgba, int* width, int* height) {
    const unsigned char* encoded;
    int length;
    using Family = input::ControllerFamily;
    switch (family) {
#ifndef __vita__
    case Family::Keyboard: encoded = fsw_prompts_keyboard; length = sizeof fsw_prompts_keyboard; break;
    case Family::Xbox: encoded = fsw_prompts_xbox; length = sizeof fsw_prompts_xbox; break;
    case Family::Nintendo: encoded = fsw_prompts_nintendo; length = sizeof fsw_prompts_nintendo; break;
    case Family::SteamDeck: encoded = fsw_prompts_steamdeck; length = sizeof fsw_prompts_steamdeck; break;
    case Family::SteamController: encoded = fsw_prompts_steamcontroller; length = sizeof fsw_prompts_steamcontroller; break;
    case Family::SteamController2026:
        encoded = fsw_prompts_steamcontroller2026;
        length = sizeof fsw_prompts_steamcontroller2026;
        break;
#endif
    case Family::PlayStation: encoded = fsw_prompts_playstation; length = sizeof fsw_prompts_playstation; break;
    case Family::Vita: encoded = fsw_prompts_vita; length = sizeof fsw_prompts_vita; break;
    default: return false;
    }
    return decode(encoded, length, rgba, width, height);
}

bool decode(const unsigned char* png, int size, std::vector<uint8_t>* rgba, int* width, int* height) {
    int channels = 0;
    unsigned char* p = stbi_load_from_memory(png, size, width, height, &channels, 4);
    if (!p) return false;
    rgba->assign(p, p + size_t(*width) * size_t(*height) * 4);
    stbi_image_free(p);
    return true;
}
}  // namespace fsw::prompts
