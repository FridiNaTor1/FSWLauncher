#pragma once
#include <memory>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

namespace import {
class WldPak;
}
class PakScene;

struct WldHeader {
    int version;
    int size;
    int dataOffset;
    int objSizes[33];
    int objects[33];
    int objCounts[33];
    int physSize;
    int physZipSize;
    int skinSize;
    int sysSize;
    int sysZipSize;
    int stringCount;
    const char *strings;
    int DSPsize;
    const char *DSPimage;
    int HavokSize;
    const char *HavokData;
    MemFileSystem *tempFiles;
    MemFileSystem *memFiles;
    ZeroColorValue ambientColor;
    ZeroColorValue sunColor;
    ZeroVector3 sunDirection;
    ZeroColorValue fillerColor;
    ZeroVector3 fillerDirection;
    char *VOTable;
    char *MovieTable;
    char *UITable;
    int sysFixupCount;
    int sysFixups;
    unsigned int crcHeader;
};

struct TexTOC {
    int size;
    int crc;
    int offset;
    int zipSize;
    int zipCRC;
};

void SetupLighting();
void ReadCompressedPAK(void *ptr, ZeroDirectStream *pStream, int offset, int size, int zipSize, bool bCopy);
bool LoadLevel(const char *fname);
enum class LevelFailure { NONE, DATA, MEMORY };
LevelFailure GetLevelFailure();  // why the last one couldn't be loaded; that of a mission stays when the menus come after it
extern void (*g_LevelLoaded)();  // for tests: a machine that takes longer for a level and for the menus
extern bool g_bUsePrepared;  // false: always the original pak (--no-prepared)
void *GetPhysData(int size);
void InitShell();
void InitLevel();
bool TMPFileExists(CRC);
void FreeTMP();
void DeleteTMP(CRC);
void FlushTMP();
int LoadWLD(CRC);
void SetupParticles();  // of LoadWLD: the particle effects of the pak
ZeroObject *FindMesh(CRC);
ZeroObject *LoadMesh(ZeroObject *obj, CRC, bool);
char *GetTRI();
void FreeLevel();
void StartLoadingBar(bool cache);
void OffsetLoadingBar(float time);
void UpdateLoadingBar(float time1, float time2);
void StopLoadingBar();
bool VerifyDLLevel(CRC);
char QuickVerifyDLLevel(CRC);
bool VerifyDLCampaign(const char *path);

// The loaded pak: what the original had in g_Header, g_SysData and g_PhysData. Null before the first level.
const import::WldPak *GetPAK();
// Makes it the loaded one, with its files (LoadLevel does)
void UsePAK(std::unique_ptr<import::WldPak> pak);
void RegisterHKDescriptors();
// Materials, meshes, cookies, descriptors and objects of a pak (the renderer's part of ConstructObjects)
void ConstructSceneObjects(const import::WldPak &pak);
// What they made of the loaded pak; empty before the first level
const PakScene &GetPakScene();

extern bool g_bLoadingBar;
void RegisterABKs();
extern CPageAnimCache g_AnimCache;

}  // namespace fswth
