#include "main/vita_patches.h"
#include "main/collision_patch.h"
#include "main/motion_patch.h"
#include "bolt/mmifile.h"

#include <fstream>
#include <string>

#define STBI_ONLY_ZLIB
#define STBI_SUPPORT_ZLIB
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace fsw {
namespace {
std::string loadPatch(const std::string& name) {
    std::ifstream in(MMI::GetBOLTPath() / "vita/patches" / name, std::ios::binary | std::ios::ate);
    const auto length = in.tellg();
    if (length <= 0 || length > 16 << 20) return {};
    std::string data(size_t(length), '\0');
    in.seekg(0);
    if (!in.read(data.data(), length)) return {};
    return data;
}
}

// Use the same compressed bytes as desktop for the campaign fingerprint.
// The verified files live on the card, never in the VPK.
std::string_view MotionPatch() {
    static const auto bytes = loadPatch("soldier.fsm");
    return bytes;
}

std::span<const char> CollisionPatch(std::string_view level) {
    if (level.empty() || level.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") !=
                         std::string_view::npos) return {};
    static std::string name, bytes;
    if (name != level) {
        name = level;
        bytes = loadPatch(name + ".fsc");
    }
    return bytes;
}

bool InflateVitaPatch(std::span<const char> input, std::span<char> output) {
    return stbi_zlib_decode_buffer(output.data(), int(output.size()), input.data(), int(input.size())) == int(output.size());
}
}
