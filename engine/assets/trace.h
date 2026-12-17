#pragma once
// Developer asset trace (off by default): with FSW_DEV_ASSETTRACE=<file> the runtime appends one tab-separated line
// per distinct asset it loads, looks up, instantiates or plays:
//   <kind> \t <level> \t <id, hex> \t <second id, hex> \t <name or note>
// <level> is the current level (SetLevel), "-" before the first. Kinds written by the hooks:
//   level      a level load starts (id 0)
//   file       FSWFILE::Open: a game file or FSW.BLT member by name (id 1 opened, 0 missing)
//   bolt       MMI::GetBOLTMember: archive member id (group << 16 | member), name = the archive
//   memfile    ZeroFile::FindMemFile: CalcStrCRC of the name, id2 1 found / 0 missing
//   text       CLocationStringTable::Find: the text key, id2 1 found / 0 missing
//   surface    XBVideo::UseSurface by name / id: the surface name id, id2 = surface index (ffffffff none)
//   template   ZeroWorld::Template: the name CRC, id2 = node (ffffffff none)
//   instance   a scene object or clone: root node name CRC, id2 = node
//   mesh       a Scene mesh reachable from an instance, clone, draw or RenderNow: id = mesh index
//   msurface   a surface a used mesh's material draws: id = surface index, id2 = surface name id
//   anim       a pose evaluated: id = AnimationSet id, id2 = clip name CRC
//   cue        CSoundEngine::mmiaPlay2: the cue CRC
//   wave       the recording a cue plays: id = FSWAUDIO member / sound index, id2 = cue CRC
//   movie      CVideoObject::Load: the video name CRC, name = the file
// plus the level inventory lines from the importer (inv-*: see fsw/main/mission_load.cpp). Writing happens at once
// (one fflush per new line) so a crash keeps everything; duplicates within a level are dropped.
#include <cstdint>

namespace fsw::assettrace {
// FSW_DEV_ASSETTRACE is set (read once)
bool Enabled();
void SetLevel(const char* name);
void Note(const char* kind, uint32_t id, uint32_t id2 = 0, const char* name = nullptr);
// A line without the duplicate check (inventory rows)
void Line(const char* kind, uint32_t id, uint32_t id2, const char* name);
// Marks a Scene mesh as used once per level: true the first time (the caller then notes its surfaces)
bool FirstMeshUse(int mesh);
}  // namespace fsw::assettrace

#define FSW_ASSET_TRACE(...)                                                          \
    do {                                                                              \
        if (::fsw::assettrace::Enabled()) ::fsw::assettrace::Note(__VA_ARGS__);       \
    } while (0)
