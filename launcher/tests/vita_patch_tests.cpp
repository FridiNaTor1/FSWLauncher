// Check the handheld inflater against the desktop patch generator's streams.
#include "main/vita_patches.h"
#include "main/collision_patch.h"
#include "main/motion_patch.h"
#include "bolt/mmifile.h"
#include <zlib.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>

namespace fs = std::filesystem;
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    auto root = fs::temp_directory_path() / ("vita-patches-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); }
    } cleanup{root};
    fs::create_directories(root / "vita/patches");
    MMI::SetBOLTPath(root);
    for (int i = 1; i < argc; ++i) {
        fs::path path = argv[i];
        fs::copy_file(path, root / "vita/patches" / path.filename());
        std::span<const char> bytes = path.extension() == ".fsm" ?
            std::span<const char>(fsw::MotionPatch()) : fsw::CollisionPatch(path.stem().string());
        if (bytes.size() < 8) return 1;
        uint32_t size;
        std::memcpy(&size, bytes.data() + 4, 4);
        if (size > 16 << 20) return 1;
        std::vector<char> expected(size), actual(size);
        uLongf n = size;
        auto src = bytes.subspan(8);
        if (uncompress(reinterpret_cast<Bytef*>(expected.data()), &n,
                       reinterpret_cast<const Bytef*>(src.data()), src.size()) != Z_OK || n != size ||
            !fsw::InflateVitaPatch(src, actual) || actual != expected) return 1;
    }
    if (!fsw::CollisionPatch("../other").empty() || !fsw::CollisionPatch("unknown").empty()) return 1;
    std::printf("Verified %d compressed patch files.\n", argc - 1);
}
