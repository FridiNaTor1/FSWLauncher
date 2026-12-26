#pragma once

#include "prepared/container.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string_view>

class LoadedLevel;
namespace fsw {
class PakView;
namespace pc { struct Draw; class Pak; }
namespace render { struct TextureImage; }
namespace scene { class Scene; struct Primitive; }
namespace prepared {

class ImageBank;
inline bool enabled = true;

std::string fileName(std::string_view pak, bool pc);
// Both graphics encoders consume the same decoded source mips.
bool importImage(const PakView& pak, int index, render::TextureImage& image);
bool writeLevel(std::ostream& out, const PakView& pak, Source source, ImageBank& bank, const std::function<bool()>& progress);

class Level {
public:
    bool open(const std::filesystem::path& path, Bytes source);
    bool texture(unsigned index, uint32_t& id);
    bool primitive(scene::Primitive& primitive);
    bool draw(pc::Draw& draw);
    bool complete() const { return !failed && reader.complete(); }
    void report(const std::string& name) const;

private:
    bool model();
    bool reject();
    bool failed = false;
    std::filesystem::path sharedPath;
    std::ifstream file, shared;
    Reader reader;
    Buffer buffer;
    unsigned images = 0, models = 0;
};

// Only the import of the current mission can consume its ordered stream.
Level* current(const PakView& pak);
Level* current(const pc::Pak& pak);
void attach(LoadedLevel& level, const std::string& name, bool pc, Bytes source);
void bindTextures(const PakView& pak, scene::Scene& scene);
}  // namespace prepared
}  // namespace fsw
