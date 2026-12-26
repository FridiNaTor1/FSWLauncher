#pragma once
#include <filesystem>
// The level loader (C:/FSW/FSW/Main/LoadPAK.cpp, Main.cpp; SLES_531.14), ported for every level the port runs (the
// front end's shell.pak now, the training and chapter levels with their tasks):
//   CSettings::GetPakFilePath 0x1760a0  CUIMissionDataManager::GetPathName of the mission (index by CalcStrCRC of the
//                                       level name; not a mission: "D:\Chapters\") + the level name + ".pak"
//   LoadLevel 0x16bbe0                  reads "<drive><dir><name>.ptr" (the relocation list: u32 offsets) and the .pak:
//                                       the 0x800-byte WldHeader (copied to 0x7150b0), the map zoom block (header+8,
//                                       MapZoom::Init: level task), the main block (+0x1c8 / +0x178), relocates (the
//                                       first 0x23 offsets are header fields, the rest main-block words: each gets the
//                                       block's address added), CalcStrCRC of the level's name list (+0x180, count
//                                       +0x17c), ZeroFile::AddMemFiles(+0x194), (+0x198), the texture block (+0x174)
//   InitLevel 0x16c150                  FUN_0016b078 CreatePS2Texture for every _Texture (+0x88, count +0x100);
//                                       XBVideo::AddSurface for every {id, XBSurface*} (+0xf0, count +0x168);
//                                       FUN_0016b0f0 / b538 / b678 / bb48 (objects, animation, object tree: level
//                                       task); FUN_0016b9b8 Font::Init + FontSys::AddFont(CalcStrCRC(the font's file
//                                       name without extension), font) for every font (+0xe8, count +0x160);
//                                       FUN_0016ba90 CSoundEngine::AddSoundBank for every 0x14-byte entry (+0xe0,
//                                       count +0x158: {bank CRC, cue count, -, cue table, -}); CurrentLanguage ->
//                                       CSettings +0x101c; LocationSetup; CUIMissionDataManager::ResolveNames; the
//                                       lip data (+0x1cc) and the "<Language>.lng" override (+0x1d0: chapter levels)
//   CUIMissionDataManager 0x1e7ac0..    the 14 missions (SetupData 0x1e7bf8), ResolveNames, GetMissionIndex,
//                                       GetPathName, GetMissionCRCFromShortName, GetImageCRC, GetNumSavepoints
// The port reads the tables in place (PakView: pointers stay offsets into the main block) instead of patching
// absolute addresses; the .ptr list is still read and checked (every relocated word must lie in its block), which
// is what the relocation guarantees the original.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "interface/font.h"
#include "main/pakview.h"
#ifdef __vita__
#include "prepared/container.h"
#endif
#include "render/draw2d.h"

struct GameState;

// CurrentLanguage 0x5310b0: the language the language menu chose (CUIFunctionHelper::SelectLanguage), 0 before.
extern int CurrentLanguage;

class CUIMissionDataManager {
public:
    struct Mission {        // 0x44 bytes
        char16_t name[0x10] = {};   // +0x00 (ResolveNames: "menu.chapter.chapter<n>")
        uint32_t crc = 0;           // +0x20 CalcStrCRC("Chapter1_1")
        char shortName[6] = {};     // +0x24 "Ch1"
        char imagePrefix[0x12] = {};// +0x2a "CS_1_"
        int custom = 0;             // +0x3c (non-zero: a mission folder of its own; none in this build)
        int savepoints = 0;         // +0x40
    };
    static CUIMissionDataManager* Get();
    void SetupData();
    void ResolveNames();
    unsigned GetMissionIndex(uint32_t crc) const;  // 0xffffffff if none
    uint32_t GetMissionCRCFromShortName(const char* shortName) const;
    void GetPathName(unsigned index, char* out) const;
    int GetNumSavepoints(unsigned index) const;
    unsigned Count() const { return unsigned(m_missions.size()); }
    const Mission& At(unsigned i) const { return m_missions[i]; }

private:
    std::vector<Mission> m_missions;
};

// CSettings::GetPakFilePath: `levelName` is CSettings +0 (the level's name, "shell", "training1").
std::string GetPakFilePath(const char* levelName);

// A surface of the loaded level as XBVideo::UseSurface gives it: the texture (decoded once, as FUN_0016b078
// uploads it) and the 2D material of its LAYER.
struct XBSurfaceRef {
    fsw::render::Material2D material;
    int width = 0, height = 0;
    std::string name;
    // A frame picture drawn in nine parts (the port's remade menu textures, ui/our_art.h): the border band is
    // sliceUV of the texture on each side and sliceSize of the drawn quad, so it keeps the original's proportions
    // while the texture holds only the band at a high resolution. 0: one quad.
    float sliceUV = 0, sliceSize = 0;
};

namespace fsw::prepared { class Level; class GxmCache; }

class LoadedLevel {
public:
#ifdef __vita__
    // Cached user memory backing the PC / Xbox memory files and the import view.
    std::shared_ptr<void> pcHead;
    bool LoadHandheldPak(const char* path, bool withTextures);
#endif
#ifndef __vita__
    std::shared_ptr<fsw::prepared::Level> prepared;
#endif
    fsw::PakView pak;
    std::vector<std::vector<uint8_t>> memoryFiles;
    void ReleaseImportData();
    int foreignRelocations = 0;  // relocated words whose value is not a main-block offset
    std::vector<uint32_t> relocations;  // the .ptr list
    std::vector<XBSurfaceRef> surfaces; // per XBSurface (created by InitLevel)
    std::vector<int> surfaceTexture;    // XBSurface -> _Texture
    std::vector<fsw::render::TextureId> textures;
#ifdef __vita__
    fsw::prepared::Source source{};
    // Only a converted scene keeps its stream until LoadMission. Sky
    // and font reads use an independent handle after the GPU upload.
    std::shared_ptr<fsw::prepared::GxmCache> geometry;
    std::filesystem::path pcCache;
    std::vector<fsw::prepared::ImageRef> pcRecords;
    std::vector<uint8_t> pcMipCounts;  // TextureStore drops the levels after upload
#endif
    struct FontEntry {
        uint32_t crc = 0;
        Font font;
        int surface = -1;
    };
    std::vector<FontEntry> fonts;
    std::string path, error;
    // A PC / Xbox shell with levels imported from a PS2 install (import/pc/files.h): the PS2 shell's pictures of
    // those levels (the deploy menu's "CS_DL3_*"), which the install's own shell lacks; loaded on first use.
    struct ImportedSurfaces;
    std::shared_ptr<ImportedSurfaces> imported;
};

LoadedLevel* CurrentLevel();
#ifdef __vita__
// The texels of the current PC / Xbox level's cached texture `id` (every level, as the desktop decode gives them),
// read again from its GXM cache; false for any other texture.
bool CachedPcTexels(fsw::render::TextureId id, fsw::render::TextureImage& out);
// boot.log: the heap and free memory at a load phase ("Vita <phase> elapsed ...").
void ReportLoadPhase(const char* phase);
// A PC / Xbox level's texture block after its last reader (LoadMission's animation sets): the mission import's peak
// is then without it (notes/VITA.md "PC and Xbox levels").
void ReleasePcTextureBlock();
#endif
// LoadLevel: false (and the reason in CurrentLevel()->error) when the files are missing or malformed.
bool LoadLevel(const char* pakPath, GameState& state);
namespace fsw { class MapZoom; }
bool InitLevel(fsw::MapZoom* loading = nullptr);
// The pak's memory-file tables (WldHeader +0x194 / +0x198) into ZeroFile, owned by `tag` (ZeroFile::DelMemFiles)
void AddPakMemFiles(const fsw::PakView& pak, const void* tag);
void FreeLevel();  // 0x16dc58: the parts the port loads (memory files, fonts, surfaces, textures)

// XBVideo::UseSurface 0x403770 (by name: without extension, ".dds", as given) / by id; null when the level has none.
const XBSurfaceRef* XBVideoUseSurface(const char* name);
const XBSurfaceRef* XBVideoUseSurface(uint32_t id);

// FontSys (C:/FSW/LIBRARIES/SOURCE/INTERFACE/FontSys.cpp): GetFont by the CRC of the font's name ("OCRAEXT14");
// the surface is the font texture's.
struct FontRef {
    const Font* font = nullptr;
    const XBSurfaceRef* surface = nullptr;
};
FontRef FontSysGetFont(uint32_t crc);

// The .ptr file name LoadLevel derives from the .pak path ("D:\Chapters\shell.pak" -> "D:\Chapters\shell.ptr").
std::string PtrPathForPak(const char* pakPath);
// CDirectStream::CDirectStream 0x159fc8: the file the level loader opens for a path: "<folder>\<name><ext>" with the
// folder's leading separator dropped and folder and name cut after 8 characters, the name shortened
// ("D:\Chapters\training1.pak" -> "Chapters\train1.pak", FSW.BLT's "Train1.pak")
std::string DirectStreamPath(const char* path);
// RunLevel 0x16d170: g_PS2lightmapName "lightmap/<shortened name>.LM" ("D:\Chapters\training1.pak" ->
// "lightmap/train1.LM")
std::string LightmapNameForPak(const char* pakPath);
