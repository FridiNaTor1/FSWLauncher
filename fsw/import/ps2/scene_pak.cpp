#include "import/ps2/scene_pak.h"
#include "main/level.h"
#ifndef __vita__
#include "prepared/level.h"
#endif

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "import/ps2/gs_memory.h"
#include "import/ps2/layer.h"
#include "import/ps2/mesh_records.h"
#include "import/ps2/shadow_records.h"
#include "import/ps2/texture.h"
#include "interface/crc.h"
#include "render/display_list.h"
#include "render/mesh_batch.h"
#include "render/mesh_indices.h"

namespace fsw {

namespace {

constexpr uint32_t kPDMA = 0x414d4450, kSTRM = 0x4d525453;

struct Reader {
    const PakView& pak;
    bool Has(uint32_t off, size_t n) const { return off != 0 && size_t(off) + n <= pak.MainSize(); }
    uint32_t U32(uint32_t off) const {
        uint32_t v;
        std::memcpy(&v, pak.Main() + off, 4);
        return v;
    }
    uint16_t U16(uint32_t off) const {
        uint16_t v;
        std::memcpy(&v, pak.Main() + off, 2);
        return v;
    }
    float F32(uint32_t off) const {
        float v;
        std::memcpy(&v, pak.Main() + off, 4);
        return v;
    }
};

// The texture-block record of an XBVertexBuffer, or nullptr
const uint8_t* VbRecord(const PakView& pak, const Reader& rd, uint32_t vb, size_t* limit) {
    if (!rd.Has(vb, 0x2c)) return nullptr;
    const uint32_t off = rd.U32(vb + 0x1c);
    if (size_t(off) + 32 > pak.TextureBlockSize()) return nullptr;
    *limit = pak.TextureBlockSize() - off;
    return pak.TextureBlock() + off;
}

// XBRenderCookie::SetupRecord 0x4003d0: where a vertex buffer of format `f` keeps each stream (byte offsets within a
// vertex, -1: absent). The streams follow one another: position (bit 0: 4 floats, else 3; bit 1: blend data after
// it; bits 16 / 18: none), normal (bit 2; bit 19: 3 bytes), diffuse (bit 4; bit 20: 3 bytes), specular (bit 5; bit
// 21: 3 bytes), the texture sets (bits 8..11 the count; set i: bit 12 + i three coordinates, bit 24 + i shorts)
struct XBStreams {
    int pos = -1, diffuse = -1, specular = -1;
    int uv[4] = {-1, -1, -1, -1};
    int size = 0;
};
XBStreams XBVertexLayout(uint32_t f) {
    XBStreams st;
    int off = 0;
    if (f & 1) {
        st.pos = off, off += 0x10;
    } else if (f & 2) {
        if (!(f & 0x40000)) st.pos = off, off += 0xc;
        off += 5;
    } else if (!(f & 0x10000) && !(f & 0x40000)) {
        st.pos = off, off += 0xc;
    }
    if (f & 4) off += (f & 0x80000) ? 3 : 0xc;
    if (f & 0x10) st.diffuse = off, off += (f & 0x100000) ? 3 : 4;
    if (f & 0x20) st.specular = off, off += (f & 0x200000) ? 3 : 4;
    const uint32_t sets = (f & 0xf00) >> 8;
    for (uint32_t i = 0; i < sets; ++i) {
        const bool three = (f >> (12 + i) & 1) != 0, shorts = (f >> (24 + i) & 1) != 0;
        if (i < 4) st.uv[i] = off;
        off += three ? (shorts ? 8 : 0xc) : (shorts ? 4 : 8);
    }
    off += int((f & 0xc0) >> 6) * 0xc;
    if (f & 0x20000) off += 0xf;
    st.size = off;
    return st;
}

// RenderXBoxMesh 0x4065a8's immediate triangle list (cookie +4 type 5, the vertex buffers' data at XBVertexBuffer
// +0x24: the texture block at +0x1c in the pak): per vertex the position, the colour (0xffffffff, or the diffuse word
// / its three bytes B G R with alpha 0xff; times the specular bytes / 255) and the first texture set ((s + 0.5) x 32
// / 65535 for shorts). `flags` is the descriptor's +0xc, which RenderXBoxMesh reads for the streams it uses.
bool DecodeXBoxMesh(const PakView& pak, const Reader& rd, uint32_t desc, uint32_t cookie, scene::XBoxMesh* out,
                    std::string* error) {
    const uint32_t flags = rd.U32(desc + 0xc);
    const uint32_t nvb = rd.U32(cookie + 0x10);
    if (rd.U32(cookie + 4) != 5) return false;  // (type 2: the line lists, not drawn yet)
    if (nvb < 1 || nvb > 3) return *error = "xbox mesh: vertex buffer count", false;
    const uint32_t count = rd.U32(desc + 0x14) & 0x1ffff;
    struct Stream {
        const uint8_t* base = nullptr;
        int stride = 0;
    } pos, diffuse, specular, uv;
    bool posFloat = false;
    // SetupRecord runs from the last buffer to the first; the texture sets are numbered in that order
    for (int b = int(nvb) - 1; b >= 0; --b) {
        const uint32_t f = rd.U32(cookie + 0x1c + uint32_t(b) * 4);
        const int stride = rd.U16(cookie + 0x18 + uint32_t(b) * 2);
        size_t limit = 0;
        const uint8_t* data = VbRecord(pak, rd, rd.U32(cookie + 0x24 + uint32_t(b) * 4), &limit);
        const XBStreams l = XBVertexLayout(f);
        if (!data || stride < l.size || size_t(stride) * count > limit)
            return *error = "xbox mesh: vertex buffer outside the texture block", false;
        if (l.pos >= 0) pos = {data + l.pos, stride}, posFloat = true;
        if (l.diffuse >= 0) diffuse = {data + l.diffuse, stride};
        if (l.specular >= 0) specular = {data + l.specular, stride};
        if (l.uv[0] >= 0 && !uv.base) uv = {data + l.uv[0], stride};
    }
    if (!pos.base || !posFloat) return *error = "xbox mesh: no float positions", false;
    out->type = rd.U32(desc + 0x10);
    out->vertices.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        scene::ImmediateVertex& v = out->vertices[i];
        float p[3];
        std::memcpy(p, pos.base + size_t(i) * pos.stride, sizeof p);
        v.pos = {p[0], p[1], p[2]};
        uint8_t c[4] = {0xff, 0xff, 0xff, 0xff};  // the BGRA bytes
        if ((flags & 0x10) && diffuse.base) {
            const uint8_t* d = diffuse.base + size_t(i) * diffuse.stride;
            if (flags & 0x100000) c[2] = d[0], c[1] = d[1], c[0] = d[2], c[3] = 0xff;
            else std::memcpy(c, d, 4);
        }
        if ((flags & 0x20) && specular.base) {
            const uint8_t* sp = specular.base + size_t(i) * specular.stride;
            uint8_t k[4];
            if (flags & 0x200000) k[2] = sp[0], k[1] = sp[1], k[0] = sp[2], k[3] = 0xff;
            else std::memcpy(k, sp, 4);
            for (int j = 0; j < 4; ++j) c[j] = uint8_t(unsigned(c[j]) * k[j] / 0xff);
        }
        v.colour = uint32_t(c[0]) | uint32_t(c[1]) << 8 | uint32_t(c[2]) << 16 | uint32_t(c[3]) << 24;
        if ((flags & 0xf00) && uv.base) {
            const uint8_t* t = uv.base + size_t(i) * uv.stride;
            if (flags & 0x1000000) {
                int16_t sh[2];
                std::memcpy(sh, t, sizeof sh);
                v.u = ((float(sh[0]) + 0.5f) * 32.0f) / 65535.0f;
                v.v = ((float(sh[1]) + 0.5f) * 32.0f) / 65535.0f;
            } else {
                float uvf[2];
                std::memcpy(uvf, t, sizeof uvf);
                v.u = uvf[0], v.v = uvf[1];
            }
        }
    }
    const uint32_t ni = rd.U32(desc + 0x18);
    if (ni) {
        const uint32_t ix = rd.U32(cookie + 0x14);
        const uint32_t data = rd.Has(ix, 4) ? rd.U32(ix) : 0;
        if (!rd.Has(data, size_t(ni) * 2)) return *error = "xbox mesh: indices outside the main block", false;
        out->indices.resize(ni);
        std::memcpy(out->indices.data(), pak.Main() + data, size_t(ni) * 2);
        for (uint16_t x : out->indices)
            if (x >= count) return *error = "xbox mesh: index past the vertices", false;
    }
    return true;
}

// two decodes of one record give the same geometry (vertices, triangles and runs)
bool SameGeometry(const scene::MeshGeometry& a, const scene::MeshGeometry& b) {
    if (a.skinned != b.skinned || a.vertices.size() != b.vertices.size() || a.indices != b.indices ||
        a.runs.size() != b.runs.size())
        return false;
    for (size_t i = 0; i < a.runs.size(); ++i)
        if (a.runs[i].first != b.runs[i].first || a.runs[i].count != b.runs[i].count || a.runs[i].culled != b.runs[i].culled)
            return false;
    return a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof a.vertices[0]) == 0;
}

scene::SceneTexture MakeTexture(const MMI::TEXTURE& tex, const MMI::LayerSetup& setup, std::string* error,
                                const PakView* pak = nullptr, int index = -1) {
    scene::SceneTexture st;
#ifdef __vita__
    // Only the unmodified source can share the UI handle. CLUT edits and
    // separate lightmaps below still build their own images.
    auto* level = CurrentLevel();
    if (level && pak == &level->pak && unsigned(index) < level->textures.size()) {
        st.id = render::Textures().retain(level->textures[index]);
    }
#else
    if (pak && prepared::current(*pak) && unsigned(index) < CurrentLevel()->textures.size())
        st.id = render::Textures().retain(CurrentLevel()->textures[index]);
#endif
    if (!st.id) {
        fsw::gs::LocalMemory gs;
        MMI::DecodedTexture d = MMI::DecodeTexture(tex, gs);
        if (!d.error.empty()) {
            if (error) *error = d.error;
            return st;
        }
        const int width = d.levels[0].width, height = d.levels[0].height;  // an override's own size
        std::vector<std::vector<uint32_t>> levels;
        for (auto& l : d.levels) levels.push_back(std::move(l.rgba));
        st.id = render::Textures().create(width, height, std::move(levels));
    }
    st.sampling.levels = tex.mips ? tex.mips : 1;
    st.width = tex.width;
    st.height = tex.height;
    st.sampling.filter = setup.filter;
    st.sampling.l = setup.l;
    st.sampling.k = setup.k;
    return st;
}

}  // namespace

bool MakeSurfaceTexture(const PakView& pak, int surface, scene::Scene* sc, std::string* error) {
    if (!sc || surface < 0 || size_t(surface) >= sc->textures.size()) {
        if (error) *error = "no such surface";
        return false;
    }
    if (sc->textures[size_t(surface)].id) return true;
    const int ti = surface < pak.SurfaceCount() ? pak.SurfaceTexture(surface) : -1;
    if (ti < 0) {
        if (error) *error = "no texture";
        return false;
    }
    MMI::CreatedTexture c = MMI::CreatePS2Texture(pak.Texture(ti), pak.TextureBlock(), pak.TextureBlockSize());
    if (!c.error.empty()) {
        if (error) *error = c.error;
        return false;
    }
    sc->textures[size_t(surface)] = MakeTexture(c.tex, c.layer, error, &pak, ti);
    return sc->textures[size_t(surface)].id != 0;
}

bool MakeSurfaceClutOpaque(const PakView& pak, int surface, scene::Scene* sc, float* brightness, std::string* error) {
    const int ti = surface >= 0 && surface < pak.SurfaceCount() ? pak.SurfaceTexture(surface) : -1;
    if (ti < 0) {
        if (error) *error = "no texture";
        return false;
    }
    MMI::CreatedTexture c = MMI::CreatePS2Texture(pak.Texture(ti), pak.TextureBlock(), pak.TextureBlockSize());
    if (!c.error.empty()) {
        if (error) *error = c.error;
        return false;
    }
    const size_t entries = c.tex.type == MMI::TT_T8 ? 256 : c.tex.type == MMI::TT_T4 ? 16 : 0;
    if (!entries || !c.tex.clut || (c.tex.clutBytes && c.tex.clutBytes < entries * 4)) {
        if (error) *error = "the texture has no CLUT";
        return false;
    }
    std::vector<uint8_t> clut(c.tex.clut, c.tex.clut + entries * 4);
    float best = 0.0f;
    for (size_t i = 0; i < entries; ++i) {
        uint8_t* e = &clut[i * 4];
        const float avg = (float(e[0]) / 255.0f + float(e[2]) / 255.0f + float(e[1]) / 255.0f) / 3.0f;
        if (best < avg) best = avg;
        e[3] = 0xff;
    }
    if (brightness) *brightness = best;
    c.tex.clut = clut.data();
    c.tex.clutBytes = clut.size();
    if (sc && size_t(surface) < sc->textures.size()) {
        scene::SceneTexture t = MakeTexture(c.tex, c.layer, error);
        if (!t.id) return false;
        sc->textures[size_t(surface)] = std::move(t);
    }
    return true;
}

int SceneMeshAt(const ScenePakResult& r, uint32_t off) {
    if (off >= r.skinTable && off < r.skinTable + r.skinCount * 0x30 && (off - r.skinTable) % 0x30 == 0)
        return int(r.meshCount + (off - r.skinTable) / 0x30);
    if (off < r.meshTable || off >= r.meshTable + r.meshCount * 0x20 || (off - r.meshTable) % 0x20) return -1;
    return int((off - r.meshTable) / 0x20);
}

int SceneSkinAt(const ScenePakResult& r, uint32_t bindOffset, const scene::Scene& sc, const PakView& pak) {
    (void)sc;
    for (uint32_t i = 0; i < r.skinCount; ++i) {
        const uint32_t sm = r.skinTable + i * 0x30;
        uint32_t b;
        std::memcpy(&b, pak.Main() + sm + 0x28, 4);
        if (b == bindOffset) return int(r.meshCount + i);
    }
    return -1;
}

int SceneNodeAt(const ScenePakResult& r, uint32_t off) {
    for (size_t i = 0; i < r.nodeOffset.size(); ++i)
        if (r.nodeOffset[i] == off) return int(i);
    return -1;
}

void RecordPakNames(const PakView& pak) {
    if (pak.Pc()) {
        for (auto name : pak.Pc()->names()) CalcStrCRC(name.data());
        return;
    }
    const uint32_t count = pak.Header(0x17c), off = pak.Header(0x180);
    size_t p = off;
    for (uint32_t i = 0; i < count && p < pak.MainSize(); ++i) {
        const char* s = reinterpret_cast<const char*>(pak.Main() + p);
        const size_t n = strnlen(s, pak.MainSize() - p);
        if (p + n >= pak.MainSize()) break;
        CalcStrCRC(s);
        p += n + 1;
    }
}

ScenePakResult BuildScene(const PakView& pak, scene::Scene* sc, bool withTextures, bool addRoots) {
    RecordPakNames(pak);
    ScenePakResult res;
    Reader rd{pak};
    const uint32_t surfaces = pak.Header(0xa4);
    // the object tables: ZeroObject (0x80, +0xac / +0x124) and the two derived kinds that follow it (0xa0, +0xb0 /
    // +0x128; 0xc0, +0xb4 / +0x12c), then CWindows (0xb0, +0xb8 / +0x130), CCSGLoc (0xb0, +0xbc / +0x134) and
    // CCSGObject (0xd0, +0xc0 / +0x138): the vehicle props' children, which CreateHKFromObject also walks; one tree
    // across them
    struct Table {
        uint32_t base, count, size;
    } tables[6] = {{pak.Header(0xac), pak.Header(0x124), 0x80}, {pak.Header(0xb0), pak.Header(0x128), 0xa0},
                   {pak.Header(0xb4), pak.Header(0x12c), 0xc0}, {pak.Header(0xb8), pak.Header(0x130), 0xb0},
                   {pak.Header(0xbc), pak.Header(0x134), 0xb0}, {pak.Header(0xc0), pak.Header(0x138), 0xd0}};
    uint32_t count = 0;
    for (const Table& t : tables) {
        if (t.count && !rd.Has(t.base, size_t(t.count) * t.size)) {
            res.error = "object table outside the main block";
            return res;
        }
        count += t.count;
    }
    sc->nodes.assign(count, scene::Node{});
    res.nodeOffset.resize(count);
    auto nodeIndex = [&](uint32_t off) -> int {
        int first = 0;
        for (const Table& t : tables) {
            if (off >= t.base && off < t.base + t.count * t.size && (off - t.base) % t.size == 0)
                return first + int((off - t.base) / t.size);
            first += int(t.count);
        }
        return -1;
    };
    std::map<uint32_t, int> materialIndex;
    sc->textures.clear();
    sc->textures.resize(size_t(pak.SurfaceCount()));
    std::vector<bool> surfaceTried(sc->textures.size(), false);
    // the surfaces' name IDs (XBSurface 0xc0 bytes, +4: ZeroObject::ReplaceTexture matches them)
    sc->surfaceNames.assign(sc->textures.size(), 0);
    for (size_t s = 0; s < sc->surfaceNames.size(); ++s)
        if (rd.Has(surfaces + uint32_t(s) * 0xc0, 8)) sc->surfaceNames[s] = rd.U32(surfaces + uint32_t(s) * 0xc0 + 4);
    auto surface = [&](int s) {
        if (s < 0 || size_t(s) >= sc->textures.size()) return;
        if (surfaceTried[size_t(s)] || !withTextures) return;
        surfaceTried[size_t(s)] = true;
        const int ti = pak.SurfaceTexture(s);
        if (ti < 0) return;
        MMI::CreatedTexture c = MMI::CreatePS2Texture(pak.Texture(ti), pak.TextureBlock(), pak.TextureBlockSize());
        if (!c.error.empty()) return;
        sc->textures[size_t(s)] = MakeTexture(c.tex, c.layer, nullptr, &pak, ti);
    };
    auto material = [&](uint32_t mat) -> int {
        if (!rd.Has(mat, 0xbc)) return -1;
        auto f = materialIndex.find(mat);
        if (f != materialIndex.end()) return f->second;
        scene::MaterialDesc d;
        d.nameCrc = rd.U32(mat + 4);
        d.surfaceCount = int(rd.U32(mat + 0x28));
        d.colour = rd.U32(mat + 0x54);
        d.b5c = pak.Main()[mat + 0x5c];
        d.type = pak.Main()[mat + 0x5d];
        d.b5e = pak.Main()[mat + 0x5e];
        d.b5f = pak.Main()[mat + 0x5f];
        d.w60 = rd.U32(mat + 0x60);
        // ConstructMaterial's surface count: up to the last non-null pointer of +0x44..+0x50 (Setup tests it)
        d.textured = false;
        for (uint32_t i = 0; i < 4; ++i) d.textured |= rd.U32(mat + 0x44 + i * 4) != 0;
        // XBVideo::ConstructMaterial 0x403cc0: a material whose name (InvertCRC) contains "evm_" is constructed as
        // the Env class (0x11); the names are known from the level's name list (RecordPakNames)
        if (const char* nm = InvertCRC(d.nameCrc))
            if (std::strstr(nm, "evm_")) d.type = 0x11;
        scene::SceneMaterial sm;
        sm.m = scene::CreateMaterial(d);
        sm.surfaceCount = d.surfaceCount < 4 ? (d.surfaceCount > 0 ? d.surfaceCount : 0) : 4;
        // XBEnvMaterial::Create: lighting mode 1 appends a null surface (one more layer)
        if (d.type == 0x11 && (d.b5c & 3) == 1 && sm.surfaceCount < 4) ++sm.surfaceCount;
        for (int i = 0; i < sm.surfaceCount; ++i) {
            const uint32_t sp = rd.U32(mat + 0x44 + uint32_t(i) * 4);
            if (sp >= surfaces && (sp - surfaces) % 0xc0 == 0 && int((sp - surfaces) / 0xc0) < pak.SurfaceCount()) {
                sm.surfaces[i] = int((sp - surfaces) / 0xc0);
                surface(sm.surfaces[i]);
            }
        }
        // the Env class's environment map, the second surface (EVM_texture_*): the PS2 build never draws it, the PC
        // build does (scene.h SceneMaterial::envSurface, the "PC art" option)
        if (d.type == 0x11 && (d.b5c & 3) != 1 && sm.surfaceCount >= 2 && sm.surfaces[1] >= 0) sm.envSurface = 1;
        sc->materials.push_back(sm);
        const int idx = int(sc->materials.size()) - 1;
        materialIndex[mat] = idx;
        return idx;
    };
    // the mesh records, decoded once (import/ps2/mesh_records.h); a record shared by several drawables is decoded
    // once per colour stream, its geometry kept once per distinct result (a drawable's stream can carry more than
    // colours: the lightmapped instances' streams place each instance's lightmap coordinates)
    std::map<const uint8_t*, std::vector<std::shared_ptr<const scene::MeshGeometry>>> geometryOf;
    struct Decoded {
        std::shared_ptr<const scene::MeshColours> colours;
        size_t geometry = 0;  // index into geometryOf[record]
    };
    std::map<std::pair<const uint8_t*, const uint8_t*>, Decoded> coloursOf;
    std::map<const uint8_t*, std::shared_ptr<const scene::ShadowVolumeGeometry>> shadowOf;
    auto decode = [&](scene::Primitive& p, const uint8_t* rec, size_t limit, bool chain, const uint8_t* strm,
                      size_t strmLimit) {
        const int type = rec[0xc] | rec[0xd] << 8;
        if (type == 2) {  // a skinned shadow volume (DrawSkinnedShadowVol): vertices +0x14, then the commands
            const size_t nq = size_t(rec[0x10] | rec[0x11] << 8);
            if (0x14 + nq * 16 > limit) {
                p.error = "shadow volume: vertices past the record";
                return;
            }
            auto& known = shadowOf[rec];
#ifndef __vita__
            if (!known && p.shadow) {
                known = p.shadow;
                ++res.shadowVolumes;
            }
#endif
            if (!known) {
                auto g = std::make_shared<scene::ShadowVolumeGeometry>();
                import::ps2::ShadowRecordStats sst;
                if (!import::ps2::DecodeShadowVolumeRecord(rec + 0x14, nq * 16, rec + 0x14 + nq * 16,
                                                           limit - 0x14 - nq * 16, g.get(), &p.error, &sst))
                    return;
                ++res.shadowVolumes;
                res.shadowCountMismatches += sst.countMismatches;
                known = std::move(g);
            }
            p.shadow = known;
            p.kind = scene::PrimitiveKind::ShadowVolume;
            return;
        }
        const auto key = std::make_pair(rec, type == 0 && chain ? strm : nullptr);
        auto c = coloursOf.find(key);
        if (c != coloursOf.end()) {
            p.geometry = geometryOf[rec][c->second.geometry];
            p.colours = c->second.colours;
            p.kind = type == 1 ? scene::PrimitiveKind::Skinned : scene::PrimitiveKind::Static;
            return;
        }
        auto& known = geometryOf[rec];
        auto geometryIndex = [&](const scene::MeshGeometry& g) {
            size_t gi = 0;
            while (gi < known.size() && !SameGeometry(*known[gi], g)) ++gi;
            return gi;
        };
#ifndef __vita__
        if (p.geometry) {
            // First-use ordering and colour-dependent compaction can
            // split instances. Compare the final streams before sharing.
            const size_t gi = geometryIndex(*p.geometry);
            if (gi == known.size()) known.push_back(p.geometry);
            else p.geometry = known[gi];
            coloursOf[key] = {p.colours, gi};
            return;
        }
#endif
        auto geo = std::make_shared<scene::MeshGeometry>();
        auto col = std::make_shared<scene::MeshColours>();
        bool ok = false;
        if (type == 0) {
            ok = import::ps2::DecodeStaticRecord(rec, limit, chain, strm, strmLimit, geo.get(), col.get(), &p.error);
        } else if (type == 1) {
            // XBVertexBuffer::XBVertexBuffer: +0x10 u16 vertex qwords, the vertices at +0x14 (MESH+0x24), the
            // commands right after them (MESH+0x28)
            const size_t nq = size_t(rec[0x10] | rec[0x11] << 8);
            if (0x14 + nq * 16 > limit) p.error = "skin: vertices past the record";
            else
                ok = import::ps2::DecodeSkinnedRecord(rec + 0x14, limit - 0x14, rec + 0x14 + nq * 16,
                                                      limit - 0x14 - nq * 16, geo.get(), col.get(), &p.error);
        } else {
            p.error = "mesh record type " + std::to_string(type);
        }
        if (!ok) return;
        // Instance colours can split an otherwise identical vertex pair.
        // Compare the resulting geometry only after remapping this stream.
        if (type == 0 && render::meshBatchLimit &&
            !render::CompactMeshVertices(geo->vertices, col->rgba, geo->indices)) {
            p.error = "invalid static mesh indices or colours";
            return;
        }
        const size_t gi = geometryIndex(*geo);
        if (gi == known.size()) {
            geo->vertices.shrink_to_fit();
            geo->indices.shrink_to_fit();
            geo->runs.shrink_to_fit();
            // On the handheld the first visibility pass needs the box.
            // Read the final compacted positions while they are hot.
            if (type == 0 && render::clipRigidMeshes) geo->measureBounds();
            known.push_back(std::move(geo));
        }
        col->rgba.shrink_to_fit();
        p.geometry = known[gi];
        p.colours = col;
        coloursOf[key] = {std::move(col), gi};
        p.kind = type == 1 ? scene::PrimitiveKind::Skinned : scene::PrimitiveKind::Static;
    };
    auto mesh = [&](uint32_t me) {
        scene::Mesh m;
        m.flags = rd.U32(me + 0x1c);
        const uint32_t n = rd.U16(me + 0x10), descs = rd.U32(me + 0x14), mats = rd.U32(me + 0xc);
        for (uint32_t j = 0; j < n; ++j) {
            if (!rd.Has(descs + j * 4, 4) || !rd.Has(mats + j * 4, 4)) break;
            const uint32_t desc = rd.U32(descs + j * 4), mat = rd.U32(mats + j * 4);
            if (desc) res.descriptors.emplace(desc, std::make_pair(int(sc->meshes.size()), int(m.prims.size())));
            scene::Primitive p;
            p.material = material(mat);
#ifndef __vita__
            // Consume one record per descriptor, including empty and immediate
            // slots. Use the same source identities below for buffer sharing.
            if (auto* level = prepared::current(pak)) level->primitive(p);
#endif
            if (rd.Has(desc, 0x20)) {
                p.descFlags = rd.U32(desc + 0xc);
                p.lighting = uint16_t(rd.U32(desc + 0x14) >> 17 & 0x3fff);
                const uint32_t cookie = rd.U32(desc + 0x1c);
                if (rd.Has(cookie, 0x30) && rd.U32(cookie + 0xc) == 0) {
                    const uint32_t vbn = rd.U32(cookie + 0x10);
                    if (vbn >= 1 && vbn <= 3) {
                        const uint32_t vb = rd.U32(cookie + 0x24 + (vbn - 1) * 4);
                        size_t limit = 0;
                        const uint8_t* rec = VbRecord(pak, rd, vb, &limit);
                        uint32_t magic = 0;
                        if (rec) std::memcpy(&magic, rec, 4);
                        const uint8_t* crec = nullptr;
                        size_t climit = 0;
                        if (vbn >= 2) {
                            const uint32_t cvb = rd.U32(cookie + 0x24);
                            const uint8_t* c = VbRecord(pak, rd, cvb, &climit);
                            uint32_t cm = 0;
                            if (c) std::memcpy(&cm, c, 4);
                            if (c && cm == kSTRM) crec = c;
                        }
                        if (rec && magic == kPDMA) decode(p, rec, limit, pak.Main()[vb + 0xc] != 0, crec, climit);
                    }
                } else if (rd.Has(cookie, 0x30) && int32_t(rd.U32(cookie + 0xc)) > 0) {
                    // RenderXBoxMesh's own buffers (vehicle window panes)
                    auto xb = std::make_shared<scene::XBoxMesh>();
                    if (DecodeXBoxMesh(pak, rd, desc, cookie, xb.get(), &p.error)) {
                        p.xbox = std::move(xb);
                        p.kind = scene::PrimitiveKind::Immediate;
                    }
                }
            }
            m.prims.push_back(p);
        }
        sc->meshes.push_back(std::move(m));
    };
    // every ZeroMesh of the table (0x20 each, +0x94 / +0x10c), in table order
    res.meshTable = pak.Header(0x94);
    res.meshCount = pak.Header(0x10c);
    if (res.meshCount && !rd.Has(res.meshTable, size_t(res.meshCount) * 0x20)) {
        res.error = "mesh table outside the main block";
        return res;
    }
    sc->meshes.clear();
    for (uint32_t i = 0; i < res.meshCount; ++i) mesh(res.meshTable + i * 0x20);
    // the ZeroSkinMesh table (0x30 each, +0x98 / +0x110) after them: the ZeroMesh part, the bone list (+0x20: the
    // bone objects, relocated pointers in the pak), +0x24 count, +0x28 the bind matrices (precomputed:
    // ZeroSkinMesh::PostProcess's mesh world x inverse bone world)
    res.skinTable = pak.Header(0x98);
    res.skinCount = pak.Header(0x110);
    if (res.skinCount && !rd.Has(res.skinTable, size_t(res.skinCount) * 0x30)) {
        res.error = "skin mesh table outside the main block";
        return res;
    }
    std::vector<std::vector<uint32_t>> skinBoneOffsets(res.skinCount);
    for (uint32_t i = 0; i < res.skinCount; ++i) {
        const uint32_t sm = res.skinTable + i * 0x30;
        mesh(sm);
        scene::Mesh& m = sc->meshes.back();
        m.skin = true;
        const uint32_t n = rd.U16(sm + 0x24), list = rd.U32(sm + 0x20), bind = rd.U32(sm + 0x28);
        if (!rd.Has(list, size_t(n) * 4) || !rd.Has(bind, size_t(n) * 64)) continue;
        for (uint32_t b = 0; b < n; ++b) {
            skinBoneOffsets[i].push_back(rd.U32(list + b * 4));
            float f[16];
            std::memcpy(f, pak.Main() + bind + b * 64, sizeof f);
            m.bind.push_back(scene::Mat4::FromFloats(f));
        }
    }

    uint32_t ni = 0;
    uint8_t table = 0;
    for (const Table& t : tables) {
        for (uint32_t j = 0; j < t.count; ++j, ++ni) {
            const uint32_t o = t.base + j * t.size;
            res.nodeOffset[ni] = o;
            scene::Node& n = sc->nodes[ni];
            n.nameCrc = rd.U32(o + 4);
            n.parent = nodeIndex(rd.U32(o + 0xc));
            n.child = nodeIndex(rd.U32(o + 0x10));
            n.sibling = nodeIndex(rd.U32(o + 0x14));
            n.mesh = SceneMeshAt(res, rd.U32(o + 0x18));
            n.flags = rd.U32(o + 0x1c);
            float f[16];
            std::memcpy(f, pak.Main() + o + 0x20, sizeof f);
            n.local = scene::Mat4::FromFloats(f);
            n.local.m[3][3] = 1.0f;
            for (int k = 0; k < 3; ++k) n.dims[k] = rd.F32(o + 0x60 + uint32_t(k) * 4);
            n.radius = rd.F32(o + 0x6c);
            n.dirty = true;
            n.objectTable = table;
            if (t.size >= 0xa0) {
                n.health = int16_t(rd.U16(o + 0x90));
                n.maxHealth = int16_t(rd.U16(o + 0x92));
            }
        }
        ++table;
    }
    // the skin meshes' bones as depth-first indices from the root of the (first) object using the mesh, as
    // ZeroSkinMesh::PostProcess finds them again in a clone; the template objects get their bones bound
    for (uint32_t i = 0; i < count; ++i) {
        const int mi = sc->nodes[i].mesh;
        if (mi < int(res.meshCount) || mi >= int(res.meshCount + res.skinCount)) continue;
        scene::Mesh& m = sc->meshes[size_t(mi)];
        const auto& offs = skinBoneOffsets[size_t(mi) - res.meshCount];
        if (m.boneIndex.empty() && !offs.empty()) {
            int root = int(i);
            while (sc->nodes[size_t(root)].parent >= 0) root = sc->nodes[size_t(root)].parent;
            std::vector<int> order, stack{root};
            while (!stack.empty()) {
                const int c = stack.back();
                stack.pop_back();
                order.push_back(c);
                std::vector<int> kids;
                for (int k = sc->nodes[size_t(c)].child; k >= 0 && kids.size() < count; k = sc->nodes[size_t(k)].sibling)
                    kids.push_back(k);
                for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
            }
            for (uint32_t off : offs) {
                const int bn = nodeIndex(off);
                int idx = -1;
                for (size_t k = 0; k < order.size(); ++k)
                    if (order[k] == bn) idx = int(k);
                m.boneIndex.push_back(idx);
            }
        }
        sc->BindSkin(int(i));
    }
    if (addRoots)
        for (uint32_t i = 0; i < count; ++i)
            if (sc->nodes[i].parent < 0) {
                sc->AddObject(int(i));
                ++res.roots;
            }
    res.ok = true;
    return res;
}

bool LoadSceneLightmap(std::span<const uint8_t> file, scene::Scene* sc, std::string* error) {
    constexpr size_t kClut = 0xe4, kPixels = 0x4e4, kSide = 512;
    if (file.size() < kPixels + kSide * kSide) {
        if (error) *error = "lightmap file too short";
        return false;
    }
    MMI::TEXTURE t;
    t.flags = 0;  // not pre-swizzled (flag 0x40 cleared)
    t.width = t.height = uint16_t(kSide);
    t.type = MMI::TT_T8H;
    t.mips = 1;
    t.pixels = file.data() + kPixels;
    t.pixelBytes = kSide * kSide;
    t.clut = file.data() + kClut;
    t.clutBytes = 0x400;
    MMI::FillPS2Fields(t);
    MMI::LayerSetup setup;
    std::string err;
    scene::SceneTexture st = MakeTexture(t, setup, &err);
    if (!st.id) {
        if (error) *error = "lightmap: " + err;
        return false;
    }
    sc->lightmap = std::move(st);
    return true;
}

}  // namespace fsw

namespace fsw {

bool LoadAnimationSets(const PakView& pak, std::vector<scene::AnimationSet>* sets, std::string* error) {
    const Reader rd{pak};
    sets->clear();
    auto fail = [&](const char* what, uint32_t at) {
        if (error) {
            char b[96];
            std::snprintf(b, sizeof b, "animation sets: %s at 0x%x", what, at);
            *error = b;
        }
        return false;
    };
    // offsets, not pointers yet: 0 is the start of the main block (set 4 of Train1 has its bones there); a count
    // says whether a table exists
    auto fits = [&](uint32_t off, size_t n) { return size_t(off) + n <= pak.MainSize(); };
    const auto* pcPak = pak.Pc();
    const auto ref = [&](uint32_t off) {
        return pcPak ? pcPak->mainOffset(rd.U32(off)) : rd.U32(off);
    };
    const uint32_t table = pcPak ? pcPak->tableOffset(pc::Pak::Animation) : pak.Header(0xdc);
    const uint32_t count = pcPak ? pcPak->count(pc::Pak::Animation) : pak.Header(0x154);
    const uint32_t stride = pcPak ? 0x30 : 0x1c;
    if (count == 0) return true;
    if (!fits(table, size_t(count) * 0x18)) return fail("table", table);
    for (uint32_t s = 0; s < count; ++s) {
        const uint32_t so = table + s * 0x18;
        scene::AnimationSet set;
        const uint32_t anims = ref(so), na = rd.U32(so + 4), bones = ref(so + 0xc), nb = rd.U32(so + 0x10);
        set.id = rd.U32(so + 8);
        if (na && !fits(anims, size_t(na) * stride)) return fail("animations", so);
        if (nb && !fits(bones, size_t(nb) * 0x20)) return fail("bones", so);
        for (uint32_t b = 0; b < nb; ++b) {
            const uint32_t bo = bones + b * 0x20;
            scene::AnimBone ab;
            ab.nameCrc = rd.U32(bo);
            ab.rot = {rd.F32(bo + 4), rd.F32(bo + 8), rd.F32(bo + 0xc), rd.F32(bo + 0x10)};
            ab.pos = {rd.F32(bo + 0x14), rd.F32(bo + 0x18), rd.F32(bo + 0x1c)};
            set.bones.push_back(ab);
        }
        for (uint32_t a = 0; a < na; ++a) {
            const uint32_t ao = anims + a * stride, co = ao + 4;
            scene::Animation an;
            an.nameCrc = rd.U32(ao);
            const uint32_t tracks = ref(co), nt = rd.U32(co + 4);
            const uint32_t events = ref(ao + stride - 8), ne = rd.U32(ao + stride - 4);
            an.duration = rd.F32(co + 0xc);
            if (nt && !fits(tracks, size_t(nt) * 0x14)) return fail("tracks", ao);
            if (ne && !fits(events, size_t(ne) * 0xc)) return fail("events", ao);
            an.tracks.reserve(nt);
            for (uint32_t t = 0; t < nt; ++t) {
                const uint32_t to = tracks + t * 0x14;
                scene::AnimTrack tr;
                tr.scale = rd.F32(to + 0x10);
                const uint32_t rk = tr.scale < 0 ? rd.U32(to) : ref(to), nr = rd.U32(to + 4);
                const uint32_t pk = ref(to + 8), np = rd.U32(to + 0xc);
                // CAnimation::PostPostLoad(0, texture block): a negative scale bases the rotation keys on the
                // texture block
                const uint8_t* rbase = tr.scale < 0 ? pak.TextureBlock() : pak.Main();
                const size_t rsize = tr.scale < 0 ? pak.TextureBlockSize() : pak.MainSize();
                if (nr && (size_t(rk) + size_t(nr) * 8 > rsize)) return fail("rotation keys", to);
                if (np && !fits(pk, size_t(np) * 6)) return fail("position keys", to);
                // PC CAnimTrack::GetRotation 0x1043e190. Negative-scale
                // tracks share DXT5 blocks with a texture. Each block
                // contributes its alpha half only, and counts as two slots.
                const bool interleaved = pcPak && tr.scale < 0;
                if (interleaved && (nr & 1)) return fail("odd PC rotation slots", to);
                const size_t keys = interleaved ? nr / 2 : nr;
                tr.rot.resize(keys * 4);
                if (interleaved) {
                    for (size_t k = 0; k < keys; ++k)
                        std::memcpy(tr.rot.data() + k * 4, rbase + rk + k * 16, 8);
                } else if (nr) std::memcpy(tr.rot.data(), rbase + rk, size_t(nr) * 8);
                tr.pos.resize(size_t(np) * 3);
                if (np) std::memcpy(tr.pos.data(), pak.Main() + pk, size_t(np) * 6);
                an.tracks.push_back(std::move(tr));
            }
            for (uint32_t e = 0; e < ne; ++e) {
                const uint32_t eo = events + e * 0xc;
                an.events.push_back({rd.F32(eo), rd.U32(eo + 4), rd.U32(eo + 8)});
            }
            set.anims.push_back(std::move(an));
        }
        sets->push_back(std::move(set));
    }
    return true;
}

}  // namespace fsw
