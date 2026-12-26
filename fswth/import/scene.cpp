#include "import/scene.h"

#include <cmath>
#include <cstring>

#include "import/mesh.h"
#include "scene/shadow_volume.h"

namespace fswth::import {
namespace scene = fsw::scene;
namespace render = fsw::render;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
scene::Mat4 ToMat4(const Matrix& m) { return scene::Mat4::FromFloats(&m.m[0][0]); }

// The engine's vertex colours have 0x80 for one, D3D's 0xff.
uint32_t HalfColour(uint32_t c) {
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) out |= (((c >> shift & 255) + 1) / 2) << shift;
    return out;
}

std::shared_ptr<scene::ShadowVolumeGeometry> ShadowVolume(const Geometry& g) {
    auto result = std::make_shared<scene::ShadowVolumeGeometry>();
    auto add = [&](const Float3& position, const SkinInfluence& s) {
        auto& v = result->vertices.emplace_back();
        std::copy(position.begin(), position.end(), v.pos);
        v.count = 3;
        for (int k = 0; k < 3; ++k) {
            v.bones[k] = s.bone[size_t(k)];
            result->boneCount = std::max(result->boneCount, v.bones[k] + 1);
        }
        v.weights[0] = s.weight[0], v.weights[1] = s.weight[1];
    };
    for (size_t i = 0; i < g.size(); ++i) {
        const auto first = uint32_t(result->vertices.size());
        result->faces.push_back({first, first + 1, first + 2});
        add(g.position[i], g.skin[i]);
        for (const auto& point : g.face[i]) add(point.position, point.skin);
    }
    for (size_t i = 0; i < g.triangles.size(); i += 3) {
        auto& t = result->triangles.emplace_back();
        for (size_t k = 0; k < 3; ++k) t.v[k] = 3 * g.triangles[i + k], t.face[k] = g.triangles[i + k];
    }
    return result;
}

// STAND-IN: the engine's materials are the first game's. The classes Ten Hammers added are drawn as the nearest one
// (base texture and lighting only: no scrolling, bump, gloss or water) until the renderer package has them.
// A specular material on a figure keeps type 0x18; its attributes tell that it is lit as a skin.
uint8_t EngineType(uint8_t type, uint32_t attributes) {
    constexpr uint32_t kSkin = 0x2000000;  // AttribFlag SKIN
    switch (type) {
    case 0x14: case 0x16: case 0x18:
        if (attributes & kSkin) return 8;
        break;
    default: break;
    }
    switch (type) {
    case 2: case 0x14: case 0x16: case 0x18: return 9;     // scrolling, bump, bump specular, specular
    case 3: return 0xa;                                    // scrolling decal
    case 0x15: case 0x19: return 8;                        // bump skin, specular skin
    case 0x20: case 0x21: return 5;                        // water, volumetric
    default: return type;
    }
}
bool UsesAlpha(const MaterialDesc& m) {
    // ALPHABLEND, ALPHATEST, ALPHAKILL, ALPHAADD, DECAL
    if ((m.attribFlags & 0x400f00) || (m.flags & 0x10)) return true;
    switch (m.type) {
    case 2: case 8: case 9: case 0x14: case 0x15: case 0x16: case 0x18: case 0x19: return false;
    default: return true;
    }
}
}  // namespace

bool BuildPrimitive(const Geometry& g, scene::Primitive& out) {
    if (!g.face.empty()) {
        out.shadow = ShadowVolume(g);
        out.kind = scene::PrimitiveKind::ShadowVolume;
        return true;
    }
    auto mesh = std::make_shared<scene::MeshGeometry>();
    auto colours = std::make_shared<scene::MeshColours>();
    mesh->skinned = !g.skin.empty() || !g.object.empty();
    mesh->vertices.resize(g.size());
    colours->rgba.assign(g.size(), 0x80808080);
    const size_t stages = g.stageUv.size(), base = g.lightmap && stages ? stages - 1 : stages;
    for (size_t i = 0; i < g.size(); ++i) {
        auto& v = mesh->vertices[i];
        std::copy(g.position[i].begin(), g.position[i].end(), v.pos);
        if (!g.normal.empty()) std::copy(g.normal[i].begin(), g.normal[i].end(), v.normal);
        for (size_t s = 0; s < base && s < 2; ++s)
            for (size_t k = 0; k < 2; ++k) v.uv[2 * s + k] = g.uv[g.stageUv[s]][i][k];
        if (g.lightmap && stages)
            for (size_t k = 0; k < 2; ++k) v.uvLightmap[k] = g.uv[g.stageUv[stages - 1]][i][k];
        if (!g.skin.empty()) {
            v.flags = 3 << 8;
            for (size_t k = 0; k < 2; ++k) v.weights[k] = g.skin[i].weight[k];
            for (size_t k = 0; k < 3; ++k) v.bones[k] = g.skin[i].bone[k];
        } else if (!g.object.empty()) {
            v.flags = 1 << 8;
            v.weights[0] = 1;
            v.bones[0] = g.object[i];
        }
        // A figure's vertex colours are its blood: VSH_T1_SkinSun uses them only where the alpha lies in the band of the damage
        // level (CHuman::Render 0x62d510), which an unhurt figure (level 9.99) has nowhere.
        uint32_t c = g.diffuse.empty() || !g.skin.empty() ? 0x80808080 : HalfColour(g.object.empty() ? g.diffuse[i] : g.diffuse[i] | 0xff000000);
        if (!g.light.empty()) {  // the baked light: 0x80 is one
            const uint32_t light = g.light[i];
            uint32_t lit = HalfColour(light) & 0xff000000;
            for (int shift = 0; shift < 24; shift += 8)
                lit |= std::min(255u, ((c >> shift & 255) * (light >> shift & 255) + 64) >> 7) << shift;
            c = lit;
        }
        colours->rgba[i] = c;
    }
    mesh->indices = g.triangles;
    if (!mesh->indices.empty()) mesh->runs.push_back({0, uint32_t(mesh->indices.size()), true});
    out.kind = mesh->skinned ? scene::PrimitiveKind::Skinned : scene::PrimitiveKind::Static;
    out.geometry = std::move(mesh);
    out.colours = std::move(colours);
    return true;
}

bool LevelScene::build(const WldPak& pak, scene::Scene& sc, bool withTextures, std::string* error) {
    if (!sc.nodes.empty() || !sc.meshes.empty()) return Fail(error, "the scene is not empty");
    if (!tree.read(pak, error) || !ReadMaterials(pak, materials, error)) return false;

    sc.textures.resize(pak.count(SURFACE));
    sc.surfaceNames.assign(sc.textures.size(), 0);
    std::vector<int> firstUse(pak.count(TEXTURE), -1);  // several surfaces can share a texture
    std::vector<uint8_t> translucent(sc.textures.size());
    for (uint32_t i = 0; i < sc.textures.size(); ++i) {
        sc.surfaceNames[i] = fsw::import::xbox::U32(pak.record(SURFACE, i), 0xc);
        const int texture = pak.surfaceTexture(i);
        if (!withTextures || texture < 0) continue;
        if (int& first = firstUse[size_t(texture)]; first >= 0) {
            auto& t = sc.textures[i];
            const auto& other = sc.textures[size_t(first)];
            t.width = other.width, t.height = other.height, t.sampling = other.sampling;
            t.id = render::Textures().retain(other.id);
            translucent[i] = translucent[size_t(first)];
            continue;
        } else {
            first = int(i);
        }
        render::TextureImage image;
        if (!pak.decodeTexture(uint32_t(texture), image)) continue;  // a volume texture: no mesh has one as its base
        for (uint32_t texel : image.levels[0]) translucent[i] |= (texel >> 24) < 0x80;
        auto& t = sc.textures[i];
        t.width = image.width, t.height = image.height;
        t.sampling.levels = int(image.levels.size());
        t.sampling.gradients = true;
        t.id = render::Textures().create(image.width, image.height, std::move(image.levels));
    }

    // Only the blended and tested classes turn on D3D's alpha states. In the others a texture's alpha is the gloss, and the
    // engine, which always blends, gets the texture without it.
    std::vector<int> opaque(sc.textures.size(), -1);
    auto withoutAlpha = [&](int surface) {
        if (surface < 0 || size_t(surface) >= translucent.size() || !translucent[size_t(surface)]) return surface;
        int& copy = opaque[size_t(surface)];
        render::TextureImage image;
        if (copy >= 0 || !pak.decodeTexture(uint32_t(pak.surfaceTexture(uint32_t(surface))), image)) return copy >= 0 ? copy : surface;
        for (auto& level : image.levels)
            for (uint32_t& texel : level) texel = (texel & 0xffffff) | 0x80000000;
        scene::SceneTexture t;
        const auto& source = sc.textures[size_t(surface)];
        t.width = source.width, t.height = source.height, t.sampling = source.sampling;
        t.id = render::Textures().create(image.width, image.height, std::move(image.levels));
        copy = int(sc.textures.size());
        sc.textures.push_back(std::move(t));
        sc.surfaceNames.push_back(uint32_t(sc.surfaceNames[size_t(surface)]));
        return copy;
    };
    for (const auto& source : materials) {
        auto& m = sc.materials.emplace_back();
        scene::MaterialDesc d;
        d.nameCrc = source.nameCrc;
        d.b5c = source.flags, d.type = EngineType(source.type, source.attribFlags), d.b5e = source.data, d.b5f = source.arg;
        d.w60 = source.attribFlags;
        d.colour = source.diffuse;
        // the base texture, and the lightmap as the last one
        const bool lightmapped = (source.flags & 3) == 3 && source.textureCount >= 2;
        d.surfaceCount = m.surfaceCount = std::min(source.textureCount, lightmapped ? 2 : 1);
        if (source.textureCount) m.surfaces[0] = source.textures[0];
        if (lightmapped) m.surfaces[1] = source.textures[size_t(source.textureCount - 1)];
        if (!UsesAlpha(source)) m.surfaces[0] = withoutAlpha(m.surfaces[0]);
        d.textured = m.surfaces[0] >= 0;
        m.m = scene::CreateMaterial(d);
        if (lightmapped && m.m.lightingMode() == 3) m.combine = render::TextureCombine::Lightmap;
    }

    std::vector<std::vector<int>> bones;
    for (TObjType type : {ZERO_MESH, ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
        for (uint32_t i = 0; i < pak.count(type); ++i) {
            Mesh source;
            if (!ReadMesh(pak, type, i, source, error)) return false;
            auto& mesh = sc.meshes.emplace_back();
            mesh.flags = source.flags;
            mesh.skin = source.kind != Mesh::Static;
            mesh.palette = source.kind == Mesh::Palette;
            auto& list = bones.emplace_back();
            for (uint32_t b : source.bones) {
                list.push_back(tree.find(b));
                if (list.back() < 0) return Fail(error, "a skin with a bone that is no object");
            }
            for (const auto& pose : source.basePose) mesh.bind.push_back(scene::Mat4::FromFloats(pose.data()));
            if (mesh.palette) mesh.bind.assign(list.size(), {});  // its vertices are in their objects' spaces
            for (const auto& p : source.primitives) {
                Geometry geometry;
                auto& primitive = mesh.prims.emplace_back();
                primitive.material = p.material;
                if (!ReadGeometry(pak, uint32_t(p.descriptor), mesh.palette, geometry, error)) return false;
                for (uint8_t object : geometry.object)
                    if (object >= list.size()) return Fail(error, "a palette mesh with an index past its objects");
                for (const auto& s : geometry.skin)
                    for (uint8_t bone : s.bone)
                        if (bone >= list.size()) return Fail(error, "a skin with an index past its bones");
                if (!BuildPrimitive(geometry, primitive)) return Fail(error, "geometry the engine cannot hold");
            }
        }

    for (const auto& o : tree.objects) {
        auto& n = sc.nodes.emplace_back();
        n.local = ToMat4(o.local);
        n.parent = o.parent, n.child = o.child, n.sibling = o.sibling;
        n.mesh = o.mesh;
        n.nameCrc = o.nameCrc;
        n.flags = o.flags & Object::kHidden;
        n.health = o.health, n.maxHealth = o.maxHealth;
        // the engine's bounds have no offset: enclose the sphere's
        n.dims[0] = o.size.x + std::fabs(o.centre.x);
        n.dims[1] = o.size.y + std::fabs(o.centre.y);
        n.dims[2] = o.size.z + std::fabs(o.centre.z);
        n.radius = o.size.w + std::sqrt(o.centre.x * o.centre.x + o.centre.y * o.centre.y + o.centre.z * o.centre.z);
        if (o.mesh >= 0) n.bones = bones[size_t(o.mesh)];
    }
    for (size_t i = 0; i < tree.objects.size(); ++i)
        if (const int far = tree.objects[i].lodObject; far >= 0) {
            sc.nodes[i].distantNode = far;
            sc.nodes[size_t(far)].distantOnly = true;
        }

    // as the first game's CSceneManager::SetupLighting: set 0 is an object in the shade, set 1 one in the sun
    const WldLight& light = pak.light();
    const auto colour = [](const std::array<float, 4>& c, float scale) { return scene::Vec3{c[0] * scale, c[1] * scale, c[2] * scale}; };
    sc.ambient = colour(light.ambientColor, 1);
    sc.sunDirection = scene::Normalize({light.sunDirection[0], light.sunDirection[1], light.sunDirection[2]});
    sc.sun2xColour = colour(light.sunColor, 2);
    sc.lightingSets.assign(2, {});
    sc.lightingSets[0].sun = sc.ambient;
    sc.lightingSets[1].sun = colour(light.sunColor, .7f);
    return true;
}

int LevelScene::placeMesh(uint32_t nameCrc, const Matrix& matrix, scene::Scene& sc) const {
    const int named = tree.findMesh(nameCrc);
    if (named < 0) return -1;
    const int root = int(sc.nodes.size());
    sc.nodes.emplace_back().local = ToMat4(matrix);
    sc.nodes.back().nameCrc = nameCrc;
    // Copy the named object, its siblings and everything below them; then point the links into the copy.
    std::vector<int> copyOf(tree.objects.size(), -1), order;
    std::vector<int> stack{named};
    while (!stack.empty()) {
        const int n = stack.back();
        stack.pop_back();
        copyOf[size_t(n)] = root + 1 + int(order.size());
        order.push_back(n);
        const auto& o = tree.objects[size_t(n)];
        if (o.sibling >= 0) stack.push_back(o.sibling);
        if (o.child >= 0) stack.push_back(o.child);
    }
    auto moved = [&](int n) { return n >= 0 ? copyOf[size_t(n)] : -1; };
    float radius = 0;
    for (int source : order) {
        scene::Node n = sc.nodes[size_t(source)];
        n.parent = tree.objects[size_t(source)].parent < 0 ? root : moved(n.parent);
        n.child = moved(n.child), n.sibling = moved(n.sibling), n.distantNode = moved(n.distantNode);
        for (int& bone : n.bones) bone = copyOf[size_t(bone)] >= 0 ? copyOf[size_t(bone)] : bone;
        n.dirty = true;
        if (n.parent == root) radius = std::max(radius, n.radius + std::sqrt(scene::Dot(n.local.Row(3), n.local.Row(3))));
        sc.nodes.push_back(std::move(n));
    }
    sc.nodes[size_t(root)].child = root + 1;
    sc.nodes[size_t(root)].radius = radius;
    for (float& d : sc.nodes[size_t(root)].dims) d = radius;
    return root;
}

int LevelScene::place(const World& world, scene::Scene& sc) const {
    int objects = 0;
    bool level = false;
    for (const auto& chunk : world.chunks) {
        uint32_t mesh = 0;
        Matrix matrix{};
        if (chunk.tag == WorldTag("WRLD")) {
            WLDWorld w;
            if (!ReadRecord(chunk.data, w)) return -1;
            // CBuilding::InitInstance 0x7db820: every sibling that is a tile of the level is an object of its own
            for (int n = tree.findMesh(w.mesh); n >= 0; n = tree.objects[size_t(n)].sibling) {
                level = true;
                if (tree.objects[size_t(n)].flags & Object::kLevelTile) sc.AddObject(n, 1), ++objects;
            }
        } else if (chunk.tag == WorldTag("PROP") || chunk.tag == WorldTag("VHCL") || chunk.tag == WorldTag("SWPN")) {
            WLDProp p;
            if (!ReadRecord(chunk.data, p)) return -1;
            mesh = p.mesh, matrix = p.matrix;
        } else if (chunk.tag == WorldTag("APRP")) {
            WLDAnimProp p;
            if (!ReadRecord(chunk.data, p)) return -1;
            mesh = p.mesh, matrix = p.matrix;
        }
        if (const int node = mesh ? placeMesh(mesh, matrix, sc) : -1; node >= 0) sc.AddObject(node, 1), ++objects;
    }
    return level ? objects : -1;
}
}  // namespace fswth::import
