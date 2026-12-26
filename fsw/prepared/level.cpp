#include "prepared/level.h"
#include "prepared/bank.h"
#include "prepared/records.h"

#include "import/pc/mesh.h"
#include "import/pc/scene.h"
#include "import/ps2/scene_pak.h"
#include "main/level.h"
#include "mmi/system.h"
#include "assets/vfs.h"
#include "bolt/mmifile.h"

#include <algorithm>
#include <cctype>

namespace fsw::prepared {
bool importImage(const PakView& pak, int index, render::TextureImage& image) {
    if (index < 0 || index >= pak.TextureCount()) return false;
    if (auto* pc = pak.Pc()) return pc->decodeTexture(index, image);
    auto t = MMI::CreatePS2Texture(pak.Texture(index), pak.TextureBlock(), pak.TextureBlockSize());
    if (!t.error.empty()) return false;
    auto decoded = MMI::DecodeTexture(t.tex);
    if (!decoded.error.empty() || decoded.levels.empty()) return false;
    image = {};
    image.width = decoded.levels.front().width;
    image.height = decoded.levels.front().height;
    for (auto& m : decoded.levels) image.levels.push_back(std::move(m.rgba));
    return true;
}

namespace {
enum ModelType : uint8_t { Original, Mesh, Shadow };

// The full-detail PC importer builds a face for every corner triple.
// Restore the stream it consumes without changing winding or float order.
bool restoreDraw(const scene::ShadowVolumeGeometry& g, pc::Draw& draw) {
    if (g.faces.empty() || g.vertices.size() != 3 * g.faces.size()) return false;
    pc::Draw result;
    result.geometry.vertices.resize(g.faces.size());
    result.adjacent.resize(g.faces.size());
    for (size_t i = 0; i < g.faces.size(); ++i) {
        const auto face = g.faces[i];
        if (face.p != i * 3 || face.q != i * 3 + 1 || face.r != i * 3 + 2) return false;
        for (unsigned k = 0; k < 3; ++k) {
            auto& p = g.vertices[i * 3 + k];
            if (p.count != 3) return false;
            auto& v = k ? result.adjacent[i][k-1] : result.geometry.vertices[i];
            std::copy_n(p.pos, 3, v.pos);
            std::copy_n(p.bones, 3, v.bones);
            std::copy_n(p.weights, 2, v.weights);
            v.flags = 3 << 8;
        }
    }
    for (const auto& t : g.triangles)
        for (int k = 0; k < 3; ++k) {
            if (t.v[k] != 3 * t.face[k]) return false;
            result.geometry.indices.push_back(t.face[k]);
        }
    draw.geometry.vertices = std::move(result.geometry.vertices);
    draw.geometry.indices = std::move(result.geometry.indices);
    draw.geometry.skinned = true;
    draw.adjacent = std::move(result.adjacent);
    return true;
}
}  // namespace

std::string fileName(std::string_view pak, bool pc) {
    pak.remove_prefix(pak.find_last_of("/\\") + 1);
    std::string key = pc ? "direct-" : "disc-";
    for (unsigned char c : pak) {
        if (!std::isalnum(c) && c != '_' && c != '.') return {};
        key.push_back(char(std::tolower(c)));
    }
    return key + ".fswl";
}

bool writeLevel(std::ostream& out, const PakView& pak, Source source, ImageBank& bank, const std::function<bool()>& progress) {
    Writer writer(out, source);
    Buffer buffer;
    for (int i = 0; i < pak.TextureCount(); ++i) {
        if (progress && !progress()) return false;
        render::TextureImage image;
        if (!importImage(pak, i, image) || !encodeImage(image, buffer)) buffer.assign(1, Original);
        if (pak.Pc() && !bank.share(buffer)) return false;
        if (!writer.append(Section::Image, i, buffer)) return false;
    }
    scene::Scene sc;
    const auto result = pak.Pc() ? pc::buildScene(*pak.Pc(), sc, false, false) : BuildScene(pak, &sc, false, false);
    if (!result.ok) return false;
    uint32_t index = 0;
    for (const auto& mesh : sc.meshes) {
        if (progress && !progress()) return false;
        for (const auto& p : mesh.prims) {
            if (p.shadow) {
                if (!encodeShadow(*p.shadow, buffer)) return false;
                buffer.push_back(Shadow);
            } else if (p.geometry && p.colours) {
                if (!encodeMesh(*p.geometry, *p.colours, buffer)) return false;
                buffer.push_back(Mesh);
            } else {
                // Immediate window panes and non-drawable slots use the original reader.
                buffer.assign(1, Original);
            }
            if (!writer.append(Section::Model, index++, buffer)) return false;
        }
    }
    return writer.finish();
}

bool Level::open(const std::filesystem::path& path, Bytes source) {
    sharedPath = path.parent_path() / "images.fswl";
    file.open(path, std::ios::binary);
    return file && reader.open(file, identify(source));
}

bool Level::reject() {
    failed = true;
    return false;
}

bool Level::texture(unsigned index, uint32_t& id) {
    if (failed) return false;
    // Stream mip rows into their final storage. A shared offset must
    // pass the level record's checksum before we seek into the bank.
    render::TextureImage img;
    auto decode = [&](Record& record) { return readImage(record, img); };
    ImageRef ref{};
    bool original = false, bank = false;
    auto load = [&](Record& record) {
        if (record.remaining() == 1) {
            uint8_t marker;
            original = true;
            return record.read(&marker, 1) && marker == Original;
        }
        if (record.remaining() == sizeof ref) {
            bank = true;
            return record.read(&ref, sizeof ref);
        }
        return decode(record);
    };
    if (!reader.consume(Section::Image, index, load)) return reject();
    ++images;
    if (original) return false;
    if (bank) {
        if (!shared.is_open()) shared.open(sharedPath, std::ios::binary);
        if (!ImageBank::read(shared, ref, decode)) return reject();
    }
    id = render::Textures().createPrepared(std::move(img));
    return id != 0;
}

bool Level::model() {
    if (failed) return false;
    if (!reader.next(Section::Model, models, buffer)) return reject();
    ++models;
    return buffer.size() != 1 || buffer.back() != Original;
}

bool Level::primitive(scene::Primitive& p) {
    if (!model()) return false;
    const auto bytes = Bytes(buffer).first(buffer.size() - 1);
    if (buffer.back() == Shadow) {
        auto g = std::make_shared<scene::ShadowVolumeGeometry>();
        if (!decodeShadow(bytes, *g)) return reject();
        p.kind = scene::PrimitiveKind::ShadowVolume;
        p.shadow = std::move(g);
    } else {
        auto g = std::make_shared<scene::MeshGeometry>();
        auto c = std::make_shared<scene::MeshColours>();
        if (buffer.back() != Mesh || !decodeMesh(bytes, *g, *c)) return reject();
        p.kind = g->skinned ? scene::PrimitiveKind::Skinned : scene::PrimitiveKind::Static;
        p.geometry = std::move(g);
        p.colours = std::move(c);
    }
    return true;
}

bool Level::draw(pc::Draw& draw) {
    if (!model()) return false;
    const auto bytes = Bytes(buffer).first(buffer.size() - 1);
    if (buffer.back() == Mesh && decodeMesh(bytes, draw.geometry, draw.colours)) return true;
    scene::ShadowVolumeGeometry g;
    if (buffer.back() == Shadow && decodeShadow(bytes, g) && restoreDraw(g, draw)) return true;
    return reject();
}

void Level::report(const std::string& name) const {
    MMI::BootLog("Prepared %s: %u images, %u models (%s)", name.c_str(), images, models,
                 complete() ? "complete" : "source fallback");
}

Level* current(const PakView& pak) {
    auto* level = CurrentLevel();
    return level && &level->pak == &pak ? level->prepared.get() : nullptr;
}

Level* current(const pc::Pak& pak) {
    auto* level = CurrentLevel();
    return level && level->pak.Pc() == &pak ? level->prepared.get() : nullptr;
}

void attach(LoadedLevel& level, const std::string& name, bool pc, Bytes source) {
    if (!enabled || assets::HasAssets(assets::kTextureOverride)) return;
    auto data = std::make_shared<Level>();
    const auto path = MMI::GetBOLTPath() / "prepared" / fileName(name, pc);
    if (data->open(path, source)) level.prepared = std::move(data);
}

void bindTextures(const PakView& pak, scene::Scene& sc) {
    auto& ids = CurrentLevel()->textures;
    for (size_t i = 0; i < sc.textures.size(); ++i) {
        const int ti = pak.Pc()->surfaceTexture(i);
        if (unsigned(ti) >= ids.size()) continue;
        const auto* img = render::Textures().get(ids[ti]);
        if (!img) continue;
        auto& tex = sc.textures[i];
        if (!pak.Pc()->textureSize(ti, &tex.width, &tex.height)) {
            tex.width = img->width;
            tex.height = img->height;
        }
        tex.sampling.levels = int(img->levels.size());
        tex.sampling.gradients = true;
        tex.id = render::Textures().retain(ids[ti]);
    }
}
}  // namespace fsw::prepared
