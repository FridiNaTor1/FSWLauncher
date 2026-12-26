// See asset_tool.h.
#include "modding/asset_tool.h"

#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "assets/format.h"
#include "assets/languages.h"
#include "assets/overrides.h"
#include "assets/vfs.h"
#include "assets/writer.h"
#include "audio/wav.h"
#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "import/pc/audio.h"
#include "import/pc/files.h"
#include "import/pc/pak.h"
#include "import/pc/scene.h"
#include "main/scene_pak.h"
#include "import/ps2/sound.h"
#include "import/ps2/texture.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/location.h"
#include "main/pakview.h"
#include "media/vag.h"
#include "platform/fs_util.h"
#include "platform/iso9660.h"
#include "platform/sha256.h"
#include "render/display_list.h"
#include "import/ps2/mma.h"
#include "sound/sound_engine.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fsw::modding {
namespace fs = std::filesystem;
namespace {

constexpr const char* kTable = "extracted.tsv";
constexpr const char* kInfo = "assets.ini";

std::string Hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) s += d[p[i] >> 4], s += d[p[i] & 15];
    return s;
}
bool Unhex(const std::string& s, uint8_t out[32]) {
    if (s.size() != 64) return false;
    for (size_t i = 0; i < 32; ++i) {
        auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
        const int hi = v(s[2 * i]), lo = v(s[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = uint8_t(hi << 4 | lo);
    }
    return true;
}
std::string ShaHex(const void* data, size_t size) {
    uint8_t d[32];
    assets::Sha256Of(data, size, d);
    return Hex(d, 32);
}
bool ReadAll(const fs::path& path, std::vector<uint8_t>* out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad();
}
bool WriteAll(const fs::path& path, const void* data, size_t size) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(data), std::streamsize(size));
    return bool(out);
}
std::string Safe(std::string s) {
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.') c = '_';
    return s;
}
std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
uint32_t Rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// One extracted file: what it replaces.
struct Row {
    std::string file, kind, key, sha, info;
};

class Table {
public:
    void add(Row r) { rows.push_back(std::move(r)); }
    bool write(const fs::path& folder) const {
        std::string s = "# file\tkind\tkey\tsha256\tinfo (notes/ASSETS.md section 4)\n";
        for (const Row& r : rows) s += r.file + "\t" + r.kind + "\t" + r.key + "\t" + r.sha + "\t" + r.info + "\n";
        return WriteAll(folder / kTable, s.data(), s.size());
    }
    static bool read(const fs::path& folder, std::vector<Row>* out) {
        std::ifstream in(folder / kTable);
        if (!in) return false;
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            Row r;
            std::string* f[5] = {&r.file, &r.kind, &r.key, &r.sha, &r.info};
            size_t field = 0, start = 0;
            for (size_t i = 0; i <= line.size() && field < 5; ++i)
                if (i == line.size() || (line[i] == '\t' && field < 4)) {
                    *f[field++] = line.substr(start, i - start);
                    start = i + 1;
                }
            if (field >= 4) out->push_back(std::move(r));
        }
        return true;
    }
    std::vector<Row> rows;
};

// ---------------------------------------------------------------- names
// Every printable string of `data` that looks like a file name (has a dot), and its last path component.
void CollectNames(const uint8_t* data, size_t size, std::map<uint32_t, std::string>* names) {
    size_t start = 0;
    for (size_t i = 0; i <= size; ++i) {
        const bool ok = i < size && (std::isalnum(data[i]) || data[i] == '_' || data[i] == '-' || data[i] == '.' ||
                                     data[i] == '/' || data[i] == '\\' || data[i] == ' ');
        if (ok) continue;
        if (i - start >= 4 && i - start < 128) {
            std::string s(reinterpret_cast<const char*>(data + start), i - start);
            if (s.find('.') != std::string::npos) {
                for (std::string n : {s, s.substr(s.find_last_of("/\\") == std::string::npos ? 0 : s.find_last_of("/\\") + 1)}) {
                    while (!n.empty() && n.front() == ' ') n.erase(n.begin());
                    if (n.size() >= 3) names->emplace(CalcLowerCRC(n.c_str()), n);
                }
            }
        }
        start = i + 1;
    }
}

// ---------------------------------------------------------------- logical files
void Walk(const fs::path& root, const std::string& rel, std::vector<std::string>* out) {
    std::vector<std::string> names = assets::List(rel.empty() ? root : root / rel);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        if (rel.empty() && (n == assets::kFolder || n == "mods" || n == "assets.partial")) continue;  // ours, not the game's
        if (n == "fsw_install.ini" || n == ".fsw_install.lock") continue;
        const std::string path = rel.empty() ? n : rel + "/" + n;
        if (assets::IsFile(root / path)) out->push_back(path);
        else Walk(root, path, out);
    }
}
bool ReadLogical(const fs::path& root, const std::string& rel, std::vector<uint8_t>* out) {
    iso::ImageFile f;
    if (!f.open(root / rel)) return false;
    out->resize(size_t(f.size()));
    return out->empty() || f.read(0, out->data(), out->size());
}

// ---------------------------------------------------------------- level paks
struct Level {
    std::string name;  // "Shell", "Chapter1_1"
    fsw::PakView pak;
};
std::vector<std::string> LevelPaks(bool pc, const fs::path& root) {
    std::vector<std::string> paks;
    if (!pc) return fsw::ListFSWPaks();
    for (const std::string& n : assets::List(root / "Chapters"))
        if (Lower(fs::path(n).extension().string()) == ".pak") paks.push_back("Chapters/" + n);
    std::sort(paks.begin(), paks.end());
    return paks;
}
bool LoadLevel(bool pc, const std::string& path, Level* out) {
    out->name = fs::path(path).stem().string();
    return out->pak.Load(pc ? fsw::pc::readFile(path) : fsw::ReadFSWFile(path.c_str()));
}
struct MemFileEntryView {
    uint32_t crc;
    const uint8_t* data;
    size_t size;
};
// The memory files of a pak (as AddPakMemFiles registers them).
std::vector<MemFileEntryView> MemFiles(const fsw::PakView& pak) {
    std::vector<MemFileEntryView> files;
    if (const auto* pc = pak.Pc()) {
        for (const auto& system : pc->fileSystems())
            for (const auto& f : system) files.push_back({f.crc, f.data.data(), f.data.size()});
        return files;
    }
    const size_t mainSize = pak.MainSize();
    for (int h : {0x194, 0x198}) {
        const uint32_t off = pak.Header(h);
        if (off + 4 > mainSize) continue;
        const uint8_t* m = pak.Main() + off;
        const uint32_t n = Rd32(m);
        for (uint32_t i = 0; i < n && off + 4 + (i + 1) * 12 <= mainSize; ++i) {
            const uint8_t* e = m + 4 + i * 12;
            const uint32_t data = Rd32(e + 8), size = Rd32(e + 4);
            if (data > mainSize || size > mainSize - data) continue;
            files.push_back({Rd32(e), pak.Main() + data, size});
        }
    }
    return files;
}

// Surface labels of a PS2 pak's textures (tools/tex-dump): texture index -> the "<name>.tga" string whose id the
// surface has. Only labels; the pak stores ids.
std::map<int, std::string> TextureLabels(const fsw::PakView& pak) {
    std::map<int, std::string> out;
    if (pak.Pc()) return out;
    std::map<uint32_t, std::string> names;
    const uint8_t* m = pak.Main();
    const size_t n = pak.MainSize();
    size_t start = 0;
    for (size_t i = 0; i <= n; ++i) {
        const bool ok = i < n && (std::isalnum(m[i]) || m[i] == '_' || m[i] == '-' || m[i] == '.' || m[i] == ' ');
        if (ok) continue;
        if (i - start >= 5) {
            std::string s(reinterpret_cast<const char*>(m + start), i - start);
            const size_t dot = s.rfind('.');
            if (dot != std::string::npos && dot > 0) {
                const std::string ext = Lower(s.substr(dot + 1));
                if (ext == "tga" || ext == "dds" || ext == "bmp") names.emplace(CalcLowerCRC(s.substr(0, dot).c_str()), s.substr(0, dot));
            }
        }
        start = i + 1;
    }
    const uint32_t count = pak.Header(0x168);
    for (uint32_t k = 0; k < count; ++k) {
        const uint64_t at = uint64_t(pak.Header(0xf0)) + uint64_t(k) * 8;
        if (at + 8 > pak.MainSize()) break;
        const uint8_t* e = pak.Main() + at;
        const uint32_t id = Rd32(e);
        const int s = pak.FindSurfaceById(id);
        if (s < 0) continue;
        const int t = pak.SurfaceTexture(s);
        auto it = names.find(id);
        if (t >= 0 && it != names.end()) out.emplace(t, it->second);
    }
    return out;
}

// A texture of a pak: its key and how to decode the original.
struct TexRef {
    uint8_t key[32];
    int index;
};
std::vector<TexRef> PakTextures(const fsw::PakView& pak) {
    std::vector<TexRef> out;
    if (const auto* pc = pak.Pc()) {
        for (uint32_t i = 0; i < pc->count(fsw::pc::Pak::Texture); ++i) {
            fsw::pc::Bytes data;
            uint32_t packed = 0;
            TexRef r{{}, int(i)};
            if (pc->textureData(i, &data, &packed) && fsw::pc::textureKey(data, packed, pc->xbox(), r.key)) out.push_back(r);
        }
        return out;
    }
    for (int i = 0; i < pak.TextureCount(); ++i) {
        const MMI::CreatedTexture ct = MMI::CreatePS2Texture(pak.Texture(i), pak.TextureBlock(), pak.TextureBlockSize());
        TexRef r{{}, i};
        if (ct.error.empty() && MMI::TextureKey(ct.tex, r.key)) out.push_back(r);
    }
    return out;
}
// The original's level 0 as PNG-style RGBA8 (alpha 255 = opaque).
bool DecodeOriginal(const fsw::PakView& pak, int index, int* w, int* h, std::vector<uint8_t>* rgba) {
    std::vector<uint32_t> px;
    if (const auto* pc = pak.Pc()) {
        render::TextureImage img;
        if (!pc->decodeTexture(uint32_t(index), img) || img.levels.empty()) return false;
        *w = img.width, *h = img.height;
        px = std::move(img.levels[0]);
    } else {
        const MMI::CreatedTexture ct = MMI::CreatePS2Texture(pak.Texture(index), pak.TextureBlock(), pak.TextureBlockSize());
        if (!ct.error.empty()) return false;
        MMI::DecodedTexture d = MMI::DecodeTexture(ct.tex, false);
        if (!d.error.empty() || d.levels.empty()) return false;
        *w = d.levels[0].width, *h = d.levels[0].height;
        px = std::move(d.levels[0].rgba);
    }
    rgba->resize(px.size() * 4);
    for (size_t i = 0; i < px.size(); ++i) {
        const uint32_t v = px[i];
        (*rgba)[i * 4] = uint8_t(v), (*rgba)[i * 4 + 1] = uint8_t(v >> 8), (*rgba)[i * 4 + 2] = uint8_t(v >> 16);
        (*rgba)[i * 4 + 3] = uint8_t(std::min(255u, (v >> 24) * 2));
    }
    return true;
}

std::vector<uint8_t> Png(int w, int h, const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> out;
    stbi_write_png_to_func([](void* ctx, void* data, int size) {
        auto* o = static_cast<std::vector<uint8_t>*>(ctx);
        o->insert(o->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
    }, &out, w, h, 4, rgba.data(), w * 4);
    return out;
}

// ---------------------------------------------------------------- WAV
bool ReadWav(const std::vector<uint8_t>& b, assets::SoundPcm* out, std::string* error) {
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0)
        return *error = "not a RIFF WAVE file", false;
    int format = 0, channels = 0, rate = 0, bits = 0;
    for (size_t p = 12; p + 8 <= b.size();) {
        const uint32_t size = Rd32(b.data() + p + 4);
        const uint8_t* d = b.data() + p + 8;
        if (size > b.size() - p - 8) return *error = "truncated chunk", false;
        if (std::memcmp(b.data() + p, "fmt ", 4) == 0 && size >= 16) {
            format = d[0] | d[1] << 8;
            channels = d[2] | d[3] << 8;
            rate = int(Rd32(d + 4));
            bits = d[14] | d[15] << 8;
            if (format == 0xfffe && size >= 26) format = d[24] | d[25] << 8;  // WAVE_FORMAT_EXTENSIBLE sub-format
        } else if (std::memcmp(b.data() + p, "data", 4) == 0) {
            if (format != 1 || bits != 16 || (channels != 1 && channels != 2) || rate <= 0)
                return *error = "only 16-bit PCM mono / stereo WAV files can be rebuilt", false;
            out->rate = rate;
            out->channels = channels;
            out->pcm.resize(size / 2 / size_t(channels) * size_t(channels));
            std::memcpy(out->pcm.data(), d, out->pcm.size() * 2);
            return true;
        }
        p += 8 + size + (size & 1);
    }
    return *error = "no data chunk", false;
}

std::string KeyHex(const uint8_t key[32]) { return Hex(key, 32); }

// What "unchanged" compares (the sha256 column): a PNG's pixels and a WAV's samples, so a file saved again by an
// editor with the same picture / sound is not rebuilt; the bytes for everything else.
std::string ContentSha(const std::string& kind, const uint8_t* data, size_t size) {
    if (kind == "texture") {
        int w = 0, h = 0, n = 0;
        if (stbi_uc* px = stbi_load_from_memory(data, int(size), &w, &h, &n, 4)) {
            Sha256 sha;
            const uint32_t dims[2] = {uint32_t(w), uint32_t(h)};
            sha.update(dims, sizeof dims);
            sha.update(px, size_t(w) * size_t(h) * 4);
            stbi_image_free(px);
            uint8_t d[32];
            sha.digest(d);
            return Hex(d, 32);
        }
    } else if (kind == "sound") {
        assets::SoundPcm pcm;
        std::string error;
        if (ReadWav(std::vector<uint8_t>(data, data + size), &pcm, &error)) {
            Sha256 sha;
            const int32_t head[2] = {pcm.rate, pcm.channels};
            sha.update(head, sizeof head);
            sha.update(pcm.pcm.data(), pcm.pcm.size() * 2);
            uint8_t d[32];
            sha.digest(d);
            return Hex(d, 32);
        }
    }
    return ShaHex(data, size);
}

}  // namespace

// ---------------------------------------------------------------- LNG text
bool LngToText(const std::vector<uint8_t>& lng, std::string* text) {
    if (lng.size() >= 12 && Rd32(lng.data()) == 0) {  // an empty table (the PC's Chinese / Portuguese)
        *text = "#lng 0\n";
        return true;
    }
    CLocationStringTable t;
    if (lng.size() < 12 || !t.SetupWithData(lng.data(), uint32_t(lng.size()))) return false;
    std::string s = "#lng " + std::to_string(t.SearchCount()) + "\n";
    for (uint32_t i = 0; i < t.Count(); ++i) {
        const auto e = t.EntryAt(i);
        char key[16];
        std::snprintf(key, sizeof key, "0x%08x", e.key);
        s += key;
        if (e.offset) {
            s += '\t';
            for (char c : LocationToUtf8(t.StringAt(e.offset))) {
                if (c == '\n') s += "\\n";
                else if (c == '\r') s += "\\r";
                else if (c == '\t') s += "\\t";
                else if (c == '\\') s += "\\\\";
                else s += c;
            }
        }
        s += '\n';
    }
    *text = std::move(s);
    return true;
}

bool TextToLng(const std::string& text, std::vector<uint8_t>* lng, std::string* error) {
    std::istringstream in(text);
    std::string line;
    uint32_t search = ~0u;
    std::vector<std::pair<uint32_t, uint32_t>> entries;
    std::u16string strings(1, u'\0');  // offset 0: the empty string
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.rfind("#lng ", 0) == 0) {
            search = uint32_t(std::strtoul(line.c_str() + 5, nullptr, 10));
            continue;
        }
        if (line[0] == '#') continue;
        const size_t tab = line.find('\t');
        const std::string keyText = line.substr(0, tab);
        char* end = nullptr;
        const unsigned long key = std::strtoul(keyText.c_str(), &end, 16);
        if (keyText.size() < 3 || keyText.compare(0, 2, "0x") != 0 || !end || *end)
            return *error = "line " + std::to_string(number) + ": no 0x<key>", false;
        uint32_t offset = 0;
        if (tab != std::string::npos) {
            std::string value;
            for (size_t i = tab + 1; i < line.size(); ++i) {
                if (line[i] == '\\' && i + 1 < line.size()) {
                    const char c = line[++i];
                    value += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c;
                } else {
                    value += line[i];
                }
            }
            offset = uint32_t(strings.size() * 2);
            strings += LocationFromUtf8(value);
            strings += u'\0';
        }
        entries.push_back({uint32_t(key), offset});
    }
    // Find bsearches the first searchCount entries: they must stay sorted (new keys are sorted in)
    if (search > entries.size()) search = uint32_t(entries.size());
    std::stable_sort(entries.begin(), entries.begin() + search, [](auto& a, auto& b) { return a.first < b.first; });
    lng->clear();
    auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) lng->push_back(uint8_t(v >> (8 * i))); };
    put(uint32_t(entries.size()));
    put(search);
    put(uint32_t(strings.size() * 2));
    for (auto& [k, o] : entries) put(k), put(o);
    for (char16_t c : strings) lng->push_back(uint8_t(c)), lng->push_back(uint8_t(c >> 8));
    return true;
}

// ---------------------------------------------------------------- extract
ToolResult ExtractAssets(const fs::path& install, const fs::path& folder, const ExtractOptions& options, const ToolLog& log) {
    ToolResult res;
    auto say = [&](const std::string& s) { if (log) log(s); };
    std::error_code ec;
    if (!fs::is_regular_file(install / "fsw_install.ini", ec)) {
        res.message = install.string() + " is not an installed game.";
        return res;
    }
    assets::SetOverridesEnabled(false);  // the original's assets, whatever was rebuilt
    MMI::SetBOLTPath(install);
    const fs::path& root = MMI::GetBOLTPath();
    const bool pc = fsw::pc::installed();
    fs::create_directories(folder, ec);
    Table table;
    auto addFile = [&](const std::string& rel, const std::string& kind, const std::string& key, const void* data,
                       size_t size, const std::string& info) {
        if (!WriteAll(folder / rel, data, size)) {
            say("cannot write " + (folder / rel).string());
            ++res.failed;
            return;
        }
        table.add({rel, kind, key, ContentSha(kind, static_cast<const uint8_t*>(data), size), info});
        ++res.written;
    };

    std::vector<std::string> logical;
    Walk(root, "", &logical);
    const std::vector<std::string> paks = LevelPaks(pc, root);

    // textures and memory files: keys of every level first, so assets of several levels go to shared/
    if (options.textures || options.config) {
        std::map<std::string, std::set<std::string>> texLevels, memLevels;
        for (const std::string& path : paks) {
            Level L;
            if (!LoadLevel(pc, path, &L)) continue;
            for (const TexRef& t : PakTextures(L.pak)) texLevels[KeyHex(t.key)].insert(L.name);
            for (const auto& f : MemFiles(L.pak)) {
                uint8_t key[32];
                assets::MemFileKey(f.crc, f.data, f.size, key);
                memLevels[KeyHex(key)].insert(L.name);
            }
        }
        // file names of memory files: strings of the executables and of every pak / memory file
        std::map<uint32_t, std::string> names;
        if (options.config) {
            for (const std::string& path : logical) {
                const std::string ext = Lower(fs::path(path).extension().string());
                if (ext == ".exe" || ext == ".dll" || ext == ".14" || ext == ".irx" || Lower(path) == "modules.blt") {
                    std::vector<uint8_t> b;
                    if (ReadLogical(root, path, &b)) CollectNames(b.data(), b.size(), &names);
                }
            }
            for (int i = 0; i < 10; ++i)
                if (const char* n = LocationGetLanguageName(i)) {
                    const std::string s = std::string(n) + ".lng";
                    names.emplace(CalcLowerCRC(s.c_str()), s);
                }
        }
        std::set<std::string> done;
        for (const std::string& path : paks) {
            Level L;
            if (!LoadLevel(pc, path, &L)) {
                say(path + ": does not load");
                ++res.failed;
                continue;
            }
            say("level " + L.name);
            if (options.textures) {
                const auto labels = TextureLabels(L.pak);
                for (const TexRef& t : PakTextures(L.pak)) {
                    const std::string key = KeyHex(t.key);
                    if (!done.insert("t" + key).second) continue;
                    int w = 0, h = 0;
                    std::vector<uint8_t> rgba;
                    if (!DecodeOriginal(L.pak, t.index, &w, &h, &rgba)) {
                        ++res.failed;
                        continue;
                    }
                    const bool shared = texLevels[key].size() > 1;
                    auto label = labels.find(t.index);
                    char idx[16];
                    std::snprintf(idx, sizeof idx, "%04d", t.index);
                    std::string name = label != labels.end() ? Safe(label->second) : std::string(idx);
                    if (shared) name += "_" + key.substr(0, 8);
                    else if (label != labels.end()) name = std::string(idx) + "_" + name;
                    const std::string rel = "textures/" + (shared ? std::string("shared") : Safe(L.name)) + "/" + name + ".png";
                    const auto png = Png(w, h, rgba);
                    addFile(rel, "texture", key, png.data(), png.size(),
                            L.name + " #" + std::to_string(t.index) + " " + std::to_string(w) + "x" + std::to_string(h));
                }
            }
            if (options.config) {
                std::map<uint32_t, std::string> local = names;
                if (L.pak.Main()) CollectNames(L.pak.Main(), L.pak.MainSize(), &local);
                const auto files = MemFiles(L.pak);
                for (const auto& f : files) CollectNames(f.data, f.size, &local);
                for (const auto& f : files) {
                    uint8_t k[32];
                    assets::MemFileKey(f.crc, f.data, f.size, k);
                    const std::string key = KeyHex(k);
                    if (!done.insert("m" + key).second) continue;
                    char crc[16];
                    std::snprintf(crc, sizeof crc, "%08x", f.crc);
                    auto nm = local.find(f.crc);
                    const std::string name = nm != local.end() ? Safe(nm->second) : std::string(crc) + ".bin";
                    const std::string dir = "config/" + (memLevels[key].size() > 1 ? std::string("shared") : Safe(L.name)) + "/";
                    const std::string info = L.name + " crc 0x" + crc;
                    std::string text;
                    if (Lower(fs::path(name).extension().string()) == ".lng" &&
                        LngToText(std::vector<uint8_t>(f.data, f.data + f.size), &text)) {
                        addFile(dir + name + ".txt", "memtext", key, text.data(), text.size(), info);
                        continue;
                    }
                    std::string rel = dir + name;
                    if (nm != local.end() && memLevels[key].size() > 1 && fs::exists(folder / rel, ec))
                        rel = dir + fs::path(name).stem().string() + "_" + key.substr(0, 8) + fs::path(name).extension().string();
                    addFile(rel, "memfile", key, f.data, f.size, info + (nm != local.end() ? " " + nm->second : ""));
                }
            }
        }
    }

    // sounds: every sample / stream the sound banks name (PS2 BOLT audio)
    if (options.sounds && !pc) {
        MMI::BOLTLib* audio = nullptr;
        MMI::BOLTLib* video = nullptr;
        MMI::OpenBOLTLib(&audio, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath("Bolt/fswaudio.blt").string());
        MMI::OpenBOLTLib(&video, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath("Bolt/mmividef.blt").string());
        std::set<std::string> done;
        for (const SoundBankName& b : kSoundBanks) {
            mma::Bank bank;
            if (!audio || !LoadMMABank(b.name, &bank, nullptr)) continue;
            say("sound bank " + std::string(b.name));
            for (uint32_t i = 0; i < bank.Count(); ++i) {
                mma::Cue cue;
                if (!bank.ReadCue(i, &cue)) continue;
                for (size_t v = 0; v < cue.variants.size(); ++v)
                    for (size_t k = 0; k < cue.variants[v].samples.size(); ++k) {
                        const mma::Sample& s = cue.variants[v].samples[k];
                        MMI::BOLTLib* lib = audio;
                        MMI::AudioSampleInfo info;
                        bool ok;
                        if (s.flags & mma::kStream) {
                            const bool fromVideo = cue.crc == 0xe6ce46a0;
                            lib = fromVideo ? video : audio;
                            ok = lib && MMI::CreateAudioStreamInfoForBOLTMember(lib, fromVideo ? 0x30000 : s.member,
                                                                                 mma::StreamRate(s.flags), s.flags & mma::kStereo, &info);
                        } else {
                            ok = MMI::ReadMemberVagInfo(audio, s.member, &info);
                            info.flags &= uint16_t(~MMI::kAudioStream);
                        }
                        uint8_t key[32];
                        if (!ok || !fsw::import::ps2::SoundKey(lib, info, key)) continue;
                        const std::string hex = KeyHex(key);
                        if (!done.insert(hex).second) continue;
                        std::vector<int16_t> pcm;
                        int ch = 1;
                        if (!MMI::DecodeAudioSample(lib, info, &pcm, &ch) || pcm.empty()) {
                            ++res.failed;
                            continue;
                        }
                        char name[96];
                        std::snprintf(name, sizeof name, "%08x_%zu_%zu_%06x.wav", cue.crc, v, k, s.member);
                        auto wav = fsw::audio::WavHeader(ch, info.rate, uint32_t(pcm.size() * 2));
                        wav.insert(wav.end(), reinterpret_cast<uint8_t*>(pcm.data()), reinterpret_cast<uint8_t*>(pcm.data() + pcm.size()));
                        char inf[96];
                        std::snprintf(inf, sizeof inf, "%s cue 0x%08x member 0x%06x %d Hz %s", b.name, cue.crc, s.member,
                                      int(info.rate), ch == 2 ? "stereo" : "mono");
                        addFile("sounds/" + std::string(b.name) + "/" + name, "sound", hex, wav.data(), wav.size(), inf);
                    }
            }
        }
        if (audio) MMI::CloseBOLTLib(&audio);
        if (video) MMI::CloseBOLTLib(&video);
    }

    // sounds of a PC / Xbox install: every wave of the XACT wave banks (the Audio folder's once, then each level's)
    if (options.sounds && pc) {
        std::set<std::string> done, used;
        bool folderDone = false;
        auto waves = [&](const fsw::pc::Audio& audio) {
            for (const auto& [bank, ids] : audio.waveBanks()) {
                say("wave bank " + bank);
                for (size_t n = 0; n < ids.size(); ++n) {
                    if (folderDone && audio.inFolder(ids[n])) continue;
                    std::vector<uint8_t> bytes;
                    uint32_t format = 0;
                    if (!audio.encoded(ids[n], bytes, format)) {
                        ++res.failed;
                        continue;
                    }
                    uint8_t key[32];
                    fsw::pc::waveKey(bytes, format, key);
                    const std::string hex = KeyHex(key);
                    if (!done.insert(hex).second) continue;
                    fsw::audio::SoundData sound;
                    if (!fsw::pc::decodeWave(bytes, format, sound) || sound.channels.empty()) {
                        ++res.failed;
                        continue;
                    }
                    const size_t ch = sound.channels.size(), frames = sound.channels[0].pcm.size();
                    std::vector<int16_t> pcm(frames * ch);
                    for (size_t c = 0; c < ch; ++c)
                        for (size_t i = 0; i < frames; ++i) pcm[i * ch + c] = sound.channels[c].pcm[i];
                    char name[32];
                    std::snprintf(name, sizeof name, "%04zu", n);
                    // a bank name of several levels with other waves at that index keeps both
                    std::string rel = "sounds/" + Safe(bank) + "/" + name + ".wav";
                    if (!used.insert(rel).second) used.insert(rel = "sounds/" + Safe(bank) + "/" + name + "_" + hex.substr(0, 8) + ".wav");
                    auto wav = fsw::audio::WavHeader(int(ch), sound.rate, uint32_t(pcm.size() * 2));
                    wav.insert(wav.end(), reinterpret_cast<uint8_t*>(pcm.data()), reinterpret_cast<uint8_t*>(pcm.data() + pcm.size()));
                    char inf[96];
                    std::snprintf(inf, sizeof inf, "%s wave %zu %d Hz %s", bank.c_str(), n, sound.rate, ch == 2 ? "stereo" : "mono");
                    addFile(rel, "sound", hex, wav.data(), wav.size(), inf);
                }
            }
        };
        fsw::pc::Audio shared;
        if (shared.loadShared()) {
            waves(shared);
            folderDone = true;
        }
        for (const std::string& path : paks) {
            Level L;
            fsw::pc::Audio audio;
            if (!LoadLevel(pc, path, &L) || !L.pak.Pc() || !audio.load(*L.pak.Pc())) {
                say(path + ": no sounds");
                ++res.failed;
                continue;
            }
            say("level " + L.name + " sounds");
            waves(audio);
        }
    }

    // text tables and whole files
    for (const std::string& path : logical) {
        const std::string lower = Lower(path);
        const std::string top = lower.substr(0, lower.find('/'));
        const bool lng = Lower(fs::path(path).extension().string()) == ".lng";
        if (options.text && lng) {
            std::vector<uint8_t> b;
            std::string text;
            if (ReadLogical(root, path, &b) && LngToText(b, &text))
                addFile("text/" + path + ".txt", "text", ShaHex(b.data(), b.size()), text.data(), text.size(), path);
            else
                ++res.failed;
        }
        if (options.files && top != "movies" && top != "attract") {
            std::vector<uint8_t> b;
            if (!ReadLogical(root, path, &b)) {
                ++res.failed;
                continue;
            }
            addFile("files/" + path, "file", ShaHex(b.data(), b.size()), b.data(), b.size(), path);
        }
    }

    // language packages: language.ini and the table as text
    if (options.languages)
        for (const auto& pack : assets::ListLanguagePacks(root)) {
            const std::string dir = "languages/" + pack.folder + "/";
            const std::string ini = assets::SerializeLanguagePack(pack);
            addFile(dir + assets::kLanguageInfoName, "langinfo", "", ini.data(), ini.size(), pack.folder);
            std::vector<uint8_t> b;
            std::string text;
            if (!pack.text.empty() && ReadLogical(root, pack.text, &b) && LngToText(b, &text))
                addFile(dir + "text.txt", "langtext", "", text.data(), text.size(), pack.folder);
        }

    const std::string ini = "[assets]\ngame = fsw\nsource = " + std::string(pc ? "pc" : "ps2") + "\nformat = " +
                            std::to_string(assets::kFormatVersion) + "\n";
    WriteAll(folder / kInfo, ini.data(), ini.size());
    if (!table.write(folder)) {
        res.message = "Cannot write " + (folder / kTable).string() + ".";
        return res;
    }
    res.ok = res.failed == 0;
    res.message = "Extracted " + std::to_string(res.written) + " files to " + folder.string() +
                  (res.failed ? " (" + std::to_string(res.failed) + " could not be read)." : ".");
    return res;
}

// ---------------------------------------------------------------- rebuild
ToolResult RebuildAssets(const std::vector<fs::path>& folders, const fs::path& install, const ToolLog& log) {
    ToolResult res;
    auto say = [&](const std::string& s) { if (log) log(s); };
    std::error_code ec;
    if (!fs::is_regular_file(install / "fsw_install.ini", ec)) {
        res.message = install.string() + " is not an installed game.";
        return res;
    }
    // later folders win: one source per asset key / logical path
    std::map<std::string, assets::Source> byId;
    std::vector<std::string> order;
    auto put = [&](const std::string& id, assets::Source s) {
        if (!byId.count(id)) order.push_back(id);
        byId[id] = std::move(s);
    };
    // every folder's extracted sounds (a language's speech names them by their sounds/ path)
    std::map<std::string, std::string> soundKeys;  // lower-case "sounds/..." -> key
    std::vector<std::vector<Row>> tables;
    for (const fs::path& folder : folders) {
        std::vector<Row> rows;
        if (!Table::read(folder, &rows) && !fs::is_directory(folder / "languages", ec)) {
            res.message = (folder / kTable).string() + " is missing: extract the assets into that folder first.";
            return res;
        }
        for (const Row& r : rows)
            if (r.kind == "sound") soundKeys[Lower(r.file)] = r.key;
        tables.push_back(std::move(rows));
    }
    for (size_t fi = 0; fi < folders.size(); ++fi) {
        const fs::path& folder = folders[fi];
        const std::vector<Row>& rows = tables[fi];
        std::set<std::string> listed;
        for (const Row& r : rows) {
            listed.insert(r.file);
            if (r.kind == "langinfo" || r.kind == "langtext") continue;  // (the languages below)
            std::vector<uint8_t> bytes;
            if (!ReadAll(folder / r.file, &bytes)) continue;  // removed: the original stays
            if (ContentSha(r.kind, bytes.data(), bytes.size()) == r.sha) continue;  // unchanged
            std::string error;
            uint8_t key[32] = {};
            const bool asset = r.kind == "texture" || r.kind == "sound" || r.kind == "memfile" || r.kind == "memtext";
            if (asset && !Unhex(r.key, key)) error = "bad key";
            std::vector<uint8_t> payload;
            uint32_t kind = 0;
            std::string path;
            if (!error.empty()) {
            } else if (r.kind == "texture") {
                int w = 0, h = 0, n = 0;
                stbi_uc* px = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &n, 4);
                if (!px) error = "not a PNG file";
                else if (w > 16384 || h > 16384) error = "larger than 16384 pixels";
                else payload = assets::TexturePayload(w, h, px);
                if (px) stbi_image_free(px);
                kind = assets::kTextureOverride;
            } else if (r.kind == "sound") {
                assets::SoundPcm pcm;
                if (ReadWav(bytes, &pcm, &error)) payload = assets::SoundPayload(pcm.rate, pcm.channels, pcm.pcm);
                kind = assets::kSoundOverride;
            } else if (r.kind == "memfile") {
                payload = std::move(bytes);
                kind = assets::kMemFileOverride;
            } else if (r.kind == "memtext") {
                TextToLng(std::string(bytes.begin(), bytes.end()), &payload, &error);
                kind = assets::kMemFileOverride;
            } else if (r.kind == "text") {
                if (TextToLng(std::string(bytes.begin(), bytes.end()), &payload, &error)) path = r.info;
            } else if (r.kind == "file") {
                payload = std::move(bytes);
                path = r.info;
            } else {
                error = "unknown kind " + r.kind;
            }
            if (!error.empty()) {
                say((folder / r.file).string() + ": " + error);
                ++res.failed;
                continue;
            }
            if (kind) {
                assets::Source s = assets::BytesSource(std::move(payload), "#" + r.kind + "/" + r.key, "");
                s.flags = assets::kInternal;
                s.assetKind = kind;
                std::memcpy(s.assetKey, key, 32);
                put(std::to_string(kind) + ":" + r.key, std::move(s));
            } else {
                put("file:" + Lower(path), assets::BytesSource(std::move(payload), path, ""));
            }
            say("rebuilt " + r.file);
        }
        // files added under files/: new or replaced logical files
        if (fs::is_directory(folder / "files", ec))
            for (auto it = fs::recursive_directory_iterator(folder / "files", ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (ec || !it->is_regular_file(ec)) continue;
                const std::string rel = it->path().lexically_relative(folder).generic_string();
                if (listed.count(rel)) continue;
                const std::string path = it->path().lexically_relative(folder / "files").generic_string();
                put("file:" + Lower(path), assets::FileSource(it->path(), path, ""));
                say("added " + rel);
            }
        // languages/<Folder>/: a changed or new language package
        if (fs::is_directory(folder / "languages", ec))
            for (const auto& e : fs::directory_iterator(folder / "languages", ec)) {
                if (!e.is_directory(ec)) continue;
                const std::string name = e.path().filename().string();
                const std::string rel = "languages/" + name + "/";
                std::vector<uint8_t> iniBytes, textBytes;
                if (!ReadAll(e.path() / assets::kLanguageInfoName, &iniBytes)) {
                    say((e.path() / assets::kLanguageInfoName).string() + ": missing");
                    ++res.failed;
                    continue;
                }
                const bool hasText = ReadAll(e.path() / "text.txt", &textBytes);
                std::vector<fs::path> extra;  // movies / speech
                for (const char* sub : {"movies", "speech"})
                    if (fs::is_directory(e.path() / sub, ec))
                        for (auto it = fs::recursive_directory_iterator(e.path() / sub, ec); it != fs::recursive_directory_iterator(); it.increment(ec))
                            if (!ec && it->is_regular_file(ec)) extra.push_back(it->path());
                // unchanged since the extraction: the install's own language stays
                auto unchanged = [&](const std::string& file, const std::vector<uint8_t>& bytes) {
                    for (const Row& r : rows)
                        if (r.file == file) return ContentSha(r.kind, bytes.data(), bytes.size()) == r.sha;
                    return false;
                };
                if (extra.empty() && unchanged(rel + assets::kLanguageInfoName, iniBytes) &&
                    (!hasText || unchanged(rel + "text.txt", textBytes)))
                    continue;
                std::string iniText(iniBytes.begin(), iniBytes.end());
                const std::string textPath = std::string(assets::kLanguagesDir) + "/" + name + "/Text.lng";
                if (hasText) iniText += "\n[language]\ntext = " + textPath + "\n";  // (the rebuilt table)
                assets::LanguagePack pack;
                if (!assets::ParseLanguagePack(name, iniText, &pack)) {
                    say((e.path() / assets::kLanguageInfoName).string() +
                        ": needs a code (letters / digits) and a table (text.txt) or a fallback language");
                    ++res.failed;
                    continue;
                }
                const std::string group = assets::LanguagePackGroup(name);
                std::string error;
                if (hasText) {
                    std::vector<uint8_t> lng;
                    if (!TextToLng(std::string(textBytes.begin(), textBytes.end()), &lng, &error)) {
                        say((e.path() / "text.txt").string() + ": " + error);
                        ++res.failed;
                        continue;
                    }
                    put("file:" + Lower(textPath), assets::BytesSource(std::move(lng), textPath, group));
                    pack.sources.erase(std::remove_if(pack.sources.begin(), pack.sources.end(),
                                                      [](const auto& s) { return s.first == "text"; }), pack.sources.end());
                    pack.sources.push_back({"text", "mod"});
                }
                for (const fs::path& f : extra) {
                    const std::string sub = f.lexically_relative(e.path()).generic_string();
                    if (sub.rfind("movies/", 0) == 0) {
                        std::string movie = f.filename().string();
                        for (char& c : movie) c = char(std::toupper(static_cast<unsigned char>(c)));
                        const std::string path = std::string(assets::kLanguagesDir) + "/" + name + "/Movies/" + movie;
                        put("file:" + Lower(path), assets::FileSource(f, path, group));
                        std::erase_if(pack.movies, [&](const auto& m) { return m.first == movie; });
                        pack.movies.push_back({movie, path});
                        say("language " + name + ": movie " + movie);
                        continue;
                    }
                    // speech/<sounds path>.wav or speech/<key>.wav: that sound in this language
                    const std::string under = sub.substr(7);
                    const std::string stem = f.stem().string();
                    std::string keyHex;
                    if (stem.size() == 64) keyHex = stem;
                    else if (auto it = soundKeys.find(Lower("sounds/" + under)); it != soundKeys.end()) keyHex = it->second;
                    uint8_t key[32], languageKey[32];
                    std::vector<uint8_t> wav;
                    assets::SoundPcm pcm;
                    if (keyHex.empty() || !Unhex(keyHex, key)) error = "no extracted sound of that name (extract the sounds first)";
                    else if (!ReadAll(f, &wav) || !ReadWav(wav, &pcm, &error)) error = error.empty() ? "cannot read" : error;
                    if (!error.empty()) {
                        say(f.string() + ": " + error);
                        error.clear();
                        ++res.failed;
                        continue;
                    }
                    assets::LanguageSoundKey(pack.code, key, languageKey);
                    assets::Source s = assets::BytesSource(assets::SoundPayload(pcm.rate, pcm.channels, pcm.pcm),
                                                           "#langsound/" + pack.code + "/" + keyHex, group);
                    s.flags = assets::kInternal;
                    s.assetKind = assets::kLanguageSoundOverride;
                    std::memcpy(s.assetKey, languageKey, 32);
                    put("langsound:" + pack.code + ":" + keyHex, std::move(s));
                }
                if (!pack.movies.empty() && pack.source("movies").empty()) pack.sources.push_back({"movies", "mod"});
                const std::string info = assets::SerializeLanguagePack(pack);
                const std::string infoPath = assets::LanguageInfoPath(name);
                put("file:" + Lower(infoPath), assets::BytesSource(std::vector<uint8_t>(info.begin(), info.end()), infoPath, group));
                say("language " + name + " (" + pack.code + ")");
            }
    }
    const fs::path dir = install / assets::kFolder;
    std::vector<assets::Source> sources;
    for (const std::string& id : order) sources.push_back(std::move(byId[id]));
    res.written = sources.size();
    // the earlier build goes first (stale packages included)
    auto removeOld = [&] {
        if (!fs::is_directory(dir, ec)) return;
        for (const auto& e : fs::directory_iterator(dir, ec)) {
            const std::string n = e.path().filename().string();
            if (n == assets::kOverrideIndexName || n.rfind("override-", 0) == 0) fs::remove(e.path(), ec);
        }
        if (fs::is_empty(dir, ec)) fs::remove(dir, ec);
    };
    if (sources.empty()) {
        removeOld();
        res.ok = res.failed == 0;
        res.message = "No edited files: the install uses the original assets.";
        return res;
    }
    removeOld();
    fs::create_directories(dir, ec);
    assets::WriteOptions options;
    options.compress = true;
    assets::WriteStats stats;
    std::string error;
    if (!assets::Write(dir, assets::kOverrideIndexName, "override-", sources, options, &stats, &error)) {
        res.message = "Cannot write the overrides: " + error;
        return res;
    }
    res.ok = res.failed == 0;
    res.message = "Rebuilt " + std::to_string(sources.size()) + " edited assets into " + (dir / assets::kOverrideIndexName).string() +
                  (res.failed ? " (" + std::to_string(res.failed) + " files could not be converted)." : ".");
    return res;
}

// ---------------------------------------------------------------- command line
// ---------------------------------------------------------------- inventory
// One TSV row per measurable asset of an install (notes/ASSETS.md section 8, the release inventory): every named
// surface's texture size (the surface name id, CalcStrID on every release, matches a texture across releases),
// each level's mesh totals, every sound sample's rate / channels / codec (headers only, nothing decoded but the
// level paks' tables), the text tables and the movies. tools/assets/inventory.py compares two of these.
ToolResult InventoryAssets(const fs::path& install, const fs::path& out, const ToolLog& log) {
    ToolResult res;
    auto say = [&](const std::string& s) { if (log) log(s); };
    std::error_code ec;
    if (!fs::is_regular_file(install / "fsw_install.ini", ec)) {
        res.message = install.string() + " is not an installed game.";
        return res;
    }
    assets::SetOverridesEnabled(false);
    MMI::SetBOLTPath(install);
    const fs::path& root = MMI::GetBOLTPath();
    const bool pc = fsw::pc::installed();
    std::string tsv = "# kind\tgroup\tid\tvalues (notes/ASSETS.md section 8)\n";
    auto row = [&](const std::string& kind, const std::string& group, const std::string& id, const std::string& values) {
        tsv += kind + "\t" + group + "\t" + id + "\t" + values + "\n";
        ++res.written;
    };
    char buf[160];
    for (const std::string& path : LevelPaks(pc, root)) {
        Level L;
        if (!LoadLevel(pc, path, &L)) {
            say(path + ": does not load");
            ++res.failed;
            continue;
        }
        say("level " + L.name);
        // textures by surface name id
        std::map<uint32_t, std::pair<int, int>> sizes;
        if (const auto* p = L.pak.Pc()) {
            for (uint32_t i = 0; i < p->count(fsw::pc::Pak::NamedTexture); ++i) {
                const auto rec = p->record(fsw::pc::Pak::NamedTexture, i);
                if (rec.size() < 8) continue;
                const uint32_t id = Rd32(rec.data());
                const int s = p->indexOf(fsw::pc::Pak::Surface, Rd32(rec.data() + 4));
                const int t = s < 0 ? -1 : p->surfaceTexture(uint32_t(s));
                int w = 0, h = 0;
                if (t >= 0 && p->textureSize(uint32_t(t), &w, &h)) sizes[id] = {w, h};
            }
        } else {
            const uint32_t count = L.pak.Header(0x168);
            for (uint32_t k = 0; k < count; ++k) {
                const uint64_t at = uint64_t(L.pak.Header(0xf0)) + uint64_t(k) * 8;
                if (at + 8 > L.pak.MainSize()) break;
                const uint32_t id = Rd32(L.pak.Main() + at);
                const int s = L.pak.FindSurfaceById(id);
                const int t = s < 0 ? -1 : L.pak.SurfaceTexture(s);
                if (t < 0 || t >= L.pak.TextureCount()) continue;
                const MMI::PakTexture tex = L.pak.Texture(t);
                sizes[id] = {1 << tex.Log2Width(), 1 << tex.Log2Height()};
            }
        }
        for (const auto& [id, wh] : sizes) {
            std::snprintf(buf, sizeof buf, "%08x", id);
            row("texture", L.name, buf, std::to_string(wh.first) + "x" + std::to_string(wh.second));
        }
        // meshes: the level's vertex and triangle totals as the importer builds them (static / skinned)
        scene::Scene sc;
        const ScenePakResult r = L.pak.Pc() ? fsw::pc::buildScene(*L.pak.Pc(), sc, false, true) : BuildScene(L.pak, &sc, false, true);
        uint64_t vs = 0, ts = 0, vk = 0, tk = 0;
        size_t meshes = 0;
        for (const scene::Mesh& m : sc.meshes) {
            bool any = false;
            for (const scene::Primitive& prim : m.prims) {
                if (!prim.geometry) continue;
                any = true;
                (m.skin ? vk : vs) += prim.geometry->vertices.size();
                (m.skin ? tk : ts) += prim.geometry->indices.size() / 3;
            }
            meshes += any;
        }
        std::snprintf(buf, sizeof buf, "%zu meshes %" PRIu64 " %" PRIu64 " skinned %" PRIu64 " %" PRIu64 "%s", meshes, vs, ts,
                      vk, tk, r.ok ? "" : " (scene error)");
        row("mesh", L.name, "totals", buf);
        // a PC / Xbox level's own wave banks
        if (const auto* p = L.pak.Pc()) {
            fsw::pc::Audio audio;
            if (audio.load(*p))
                for (const auto& [bank, ids] : audio.waveBanks())
                    for (size_t n = 0; n < ids.size(); ++n) {
                        if (audio.inFolder(ids[n])) continue;
                        std::vector<uint8_t> bytes;
                        uint32_t format = 0;
                        if (!audio.encoded(ids[n], bytes, format)) continue;
                        std::snprintf(buf, sizeof buf, "%u Hz %u ch %s %zu bytes", (format >> 5) & 0x3ffffff, (format >> 2) & 7,
                                      (format & 3) == 1 ? "xbox-adpcm" : (format & 3) == 0 ? "pcm16" : "other", bytes.size());
                        row("sound", L.name + ":" + bank, std::to_string(n), buf);
                    }
        }
    }
    if (pc) {
        fsw::pc::Audio shared;
        if (shared.loadShared())
            for (const auto& [bank, ids] : shared.waveBanks())
                for (size_t n = 0; n < ids.size(); ++n) {
                    std::vector<uint8_t> bytes;
                    uint32_t format = 0;
                    if (!shared.encoded(ids[n], bytes, format)) continue;
                    std::snprintf(buf, sizeof buf, "%u Hz %u ch %s %zu bytes", (format >> 5) & 0x3ffffff, (format >> 2) & 7,
                                  (format & 3) == 1 ? "xbox-adpcm" : (format & 3) == 0 ? "pcm16" : "other", bytes.size());
                    row("sound", "Audio:" + bank, std::to_string(n), buf);
                }
    } else {
        MMI::BOLTLib* audio = nullptr;
        MMI::OpenBOLTLib(&audio, MMI::DefaultBOLTProcs(), MMI::MakePlatformFilePath("Bolt/fswaudio.blt").string());
        std::set<uint32_t> done;
        for (const SoundBankName& b : kSoundBanks) {
            mma::Bank bank;
            if (!audio || !LoadMMABank(b.name, &bank, nullptr)) continue;
            for (uint32_t i = 0; i < bank.Count(); ++i) {
                mma::Cue cue;
                if (!bank.ReadCue(i, &cue)) continue;
                for (const auto& v : cue.variants)
                    for (const mma::Sample& s : v.samples) {
                        if (!done.insert(s.member).second) continue;
                        MMI::AudioSampleInfo info;
                        bool ok;
                        const bool stream = s.flags & mma::kStream;
                        if (stream) {
                            if (cue.crc == 0xe6ce46a0) continue;  // the menu video's sound track
                            ok = MMI::CreateAudioStreamInfoForBOLTMember(audio, s.member, mma::StreamRate(s.flags),
                                                                         s.flags & mma::kStereo, &info);
                        } else {
                            ok = MMI::ReadMemberVagInfo(audio, s.member, &info);
                        }
                        if (!ok) continue;
                        std::snprintf(buf, sizeof buf, "%d Hz %d ch ps2-adpcm%s", int(info.rate),
                                      (s.flags & mma::kStereo) ? 2 : 1, stream ? " stream" : "");
                        std::snprintf(buf + std::strlen(buf), sizeof buf - std::strlen(buf), " %u bytes", unsigned(info.size));
                        row("sound", std::string("Bolt:") + b.name, std::to_string(s.member), buf);
                    }
            }
        }
        if (audio) MMI::CloseBOLTLib(&audio);
    }
    // text tables and movies: what the install has
    std::vector<std::string> logical;
    Walk(root, "", &logical);
    for (const std::string& path : logical) {
        const std::string lower = Lower(path);
        const std::string ext = Lower(fs::path(path).extension().string());
        const std::string top = lower.substr(0, lower.find('/'));
        std::snprintf(buf, sizeof buf, "%" PRIu64 " bytes", assets::FileSize(root / path).value_or(0));
        if (ext == ".lng") row("text", "", path, buf);
        else if (top == "movies" || top == "attract" || top == "video") row("movie", "", path, buf);
    }
    const fs::path tmp = fs::path(out).concat(".part");
    if (!WriteAll(tmp, tsv.data(), tsv.size()) || (fs::rename(tmp, out, ec), ec)) {
        res.message = "cannot write " + out.string();
        return res;
    }
    res.ok = true;
    res.message = std::to_string(res.written) + " rows, " + std::to_string(res.failed) + " failures.";
    return res;
}

int RunAssetTool(int argc, char** argv) {
    if (argc < 2) return -1;
    const std::string cmd = argv[1];
    if (cmd != "--extract-assets" && cmd != "--rebuild-assets" && cmd != "--asset-inventory") return -1;
    std::vector<fs::path> folders;
    fs::path install;
    ExtractOptions opt;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) install = fsw::pathFromUtf8(argv[++i]);
        else if (a == "--kinds" && i + 1 < argc) {
            const std::string k = std::string(",") + argv[++i] + ",";
            auto has = [&](const char* n) { return k.find(std::string(",") + n + ",") != std::string::npos; };
            opt = {has("textures"), has("sounds"), has("text"), has("config"), has("files"), has("languages")};
            if (has("all")) opt = {true, true, true, true, true, true};
        } else folders.push_back(fsw::pathFromUtf8(a));
    }
    if (install.empty() || folders.empty() || (cmd == "--extract-assets" && folders.size() != 1)) {
        std::fprintf(stderr,
                     "usage: fsw --extract-assets <folder> --data <install> [--kinds textures,sounds,text,config,files|all]\n"
                     "       fsw --rebuild-assets <folder> [<folder>...] --data <install>\n");
        return 2;
    }
    auto log = [](const std::string& s) { std::printf("%s\n", s.c_str()), std::fflush(stdout); };
    if (cmd == "--asset-inventory") {
        if (install.empty() || folders.size() != 1) {
            std::fprintf(stderr, "usage: fsw --asset-inventory <out.tsv> --data <install>\n");
            return 2;
        }
        const ToolResult r = InventoryAssets(install, folders[0], log);
        std::printf("%s\n", r.message.c_str());
        return r.ok ? 0 : 1;
    }
    const ToolResult r = cmd == "--extract-assets" ? ExtractAssets(install, folders[0], opt, log) : RebuildAssets(folders, install, log);
    std::printf("%s\n", r.message.c_str());
    return r.ok ? 0 : 1;
}

}  // namespace fsw::modding
