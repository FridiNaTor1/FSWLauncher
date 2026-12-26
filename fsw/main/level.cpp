#include "import/pc/audio.h"
#include "main/level.h"
#ifndef __vita__
#include "prepared/level.h"
#endif
#ifdef __vita__
#include "main/fswfile.h"
#include "platform/iso9660.h"
#include "platform/vita_formats.h"
#include "prepared/gxm_cache.h"
#include "platform/gxm_resources.h"
#include "import/pc/handheld.h"
#include <array>
#include <fstream>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <malloc.h>
#endif
#include "ui/map_zoom.h"
#include "import/pc/files.h"

#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "import/ps2/gs_state.h"
#include "interface/crc.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "main/location.h"
#include "main/sharp_fonts.h"
#include "main/settings.h"
#include "import/ps2/layer.h"
#include "mmi/system.h"
#include "import/ps2/texture.h"
#include "sound/sound_engine.h"
#include "utility/zero_file.h"
#include "assets/overrides.h"
#include "assets/vfs.h"
#include "assets/trace.h"

using fsw::render::Textures;

int CurrentLanguage = 0;

namespace {
LoadedLevel* gLevel = nullptr;
#ifdef __vita__
using fsw::prepared::GxmFormat;
using fsw::prepared::gxmFormat;
using fsw::prepared::GxmCache;
uint64_t loadStart;
void ReportLoad(const char* phase) {
    SceKernelFreeMemorySizeInfo memory{};
    memory.size = sizeof memory;
    const int status = sceKernelGetFreeMemorySize(&memory);
    const auto heap = mallinfo();
    MMI::BootLog("Vita %s elapsed %u us, heap used %zu arena %zu, free status %d user %d cdram %d phy %d",
                 phase, unsigned(sceKernelGetProcessTimeWide() - loadStart), heap.uordblks, heap.arena,
                 status, memory.size_user, memory.size_cdram, memory.size_phycont);
}
#endif
constexpr int kHeaderRelocations = 0x23;  // LoadLevel's first loop: 0x22 down to 0

uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// _splitpath of the original's C library: drive ("D:"), directory (up to the last separator), name, extension.
void SplitPath(const char* path, std::string* drive, std::string* dir, std::string* name, std::string* ext) {
    std::string p = path ? path : "";
    std::string d;
    if (p.size() >= 2 && p[1] == ':') {
        d = p.substr(0, 2);
        p = p.substr(2);
    }
    const size_t slash = p.find_last_of("\\/");
    const std::string di = slash == std::string::npos ? std::string() : p.substr(0, slash + 1);
    std::string base = slash == std::string::npos ? p : p.substr(slash + 1);
    const size_t dot = base.find_last_of('.');
    const std::string e = dot == std::string::npos ? std::string() : base.substr(dot);
    if (dot != std::string::npos) base.resize(dot);
    if (drive) *drive = d;
    if (dir) *dir = di;
    if (name) *name = base;
    if (ext) *ext = e;
}
}  // namespace

// ---- CUIMissionDataManager ---------------------------------------------------------------------------------------

CUIMissionDataManager* CUIMissionDataManager::Get() {
    static CUIMissionDataManager* s = nullptr;  // 0x... (iGpffffae08)
    if (!s) {
        s = new CUIMissionDataManager;
        s->SetupData();
    }
    return s;
}

void CUIMissionDataManager::SetupData() {
    struct Row { const char* crcName; const char* shortName; const char* prefix; int savepoints; const char* fixedName; };
    // SetupData 0x1e7bf8 (the three epilogues get a fixed name through mbstowcs; ResolveNames overwrites 0..10)
    static const Row kRows[] = {
        {"Chapter1_1", "Ch1", "CS_1_", 4, nullptr},  {"Chapter1_2", "Ch2", "CS_2_", 5, nullptr},
        {"Chapter2_1", "Ch3", "CS_3_", 8, nullptr},  {"Chapter2_2", "Ch4", "CS_4_", 8, nullptr},
        {"Chapter3_1", "Ch5", "CS_5_", 7, nullptr},  {"Chapter3_2", "Ch6", "CS_6_", 8, nullptr},
        {"Chapter4_1", "Ch7", "CS_7_", 5, nullptr},  {"Chapter4_2", "Ch8", "CS_8_", 6, nullptr},
        {"Chapter5_1", "Ch9", "CS_9_", 4, nullptr},  {"Chapter6_1", "Ch10", "CS_10_", 4, nullptr},
        {"Chapter6_2", "Ch11", "CS_11_", 5, nullptr}, {"Epilogue1", "DL1", "CS_DL1_", 3, "Epilogue 1"},
        {"Epilogue2", "DL2", "CS_DL2_", 4, "Epilogue 2"}, {"Epilogue3", "DL3", "CS_DL3_", 6, "Epilogue 3"},
    };
    m_missions.clear();
    const bool loose = fsw::pc::installed();
    for (const Row& r : kRows) {
        // Optional chapters form a suffix. Preserve chapter indices used by
        // profiles and RunLevel even if an installation is incomplete.
        if (loose && r.fixedName && !fsw::pc::ps2Level(r.crcName) &&
            fsw::pc::filePath("Chapters/" + fsw::pc::levelName(r.crcName) + ".pak").empty()) break;
        Mission m;
        if (r.fixedName)
            for (int i = 0; i < 15 && r.fixedName[i]; ++i) m.name[i] = char16_t(r.fixedName[i]);
        m.crc = CalcStrCRC(r.crcName);
        std::snprintf(m.shortName, sizeof m.shortName, "%s", r.shortName);
        std::snprintf(m.imagePrefix, sizeof m.imagePrefix, "%s", r.prefix);
        m.savepoints = r.savepoints;
        m_missions.push_back(m);
    }
}

void CUIMissionDataManager::ResolveNames() {
    for (int i = 0; i < 11 && i < int(m_missions.size()); ++i) {
        char key[64];
        std::snprintf(key, sizeof key, "menu.chapter.chapter%d", i + 1);
        const char16_t* s = LocationGetString(CalcStrCRC(key));
        Mission& m = m_missions[size_t(i)];
        int k = 0;
        for (; k < 0x10 && s && s[k]; ++k) m.name[k] = s[k];
        for (; k < 0x10; ++k) m.name[k] = 0;  // wcsncpy pads
        m.name[0xf] = 0;
    }
}

unsigned CUIMissionDataManager::GetMissionIndex(uint32_t crc) const {
    if (crc == 0) return 0xffffffffu;
    for (unsigned i = 0; i < m_missions.size(); ++i)
        if (m_missions[i].crc == crc) return i;
    return 0xffffffffu;
}

uint32_t CUIMissionDataManager::GetMissionCRCFromShortName(const char* shortName) const {
    if (!shortName) return 0;
    for (const Mission& m : m_missions)
        if (std::strcmp(shortName, m.shortName) == 0) return m.crc;
    return 0;
}

void CUIMissionDataManager::GetPathName(unsigned index, char* out) const {
    // a mission with its own folder (+0x3c) would print "%s\\" of it; none in this build
    if (index < m_missions.size() && m_missions[index].custom) std::strcpy(out, "\\");
    else std::strcpy(out, "D:\\Chapters\\");
}

int CUIMissionDataManager::GetNumSavepoints(unsigned index) const {
    if (index >= m_missions.size()) return 0;
    const int n = m_missions[index].savepoints;
    return n < 0 ? -n : n;
}

std::string GetPakFilePath(const char* levelName) {
    CUIMissionDataManager* m = CUIMissionDataManager::Get();
    char path[0x100];
    m->GetPathName(m->GetMissionIndex(CalcStrCRC(levelName)), path);
    std::string r = path;
    r += fsw::pc::pcLevel(levelName) ? fsw::pc::levelName(levelName) : levelName;
    r += ".pak";  // pcGpffff84dc
    return r;
}

namespace {
// The renames CDirectStream::CDirectStream and RunLevel's lightmap name share: "training<n>" -> "train<n>",
// "...Chapter<n>..." -> "chap" + the name from its 8th character, "Epilogue<n>" -> "DL" + the name from its 9th
std::string ShortLevelName(const std::string& name) {
    std::string r = name;
    auto from = [&](size_t i) { return i < name.size() ? name.substr(i) : std::string(); };
    if (r.find("training") != std::string::npos) r = "train" + from(8);
    if (r.find("Chapter") != std::string::npos) r = "chap" + from(7);
    if (name.find("Epilogue") != std::string::npos) r = "DL" + from(8);
    return r;
}
}  // namespace

std::string DirectStreamPath(const char* path) {
    std::string dir, name, ext;
    SplitPath(path, nullptr, &dir, &name, &ext);
    // the folder without its leading separator, cut after 8 characters; the name cut after 8 characters
    std::string folder = dir.size() > 1 ? dir.substr(1, 8) : std::string();
    std::string n = ShortLevelName(name).substr(0, 8);
    return folder + "\\" + n + ext;
}

std::string LightmapNameForPak(const char* pakPath) {
    std::string name;
    SplitPath(pakPath, nullptr, nullptr, &name, nullptr);
    return "lightmap/" + ShortLevelName(name) + ".LM";
}

std::string PtrPathForPak(const char* pakPath) {
    std::string drive, dir, name;
    SplitPath(pakPath, &drive, &dir, &name, nullptr);
    return drive + dir + name + ".ptr";
}

// ---- LoadLevel / InitLevel -----------------------------------------------------------------------------------------

LoadedLevel* CurrentLevel() { return gLevel; }

// ZeroFile::AddMemFiles(+0x194), (+0x198)
void AddPakMemFiles(const fsw::PakView& pak, const void* tag) {
    auto registerFiles = [tag](std::vector<MemFileEntry> files) {
        // Open files and borrowed strings keep their addresses until FreeLevel.
        for (auto& file : files) {  // notes/ASSETS.md section 3: edited memory files
            size_t size = file.size;
            if (fsw::assets::ReplaceMemFile(file.crc, &file.data, &size)) file.size = size;
#ifdef __vita__
            // LoadLevel 0x16bbe0 registers files in place in the main block.
            // Other archives are discarded after import, and overrides can
            // have a separate owner, so those still need a level copy.
            else if (gLevel && tag == gLevel && gLevel->pcHead && file.size) continue;
#endif
            if (gLevel && tag == gLevel) {
                auto& bytes = gLevel->memoryFiles.emplace_back(file.data, file.data + file.size);
                if (bytes.empty()) bytes.push_back(0);
                file.data = bytes.data();
            }
        }
        ZeroFile::AddMemFiles(std::move(files), tag);
    };
    if (auto* pc = pak.Pc()) {
        for (const auto& system : pc->fileSystems()) {
            std::vector<MemFileEntry> files;
            for (const auto& file : system)
                files.push_back({file.crc, file.data.data(), uint32_t(file.data.size())});
            registerFiles(std::move(files));
        }
        return;
    }
    const size_t mainSize = pak.MainSize();
    for (int h : {0x194, 0x198}) {
        const uint32_t off = pak.Header(h);
        if (off + 4 > mainSize) continue;
        const uint8_t* m = pak.Main() + off;
        const uint32_t n = rd32(m);
        std::vector<MemFileEntry> files;
        for (uint32_t i = 0; i < n && off + 4 + (i + 1) * 12 <= mainSize; ++i) {
            const uint8_t* e = m + 4 + i * 12;
            const uint32_t data = rd32(e + 8), size = rd32(e + 4);
            if (data > mainSize || size > mainSize - data) continue;
            files.push_back({rd32(e), pak.Main() + data, size});
        }
        registerFiles(std::move(files));
    }
}

namespace {
// FSW_DEV_ASSETTRACE: the pak's surfaces and memory files (engine/assets/trace.h; the scene's rows are LoadMission's)
void TraceLevelInventory(const fsw::PakView& pak) {
    char note[96];
    if (const auto* pc = pak.Pc())
        for (auto name : pc->names()) fsw::assettrace::Line("inv-name", CalcStrCRC(std::string(name).c_str()), 0,
                                                            std::string(name).c_str());
    for (int s = 0; s < pak.SurfaceCount(); ++s) {
        const int t = pak.SurfaceTexture(s);
        uint32_t id = 0;
        int w = 0, h = 0;
        if (const auto* pc = pak.Pc()) {
            const auto rec = pc->record(fsw::pc::Pak::Surface, uint32_t(s));
            if (rec.size() >= 16) id = rd32(rec.data() + 12);
        } else {
            id = rd32(pak.Main() + pak.Header(0xa4) + uint32_t(s) * 0xc0 + 4);
            if (t >= 0) {
                const MMI::PakTexture tex = pak.Texture(t);
                w = 1 << tex.Log2Width(), h = 1 << tex.Log2Height();
            }
        }
        std::snprintf(note, sizeof note, "texture=%d size=%dx%d", t, w, h);
        fsw::assettrace::Line("inv-surface", uint32_t(s), id, note);
    }
    for (const MemFileEntry& f : ZeroFile::MemoryFiles()) {
        std::snprintf(note, sizeof note, "size=%u", unsigned(f.size));
        fsw::assettrace::Line("inv-memfile", f.crc, 0, note);
    }
}
}  // namespace

#ifdef __vita__
// Keep the main block in cached user memory. A PC chapter can need
// 26 MiB contiguous and another 12 MiB for just one memory file if
// copied into the newlib heap. FreeLevel removes the tables first.
bool LoadedLevel::LoadHandheldPak(const char* path, bool withTextures) {
    fsw::iso::ImageFile file;
    std::array<uint8_t, 0x800> header;
    if (!file.open(fsw::pc::filePath(path)) || file.size() < header.size() ||
        file.size() > UINT32_MAX - 4095u || !file.read(0, header.data(), header.size())) return false;
    const auto split = fsw::pc::Pak::headSize(header);
    if (split < header.size() || split > file.size()) return false;
    const auto bytes = (uint32_t(split) + 4095u) & ~4095u;
    const auto id = sceKernelAllocMemBlock("FSW level", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, bytes, nullptr);
    if (id < 0) return false;
    void* base = nullptr;
    if (sceKernelGetMemBlockBase(id, &base) < 0) {
        sceKernelFreeMemBlock(id);
        return false;
    }
    pcHead = std::shared_ptr<void>(base, [id](void*) { sceKernelFreeMemBlock(id); });
    std::span head(static_cast<uint8_t*>(base), size_t(split));
    if (!file.read(0, head.data(), head.size())) return false;
    const size_t remaining = size_t(file.size() - split);
    if (!withTextures) return pak.LoadPcMain(head, remaining);
    // ReleasePcTextureBlock drops the textures after the animation sets.
    fsw::FileBytes block(remaining);
    if (!block.empty() && !file.read(split, block.data(), block.size())) return false;
    if (gxmFormat == GxmFormat::Level) source = fsw::prepared::sourceKey(head, block);
    return pak.LoadPcBorrowedHead(head, std::move(block));
}
#endif

bool LoadLevel(const char* pakPath, GameState& /*state*/) {
#ifdef __vita__
    loadStart = sceKernelGetProcessTimeWide();
#endif
    FreeLevel();
#ifdef __vita__
    ReportLoad("free");
#endif
    gLevel = new LoadedLevel;
    LoadedLevel& L = *gLevel;
    L.path = pakPath;
    fsw::assettrace::SetLevel(pakPath);
    std::string levelName;  // a PC install's level imported from a PS2 install takes the PS2 path below
    SplitPath(pakPath, nullptr, nullptr, &levelName, nullptr);
    if (fsw::pc::pcLevel(levelName)) {
#ifdef __vita__
        if (!L.LoadHandheldPak(pakPath, true) || !L.pak.Pc()) {
#else
        auto bytes = fsw::pc::readFile(pakPath);
        fsw::prepared::attach(L, pakPath, true, bytes);
        if (!L.pak.Load(std::move(bytes)) || !L.pak.Pc()) {
#endif
            L.error = std::string(pakPath) + ": " + L.pak.Error();
            return false;
        }
        for (auto name : L.pak.Pc()->names()) CalcStrCRC(name.data());
        AddPakMemFiles(L.pak, gLevel);
        if (fsw::assettrace::Enabled()) TraceLevelInventory(L.pak);
        MMI::BootLog("LoadLevel(%s): %s, %d textures, %d surfaces, %d fonts", pakPath, L.pak.Pc()->xbox() ? "Xbox" : "PC",
                     L.pak.TextureCount(), L.pak.SurfaceCount(), L.pak.FontCount());
#ifdef __vita__
        ReportLoad("pak");
#endif
        return true;
    }
    const std::string ptrPath = PtrPathForPak(pakPath);
    const auto ptr = fsw::ReadFSWFile(DirectStreamPath(ptrPath.c_str()).c_str());
    if (ptr.empty()) {
        L.error = ptrPath + " not found";
        return false;
    }
    for (size_t i = 0; i + 4 <= ptr.size(); i += 4) L.relocations.push_back(rd32(ptr.data() + i));
    const auto path = DirectStreamPath(pakPath);
    auto bytes = fsw::ReadFSWFile(path.c_str());
#ifndef __vita__
    fsw::prepared::attach(L, path, false, bytes);
#else
    if (gxmFormat == GxmFormat::Level) L.source = fsw::prepared::sourceKey(bytes);
#endif
    if (!L.pak.Load(std::move(bytes))) {
        L.error = std::string(pakPath) + ": " + L.pak.Error();
        return false;
    }
    // The relocation the original applies: the first 0x23 offsets are WldHeader fields, the rest are offsets (from
    // the file start) of main-block words. Every relocated word must lie in the header or the main block.
    const uint32_t base = L.pak.Header(0x8) ? L.pak.Header(0x8) : 0x800;
    const uint32_t mainOff = base + L.pak.Header(0x1c8);
    const size_t mainSize = L.pak.MainSize();
    for (size_t i = 0; i < L.relocations.size(); ++i) {
        const uint32_t at = L.relocations[i];
        uint32_t value;
        if (i < size_t(kHeaderRelocations)) {
            if (at + 4 > 0x800) {
                L.error = "relocation outside the header";
                return false;
            }
            value = L.pak.Header(int(at));
        } else {
            if (at < mainOff || at - mainOff + 4 > mainSize) {
                L.error = "relocation outside the main block";
                return false;
            }
            value = rd32(L.pak.Main() + (at - mainOff));
        }
        // (the original relocates every listed word without a check; a few in the levels' Havok data are not
        // main-block offsets, e.g. Train1's 34 words 0xcfe9xxxx: counted, never followed by the port)
        if (value > mainSize) ++L.foreignRelocations;
    }
    // the level's name list (CalcStrCRC of each: records the names for InvertCRC)
    {
        const uint32_t count = L.pak.Header(0x17c), off = L.pak.Header(0x180);
        const uint8_t* p = L.pak.Main() + off;
        const uint8_t* end = L.pak.Main() + mainSize;
        for (uint32_t i = 0; i < count && off < mainSize && p < end; ++i) {
            const uint8_t* z = static_cast<const uint8_t*>(std::memchr(p, 0, size_t(end - p)));
            if (!z) break;
            const uint32_t crc = CalcStrCRC(reinterpret_cast<const char*>(p));
            if (fsw::assettrace::Enabled()) fsw::assettrace::Line("inv-name", crc, 0, reinterpret_cast<const char*>(p));
            p = z + 1;
        }
    }
    AddPakMemFiles(L.pak, gLevel);
    if (fsw::assettrace::Enabled()) TraceLevelInventory(L.pak);
    if (L.foreignRelocations)
        MMI::BootLog("LoadLevel(%s): %d relocated words are not main-block offsets", pakPath, L.foreignRelocations);
    MMI::BootLog("LoadLevel(%s): %zu relocations, %d textures, %d surfaces, %d fonts", pakPath, L.relocations.size(),
                 L.pak.TextureCount(), L.pak.SurfaceCount(), L.pak.FontCount());
    return true;
}

namespace {
#ifdef __vita__
// Resolve the archive's original spelling (Shell, Train1, Chap1_1, ...).
// The target filesystem can be case sensitive.
static bool TextureFile(const LoadedLevel& level, GxmCache& cache) {
    const int member = FindFSWFile(DirectStreamPath(level.path.c_str()).c_str());
    if (!member) return false;
    const auto* names = static_cast<const MMI::BOLTVarStrings*>(MMI::GetBOLTMember(MMI::FSW_Ptr, 0));
    if (!names || member > names->count) return false;
    auto file = std::filesystem::path(names->str[member - 1]).filename();
    const auto path = MMI::GetBOLTPath() / "vita/textures" / file.replace_extension(extension(gxmFormat));
    return cache.open(path, gxmFormat, level.source, level.pak, false);
}

fsw::render::TextureId Prepared(GxmCache& cache, unsigned index, const MMI::TEXTURE& tex) {
    fsw::vita::Texture info;
    fsw::render::PreparedTexture data;
    if (!cache.next(info, data.bytes, 0, fsw::gxm::swizzleTextures, false) ||
        info.index != index || info.format != fsw::vita::Texture::Linear) return 0;
    // The launcher wrote the cache with the same data's texture overrides mounted (vita::prepare), and an override
    // may have its own size (see the decoded path below); without overrides a size change means a stale cache.
    if ((info.width != tex.width || info.height != tex.height || info.levels != std::max(1u, unsigned(tex.mips))) &&
        !fsw::assets::HasAssets(fsw::assets::kTextureOverride)) return 0;
    data.bits = info.bits;
    data.offset = info.paletteBytes();
    data.swizzled = info.swizzled;
    data.minAlpha = info.minAlpha;
    return Textures().createPrepared(info.width, info.height, info.levels, std::move(data));
}
#endif

// XBVideo::AddSurface for one surface of a disc pak: its texture's LAYER state
void SetupDiscSurface(MMI::CreatedTexture& c, fsw::render::TextureId texture, XBSurfaceRef& ref) {
    MMI::LAYER layer;
    layer.texture = &c.tex;
    layer.textureCount = 1;
    layer.filter = c.layer.filter;
    layer.l = c.layer.l;
    layer.k = c.layer.k;
    const MMI::LayerRegs r = MMI::LayerRender(layer, 0);
    const MMI::BlendRegs b = MMI::SetRenderBlendState(layer, 0);
    ref.material.texture = texture;
    ref.material.texWidth = c.tex.width;
    ref.material.texHeight = c.tex.height;
    const fsw::render::TextureImage* img = Textures().get(ref.material.texture);
    fsw::render::TranslateMaterial2D(r.tex0, r.tex1, r.clamp, b.alpha, b.test, true, img ? int(img->levels.size()) : 1,
                        &ref.material);
    ref.width = c.tex.width;
    ref.height = c.tex.height;
}

bool InitDiscTextures(LoadedLevel& L, fsw::MapZoom* loading) {
#ifdef __vita__
    const auto start = sceKernelGetProcessTimeWide();
    GxmCache cache;
    bool cached = TextureFile(L, cache);
    unsigned hits = 0;
#endif
    // FUN_0016b078: CreatePS2Texture for every texture (the GS upload: decoded once into the texture store)
    L.textures.assign(size_t(L.pak.TextureCount()), 0);
    std::vector<MMI::CreatedTexture> created(size_t(L.pak.TextureCount()));
    for (int i = 0; i < L.pak.TextureCount(); ++i) {
        if (loading && !loading->Poll()) return false;
        created[size_t(i)] = MMI::CreatePS2Texture(L.pak.Texture(i), L.pak.TextureBlock(), L.pak.TextureBlockSize());
        if (!created[size_t(i)].error.empty()) continue;
#ifdef __vita__
        if (cached) {
            auto id = Prepared(cache, i, created[size_t(i)].tex);
            if (id) {
                L.textures[size_t(i)] = id;
                ++hits;
                continue;
            }
            cached = false;  // The original disc texels remain in the pak.
        }
#else
        if (L.prepared && L.prepared->texture(i, L.textures[i])) continue;
#endif
        MMI::DecodedTexture d = MMI::DecodeTexture(created[size_t(i)].tex);
        if (!d.error.empty()) continue;
        std::vector<std::vector<uint32_t>> levels;
        for (auto& l : d.levels) levels.push_back(std::move(l.rgba));
        // the decoded size (an asset override may have its own; the material keeps the original's texel space)
        L.textures[size_t(i)] = Textures().create(d.levels[0].width, d.levels[0].height, std::move(levels));
    }
    // XBVideo::AddSurface: every surface with its texture's LAYER state
    L.surfaces.assign(size_t(L.pak.SurfaceCount()), XBSurfaceRef{});
    for (int s = 0; s < L.pak.SurfaceCount(); ++s) {
        const int ti = L.pak.SurfaceTexture(s);
        if (ti < 0 || !L.textures[size_t(ti)]) continue;
        SetupDiscSurface(created[size_t(ti)], L.textures[size_t(ti)], L.surfaces[size_t(s)]);
    }
#ifdef __vita__
    MMI::BootLog("Vita textures %u/%u cached in %u us", hits, unsigned(L.textures.size()),
                 unsigned(sceKernelGetProcessTimeWide() - start));
#endif
    return true;
}

#ifdef __vita__
// Volumes stay in the pak. The other PC / Xbox texels only exist in
// the chosen cache, so there is no source fallback for a missing record.
bool LoadPcCache(LoadedLevel& L) {
    const auto start = sceKernelGetProcessTimeWide();
    const auto pak = fsw::pc::filePath(L.path);
    const bool converted = fsw::pc::handheld::enabled && L.pak.Pc()->count(fsw::pc::Pak::Descriptor);
    const auto dir = converted ? fsw::pc::handheld::folder : "vita/pc";
    auto fail = [&] {
        L.error = "missing or damaged Vita texture cache for " + L.path + ": prepare the data again in the launcher";
        MMI::BootLog("InitPcTextures: %s", L.error.c_str());
        return false;
    };
    if (pak.empty()) return fail();
    L.pcCache = MMI::GetBOLTPath() / dir / pak.filename().replace_extension(extension(gxmFormat));
    auto cache = std::make_shared<GxmCache>();
    if (!cache->open(L.pcCache, gxmFormat, L.source, L.pak, converted)) return fail();
    L.pcRecords.resize(L.textures.size());
    L.pcMipCounts.resize(L.textures.size());
    unsigned hits = 0, blocks = 0, uploaded = 0;
    size_t bytes = 0;
    while (cache->more()) {
        fsw::vita::Texture info;
        fsw::render::PreparedTexture data;
        fsw::prepared::ImageRef at;
        if (!cache->next(info, data.bytes, fsw::vita::pcTextureLimit, fsw::gxm::swizzleTextures,
                         fsw::vita::pcParticleMips, &at) || info.index >= L.textures.size()) return fail();
        data.bits = info.bits;
        data.offset = info.paletteBytes();
        data.format = info.format;
        data.swizzled = info.swizzled;
        data.minAlpha = info.minAlpha;
        bytes += data.bytes.size();
        blocks += info.format != fsw::vita::Texture::Linear;
        const auto id = Textures().createPrepared(int(info.width), int(info.height), info.levels, std::move(data));
        L.textures[info.index] = id;
        L.pcRecords[info.index] = at;
        L.pcMipCounts[info.index] = uint8_t(info.levels);
        ++hits;
        // straight into GPU memory: the level's textures are never all in the heap (whoever needs texels later,
        // the sharp fonts and the sky, reads the record again: CachedPcTexels)
        uploaded += Textures().uploadNow(id);
    }
    if (converted && gxmFormat == GxmFormat::Level) L.geometry = std::move(cache);
    else if (!cache->complete()) return fail();
    MMI::BootLog("Vita PC textures %u/%zu cached (%u UBC), %zu KiB, %u in GPU memory, in %u us", hits, L.textures.size(),
                 blocks, bytes >> 10, uploaded, unsigned(sceKernelGetProcessTimeWide() - start));
    return true;
}
#endif

bool InitPcTextures(LoadedLevel& L, const fsw::pc::Pak& pak, fsw::MapZoom* loading) {
    L.textures.resize(L.pak.TextureCount());
#ifdef __vita__
    (void)loading;
    if (!LoadPcCache(L)) return false;
#else
    for (size_t i = 0; i < L.textures.size(); ++i) {
        if (loading && !loading->Poll()) return false;
        fsw::render::TextureImage image;
        if (L.prepared && L.prepared->texture(unsigned(i), L.textures[i])) continue;
        if (pak.decodeTexture(i, image))
            L.textures[i] = Textures().create(image.width, image.height, std::move(image.levels));
    }
#endif
    L.surfaces.resize(L.pak.SurfaceCount());
    for (size_t i = 0; i < L.surfaces.size(); ++i) {
        int ti = pak.surfaceTexture(i);
        if (ti < 0) continue;
        auto id = L.textures[ti];
        const auto* img = Textures().get(id);
        if (!img) continue;
        auto& ref = L.surfaces[i];
        ref.material.texture = id;
        // the original's texel space (an asset override may decode to another size)
        if (!pak.textureSize(uint32_t(ti), &ref.width, &ref.height)) ref.width = img->width, ref.height = img->height;
        ref.material.texWidth = ref.width;
        ref.material.texHeight = ref.height;
        ref.material.texAlpha = true;
    }
    return true;
}
}  // namespace

bool InitLevel(fsw::MapZoom* loading) {
    if (!gLevel) return false;
    LoadedLevel& L = *gLevel;
    const auto* pak = L.pak.Pc();
    if (!(pak ? InitPcTextures(L, *pak, loading) : InitDiscTextures(L, loading))) return false;
#ifdef __vita__
    ReportLoad("textures");
#endif
    // FUN_0016b0f0 / FUN_0016b538 / FUN_0016b678 / FUN_0016bb48: the level's objects (the shell has none the front end
    // uses): level task.
    // FUN_0016b9b8: Font::Init + FontSys::AddFont(CalcStrCRC(file name without extension))
    for (int i = 0; i < L.pak.FontCount(); ++i) {
        LoadedLevel::FontEntry f;
        if (auto* pc = L.pak.Pc()) {
            if (!pc->readFont(i, f.font)) continue;
        } else if (!f.font.FromRecord(L.pak.Font(i), Font::kRecordSize)) continue;
        f.surface = L.pak.FindSurface(f.font.textureName().c_str());
        if (f.surface >= 0 && L.surfaces[size_t(f.surface)].width) {
            f.font.Init(L.surfaces[size_t(f.surface)].width, L.surfaces[size_t(f.surface)].height);
        }
        std::string name;
        SplitPath(f.font.path().c_str(), nullptr, nullptr, &name, nullptr);
        f.crc = CalcStrCRC(name.c_str());
        L.fonts.push_back(std::move(f));
    }
    fsw::sharpfonts::Build(L);  // QoL preview: outline fonts at the output's scale when FSW_SHARP_FONTS is set
    // FUN_0016ba90: the level's sound banks
    if (auto* pc = L.pak.Pc()) {
        CSoundEngine::Get()->UseImportedBanks(false);
        auto& audio = fsw::pc::levelAudio();
        // on the Vita its wave banks play from the pak file, not a copy (and in a host trace with its reader thread)
        const auto source = MMI::ReadsSoundsLate() ? fsw::pc::filePath(L.path) : std::filesystem::path{};
        if (!audio.load(*pc, source)) {
            MMI::BootLog("InitLevel: invalid PC wave or sound bank");
            audio = {};
        }
        if (loading) loading->StartBankAudio();
        MMI::BootLog("InitLevel: PC %zu cues, %zu waves, %zu fonts, %zu textures", audio.cueCount(),
                     audio.waveCount(), L.fonts.size(), L.textures.size());
#ifdef __vita__
        ReportLoad("audio");
#endif
    } else {
        CSoundEngine::Get()->UseImportedBanks(true);  // a PC install's level imported from a PS2 install
        const uint32_t n = L.pak.Header(0x158), off = L.pak.Header(0xe0);
        for (uint32_t i = 0; i < n && size_t(off) + (i + 1) * 0x14 <= L.pak.MainSize(); ++i)
            CSoundEngine::Get()->AddSoundBank(rd32(L.pak.Main() + off + i * 0x14));
        MMI::BootLog("InitLevel: %u sound banks added, %zu fonts, %zu textures", n, L.fonts.size(), L.textures.size());
    }
    // CurrentLanguage -> CSettings +0x101c (the language menu has set it when it ran), LocationSetup, ResolveNames
    if (CurrentLanguage != 0) CSettings::Get()->language = CurrentLanguage;
    LocationCleanup();
    LocationSetup();
    CUIMissionDataManager::Get()->ResolveNames();
    // LoadLipData(+0x1cc): "<Language>.lip" (a level memory file; Train1: English.lip, 5661 records), when found, into
    // the head animation's lip tables (CAnimHead::s_HeadAnimCount / s_HeadAnimations / s_Keyframes)
    {
        // QoL: a language the release has no records for takes the loaded table's, else the ones the level has
        // (every release has English speech; the PS2 Japan / Korea discs have only their own language's records)
        for (int language : {LocationCurrLanguage(), LocationTableLanguage(), int(kLanguageEnglish),
                             int(kLanguageJapanese), int(kLanguageKorean)}) {
            char name[64];
            std::snprintf(name, sizeof name, "%s.lip", LocationGetLanguageName(language));
            ZeroFile lip(name, "rb");
            if (!lip.IsOpen()) continue;
            fsw::game::LoadLipData(lip.Data(), lip.Size(), language, L.pak.Pc());
            break;
        }
    }
    // (the "<Language>.lng" override (+0x1d0): the shell has none; chapter levels: level task)
    return true;
}

void LoadedLevel::ReleaseImportData() {
#ifndef __vita__
    if (prepared) prepared->report(path);
    prepared.reset();
#endif
    pak.KeepSurfaceNames();
    std::vector<uint32_t>().swap(relocations);
    MMI::ReleaseTextureScratch();
    fsw::render::GetDisplay().trim();
    Textures().finishImport();
#ifdef __vita__
    ReportLoad("ready");
#endif
}

struct LoadedLevel::ImportedSurfaces {
    fsw::PakView pak;  // the PS2 shell (PS2/FSW.BLT's Shell.pak)
    std::unordered_map<std::string, XBSurfaceRef> byName;  // width 0: the PS2 shell has none
    std::vector<fsw::render::TextureId> textures;
};

namespace {
// A picture of a level imported from a PS2 install (its deploy menu image prefix, "CS_DL3_") from the PS2 shell
// (LoadedLevel::imported): the same texture and surface setup as InitDiscTextures.
const XBSurfaceRef* ImportedSurface(LoadedLevel& L, const char* name) {
    if (!L.pak.Pc() || !fsw::pc::ps2Imported()) return nullptr;
    const auto* missions = CUIMissionDataManager::Get();
    bool wanted = false;
    for (unsigned i = 0; i < missions->Count() && !wanted; ++i) {
        const auto& m = missions->At(i);
        const char* level = InvertCRC(m.crc);
        wanted = level && fsw::pc::ps2Level(level) && m.imagePrefix[0] &&
                 std::strncmp(name, m.imagePrefix, std::strlen(m.imagePrefix)) == 0;
    }
    if (!wanted) return nullptr;
    if (!L.imported) {
        L.imported = std::make_shared<LoadedLevel::ImportedSurfaces>();
        if (!L.imported->pak.Load(fsw::ReadFSWFile("Chapters\\Shell.pak")))
            MMI::BootLog("XBVideoUseSurface(%s): the imported PS2 shell: %s", name, L.imported->pak.Error().c_str());
    }
    auto& I = *L.imported;
    auto [it, added] = I.byName.try_emplace(name);
    XBSurfaceRef& ref = it->second;
    if (added) {
        const int s = I.pak.FindSurface(name);
        const int ti = s < 0 ? -1 : I.pak.SurfaceTexture(s);
        if (ti >= 0 && ti < I.pak.TextureCount()) {
            MMI::CreatedTexture c = MMI::CreatePS2Texture(I.pak.Texture(ti), I.pak.TextureBlock(), I.pak.TextureBlockSize());
            MMI::DecodedTexture d = c.error.empty() ? MMI::DecodeTexture(c.tex) : MMI::DecodedTexture{};
            if (c.error.empty() && d.error.empty() && !d.levels.empty()) {
                std::vector<std::vector<uint32_t>> levels;
                for (auto& l : d.levels) levels.push_back(std::move(l.rgba));
                const auto id = Textures().create(d.levels[0].width, d.levels[0].height, std::move(levels));
                I.textures.push_back(id);
                SetupDiscSurface(c, id, ref);
                ref.name = name;
            }
        }
    }
    return ref.width ? &ref : nullptr;
}
}  // namespace

void FreeLevel() {
    if (!gLevel) return;
    fsw::sharpfonts::Release();
    if (gLevel->imported)
        for (fsw::render::TextureId t : gLevel->imported->textures) Textures().destroy(t);
    ZeroFile::DelMemFiles(gLevel);
    for (fsw::render::TextureId t : gLevel->textures)
        if (t) Textures().destroy(t);
    delete gLevel;
    gLevel = nullptr;
    // What the level filled elsewhere. The next level replaces it too, but only after its own files are in memory.
    fsw::pc::levelAudio().release();
    fsw::game::LoadLipData(nullptr, 0);
    fsw::game::CCinematicManager::Get()->FreeCinFiles();
    MMI::ReleaseTextureScratch();
    fsw::render::GetDisplay().trim();
}

const XBSurfaceRef* XBVideoUseSurface(uint32_t id) {
    if (!gLevel) return nullptr;
    const int s = gLevel->pak.FindSurfaceById(id);
    FSW_ASSET_TRACE("surface", id, uint32_t(s));
    if (s < 0 || size_t(s) >= gLevel->surfaces.size() || !gLevel->surfaces[size_t(s)].width) return nullptr;
    return &gLevel->surfaces[size_t(s)];
}

const XBSurfaceRef* XBVideoUseSurface(const char* name) {
    if (!gLevel || !name) return nullptr;
    const int s = gLevel->pak.FindSurface(name);
    if (s < 0) return ImportedSurface(*gLevel, name);
    if (size_t(s) >= gLevel->surfaces.size() || !gLevel->surfaces[size_t(s)].width) return nullptr;
    XBSurfaceRef& r = gLevel->surfaces[size_t(s)];
    if (r.name.empty()) r.name = name;
    return &r;
}

FontRef FontSysGetFont(uint32_t crc) {
    FontRef r;
    if (!gLevel) return r;
    for (const LoadedLevel::FontEntry& f : gLevel->fonts)
        if (f.crc == crc) {
            r.font = &f.font;
            if (f.surface >= 0) r.surface = &gLevel->surfaces[size_t(f.surface)];
            return r;
        }
    return r;
}

#ifdef __vita__
bool CachedPcTexels(fsw::render::TextureId id, fsw::render::TextureImage& out) {
    const auto* L = CurrentLevel();
    if (!L || !id || L->pcCache.empty()) return false;
    for (size_t i = 0; i < L->textures.size(); ++i) {
        if (L->textures[i] != id) continue;
        std::ifstream cache(L->pcCache, std::ios::binary);
        fsw::vita::Texture info;
        std::vector<uint8_t> bytes;
        if (!GxmCache::reread(cache, gxmFormat, L->pcRecords[i], uint32_t(i), info, bytes,
                              fsw::vita::pcTextureLimit, fsw::vita::pcParticleMips)) return false;
        return fsw::pc::decodePrepared({info.format, info.bits, unsigned(info.paletteBytes()), info.width, info.height,
                                        info.levels, bytes}, out);
    }
    return false;
}
#endif

#ifdef __vita__
void ReportLoadPhase(const char* phase) { ReportLoad(phase); }
void ReleasePcTextureBlock() {
    if (gLevel) gLevel->pak.ReleaseTextureBlock();
}
#endif
