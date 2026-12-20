#include "vita.h"
#include "platform/vita_pack.h"
#include "main/fswfile.h"
#include "main/pakview.h"
#include "render/display_list.h"
#include "platform/gxm_texture.h"
#include "import/pc/pak.h"
#include "import/pc/handheld.h"
#include <fstream>

namespace fsw::vita {
bool writeTexture(std::ostream& output, unsigned index, const render::TextureImage& image) {
    gxm::LinearTexture linear;
    if (!linear.pack(image)) return false;
    Texture info;
    info.index = index;
    info.width = image.width;
    info.height = image.height;
    info.levels = image.levels.size();
    info.bits = linear.bits;
    if (info.bytes() != linear.bytes.size() || info.paletteBytes() != linear.offset) return false;
    static constexpr char padding[64]{};
    output.write(reinterpret_cast<const char*>(&info), sizeof info);
    output.write(reinterpret_cast<const char*>(linear.bytes.data()), linear.bytes.size());
    return bool(output.write(padding, (64 - linear.bytes.size() % 64) % 64));
}

// A PC / Xbox level pak (`name` relative to `root`, loaded in `pak`): its cache vita/pc/<stem>.gxm, then the pak
// in the prepared folder without the texels the cache holds (the Vita runtime reads them only from the cache).
static bool pcTextures(const std::filesystem::path& root, const std::string& name, const PakView& view,
                       const std::function<bool(std::string)>& progress) {
    namespace fs = std::filesystem;
    const auto& pak = *view.Pc();
    const auto plan = planPcTextures(pak);
    fs::create_directories(root / "vita/pc");
    auto path = root / "vita/pc" / fs::path(name).filename();
    {
        std::ofstream out(path.replace_extension(".gxm"), std::ios::binary);
        if (!writePcTextures(pak, plan, out, [&] { return progress(name); })) return false;
        out.close();
        if (!out) return false;
    }
    // The shell has no scene and always uses the original UI cache.
    if (pak.count(pc::Pak::Descriptor)) {
        const auto folder = root / pc::handheld::folder;
        fs::create_directories(folder);
        auto base = folder / path.filename();
        std::ofstream graphics(base.replace_extension(".mesh"), std::ios::binary);
        std::ofstream images(base.replace_extension(".gxm"), std::ios::binary);
        if (!writeHandheldScene(pak, graphics, images, [&] { return progress(name); })) return false;
        graphics.close();
        images.close();
        if (!graphics || !images) return false;
    }
    std::vector<uint8_t> file;
    {
        std::ifstream in(root / name, std::ios::binary);
        file.resize(fs::file_size(root / name));
        if (!in.read(reinterpret_cast<char*>(file.data()), std::streamsize(file.size()))) return false;
    }
    pc::Pak original;
    if (!original.load(file)) return false;
    const auto stripped = stripPcPak(file, original, plan);
    if (stripped.empty()) return false;
    const auto partial = root / (name + ".partial");
    std::ofstream out(partial, std::ios::binary);
    out.write(reinterpret_cast<const char*>(stripped.data()), std::streamsize(stripped.size()));
    out.close();
    if (!out) return false;
    fs::rename(partial, root / name);
    return true;
}

bool textures(const std::filesystem::path& root, const std::function<bool(std::string)>& progress) {
    namespace fs = std::filesystem;
    struct Restore {
        fs::path path = MMI::GetBOLTPath();
        ~Restore() { ResetFSWFileSystem(); MMI::SetBOLTPath(path); }
    } restore;
    ResetFSWFileSystem();
    MMI::SetBOLTPath(root);
    auto names = ListFSWPaks();
    if (fs::is_directory(root / "Chapters"))
        for (auto& file : fs::directory_iterator(root / "Chapters")) {
            auto ext = file.path().extension();
            if (ext == ".pak" || ext == ".PAK") names.push_back("Chapters/" + file.path().filename().string());
        }
    std::sort(names.begin(), names.end());
    fs::create_directories(root / "vita/textures");
    for (auto& name : names) {
        PakView pak;
        std::vector<uint8_t> bytes;
        if (name.starts_with("Chapters/")) {
            std::ifstream in(root / name, std::ios::binary);
            bytes.resize(fs::file_size(root / name));
            if (!in.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
        } else {
            bytes = ReadFSWFile(name.c_str());
            // a PC / Xbox install upgraded with PS2 levels reads them from the import's FSW.BLT, whose other levels'
            // members are empty (launcher/core/epilogue3.h): only the imported levels' paks are there
            if (bytes.empty() && fs::is_regular_file(root / "PS2" / "fsw_ps2import.ini")) continue;
        }
        if (!pak.Load(std::move(bytes))) return false;
        if (pak.Pc()) {
            if (!pcTextures(root, name, pak, progress)) return false;
            continue;
        }
        auto path = root / "vita/textures" / fs::path(name).filename();
        std::ofstream out(path.replace_extension(".gxm"), std::ios::binary);
        for (int i = 0; i < pak.TextureCount(); ++i) {
            if (!progress(name)) return false;
            render::TextureImage image;
            auto source = MMI::CreatePS2Texture(pak.Texture(i), pak.TextureBlock(), pak.TextureBlockSize());
            if (!source.error.empty()) return false;
            auto decoded = MMI::DecodeTexture(source.tex);
            if (!decoded.error.empty() || decoded.levels.empty()) return false;
            image.width = decoded.levels.front().width;
            image.height = decoded.levels.front().height;
            for (auto& mip : decoded.levels) image.levels.push_back(std::move(mip.rgba));
            if (!writeTexture(out, i, image)) return false;
        }
        out.close();
        if (!out) return false;
    }
    return !names.empty();
}
}
