#include "prepare_gxm.h"

#include "vita.h"
#include "prepare.h"
#include "import/pc/handheld.h"
#include "main/fswfile.h"
#include "main/pakview.h"
#include "platform/fs_util.h"
#include "prepared/gxm.h"
#include "prepared/level.h"
#include "render/display_list.h"

#include <fstream>
#include <sstream>

namespace fsw::vita {
bool writeGxmDisc(std::vector<uint8_t> bytes, std::ostream& images, const std::function<bool()>& progress) {
    const auto source = prepared::identify(bytes);
    PakView pak;
    if (!images || !pak.Load(std::move(bytes)) || pak.Pc()) return false;
    prepared::GxmWriter writer(images, source);
    for (int i = 0; i < pak.TextureCount(); ++i) {
        if (progress && !progress()) return false;
        render::TextureImage image;
        if (!prepared::importImage(pak, i, image) || !writeTexture(writer.textures, i, image)) return false;
    }
    return writer.finish();
}

bool writeGxmChapter(const pc::Pak& pak, std::ostream& stripped, std::ostream& original,
                     std::ostream* converted, const std::function<bool()>& progress) {
    // stripPcPak relocates offsets within one contiguous file. A split
    // runtime view can have a texture block in a different allocation.
    const auto file = pak.file();
    const auto split = pc::Pak::headSize(file);
    if (!split || split > file.size() || pak.textures().size() > file.size() - split ||
        pak.textures().data() != file.data() + split || !stripped || !original ||
        bool(converted) != bool(pak.count(pc::Pak::Descriptor)) || (converted && !*converted)) return false;
    if (progress && !progress()) return false;
    const auto plan = planPcTextures(pak);
    // A missing 2D image cannot be recovered from a stripped pak. Match
    // the importer's coverage check before publishing either look.
    for (uint32_t i = 0; i < plan.entries.size(); ++i) {
        pc::Pak::Volume volume;
        if (plan.entries[i].kind == PcTexturePlan::None && !pak.readVolume(i, volume)) return false;
    }
    prepared::Source source;
    {
        // Release the compacted copy before building the scene. Both
        // encoders still read the original texels and animation keys.
        const auto bytes = stripPcPak(file, pak, plan);
        if (bytes.empty() || !stripped.write(reinterpret_cast<const char*>(bytes.data()), bytes.size())) return false;
        source = prepared::identify(bytes);
    }
    prepared::GxmWriter full(original, source);
    if (!writePcTextures(pak, plan, full.textures, progress) || !full.finish()) return false;
    if (!converted) return true;

    prepared::GxmWriter reduced(*converted, source);
    std::ostringstream geometry;
    if (!writeHandheldScene(pak, geometry, reduced.textures, progress)) return false;
    const auto dictionary = std::move(geometry).str();
    return reduced.finish({reinterpret_cast<const uint8_t*>(dictionary.data()), dictionary.size()});
}

namespace {
bool verified(const fs::path& path, prepared::Source source, const std::function<bool()>& poll) {
    std::ifstream in(path, std::ios::binary);
    prepared::Reader reader;
    return reader.open(in, source) && reader.verify([&](size_t) { return poll(); });
}

// Chapters are plain files in the export stage. Read the actual staged
// file, including any bytes following the texture block.
prepared::Buffer readChapter(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const auto size = in.tellg();
    if (size <= 0 || size > (512u << 20)) return {};
    prepared::Buffer data(static_cast<size_t>(size));
    if (!in.seekg(0).read(reinterpret_cast<char*>(data.data()), size)) return {};
    return data;
}

bool stageChapter(const fs::path& root, const std::string& name, const std::function<bool()>& poll) {
    const auto chapter = root / name;
    const auto partial = root / (name + ".partial");
    const auto cache = chapter.filename().replace_extension(".fswl");
    const auto original = root / "vita/pc" / cache;
    const auto converted = root / pc::handheld::folder / cache;
    bool scene;
    {
        const auto data = readChapter(chapter);
        pc::Pak pak;
        if (data.empty() || !pak.load(data)) return false;
        scene = pak.count(pc::Pak::Descriptor) != 0;
        fs::create_directories(original.parent_path());
        std::ofstream stripped(partial, std::ios::binary), full(original, std::ios::binary), reduced;
        if (scene) {
            fs::create_directories(converted.parent_path());
            reduced.open(converted, std::ios::binary);
        }
        if (!writeGxmChapter(pak, stripped, full, scene ? &reduced : nullptr, poll)) return false;
        stripped.close();
        full.close();
        if (scene) reduced.close();
        if (!stripped || !full || !reduced) return false;
    }
    // Match both streams against the bytes the game will actually
    // receive. Release the original before reading the compacted pak.
    if (!poll()) return false;
    const auto source = prepared::identify(readChapter(partial));
    return source.size && verified(original, source, poll) && (!scene || verified(converted, source, poll)) &&
           poll() && atomicReplace(partial, chapter);
}
}  // namespace

bool stageGxm(const fs::path& root, std::map<std::string, std::string>& hashes,
              const std::function<bool(const std::string&)>& progress) {
    struct Restore {
        fs::path path = MMI::GetBOLTPath();
        ~Restore() {
            ResetFSWFileSystem();
            MMI::SetBOLTPath(path);
            MMI::ReleaseTextureScratch();
        }
    } restore;
    ResetFSWFileSystem();
    MMI::SetBOLTPath(root);

    bool wrote = false;
    const bool imported = hashes.contains("PS2/FSW.BLT");
    if (imported || hashes.contains("FSW.BLT")) {
        for (const auto& name : install::discPaks(imported)) {
            const auto poll = [&] { return !progress || progress(name); };
            if (!poll()) return false;
            auto data = ReadFSWFile(name.c_str());
            if (data.empty()) return false;
            const auto source = prepared::identify(data);
            const auto path = root / "vita/textures" / fs::path(name).filename().replace_extension(".fswl");
            fs::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::binary);
            if (!writeGxmDisc(std::move(data), out, poll)) return false;
            out.close();
            if (!out || !verified(path, source, poll)) return false;
            wrote = true;
        }
        if (!wrote) return false;
    }
    for (auto it = hashes.begin(); it != hashes.end();) {
        const auto& name = it->first;
        if (!name.starts_with("Chapters/") || !(name.ends_with(".pak") || name.ends_with(".PAK"))) {
            ++it;
            continue;
        }
        const auto poll = [&] { return !progress || progress(name); };
        if (!poll() || !stageChapter(root, name, poll)) return false;
        it = hashes.erase(it);
        wrote = true;
    }
    return wrote;
}
}  // namespace fsw::vita
